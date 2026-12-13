#include "core/AtomicFileWriter.h"
#include "core/Project.h"
#include "core/UndoStack.h"
#include "services/automation/AutomationManifestParser.h"
#include "services/automation/AutomationProtocol.h"
#include "services/automation/AutomationService.h"
#include "services/label/LabelEditController.h"
#include "services/project/ProjectController.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace labelqt::core;
using namespace labelqt::services;

namespace {
QJsonObject command(const QString& entry)
{
    return {{"id", "sample"},
            {"entry", entry},
            {"name", "Sample"},
            {"task", QJsonObject{{"scope", "project"}, {"read", QJsonArray{}}, {"write", QJsonArray{}}}}};
}

QJsonObject secretCommand()
{
    auto entry = command("main.py");
    entry.insert("parameters", QJsonArray{QJsonObject{{"key", "password"},
                                                      {"type", "secret"},
                                                      {"secretKey", "token"},
                                                      {"service", "legacy"},
                                                      {"account", "legacy"}}});
    entry.insert("secrets",
                 QJsonArray{QJsonObject{
                     {"key", "token"}, {"environment", "TEST_TOKEN"}, {"service", "legacy"}, {"account", "legacy"}}});
    entry.insert("environment", QJsonObject{{"NORMAL_SETTING", "ok"}});
    return entry;
}

bool writeManifest(const QDir& dir, const QJsonArray& commands)
{
    const QJsonObject manifest{{"apiVersion", 2}, {"name", "Tests"}, {"scripts", commands}};
    return AtomicFileWriter::write(dir.filePath("script.json"), QJsonDocument(manifest).toJson()).has_value();
}

QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
QJsonObject envelope(QJsonArray changes = {})
{
    return {{"apiVersion", 2}, {"taskId", uuid()}, {"sessionId", uuid()}, {"changes", changes}};
}
} // namespace

class AutomationProtocolTests : public QObject {
    Q_OBJECT
private slots:
    void rejectsLegacyAndMalformedOutput()
    {
        QVERIFY(!AutomationProtocol::result({{"apiVersion", 1}, {"operations", QJsonArray{}}}));
        auto valid = envelope();
        QVERIFY(AutomationProtocol::result(valid));
        for (const auto& key : {"apiVersion", "taskId", "sessionId", "changes"}) {
            auto invalid = valid;
            invalid.remove(key);
            QVERIFY(!AutomationProtocol::result(invalid));
        }
        valid.insert("operations", QJsonArray{});
        QVERIFY(!AutomationProtocol::result(valid));
        QJsonObject change{{"pageId", uuid()}, {"labelId", uuid()}, {"text", ""}};
        QVERIFY(AutomationProtocol::result(envelope({change})));
        QVERIFY(!AutomationProtocol::result(envelope({change, change})));
        change.insert("text", QJsonValue::Null);
        QVERIFY(!AutomationProtocol::result(envelope({change})));
        change.remove("text");
        change.insert("position", QJsonObject{{"x", 1.1}, {"y", 0.5}});
        QVERIFY(!AutomationProtocol::result(envelope({change})));
        change.insert("position", QJsonObject{{"x", 0.1}, {"y", "0.5"}});
        QVERIFY(!AutomationProtocol::result(envelope({change})));
        change.remove("position");
        change.insert("groupId", "");
        QVERIFY(!AutomationProtocol::result(envelope({change})));
    }

    void manifestScopesAreExplicit()
    {
        QJsonObject spec{{"scope", "selectedLabels"}, {"read", QJsonArray{"text"}}, {"write", QJsonArray{"text"}}};
        QVERIFY(AutomationProtocol::parseTaskSpec(spec));
        spec.insert("read", QJsonArray{});
        QVERIFY(!AutomationProtocol::parseTaskSpec(spec));
        spec.insert("allowBlindWrites", true);
        QVERIFY(AutomationProtocol::parseTaskSpec(spec));
        spec.insert("allowCreate", true);
        QVERIFY(!AutomationProtocol::parseTaskSpec(spec));
        spec.insert("scope", "currentPage");
        QVERIFY(AutomationProtocol::parseTaskSpec(spec));
        spec.insert("write", QJsonArray{"imageSource"});
        QVERIFY(!AutomationProtocol::parseTaskSpec(spec));
        spec.insert("write", QJsonArray{});
        spec.insert("read", QJsonArray{"txt"});
        QVERIFY(!AutomationProtocol::parseTaskSpec(spec));
    }

