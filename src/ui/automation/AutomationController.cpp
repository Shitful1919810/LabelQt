#include "ui/automation/AutomationController.h"
#include "services/automation/AutomationProtocol.h"

#include "core/RuntimePaths.h"
#include "ui/automation/AutomationParameterDialog.h"
#include "ui/automation/AutomationReviewPanel.h"
#include "ui/automation/AutomationRunDialog.h"
#include <QMainWindow>
#include <QScopedValueRollback>

#include <QAction>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMenu>
#include <QMessageBox>
#include <QScopeGuard>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <optional>
#include <utility>

struct AutomationController::Run {
    labelqt::services::AutomationScript script;
    labelqt::services::ProjectTaskSnapshot snapshot;
    QPointer<labelqt::services::AutomationRunner> runner;
    QPointer<AutomationRunDialog> dialog;
    bool started{false};
    bool canceled{false};
};

AutomationController::AutomationController(QWidget* window, QObject* parent) : QObject(parent), m_window(window)
{
    m_review = new AutomationReviewPanel(window);
    m_review->hide();
    connect(m_review, &AutomationReviewPanel::applyRequested, this, &AutomationController::applyReview);
    connect(m_review, &AutomationReviewPanel::discardRequested, this, &AutomationController::discardReview);
    connect(m_review, &AutomationReviewPanel::locateRequested, this, [this](int row) {
        if (m_callbacks.commitActiveTextInput)
            m_callbacks.commitActiveTextInput();
        invalidateOldReview();
        if (!m_review || !m_callbacks.project || !m_callbacks.revealLabel)
            return;
        if (row < 0 || row >= m_review->review().rows.size() || m_review->review().rows.at(row).labelId.isNull())
            return;
        const auto location = m_review->review().locate(m_callbacks.project(), row);
        if (location)
            m_callbacks.revealLabel(location->first, location->second);
    });
}

void AutomationController::setMenu(QMenu* menu)
{
    m_menu = menu;
    rebuildMenu();
}

void AutomationController::setPreferences(labelqt::core::AppPreferences preferences)
{
    m_preferences = std::move(preferences);
}

