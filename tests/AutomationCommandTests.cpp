#include "DesktopTestTheme.h"
#include "core/AtomicFileWriter.h"
#include "core/LabelPlusDocument.h"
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
    void initTestCase()
    {
        desktoptest::initializeTheme();
    }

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
        const QJsonObject order{{"groupOrder", QJsonArray{id}}};
        output.insert("structure", order);
        QVERIFY(AutomationProtocol::result(output, 3));
        output.insert("apiVersion", 2);
        QVERIFY(!AutomationProtocol::result(output, 2));
        output.insert("apiVersion", 3);
        for (const auto& bad :
             QVector<QJsonObject>{{{"groupOrder", QJsonArray{id, id}}},
                                  {{"labelOrders", QJsonArray{QJsonObject{{"pageId", id}, {"labels", QJsonArray{}}}}}},
                                  {{"removeGroups", QJsonArray{QJsonObject{{"id", id}}}}},
                                  {{"unexpected", QJsonArray{id}}}}) {
            output.insert("structure", bad);
            QVERIFY(!AutomationProtocol::result(output, 3));
        }
        output.remove("structure");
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

    void structureCommandRoundTrip()
    {
        Workspace w;
        const auto pack =
            AutomationManifestParser::parsePackage(QDir(example.absoluteFilePath("../group-tools")), false);
        QVERIFY(pack);
        QCOMPARE(pack->size(), 2);
        const auto& script = pack->first();
        auto target = w.targets(AutomationScope::CurrentPage);
        target.groups.insert(w.project().groupId("other"));
        const auto request = AutomationScopePlanner::plan(script.task, w.project(), 0, {}, target);
        QVERIFY(request);
        QTemporaryDir directory;
        w.controller.saveAs(directory.filePath("batch.txt"));
        const auto snapshot = w.tasks.capture(*request);
        QVERIFY(snapshot);
        const auto first = w.first().id();
        const auto second = w.project().images()[0].labels[1].id();
        AutomationRunner runner;
        QSignalSpy finished(&runner, &AutomationRunner::finished);
        AutomationPythonSettings settings;
        settings.command = QStandardPaths::findExecutable("python3");
        if (settings.command.isEmpty())
            QSKIP("Python 3 required");
        runner.start(script, *snapshot, {{"name", "effects"}}, {}, {}, settings);
        w.editor.setLabelText(1, 0, "manual");
        w.controller.save();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        const auto result = finished.takeFirst().first().value<AutomationRunResult>();
        QVERIFY2(result.success, qPrintable(result.error + result.standardError));
        auto review = AutomationReview::prepare(w.tasks, w.project(), *snapshot, result.output);
        QVERIFY(review);
        QVERIFY(w.project().groupId("effects").isNull());
        AutomationReviewModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.reset(std::move(*review));
        QCOMPARE(model.rowCount(), 3);
        QVERIFY(model.detail(0).contains("effects"));
        QVERIFY(!model.setData(model.index(1, 0), Qt::Unchecked, Qt::CheckStateRole));
        model.checkAll(false);
        QCOMPARE(model.checked().size(), 2);
        const auto& structure = model.review().structure;
        QVERIFY(w.tasks.submit(snapshot->taskId, model.checked(), "organize", structure));
        const auto id = w.project().groupId("effects");
        QVERIFY(!id.isNull() && id != structure.created.first().ref);
        QCOMPARE(w.first().id(), second);
        QCOMPARE(w.first().group(), "effects");
        QCOMPARE(w.project().images()[0].labels[1].group(), "effects");
        const auto loaded = LabelPlusDocument::parse(
            LabelPlusDocument::serialize(w.project(), LabelPlusDocument::CommentPolicy::PreserveWithIdentities),
            "/tmp/a.txt");
        QCOMPARE(loaded.groupId("effects"), id);
        QCOMPARE(loaded.images()[0].labels[0].id(), second);
        w.undo.undo();
        QCOMPARE(w.first().id(), first);
        QCOMPARE(w.first().group(), "dialog");
        QCOMPARE(w.project().images()[0].labels[1].group(), "other");
        QCOMPARE(w.project().images()[1].labels[0].text(), "manual");
        QVERIFY(w.project().groupId("effects").isNull());
        w.undo.redo();
        QCOMPARE(w.first().id(), second);
        QCOMPARE(w.project().groupId("effects"), id);
    }

    void pageRangeWithFilteredSlotsUndoesTogether()
    {
        Workspace w;
        Project project;
        project.setGroups({"dialog", "other"});
        for (int i = 1; i <= 9; ++i)
            project.images().append({QString::number(i) + ".png",
                                     {},
                                     {Label("a", "dialog", {}), Label("x", "other", {}), Label("b", "dialog", {})}});
        w.controller.setProject(project);
        AutomationTaskSpec spec;
        spec.writeFields = {ProjectField::Group};
        spec.structureAccess = {StructureAction::CreateGroup, StructureAction::OrderLabels};
        const AutomationTargets targets{AutomationScope::PageRange, 2, 7, {project.groupId("dialog")}};
        const auto request = AutomationScopePlanner::plan(spec, w.project(), 0, {}, targets);
        QVERIFY(request);
        const auto task = w.tasks.capture(*request);
        QVERIFY(task);
        QCOMPARE(task->labels.size(), 12);
        ProjectStructure structure;
        const auto ref = QUuid::createUuid();
        structure.created.append({ref, "拟声词"});
        QVector<LabelChange> changes;
        for (const auto& target : task->labels) {
            LabelChange change;
            change.pageId = target.pageId;
            change.labelId = target.id;
            change.groupId = ref;
            changes.append(change);
            structure.labelOrders[target.pageId].prepend(target.id);
        }
        QVERIFY(w.tasks.submit(task->taskId, changes, "batch", structure));
        for (int i = 0; i < project.images().size(); ++i) {
            const bool inside = i >= 2 && i <= 7;
            const auto& original = project.images().at(i).labels;
            const auto& result = w.project().images().at(i).labels;
            QCOMPARE(result.at(0).id(), original.at(inside ? 2 : 0).id());
            QCOMPARE(result.at(0).group(), inside ? "拟声词" : "dialog");
            QCOMPARE(result.at(1).id(), original.at(1).id());
            QCOMPARE(result.at(1).group(), "other");
        }
        w.undo.undo();
        QVERIFY(!w.undo.canUndo());
        QCOMPARE(LabelPlusDocument::serialize(w.project(), LabelPlusDocument::CommentPolicy::PreserveWithIdentities),
                 LabelPlusDocument::serialize(project, LabelPlusDocument::CommentPolicy::PreserveWithIdentities));
    }

    void slotsAndTemporaryReferences()
    {
        Workspace w;
        w.editor.addLabel(0, Label("third", "dialog", {0, 0}));
        AutomationTaskSpec spec;
        spec.allowCreate = true;
        spec.structureAccess = {StructureAction::OrderLabels};
        const auto plan =
            AutomationScopePlanner::plan(spec, w.project(), 0, {}, w.targets(AutomationScope::CurrentPage));
        QVERIFY(plan);
        const auto task = w.tasks.capture(*plan);
        QVERIFY(task);
        const auto& labels = w.project().images()[0].labels;
        const auto a = labels[0].id(), hidden = labels[1].id(), b = labels[2].id();
        LabelChange create;
        create.pageId = task->pages[0];
        create.position = QPointF(0, 0);
        create.groupId = task->targetGroups[0];
        create.text = "insert";
        const auto ref = create.creationRef = QUuid::createUuid();
        ProjectStructure structure;
        auto& order = structure.labelOrders[create.pageId];
        for (auto invalid : QVector<QVector<QUuid>>{
                 {a, b}, {a, a, ref}, {a, b, hidden}, {a, b, w.project().images()[1].labels[0].id()}}) {
            order = invalid;
            QVERIFY(!w.tasks.preview(task->taskId, {create}, structure));
        }
        order = {b, ref, a};
        QVERIFY(w.tasks.preview(task->taskId, {create}, structure));
        QCOMPARE(labels.size(), 3);
        const auto receipt = w.tasks.submit(task->taskId, {create}, "insert", structure);
        QVERIFY(receipt);
        const auto real = receipt->labels.createdLabels.first();
        QVERIFY(real != ref);
        QCOMPARE(labels[0].id(), b);
        QCOMPARE(labels[1].id(), hidden);
        QCOMPARE(labels[2].id(), real);
        QCOMPARE(labels[3].id(), a);
        w.undo.undo();
        QCOMPARE(labels.size(), 3);
        QCOMPARE(labels[0].id(), a);
        QCOMPARE(labels[2].id(), b);
        w.undo.redo();
        QCOMPARE(labels[2].id(), real);
    }

    void groupScopeConfirmationAndConflicts()
    {
        Workspace w;
        const auto a = w.project().groupId("dialog"), b = w.project().groupId("other");
        AutomationTaskSpec spec;
        spec.groups = true;
        spec.structureAccess = {StructureAction::RemoveGroup, StructureAction::RenameGroup,
                                StructureAction::OrderGroups};
        const auto request =
            AutomationScopePlanner::plan(spec, w.project(), 0, {}, w.targets(AutomationScope::CurrentPage));
        QVERIFY(request);
        const auto snapshot = w.tasks.capture(*request);
        QVERIFY(snapshot);
        AutomationTaskResult out;
        out.taskId = snapshot->taskId;
        out.sessionId = snapshot->sessionId;
        out.structure.removed.insert(a, b);
        const auto review = AutomationReview::prepare(w.tasks, w.project(), *snapshot, out);
        QVERIFY(review);
        QCOMPARE(review->impact.affectedPages, QStringList({"a.png", "b.png"}));
        QCOMPARE(review->impact.outsideTargets, 1);
        QCOMPARE(review->candidateCount, 1);
        QVERIFY(!w.tasks.submit(out.taskId, {}, "unconfirmed", out.structure));
        QVERIFY(!w.undo.canUndo());
        auto other = w.tasks.capture(*request);
        QVERIFY(other);
        w.editor.setLabelGroup(1, 0, "other");
        w.undo.undo();
        const auto stale = w.tasks.submit(other->taskId, {}, "old", out.structure, true);
        QVERIFY(!stale);
        QCOMPARE(stale.error(), TaskError::Conflict);
        w.editor.deleteLabels(1, {0});
        other = w.tasks.capture(*request);
        QVERIFY(other);
        out.structure.renamed.insert(b, "merged");
        out.structure.groupOrder = {b};
        QVERIFY(w.tasks.submit(other->taskId, {}, "merge", out.structure, true));
        QCOMPARE(w.project().groups(), QStringList({"merged"}));
        QCOMPARE(w.project().groupId("merged"), b);
        QCOMPARE(w.first().group(), "merged");
        QVERIFY(w.project().images()[1].labels.first().isDeleted());
        QCOMPARE(w.project().images()[1].labels.first().group(), "merged");
        w.undo.undo();
        QCOMPARE(w.project().groupId("dialog"), a);
        QCOMPARE(w.project().images()[1].labels.first().group(), "dialog");
        w.undo.undo();
        QVERIFY(!w.project().images()[1].labels.first().isDeleted());
    }

    void groupOnlyReviewNeedsConfirmation()
    {
        Workspace w;
        QMainWindow window;
        AutomationController ui(&window);
        ui.setTaskService(&w.tasks);
        auto* panel = window.findChild<AutomationReviewPanel*>();
        QVERIFY(panel);
        AutomationTaskSpec spec;
        spec.structureAccess = {StructureAction::RemoveGroup, StructureAction::OrderGroups};
        const auto request =
            AutomationScopePlanner::plan(spec, w.project(), 0, {}, w.targets(AutomationScope::CurrentPage));
        QVERIFY(request);
        auto snapshot = w.tasks.capture(*request);
        QVERIFY(snapshot);
        const auto a = w.project().groupId("dialog"), b = w.project().groupId("other");
        AutomationTaskResult out;
        out.taskId = snapshot->taskId;
        out.sessionId = snapshot->sessionId;
        out.structure.removed.insert(a, b);
        auto review = AutomationReview::prepare(w.tasks, w.project(), *snapshot, out);
        QVERIFY(review);
        panel->present("merge", std::move(*review));
        for (auto answer : {QMessageBox::No, QMessageBox::Yes}) {
            bool prompted = false;
            QTimer::singleShot(0, &window, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (box) {
                    prompted = box->detailedText().contains("b.png");
                    box->done(answer);
                }
            });
            panel->applyRequested();
            QVERIFY(prompted);
            QCOMPARE(w.project().groups().size(), answer == QMessageBox::Yes ? 1 : 2);
            QCOMPARE(panel->review().rows.isEmpty(), answer == QMessageBox::Yes);
        }
        w.undo.undo();
        snapshot = w.tasks.capture(*request);
        QVERIFY(snapshot);
        ProjectStructure order;
        order.groupOrder = {b, a};
        QVERIFY(w.tasks.preview(snapshot->taskId, {}, order));
        w.editor.addLabel(1, Label("new", "other", {}));
        const auto stale = w.tasks.submit(snapshot->taskId, {}, "reorder", order, true);
        QVERIFY(!stale);
        QCOMPARE(stale.error(), TaskError::Conflict);
    }

    void invalidStructureCannotPublishPartialResults()
    {
        Workspace w;
        const auto a = w.project().groupId("dialog"), b = w.project().groupId("other");
        const auto plan = AutomationScopePlanner::plan({}, w.project(), 0, {}, w.targets(AutomationScope::CurrentPage));
        QVERIFY(plan);
        const auto task = w.tasks.capture(*plan);
        QVERIFY(task);
        ProjectEditPlan edit;
        LabelChange change;
        change.pageId = task->pages[0];
        change.labelId = w.first().id();
        change.text = "must not appear";
        edit.changes.append(change);
        edit.structure.removed.insert(a, b);
        QVERIFY(!w.tasks.preview(task->taskId, {}, edit.structure));
        edit.structure.removed.insert(b, a);
        QVERIFY(!w.editor.commitPlan(edit, "cycle"));
        edit.structure.removed.clear();
        edit.structure.groupOrder = {a, a};
        QVERIFY(!w.editor.commitPlan(edit, "repeat"));
        edit.structure.groupOrder = {a};
        QVERIFY(!w.editor.commitPlan(edit, "omission"));
        edit.structure.groupOrder.clear();
        edit.structure.renamed.insert(a, "other");
        QVERIFY(!w.editor.commitPlan(edit, "duplicate"));
        edit.structure.renamed.clear();
        edit.structure.created.append({w.first().id(), "collision"});
        QVERIFY(!w.editor.commitPlan(edit, "alias"));
        QCOMPARE(w.first().text(), "a  ");
        QCOMPARE(w.project().groups(), QStringList({"dialog", "other"}));
        QVERIFY(!w.undo.canUndo());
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
        QSignalSpy editing(&ui, &AutomationController::editingBlockedChanged);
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
            QCOMPARE(editing.size(), 2);
            QCOMPARE(editing.takeFirst().first().toBool(), true);
            QCOMPARE(editing.takeFirst().first().toBool(), false);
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