    void selectedScopeDoesNotFallBackToWholePage()
    {
        Project project;
        project.setGroups({"dialog"});
        project.images() = {{"a.png", {}, {Label("a", "dialog", {0.2, 0.3}), Label("b", "dialog", {0.4, 0.5})}}};
        AutomationTaskSpec spec;
        spec.readFields = {ProjectField::Text};
        spec.writeFields = {ProjectField::Text};
        QVERIFY(!AutomationScopePlanner::plan(spec, project, 0, {}));
        const auto request = AutomationScopePlanner::plan(spec, project, 0, {1});
        QVERIFY(request);
        QVERIFY(request->pages.isEmpty());
        QCOMPARE(request->writeLabels, QSet<QUuid>{project.images()[0].labels[1].id()});
    }

    void nativeCreateEditDeleteShareOneUndo()
    {
        ProjectController controller;
        Project project;
        project.setGroups({"dialog"});
        project.images() = {{"a.png", {}, {Label("a", "dialog", {0.1, 0.2}), Label("b", "dialog", {0.3, 0.4})}}};
        controller.setProject(std::move(project));
        UndoStack undo;
        LabelEditController editor(controller, undo, {});
        ProjectTaskService tasks(controller, editor);
        AutomationTaskSpec spec;
        spec.scope = AutomationScope::CurrentPage;
        spec.writeFields = {ProjectField::Text, ProjectField::Position, ProjectField::Deleted};
        spec.allowCreate = true;
        const auto request = AutomationScopePlanner::plan(spec, controller.project(), 0, {});
        QVERIFY(request);
        const auto snapshot = tasks.capture(*request);
        QVERIFY(snapshot);
        const auto pageId = snapshot->pages.first().toString(QUuid::WithoutBraces);
        const auto firstId = snapshot->labels[0].id.toString(QUuid::WithoutBraces);
        const auto secondId = snapshot->labels[1].id.toString(QUuid::WithoutBraces);
        const QJsonArray changes{
            QJsonObject{{"pageId", pageId},
                        {"labelId", firstId},
                        {"text", "new"},
                        {"position", QJsonObject{{"x", 0.8}, {"y", 0.9}}}},
            QJsonObject{{"pageId", pageId}, {"labelId", secondId}, {"deleted", true}},
            QJsonObject{{"pageId", pageId},
                        {"text", "added"},
                        {"groupId", snapshot->groups.cbegin().key().toString(QUuid::WithoutBraces)},
                        {"position", QJsonObject{{"x", 0.5}, {"y", 0.5}}}}};
        const auto decoded = AutomationProtocol::result(envelope(changes));
        QVERIFY(decoded);
        const auto receipt = tasks.submit(snapshot->taskId, decoded->changes, "Batch");
        QVERIFY(receipt);
        QCOMPARE(receipt->labels.createdLabels.size(), 1);
        const auto createdId = receipt->labels.createdLabels.first();
        const auto& labels = std::as_const(controller.project()).images()[0].labels;
        QCOMPARE(labels.size(), 3);
        QCOMPARE(labels[0].text(), QString("new"));
        QVERIFY(labels[1].isDeleted());
        undo.undo();
        QCOMPARE(labels.size(), 2);
        QCOMPARE(labels[0].text(), QString("a"));
        QCOMPARE(labels[0].position(), QPointF(0.1, 0.2));
        QVERIFY(!labels[1].isDeleted());
        QVERIFY(!undo.canUndo());
        undo.redo();
        QCOMPARE(labels.last().id(), createdId);
    }