void AutomationController::setCallbacks(Callbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

void AutomationController::refreshScripts()
{
    if (isRunning())
        return;
    QStringList warnings;
    m_scripts = labelqt::services::AutomationService::discoverScripts(&warnings);
    emit scriptsChanged(m_scripts);
    if (!warnings.isEmpty()) {
        emit discoveryWarningsFound(warnings);
    }
    rebuildMenu();
}

const QVector<labelqt::services::AutomationScript>& AutomationController::scripts() const noexcept
{
    return m_scripts;
}

bool AutomationController::isRunning() const noexcept
{
    return m_run != nullptr;
}

void AutomationController::runScriptById(const QString& scriptId)
{
    if (isRunning())
        return;
    const auto script = std::find_if(m_scripts.cbegin(), m_scripts.cend(),
                                     [&scriptId](const auto& candidate) { return candidate.id == scriptId; });
    if (script == m_scripts.cend()) {
        showMissingScriptMessage(scriptId);
        return;
    }

    runScript(*script);
}

void AutomationController::showMissingScriptMessage(const QString& scriptId)
{
    emit statusMessageRequested(tr("Automation script is no longer available: %1").arg(scriptId), 5000);
}

void AutomationController::cancelRunningScript()
{
    const auto run = m_run;
    if (!run)
        return;
    run->canceled = true;
    if (m_taskService)
        (void)m_taskService->cancel(run->snapshot.taskId);
    if (run->runner) {
        run->runner->cancel();
    }
    if (run->dialog) {
        run->dialog->setCanceling();
    }
    emit statusMessageRequested(tr("Canceling automation script..."), 0);
}

void AutomationController::rebuildMenu()
{
    if (m_menu == nullptr) {
        return;
    }

    // The toolbar popup also borrows these actions. QMenu::clear() alone
    // would retain shared actions and the submenus created on each refresh.
    for (auto* action : m_menu->actions()) {
        if (auto* submenu = action->menu(); submenu && submenu->parent() == m_menu)
            delete submenu;
        else if (action->parent() == m_menu)
            delete action;
        else
            m_menu->removeAction(action);
    }
    auto* results = m_menu->addAction(tr("Show automation results"));
    results->setObjectName("automationReviewAction");
    results->setEnabled(m_review && !m_review->review().rows.isEmpty());
    connect(results, &QAction::triggered, this, [this] {
        if (m_review) {
            m_review->show();
            m_review->raise();
        }
    });
    auto* cancelAction = m_menu->addAction(tr("Cancel Running Script"));
    cancelAction->setObjectName(QStringLiteral("automationCancelAction"));
    cancelAction->setEnabled(isRunning());
    connect(cancelAction, &QAction::triggered, this, &AutomationController::cancelRunningScript);
    m_menu->addSeparator();

    if (m_scripts.isEmpty()) {
        QAction* emptyAction = m_menu->addAction(tr("No automation scripts found"));
        emptyAction->setObjectName(QStringLiteral("automationEmptyAction"));
        emptyAction->setEnabled(false);
    }
    else {
        QHash<QString, QVector<int>> scriptIndexesByDirectory;
        QStringList directoryOrder;
        for (int i = 0; i < m_scripts.size(); ++i) {
            const QString directoryPath = m_scripts.at(i).directoryPath;
            if (!scriptIndexesByDirectory.contains(directoryPath)) {
                directoryOrder.append(directoryPath);
            }
            scriptIndexesByDirectory[directoryPath].append(i);
        }

        auto addScriptAction = [this](QMenu* menu, int scriptIndex) {
            const labelqt::services::AutomationScript& script = m_scripts.at(scriptIndex);
            QAction* scriptAction = menu->addAction(script.name);
            scriptAction->setObjectName(QStringLiteral("automationScriptAction"));
            scriptAction->setData(script.id);
            scriptAction->setToolTip(script.description);
            scriptAction->setEnabled(!isRunning());
            connect(scriptAction, &QAction::triggered, this, [this, scriptId = script.id]() {
                QTimer::singleShot(0, this, [this, scriptId]() { runScriptById(scriptId); });
            });
        };

        for (const QString& directoryPath : std::as_const(directoryOrder)) {
            const QVector<int> scriptIndexes = scriptIndexesByDirectory.value(directoryPath);
            if (scriptIndexes.size() == 1) {
                addScriptAction(m_menu, scriptIndexes.first());
                continue;
            }

            const labelqt::services::AutomationScript& firstScript = m_scripts.at(scriptIndexes.first());
            QMenu* scriptMenu = m_menu->addMenu(firstScript.directoryName);
            scriptMenu->menuAction()->setObjectName(QStringLiteral("automationScriptMenuAction"));
            scriptMenu->setEnabled(!isRunning());
            for (int scriptIndex : scriptIndexes) {
                addScriptAction(scriptMenu, scriptIndex);
            }
        }
    }

    m_menu->addSeparator();
    QAction* openUserScriptFolderAction = m_menu->addAction(tr("Open User Script Folder"));
    openUserScriptFolderAction->setObjectName(QStringLiteral("automationOpenUserScriptFolderAction"));
    connect(openUserScriptFolderAction, &QAction::triggered, this, &AutomationController::openUserScriptFolder);

    QAction* refreshAction = m_menu->addAction(tr("Refresh Scripts"));
    refreshAction->setObjectName(QStringLiteral("automationRefreshAction"));
    refreshAction->setEnabled(!isRunning());
    connect(refreshAction, &QAction::triggered, this,
            [this]() { QTimer::singleShot(0, this, &AutomationController::refreshScripts); });
}

AutomationController::~AutomationController()
{
    discardReview();
    delete m_review.data();
    if (m_run) {
        if (m_run->runner)
            QObject::disconnect(m_run->runner, nullptr, this, nullptr);
        if (m_taskService)
            (void)m_taskService->cancel(m_run->snapshot.taskId);
    }
}

void AutomationController::updateMenuEnabledState()
{
    if (m_menu == nullptr) {
        return;
    }

    const auto updateActions = [this](const QList<QAction*>& actions, const auto& updateActionsRef) -> void {
        for (QAction* action : actions) {
            if (action == nullptr || action->isSeparator()) {
                continue;
            }

            if (action->objectName() == "automationReviewAction")
                action->setEnabled(m_review && !m_review->review().rows.isEmpty());
            else if (action->objectName() == QStringLiteral("automationCancelAction")) {
                action->setEnabled(isRunning());
            }
            else if (action->objectName() == QStringLiteral("automationEmptyAction")) {
                action->setEnabled(false);
            }
            else if (action->objectName() == QStringLiteral("automationOpenUserScriptFolderAction")) {
                action->setEnabled(true);
            }
            else {
                action->setEnabled(!isRunning());
            }

            if (QMenu* menu = action->menu()) {
                updateActionsRef(menu->actions(), updateActionsRef);
            }
        }
    };
    updateActions(m_menu->actions(), updateActions);
}

void AutomationController::runScript(labelqt::services::AutomationScript script)
{
    if (m_applying)
        return;
    invalidateOldReview();
    if (m_review && !m_review->review().rows.isEmpty()) {
        if (m_review->review().candidateCount) {
            m_review->show();
            m_review->raise();
            emit statusMessageRequested(tr("Apply or discard the pending changes first."), 5000);
            return;
        }
        discardReview();
    }
    if (!QFileInfo::exists(script.entryPath)) {
        showMissingScriptMessage(script.id);
        QTimer::singleShot(0, this, &AutomationController::refreshScripts);
        return;
    }
    if (isRunning()) {
        return;
    }
    if (m_callbacks.isProjectEmpty == nullptr || m_callbacks.project == nullptr || m_callbacks.isProjectEmpty()) {
        QMessageBox::information(m_window.data(), tr("Automation"),
                                 tr("Open a project before running automation scripts."));
        return;
    }

    const auto run = std::make_shared<Run>();
    run->script = script;
    m_run = run;
    const auto preparation = qScopeGuard([this, run] {
        if (!run->started)
            finishRun(run);
    });
    // Disabling an editor triggers focus-out. Commit its draft before the write guard takes effect.
    if (m_callbacks.commitActiveTextInput)
        m_callbacks.commitActiveTextInput();
    emit editingBlockedChanged(true);
    emit runningChanged(true);
    updateMenuEnabledState();
    if (run->canceled)
        return;
    const int imageIndex = m_callbacks.currentImageIndex ? m_callbacks.currentImageIndex() : -1;
    const auto selectedLabels = m_callbacks.selectedLabels ? m_callbacks.selectedLabels() : QVector<int>{};
    const QVector<labelqt::core::LabelGroupStyle> groupStyles =
        m_callbacks.groupStyles == nullptr ? QVector<labelqt::core::LabelGroupStyle>{} : m_callbacks.groupStyles();
    const std::optional<AutomationParameterDialog::Values> values = AutomationParameterDialog::getValues(
        m_window.data(), script, m_callbacks.project(), imageIndex, selectedLabels, groupStyles);
    if (!values.has_value() || run->canceled) {
        return;
    }

    QString automationError;
    if (!labelqt::services::AutomationService::storeParameterSecrets(script, values->secrets, &automationError)) {
        QMessageBox::warning(m_window.data(), tr("Automation"), automationError);
        return;
    }
    if (run->canceled)
        return;

    QMap<QString, QString> secretEnvironment;
    if (!labelqt::services::AutomationService::secretEnvironment(script, &secretEnvironment, &automationError)) {
        QMessageBox::warning(m_window.data(), tr("Automation"), automationError);
        return;
    }

    if (!m_taskService || run->canceled)
        return;
    if (m_callbacks.commitActiveTextInput)
        m_callbacks.commitActiveTextInput();
    auto request = values->request;
    if (!script.isCommand()) {
        const auto legacy = labelqt::services::AutomationScopePlanner::plan(script.task, m_callbacks.project(),
                                                                            imageIndex, selectedLabels);
        if (legacy)
            request = *legacy;
    }
    if (!request) {
        QMessageBox::warning(m_window.data(), tr("Automation failed"),
                             tr("Select the pages or labels required by this script."));
        return;
    }
    const auto task = m_taskService->capture(*request);
    if (!task) {
        QMessageBox::warning(m_window.data(), tr("Automation failed"), tr("The automation script failed."));
        return;
    }
    QJsonObject selection;
    if (m_callbacks.selection && imageIndex >= 0 && imageIndex < m_callbacks.project().images().size()) {
        const auto selected = m_callbacks.selection();
        const auto pageId = m_callbacks.project().images().at(imageIndex).id;
        if (selected && task->pages.contains(pageId)) {
            const auto rect = selected->normalized().intersected(QRectF(0, 0, 1, 1));
            if (!rect.isEmpty())
                selection = {{"pageId", pageId.toString(QUuid::WithoutBraces)},
                             {"x", rect.x()},
                             {"y", rect.y()},
                             {"width", rect.width()},
                             {"height", rect.height()}};
        }
    }
    run->snapshot = *task;
    if (script.isCommand())
        emit editingBlockedChanged(false);
    emit statusMessageRequested(tr("Running automation script: %1").arg(script.name), 0);
    if (run->canceled)
        return;

    auto* runner = new labelqt::services::AutomationRunner(this);
    const bool willInstallRequirements =
        m_preferences.automationAutoInstallRequirements() &&
        QFileInfo::exists(QDir(script.directoryPath).filePath(QStringLiteral("requirements.txt")));
    AutomationRunDialog* dialog = nullptr;
    if (m_preferences.showAutomationRunLog() || willInstallRequirements) {
        dialog = new AutomationRunDialog(script.name, m_window.data());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
    }
    run->runner = runner;
    run->dialog = dialog;

    if (dialog != nullptr) {
        connect(dialog, &AutomationRunDialog::cancelRequested, this, [this, run] {
            if (m_run == run)
                cancelRunningScript();
        });
        connect(runner, &labelqt::services::AutomationRunner::standardOutputReceived, dialog,
                &AutomationRunDialog::appendStandardOutput);
        connect(runner, &labelqt::services::AutomationRunner::standardErrorReceived, dialog,
                &AutomationRunDialog::appendStandardError);
    }
    connect(runner, &labelqt::services::AutomationRunner::finished, this,
            [this, run](const labelqt::services::AutomationRunResult& result) { finishScript(run, result); });

    if (dialog != nullptr) {
        dialog->show();
    }
    if (run->canceled)
        return;
    run->started = true;

    runner->start(script, *task, values->parameters, selection, secretEnvironment,
                  {
                      m_preferences.automationPythonCommand(),
                      m_preferences.automationPythonArguments(),
                      m_preferences.automationAutoInstallRequirements(),
                      m_preferences.automationPipIndexUrl(),
                  });
}

void AutomationController::openUserScriptFolder()
{
    const QString path = labelqt::core::userAutomationScriptsDirectory();
    if (path.isEmpty()) {
        QMessageBox::warning(m_window.data(), tr("Automation"), tr("Could not open the user script folder."));
        return;
    }

    QDir directory(path);
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        QMessageBox::warning(m_window.data(), tr("Automation"), tr("Could not open the user script folder."));
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory.absolutePath()))) {
        QMessageBox::warning(m_window.data(), tr("Automation"), tr("Could not open the user script folder."));
    }
}

