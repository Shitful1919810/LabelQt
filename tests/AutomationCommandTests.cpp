#include "core/AtomicFileWriter.h"
#include "core/UndoStack.h"
#include "services/automation/AutomationManifestParser.h"
#include "services/label/LabelEditController.h"
#include "services/project/ProjectController.h"
#include "ui/automation/AutomationController.h"
#include "ui/automation/AutomationReviewPanel.h"
#include "ui/automation/AutomationScopeWidget.h"

#include <QAbstractItemModelTester>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QJsonArray>
#include <QMainWindow>
#include <QMessageBox>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTimer>

using namespace labelqt::core;
using namespace labelqt::services;

namespace {
const QDir example(QStringLiteral(LABELQT_SOURCE_DIR "/sdk/examples/text-tools"));
struct Workspace {
    ProjectController controller;
    UndoStack undo;
    LabelEditController editor{controller, undo, {}};
    ProjectTaskService tasks{controller, editor};
    Workspace()
    {
        Project project;
        project.setGroups({"dialog", "other"});
        project.images() = {{"a.png", {}, {Label("a  ", "dialog", {0.2, 0.3}), Label("", "other", {0.2, 0.2})}},
                            {"b.png", {}, {Label("b  ", "dialog", {0.3, 0.4})}}};
        controller.setProject(std::move(project));
    }
    const Project& project() const
    {
        return controller.project();
    }
    const Label& first() const
    {
        return project().images().first().labels.first();
    }
    AutomationTargets targets(AutomationScope scope) const
    {
        return {scope, 1, 1, {project().groupId("dialog")}};
    }
};
} // namespace

class AutomationCommandTests : public QObject {
    Q_OBJECT
private slots:
    void explicitScopeAndCreation()
    {
        Workspace w;
        const auto pack = AutomationManifestParser::parsePackage(example, false);
        QVERIFY(pack);
        AutomationScopeWidget scope(pack->first(), w.project(), 0, {}, {}, nullptr);
        QVERIFY(!scope.request());
        auto* selector = scope.findChild<QComboBox*>("automationScope");
        QVERIFY(selector);
        selector->setCurrentIndex(selector->findData(static_cast<int>(AutomationScope::CurrentPage)));
        QVERIFY(scope.request());
        QCOMPARE(scope.request()->pages.size(), 1);
        AutomationTaskSpec spec;
        spec.allowCreate = true;
        spec.writeFields = {ProjectField::Text};
        const auto request =
            AutomationScopePlanner::plan(spec, w.project(), 0, {}, w.targets(AutomationScope::CurrentPage));
        QVERIFY(request);
        const auto task = w.tasks.capture(*request);
        QVERIFY(task);
        QCOMPARE(task->groupOrder.size(), 2);
        QCOMPARE(task->targetGroups, QVector<QUuid>{w.project().groupId("dialog")});
        LabelChange create;
        create.pageId = task->pages.first();
        create.groupId = w.project().groupId("other");
        create.position = QPointF(0.5, 0.5);
        create.text = "new";
        QVERIFY(!w.tasks.preview(task->taskId, {create}));
        create.groupId = task->targetGroups.first();
        LabelChange edit;
        edit.labelId = w.first().id();
        edit.pageId = create.pageId;
        edit.text = "changed";
        QVERIFY(w.tasks.submit(task->taskId, {create, edit, create}, "batch"));
        QCOMPARE(w.project().images().first().labels.size(), 4);
        QCOMPARE(w.first().text(), "changed");
        w.undo.undo();
        QCOMPARE(w.project().images().first().labels.size(), 2);
        QCOMPARE(w.first().text(), "a  ");
        w.undo.redo();
        QCOMPARE(w.project().images().first().labels.size(), 4);
        QCOMPARE(w.first().text(), "changed");
    }