    void pythonSdkRunsThroughNativeCommit()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 is unavailable");
        ProjectController controller;
        Project project;
        project.setGroups({"dialog"});
        project.images() = {{"a.png", {}, {Label("original", "dialog", {0.2, 0.3})}}};
        controller.setProject(std::move(project));
        UndoStack undo;
        LabelEditController editor(controller, undo, {});
        ProjectTaskService tasks(controller, editor);
        AutomationTaskSpec spec;
        spec.readFields = {ProjectField::Text};
        spec.writeFields = {ProjectField::Text};
        const auto request = AutomationScopePlanner::plan(spec, controller.project(), 0, {0});
        QVERIFY(request);
        const auto snapshot = tasks.capture(*request);
        QVERIFY(snapshot);
        const auto input = AutomationProtocol::input(*snapshot, {});
        QVERIFY(!input.contains("project"));
        QVERIFY(!input.value("pages").toArray().first().toObject().contains("imageSource"));
        QVERIFY(!input.value("labels").toArray().first().toObject().contains("labelIndex"));
        const auto examples =
            AutomationManifestParser::discover({QStringLiteral(LABELQT_SOURCE_DIR "/scripts/official")});
        QCOMPARE(examples.size(), 3);
        const auto& script = examples.at(1);
        QCOMPARE(script.id, QStringLiteral("official:test:prefix_selected"));
        AutomationRunner runner;
        AutomationRunResult result;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        connect(&runner, &AutomationRunner::finished, this, [&](const AutomationRunResult& value) { result = value; });
        AutomationPythonSettings settings;
        settings.command = python;
        runner.start(script, *snapshot, {{"prefix", "Reviewed: "}}, {}, {}, settings);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY2(result.success, qPrintable(result.error + result.standardError));
        QCOMPARE(result.output.taskId, snapshot->taskId);
        QVERIFY(tasks.submit(result.output.taskId, result.output.changes, "Script"));
        QCOMPARE(controller.project().images()[0].labels[0].text(), QString("Reviewed: original"));
        undo.undo();
        QCOMPARE(controller.project().images()[0].labels[0].text(), QString("original"));
        undo.redo();
        QCOMPARE(controller.project().images()[0].labels[0].text(), QString("Reviewed: original"));

        for (const int index : {0, 2}) {
            const auto& example = examples.at(index);
            const auto scope = AutomationScopePlanner::plan(example.task, controller.project(), 0, {});
            QVERIFY(scope);
            const auto task = tasks.capture(*scope);
            QVERIFY(task);
            finished.clear();
            runner.start(example, *task, {}, {}, {}, settings);
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
            QVERIFY2(result.success, qPrintable(result.error + result.standardError));
            QVERIFY(tasks.submit(task->taskId, result.output.changes, "Script"));
            if (index == 0)
                QCOMPARE(result.output.text, QStringLiteral("1 labels, 18 characters"));
            else
                QCOMPARE(controller.project().images()[0].labels.size(), 2);
        }
    }

    void discoveryRejectsInvalidFilesAndAmbiguousIds()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QDir package(root.filePath("sample"));
        QVERIFY(package.mkpath("nested"));
        QVERIFY(AtomicFileWriter::write(package.filePath("nested/main.py"), "pass"));
        QVERIFY(AtomicFileWriter::write(root.filePath("outside.py"), "pass"));
        const auto valid = command("nested/main.py");
        const auto rejected = [&](const QJsonArray& commands) {
            QVERIFY(writeManifest(package, commands));
            QStringList warnings;
            QVERIFY(AutomationManifestParser::discover({root.path()}, &warnings).isEmpty());
            QVERIFY(!warnings.isEmpty());
        };
        rejected({valid, valid});
        rejected({});
        for (const auto& entry : QStringList{"../outside.py", root.filePath("outside.py"), "nested/../nested/main.py",
                                             "nested", "nested\\main.py", "C:/outside.py", "nested/missing.py"})
            rejected({command(entry)});
        for (const auto& id : QStringList{"", " ", "bad:id", "id\n"}) {
            auto invalid = valid;
            invalid.insert("id", id);
            rejected({invalid});
        }
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(root.filePath("outside.py"), package.filePath("link.py")));
        rejected({command("link.py")});
        QVERIFY(QFile::link(package.filePath("nested"), package.filePath("alias")));
        rejected({command("alias/main.py")});
        QVERIFY(QFile::link(root.filePath("outside.py"), package.filePath("requirements.txt")));
        rejected({valid});