void AutomationController::finishScript(const std::shared_ptr<Run>& run,
                                        const labelqt::services::AutomationRunResult& result)
{
    if (m_run != run || !run->runner)
        return;
    run->runner->deleteLater();
    run->runner.clear();
    QTimer::singleShot(0, this, [this, run, result = labelqt::services::AutomationRunResult(result)]() mutable {
        if (m_run != run)
            return;
        const auto dialogPointer = run->dialog;
        const auto& script = run->script;
        if (script.isCommand() && (!m_taskService || !m_taskService->sameSession(run->snapshot.sessionId))) {
            if (dialogPointer)
                dialogPointer->deleteLater();
            finishRun(run);
            emit statusMessageRequested(taskError(labelqt::services::TaskError::StaleSession), 5000);
            return;
        }
        if (run->canceled) {
            result.success = false;
            result.error = tr("Automation script was canceled.");
        }
        if (result.success && m_taskService && m_review) {
            auto review = labelqt::services::AutomationReview::prepare(*m_taskService, m_callbacks.project(),
                                                                       run->snapshot, result.output);
            if (!review) {
                result.success = false;
                result.error = taskError(review.error());
            }
            else if (!review->rows.isEmpty()) {
                if (review->candidateCount)
                    run->snapshot.taskId = {}; // Transfer the one-shot task to the review panel.
                // Attach only after the first result: restoring a previous window
                // layout must not open an empty, session-local review.
                if (auto* main = qobject_cast<QMainWindow*>(m_window.data());
                    main && main->dockWidgetArea(m_review) == Qt::NoDockWidgetArea &&
                    !main->restoreDockWidget(m_review))
                    main->addDockWidget(Qt::BottomDockWidgetArea, m_review);
                m_review->present(script.name, std::move(*review));
            }
        }
        else if (result.success) {
            result.success = false;
            result.error = tr("The automation script failed.");
        }
        if (!dialogPointer.isNull()) {
            dialogPointer->setFinished(result.success);
        }

        if (!result.success) {
            finishRun(run);
            const QString errorMessage = result.error == QStringLiteral("Automation script was canceled.")
                                             ? tr("Automation script was canceled.")
                                             : result.error;
            const QString displayError = errorMessage.isEmpty() ? tr("The automation script failed.") : errorMessage;
            if (!dialogPointer.isNull()) {
                dialogPointer->appendStandardError(displayError + QLatin1Char('\n'));
            }
            else {
                QMessageBox::critical(m_window.data(), tr("Automation failed"), displayError);
            }
            emit statusMessageRequested(tr("Automation script failed: %1").arg(script.name), 5000);
            if (!dialogPointer.isNull() && !dialogPointer->isVisible()) {
                dialogPointer->deleteLater();
            }
            return;
        }

        finishRun(run);

        if (dialogPointer && (script.isCommand() || (m_review && !m_review->review().rows.isEmpty())))
            dialogPointer->close();
        if (!script.isCommand() && !result.output.quiet &&
            (!result.output.text.isEmpty() || !result.output.summary.isEmpty())) {
            const QString title = result.output.title.isEmpty() ? script.name : result.output.title;
            const QString text = result.output.text.isEmpty() ? result.output.summary : result.output.text;
            QMessageBox::information(!dialogPointer.isNull() && dialogPointer->isVisible()
                                         ? static_cast<QWidget*>(dialogPointer.data())
                                         : m_window.data(),
                                     title, text);
        }
        emit statusMessageRequested(tr("Automation script finished: %1").arg(script.name), 5000);
        if (!dialogPointer.isNull() && !dialogPointer->isVisible()) {
            dialogPointer->deleteLater();
        }
    });
}