    void strictV3Envelope()
    {
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject diagnostic{
            {"labelId", id}, {"pageId", id}, {"level", "warning"}, {"code", "empty"}, {"message", "check"}};
        QJsonObject output{{"apiVersion", 3},
                           {"sessionId", id},
                           {"taskId", id},
                           {"changes", QJsonArray{}},
                           {"diagnostics", QJsonArray{diagnostic}}};
        QVERIFY(AutomationProtocol::result(output, 3));
        QVERIFY(!AutomationProtocol::result(output, 2));
        output.insert("quiet", true);
        QVERIFY(!AutomationProtocol::result(output, 3));
        output.remove("quiet");
        diagnostic.insert("level", "critical");
        output.insert("diagnostics", QJsonArray{diagnostic});
        QVERIFY(!AutomationProtocol::result(output, 3));
        output.remove("diagnostics");
        output.insert("changes",
                      QJsonArray{QJsonObject{{"pageId", id}, {"labelId", id}, {"deleted", true}, {"text", ""}}});
        QVERIFY(!AutomationProtocol::result(output, 3));
    }
    void scopesAndAuthorization()
    {
        Workspace w;
        const auto pack = AutomationManifestParser::parsePackage(example, false);
        QVERIFY(pack);
        QCOMPARE(pack->size(), 2);
        QCOMPARE(pack->first().id, "v3:org.labelqt.texttools:normalize");
        const auto spec = pack->first().task;
        const auto selected = w.targets(AutomationScope::SelectedLabels);
        QVERIFY(!AutomationScopePlanner::plan(spec, w.project(), 0, {}, selected));
        QVERIFY(!AutomationScopePlanner::plan(spec, w.project(), 0, {1}, selected));
        QVERIFY(!AutomationScopePlanner::plan(spec, w.project(), 0, {0}, AutomationTargets{}));
        for (auto scope : pack->first().targets) {
            const auto request = AutomationScopePlanner::plan(spec, w.project(), 0, {0, 1}, w.targets(scope));
            QVERIFY(request);
            const auto snapshot = w.tasks.capture(*request);
            QVERIFY(snapshot);
            QCOMPARE(snapshot->labels.size(), scope == AutomationScope::Project ? 2 : 1);
            QCOMPARE(*snapshot->labels.first().text, scope == AutomationScope::PageRange ? "b  " : "a  ");
            QVERIFY(!snapshot->labels.first().groupId);
            AutomationTaskResult output;
            output.taskId = snapshot->taskId;
            output.sessionId = snapshot->sessionId;
            LabelChange valid;
            valid.pageId = snapshot->labels.first().pageId;
            valid.labelId = snapshot->labels.first().id;
            valid.text = "fixed";
            auto invalid = valid;
            invalid.pageId = w.project().images().first().id;
            invalid.labelId = w.project().images().first().labels.last().id();
            output.changes = {valid, invalid};
            QVERIFY(!AutomationReview::prepare(w.tasks, w.project(), *snapshot, output));
            output.changes = {valid};
            output.diagnostics.append({invalid.pageId, invalid.labelId, "error", "test", "test"});
            QVERIFY(!AutomationReview::prepare(w.tasks, w.project(), *snapshot, output));
            output.diagnostics.clear();
            QVERIFY(AutomationReview::prepare(w.tasks, w.project(), *snapshot, output));
            QVERIFY(!w.undo.canUndo());
            QVERIFY(w.tasks.cancel(snapshot->taskId));
        }
    }

    void staleDeleteCannotLoseText()
    {
        Workspace w;
        AutomationTaskSpec spec;
        spec.writeFields = {ProjectField::Deleted};
        const auto request =
            AutomationScopePlanner::plan(spec, w.project(), 0, {0}, w.targets(AutomationScope::SelectedLabels));
        QVERIFY(request);
        const auto snapshot = w.tasks.capture(*request);
        QVERIFY(snapshot);
        QVERIFY(!snapshot->labels.first().text);
        LabelChange remove;
        remove.pageId = snapshot->labels.first().pageId;
        remove.labelId = snapshot->labels.first().id;
        remove.deleted = true;
        QVERIFY(w.tasks.preview(snapshot->taskId, {remove}));
        w.editor.setLabelText(0, 0, "manual");
        const auto result = w.tasks.submit(snapshot->taskId, {remove}, "delete");
        QVERIFY(!result);
        QCOMPARE(result.error(), TaskError::Conflict);
        QCOMPARE(w.first().text(), "manual");
        QVERIFY(!w.first().isDeleted());
    }

    void commandRoundTrip()
    {
        const auto python = QStandardPaths::findExecutable("python3");
        if (python.isEmpty())
            QSKIP("Python 3 required");
        Workspace w;
        const auto pack = AutomationManifestParser::parsePackage(example, false);
        QVERIFY(pack);
        AutomationReviewModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        for (const auto& script : *pack) {
            auto targets = w.targets(AutomationScope::Project);
            targets.groups.insert(w.project().groupId("other"));
            const auto plan = AutomationScopePlanner::plan(script.task, w.project(), 0, {}, targets);
            QVERIFY(plan);
            const auto snapshot = w.tasks.capture(*plan);
            QVERIFY(snapshot);
            AutomationRunner runner;
            QSignalSpy finished(&runner, &AutomationRunner::finished);
            AutomationPythonSettings settings;
            settings.command = python;
            runner.start(script, *snapshot, {{"trimFullWidth", true}}, {}, {}, settings);
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
            auto result = finished.takeFirst().first().value<AutomationRunResult>();
            QVERIFY2(result.success, qPrintable(result.error + result.standardError));
            auto review = AutomationReview::prepare(w.tasks, w.project(), *snapshot, result.output);
            QVERIFY(review);
            model.reset(std::move(*review));
            if (script.function == "empty") {
                QCOMPARE(model.rowCount(), 1);
                QCOMPARE(model.checkedCount(), 0);
                QCOMPARE(model.review().locate(w.project(), 0).value(), qMakePair(0, 1));
                QVERIFY(!w.controller.isDirty());
                QVERIFY(w.tasks.cancel(snapshot->taskId));
            }
            else {
                QCOMPARE(model.checkedCount(), 2);
                QTextDocument preview;
                preview.setHtml(model.detail(0));
                QCOMPARE(preview.toPlainText(), "a  ");
                QVERIFY(model.setData(model.index(1, 0), Qt::Unchecked, Qt::CheckStateRole));
                QCOMPARE(model.checkedCount(), 1);
                QVERIFY(!w.undo.canUndo());
                QVERIFY(w.tasks.submit(snapshot->taskId, model.checked(), "apply"));
                QCOMPARE(w.first().text(), "a");
                QCOMPARE(w.project().images().last().labels.first().text(), "b  ");
                w.undo.undo();
                QCOMPARE(w.first().text(), "a  ");
                QVERIFY(!w.undo.canUndo());
                w.controller.setDirty(false);
            }
        }
    }