#endif
    }

    void credentialIdentityIsLocalToTheInstalledCommand()
    {
        QTemporaryDir root;
        const QDir first(root.filePath("one/tool"));
        const QDir second(root.filePath("two/tool"));
        const auto sample = secretCommand();
        auto other = sample;
        other.insert("id", "other");
        for (const auto& directory : {first, second}) {
            QVERIFY(directory.mkpath("."));
            QVERIFY(AtomicFileWriter::write(directory.filePath("main.py"), "pass"));
            QVERIFY(writeManifest(directory, {sample, other}));
        }
        const auto commands = AutomationManifestParser::parsePackage(first, false);
        const auto copy = AutomationManifestParser::parsePackage(second, false);
        QVERIFY(commands && copy);
        QCOMPARE(commands->size(), 2);
        const auto& original = commands->first();
        const auto account = AutomationService::secretAccount(original, "token");
        QVERIFY(account != "legacy");
        QVERIFY(account != AutomationService::secretAccount(original, "other"));
        QVERIFY(account != AutomationService::secretAccount(commands->last(), "token"));
        QVERIFY(account != AutomationService::secretAccount(copy->first(), "token"));
        QVERIFY(AutomationManifestParser::discover({root.filePath("one"), root.filePath("two")}).isEmpty());
        QVERIFY(AutomationManifestParser::isCurrent(original));
        QVERIFY(AtomicFileWriter::write(first.filePath("main.py"), "print(1)"));
        QVERIFY(!AutomationManifestParser::isCurrent(original));
        const auto changed = AutomationManifestParser::parsePackage(first, false);
        QVERIFY(changed);
        QVERIFY(account != AutomationService::secretAccount(changed->first(), "token"));
        QVERIFY(writeManifest(first, {sample}));
        QVERIFY(!AutomationManifestParser::isCurrent(changed->first()));
        for (const auto& replacement : QList<QJsonObject>{
                 {{"environment", QJsonObject{{"test_token", "collision"}}}},
                 {{"secrets", QJsonArray{QJsonObject{{"key", "unbound"}, {"environment", "ABC"}}}}},
                 {{"secrets", QJsonArray{QJsonObject{{"key", "token"}, {"environment", "bad=name"}}}}},
                 {{"parameters", QJsonArray{QJsonObject{{"key", "token"}, {"type", "secret"}, {"default", "x"}}}}},
                 {{"parameters", QJsonArray{}}}}) {
            auto invalid = sample;
            for (auto it = replacement.begin(); it != replacement.end(); ++it)
                invalid.insert(it.key(), it.value());
            QVERIFY(writeManifest(first, {invalid}));
            QVERIFY(!AutomationManifestParser::parsePackage(first, false));
        }
    }

    void installationIsIsolatedAndRechecksPackage()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 is unavailable");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(writeManifest(dir.path(), {secretCommand()}));
        QVERIFY(AtomicFileWriter::write(dir.filePath("requirements.txt"), "# simulated installation"));
        QVERIFY(AtomicFileWriter::write(dir.filePath("main.py"), "pass"));
        const auto fixture = dir.filePath("fixture.py");
        QVERIFY(AtomicFileWriter::write(fixture, R"PY(
import json, os, sys
from pathlib import Path
package = Path(__file__).parent
stamp = package / "installed"
if "pip" in sys.argv:
    assert "-I" in sys.argv and "--input" not in sys.argv and "--output" not in sys.argv
    assert Path.cwd() != package and not Path("input.json").exists()
    assert "TEST_TOKEN" not in os.environ and "NORMAL_SETTING" not in os.environ
    stamp.write_text(str(Path.cwd()))
    print("installer-private", file=sys.stderr)
    if "replace" in sys.argv:
        (package / "main.py").write_text("print(1)")
else:
    assert stamp.is_file() and Path.cwd() == package
    source = Path(sys.argv[sys.argv.index("--input")+1])
    assert source.parent != Path(stamp.read_text())
    assert os.environ["NORMAL_SETTING"] == "ok"
    secret = os.environ["TEST_TOKEN"]
    assert secret == "mock-credential" and secret not in source.read_text()
    print(secret[:5], flush=True)
    print(secret[5:], file=sys.stderr, flush=True)
    data = json.loads(source.read_text())
    target = Path(sys.argv[sys.argv.index("--output")+1])
    target.write_text(json.dumps(dict(apiVersion=2, taskId=data["taskId"], sessionId=data["sessionId"], changes=[])))
)PY"));
        const auto package = AutomationManifestParser::parsePackage(dir.path(), false);
        QVERIFY(package);
        ProjectTaskSnapshot snapshot;
        snapshot.taskId = QUuid::createUuid();
        snapshot.sessionId = QUuid::createUuid();
        AutomationPythonSettings settings;
        settings.command = python;
        settings.autoInstallRequirements = true;
        settings.pipIndexUrl = "https://example.invalid/private-index";
        AutomationRunner runner;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        QString log;
        connect(&runner, &AutomationRunner::standardOutputReceived, this, [&](const QString& s) { log += s; });
        connect(&runner, &AutomationRunner::standardErrorReceived, this, [&](const QString& s) { log += s; });
        for (const bool replace : {false, true}) {
            settings.arguments = {fixture, replace ? "replace" : "normal"};
            runner.start(package->first(), snapshot, {}, {}, {{"TEST_TOKEN", "mock-credential"}}, settings);
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
            const auto result = finished.takeFirst().first().value<AutomationRunResult>();
            QCOMPARE(result.success, !replace);
            if (replace)
                QCOMPARE(result.error, AutomationManifestParser::packageError());
            QVERIFY(result.standardOutput.isEmpty() && result.standardError.isEmpty());
            QVERIFY(!log.contains("mock-") && !log.contains("credential") && !log.contains("installer-private"));
            QVERIFY(!log.contains("private-index") && !log.contains(dir.path()));
        }
    }

    void runnerRejectsResultForDifferentTask()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 is unavailable");
        QTemporaryDir dir;
        QFile file(dir.filePath("wrong.py"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("import argparse,json,uuid\np=argparse.ArgumentParser()\np.add_argument('--input')\n"
                   "p.add_argument('--output')\na=p.parse_args()\n"
                   "json.dump({'apiVersion':2,'taskId':str(uuid.uuid4()),'sessionId':str(uuid.uuid4()),"
                   "'changes':[]},open(a.output,'w'))\n");
        file.close();
        QVERIFY(writeManifest(dir.path(), {command(QFileInfo(file).fileName())}));
        const auto package = AutomationManifestParser::parsePackage(dir.path(), false);
        QVERIFY(package);
        const auto& script = package->first();
        AutomationRunner runner;
        AutomationRunResult result;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        connect(&runner, &AutomationRunner::finished, this, [&](const AutomationRunResult& value) { result = value; });
        AutomationPythonSettings settings;
        settings.command = python;
        ProjectTaskSnapshot snapshot;
        snapshot.taskId = QUuid::createUuid();
        snapshot.sessionId = QUuid::createUuid();
        runner.start(script, snapshot, {}, {}, {}, settings);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY(!result.success);
        QVERIFY(result.output.changes.isEmpty());
    }

    void completionCanStartAnotherTaskOnSameRunner()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 is unavailable");
        QTemporaryDir dir;
        QFile file(dir.filePath("echo.py"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("import argparse,json\np=argparse.ArgumentParser()\np.add_argument('--input')\n"
                   "p.add_argument('--output')\na=p.parse_args()\nv=json.load(open(a.input))\n"
                   "json.dump({'apiVersion':2,'taskId':v['taskId'],'sessionId':v['sessionId'],"
                   "'changes':[]},open(a.output,'w'))\n");
        file.close();
        QVERIFY(writeManifest(dir.path(), {command(QFileInfo(file).fileName())}));
        const auto package = AutomationManifestParser::parsePackage(dir.path(), false);
        QVERIFY(package);
        const auto& script = package->first();
        AutomationPythonSettings settings;
        settings.command = python;
        ProjectTaskSnapshot snapshot;
        snapshot.taskId = QUuid::createUuid();
        snapshot.sessionId = QUuid::createUuid();
        AutomationRunner runner;
        int count = 0;
        bool success = true;
        connect(&runner, &AutomationRunner::finished, this, [&](const AutomationRunResult& result) {
            success = success && result.success && result.output.taskId == snapshot.taskId;
            ++count;
            if (count == 1) {
                snapshot.taskId = QUuid::createUuid();
                runner.start(script, snapshot, {}, {}, {}, settings);
            }
        });
        runner.start(script, snapshot, {}, {}, {}, settings);
        QTRY_COMPARE_WITH_TIMEOUT(count, 2, 10000);
        QVERIFY(success);
        QVERIFY(!runner.isRunning());
    }

    void cancellationRejectsAlreadyWrittenResult()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 is unavailable");
        QTemporaryDir dir;
        QFile file(dir.filePath("wait.py"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("import argparse,json,time\np=argparse.ArgumentParser()\np.add_argument('--input')\n"
                   "p.add_argument('--output')\na=p.parse_args()\nv=json.load(open(a.input))\n"
                   "with open(a.output,'w') as f:\n"
                   " json.dump({'apiVersion':2,'taskId':v['taskId'],'sessionId':v['sessionId'],'changes':[]},f)\n"
                   "print('result-written',flush=True)\ntime.sleep(30)\n");
        file.close();
        QVERIFY(writeManifest(dir.path(), {command(QFileInfo(file).fileName())}));
        const auto package = AutomationManifestParser::parsePackage(dir.path(), false);
        QVERIFY(package);
        const auto& script = package->first();
        AutomationPythonSettings settings;
        settings.command = python;
        ProjectTaskSnapshot snapshot;
        snapshot.taskId = QUuid::createUuid();
        snapshot.sessionId = QUuid::createUuid();
        AutomationRunner runner;
        AutomationRunResult result;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        connect(&runner, &AutomationRunner::finished, this, [&](const AutomationRunResult& value) { result = value; });
        QString log;
        connect(&runner, &AutomationRunner::standardOutputReceived, this, [&](const QString& value) {
            log += value;
            if (log.contains("result-written"))
                runner.cancel();
        });
        runner.start(script, snapshot, {}, {}, {}, settings);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY(!result.success);
        QVERIFY(result.output.changes.isEmpty());
        QVERIFY(result.error.contains("canceled"));
        QVERIFY(!runner.isRunning());
    }

    void interpreterDisappearingAfterRequirementsCompletesTask()
    {
#ifdef Q_OS_WIN
        QSKIP("The self-removing interpreter fixture uses a POSIX shell");
#else
        QTemporaryDir dir;
        QFile interpreter(dir.filePath("python"));
        QVERIFY(interpreter.open(QIODevice::WriteOnly));
        interpreter.write("#!/bin/sh\nrm -- \"$0\"\nexit 0\n");
        interpreter.close();
        QVERIFY(interpreter.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QFile requirements(dir.filePath("requirements.txt"));
        QVERIFY(requirements.open(QIODevice::WriteOnly));
        requirements.close();
        QVERIFY(AtomicFileWriter::write(dir.filePath("unused.py"), "pass"));
        QVERIFY(writeManifest(dir.path(), {command("unused.py")}));
        const auto package = AutomationManifestParser::parsePackage(dir.path(), false);
        QVERIFY(package);
        const auto& script = package->first();
        AutomationPythonSettings settings;
        settings.command = interpreter.fileName();
        settings.autoInstallRequirements = true;
        AutomationRunner runner;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        bool success = true;
        connect(&runner, &AutomationRunner::finished, this,
                [&](const AutomationRunResult& result) { success = result.success; });
        runner.start(script, {}, {}, {}, {}, settings);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QVERIFY(!success);
        QVERIFY(!runner.isRunning());
#endif
    }
};
QTEST_GUILESS_MAIN(AutomationProtocolTests)
#include "AutomationProtocolTests.moc"