void AutomationController::finishRun(const std::shared_ptr<Run>& run)
{
    if (m_run != run)
        return;
    if (m_taskService && !run->snapshot.taskId.isNull())
        (void)m_taskService->cancel(run->snapshot.taskId);
    if (!run->started) {
        if (run->runner)
            run->runner->deleteLater();
        if (run->dialog)
            run->dialog->deleteLater();
    }
    if (!run->script.isCommand() || run->snapshot.sessionId.isNull())
        emit editingBlockedChanged(false);
    m_run.reset();
    emit runningChanged(false);
    updateMenuEnabledState();
}

void AutomationController::addSelectionCommands(QMenu& menu)
{
    QMenu* commands = nullptr;
    for (const auto& script : m_scripts) {
        if (!script.targets.contains(labelqt::services::AutomationScope::SelectedLabels))
            continue;
        if (!commands)
            commands = menu.addMenu(tr("Automation"));
        auto* action = commands->addAction(script.name);
        connect(action, &QAction::triggered, this,
                [this, id = script.id] { QTimer::singleShot(0, this, [this, id] { runScriptById(id); }); });
    }
}

QString AutomationController::taskError(labelqt::services::TaskError error) const
{
    using labelqt::services::TaskError;
    if (error == TaskError::Conflict || error == TaskError::StaleSession || error == TaskError::UnknownTask)
        return tr("The project changed or the task expired. Run the command again.");
    return tr("The script returned invalid or unauthorized changes. No changes were applied.");
}