    void reviewLifecycle()
    {
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("Python 3 required");
        QStandardPaths::setTestModeEnabled(true);
        const QString root = QDir(QCoreApplication::applicationDirPath()).filePath("scripts/custom");
        QVERIFY(QDir().mkpath(root));
        QTemporaryDir directory(root + "/cmdtest-XXXXXX");
        QVERIFY(directory.isValid());
        for (auto name : {"script.json", "tools.py"})
            QVERIFY(QFile::copy(example.filePath(name), directory.filePath(name)));
        const auto duplicate = AutomationManifestParser::discover({root, example.absoluteFilePath("..")});
        QVERIFY(std::ranges::none_of(duplicate,
                                     [](const auto& item) { return item.id.startsWith("v3:org.labelqt.texttools:"); }));
        Workspace w;
        QTemporaryDir projectDir;
        const auto path = projectDir.filePath("test.txt");
        w.controller.saveAs(path);
        QVERIFY(w.tasks.diskMatches());
        QMainWindow window;
        AutomationController ui(&window);
        ui.setTaskService(&w.tasks);
        AutomationController::Callbacks callbacks;
        callbacks.isProjectEmpty = [] { return false; };
        callbacks.project = [&]() -> const Project& { return w.project(); };
        callbacks.currentImageIndex = [] { return 0; };
        callbacks.selectedLabels = [] { return QVector<int>{0}; };
        ui.setCallbacks(callbacks);
        ui.refreshScripts();
        window.show();
        auto* panel = window.findChild<AutomationReviewPanel*>();
        QVERIFY(panel);
        QString error;
        QTimer watcher;
        connect(&watcher, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (auto* message = qobject_cast<QMessageBox*>(dialog)) {
                error = message->text();
                message->reject();
            }
            else if (dialog && dialog->findChild<QComboBox*>("automationScope"))
                dialog->accept();
        });
        watcher.start(10);
        enum class Scenario { Discard, Apply, ManualEdit, ExternalChange };
        for (auto scenario : {Scenario::Discard, Scenario::Apply, Scenario::ManualEdit, Scenario::ExternalChange}) {
            ui.runScriptById("v3:org.labelqt.texttools:normalize");
            QTRY_VERIFY_WITH_TIMEOUT(!ui.isRunning(), 10000);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QVERIFY(panel->isVisible());
            QCOMPARE(panel->checked().size(), 1);
            QCOMPARE(w.first().text(), "a  ");
            if (scenario == Scenario::Discard) {
                panel->close();
                ui.runScriptById("v3:org.labelqt.texttools:normalize");
                QVERIFY(!ui.isRunning());
                QVERIFY(panel->isVisible());
                panel->discardRequested();
                QVERIFY(!w.undo.canUndo());
            }
            else if (scenario == Scenario::Apply) {
                panel->applyRequested();
                QCOMPARE(w.first().text(), "a");
                w.undo.undo();
            }
            else if (scenario == Scenario::ManualEdit) {
                w.editor.setLabelText(0, 0, "manual");
                panel->applyRequested();
                QCOMPARE(w.first().text(), "manual");
                panel->discardRequested();
                w.undo.undo();
            }
            else {
                QVERIFY(AtomicFileWriter::write(path, "external"));
                QVERIFY(!w.tasks.diskMatches());
                panel->applyRequested();
                QCOMPARE(w.first().text(), "a  ");
                QVERIFY(panel->isVisible());
                w.controller.setProject(Project{});
                ui.invalidateOldReview();
            }
            QVERIFY(panel->review().rows.isEmpty());
            QVERIFY(!panel->isVisible());
        }
    }
};

QTEST_MAIN(AutomationCommandTests)
#include "AutomationCommandTests.moc"