void AutomationController::invalidateOldReview()
{
    if (m_run && m_run->script.isCommand() && !m_run->snapshot.sessionId.isNull() && !m_run->canceled &&
        (!m_taskService || !m_taskService->sameSession(m_run->snapshot.sessionId)))
        cancelRunningScript();
    if (m_review && !m_review->review().rows.isEmpty() &&
        (!m_taskService || !m_taskService->sameSession(m_review->review().sessionId)))
        discardReview();
}

void AutomationController::discardReview()
{
    if (!m_review)
        return;
    if (m_taskService && !m_review->review().taskId.isNull())
        (void)m_taskService->cancel(m_review->review().taskId);
    m_review->clear();
    updateMenuEnabledState();
}

void AutomationController::applyReview()
{
    if (isRunning() || !m_review || !m_taskService || m_applying)
        return;
    QScopedValueRollback guard(m_applying, true);
    const auto id = m_review->review().taskId;
    if (m_callbacks.commitActiveTextInput)
        m_callbacks.commitActiveTextInput();
    if (!m_review || !m_taskService || id.isNull() || m_review->review().taskId != id)
        return;
    const auto structure = m_review->review().structure;
    if (structure.global()) {
        if (!m_review->confirmGlobalChanges() || !m_review || !m_taskService || m_review->review().taskId != id)
            return;
    }
    auto changes = m_review->checked();
    if (changes.isEmpty() && structure.empty())
        return;
    if (!m_taskService->diskMatches()) {
        emit statusMessageRequested(tr("Resolve the external project change before applying results."), 8000);
        return;
    }
    const auto applied =
        m_taskService->submit(id, std::move(changes), m_review->windowTitle(), structure, structure.global());
    if (!m_review || m_review->review().taskId != id)
        return;
    if (!applied) {
        m_review->failed(taskError(applied.error()));
        return;
    }
    discardReview();
    if (!structure.empty()) {
        emit statusMessageRequested(tr("Applied the entire plan."), 5000);
        return;
    }
    emit statusMessageRequested(tr("Applied changes to %1 labels.").arg(applied->labels.changedLabels.size()), 5000);
}
