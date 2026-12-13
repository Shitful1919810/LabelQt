#include "services/automation/AutomationService.h"

#include "core/AtomicFileWriter.h"
#include "core/RuntimePaths.h"
#include "services/automation/AutomationCommand.h"
#include "services/automation/AutomationManifestParser.h"
#include "services/automation/AutomationPythonResolver.h"
#include "services/automation/SecretStore.h"
#include "services/io/BoundedJsonIo.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTimer>

#include <expected>
#include <optional>
#include <utility>

namespace labelqt::services {

namespace {
constexpr int automationTimeoutMs = 300000;
constexpr int automationProcessStopWaitMs = 3000;
constexpr int automationLogMaxCharacters = 1024 * 1024;

const QString keychainService = QStringLiteral("LabelQt.Automation");

QProcessEnvironment pythonEnvironment()
{
    const auto system = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment environment;
    for (const auto& key :
         {"PATH", "SystemRoot", "SystemDrive", "COMSPEC", "PATHEXT", "WINDIR", "TEMP", "TMP", "TMPDIR", "HOME",
          "USERPROFILE", "APPDATA", "LOCALAPPDATA", "LANG", "LC_ALL", "VIRTUAL_ENV", "SSL_CERT_FILE", "SSL_CERT_DIR"}) {
        if (system.contains(key))
            environment.insert(key, system.value(key));
    }
    environment.insert("PYTHONUTF8", "1");
    environment.insert("PYTHONIOENCODING", "utf-8");
    return environment;
}

void appendLog(QString* log, const QString& text)
{
    if (log == nullptr || text.isEmpty()) {
        return;
    }
    log->append(text);
    if (log->size() > automationLogMaxCharacters) {
        const int keepCharacters = automationLogMaxCharacters / 2;
        *log = QCoreApplication::translate("AutomationService", "[Earlier automation log output was truncated.]\n") +
               log->right(keepCharacters);
    }
}

} // namespace

QVector<AutomationScript> AutomationService::discoverScripts(QStringList* warnings)
{
    return AutomationManifestParser::discover(labelqt::core::automationScriptsRootCandidates(), warnings);
}

QString AutomationService::secretAccount(const AutomationScript& script, const QString& alias)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(script.packageFingerprint + alias.toUtf8(), QCryptographicHash::Sha256).toHex());
}

std::expected<void, QString> AutomationService::tryStoreParameterSecrets(const AutomationScript& script,
                                                                         const QMap<QString, QString>& secrets)
{
    if (!secrets.isEmpty() && !AutomationManifestParser::isCurrent(script))
        return std::unexpected(AutomationManifestParser::packageError());
    for (const AutomationParameter& parameter : script.parameters) {
        if (parameter.type.compare(QStringLiteral("secret"), Qt::CaseInsensitive) != 0 ||
            !secrets.contains(parameter.secretKey)) {
            continue;
        }

        const std::expected<void, QString> result = SecretStore::tryWriteText(
            keychainService, secretAccount(script, parameter.secretKey), secrets.value(parameter.secretKey));
        if (!result.has_value()) {
            return std::unexpected(
                QCoreApplication::translate("AutomationService", "Failed to store automation secret %1: %2")
                    .arg(parameter.label, result.error()));
        }
    }
    return {};
}

bool AutomationService::storeParameterSecrets(const AutomationScript& script, const QMap<QString, QString>& secrets,
                                              QString* error)
{
    const std::expected<void, QString> result = tryStoreParameterSecrets(script, secrets);
    if (result.has_value()) {
        return true;
    }
    if (error != nullptr) {
        *error = result.error();
    }
    return false;
}

std::expected<QMap<QString, QString>, QString> AutomationService::trySecretEnvironment(const AutomationScript& script)
{
    if (!script.secrets.isEmpty() && !AutomationManifestParser::isCurrent(script))
        return std::unexpected(AutomationManifestParser::packageError());
    QMap<QString, QString> environment;
    for (const AutomationSecret& secret : script.secrets) {
        const std::expected<std::optional<QString>, QString> result =
            SecretStore::tryReadText(keychainService, secretAccount(script, secret.key));
        if (!result.has_value()) {
            return std::unexpected(
                QCoreApplication::translate("AutomationService", "Failed to read automation secret %1: %2")
                    .arg(secret.label, result.error()));
        }
        if (!result->has_value() || result->value().isEmpty()) {
            if (secret.required) {
                return std::unexpected(
                    QCoreApplication::translate("AutomationService",
                                                "Enter the required secret %1 in the script parameters.")
                        .arg(secret.label));
            }
            continue;
        }
        environment.insert(secret.environment, result->value());
    }
    return environment;
}

bool AutomationService::secretEnvironment(const AutomationScript& script, QMap<QString, QString>* environment,
                                          QString* error)
{
    if (environment != nullptr) {
        environment->clear();
    }

    const std::expected<QMap<QString, QString>, QString> result = trySecretEnvironment(script);
    if (!result.has_value()) {
        if (error != nullptr) {
            *error = result.error();
        }
        return false;
    }
    if (environment != nullptr) {
        *environment = *result;
    }
    return true;
}

AutomationRunner::AutomationRunner(QObject* parent) : QObject(parent)
{
    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setSingleShot(true);
    connect(m_timeoutTimer, &QTimer::timeout, this, &AutomationRunner::handleTimeout);
}

AutomationRunner::~AutomationRunner()
{
    m_timeoutTimer->stop();
    m_timeoutTimer->disconnect(this);
    if (m_process != nullptr) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
            m_process->waitForFinished(automationProcessStopWaitMs);
        }
    }
}

void AutomationRunner::start(const AutomationScript& script, const ProjectTaskSnapshot& snapshot,
                             const QJsonObject& parameters, const QJsonObject& selection,
                             const QMap<QString, QString>& environmentOverrides,
                             AutomationPythonSettings pythonSettings)
{
    if (m_running)
        return;

    m_script = script;
    m_taskId = snapshot.taskId;
    m_sessionId = snapshot.sessionId;
    m_environmentOverrides = environmentOverrides;
    m_pythonSettings = std::move(pythonSettings);
    m_pythonCandidates = AutomationPythonResolver::candidates(m_pythonSettings);
    m_candidateIndex = -1;
    m_lastFailure = {};
    m_cancelRequested = false;
    m_running = true;

    m_input = script.isCommand() ? AutomationCommand::input(script, snapshot, parameters)
                                 : AutomationProtocol::input(snapshot, parameters, selection);
    startNextCandidate();
}

void AutomationRunner::cancel()
{
    m_cancelRequested = true;
    if (m_process != nullptr && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
    }
}

bool AutomationRunner::isRunning() const noexcept
{
    return m_running;
}

void AutomationRunner::startNextCandidate()
{
    if (m_cancelRequested) {
        m_lastFailure.error = QStringLiteral("Automation script was canceled.");
        finishWithResult(m_lastFailure);
        return;
    }
    if (++m_candidateIndex >= m_pythonCandidates.size()) {
        m_lastFailure.error = AutomationPythonResolver::unavailableError(m_pythonCandidates, m_lastFailure.error);
        finishWithResult(m_lastFailure);
        return;
    }

    const bool install = m_pythonSettings.autoInstallRequirements &&
                         QFileInfo::exists(QDir(m_script.directoryPath).filePath("requirements.txt"));
    startProcess(install ? RunPhase::InstallRequirements : RunPhase::RunScript);
}

void AutomationRunner::startProcess(RunPhase phase)
{
    if (m_process != nullptr) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (!AutomationManifestParser::isCurrent(m_script)) {
        m_lastFailure.error = AutomationManifestParser::packageError();
        finishWithResult(m_lastFailure);
        return;
    }
    // Never share a working directory, task file or script overrides with the installer.
    m_temporaryDirectory = std::make_unique<QTemporaryDir>();
    if (!m_temporaryDirectory->isValid()) {
        m_lastFailure.error = m_temporaryDirectory->errorString();
        finishWithResult(m_lastFailure);
        return;
    }

    const auto& command = m_pythonCandidates.at(m_candidateIndex);
    m_phase = phase;
    QStringList arguments = command.arguments;
    auto environment = pythonEnvironment();
    QString workingDirectory = m_temporaryDirectory->path();
    if (phase == RunPhase::InstallRequirements) {
        arguments.append(
            {"-I", "-m", "pip", "install", "-r", QDir(m_script.directoryPath).filePath("requirements.txt")});
        if (!m_pythonSettings.pipIndexUrl.trimmed().isEmpty())
            arguments.append({"-i", m_pythonSettings.pipIndexUrl.trimmed()});
    }
    else {
        const auto inputPath = m_temporaryDirectory->filePath("input.json");
        const auto written =
            labelqt::core::AtomicFileWriter::writeNew(inputPath, QJsonDocument(m_input).toJson(QJsonDocument::Compact));
        if (!written) {
            m_lastFailure.error = written.error();
            finishWithResult(m_lastFailure);
            return;
        }
        m_outputPath = m_temporaryDirectory->filePath("output.json");
        if (m_script.isCommand()) {
            const auto sdk = AutomationCommand::arguments(QDir(m_temporaryDirectory->path()), m_script);
            if (!sdk) {
                m_lastFailure.error = sdk.error();
                finishWithResult(m_lastFailure);
                return;
            }
            arguments.append(*sdk);
        }
        else
            arguments.append(m_script.entryPath);
        arguments.append({"--input", inputPath, "--output", m_outputPath});
        workingDirectory = m_script.directoryPath;
        for (auto it = m_script.environment.cbegin(); it != m_script.environment.cend(); ++it)
            environment.insert(it.key(), it.value());
        for (const auto& secret : m_script.secrets) {
            environment.remove(secret.environment);
            if (m_environmentOverrides.contains(secret.environment))
                environment.insert(secret.environment, m_environmentOverrides.value(secret.environment));
        }
    }

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(workingDirectory);
    m_process->setProcessEnvironment(environment);

    // Redaction by chunk cannot protect a credential split across writes or streams.
    if (phase == RunPhase::InstallRequirements || !m_environmentOverrides.isEmpty()) {
        m_process->setStandardOutputFile(QProcess::nullDevice());
        m_process->setStandardErrorFile(QProcess::nullDevice());
    }
    else {
        connect(m_process, &QProcess::readyReadStandardOutput, this, &AutomationRunner::appendProcessOutput);
        connect(m_process, &QProcess::readyReadStandardError, this, &AutomationRunner::appendProcessOutput);
    }
    connect(m_process, &QProcess::started, this, &AutomationRunner::handleStarted);
    connect(m_process, &QProcess::errorOccurred, this, &AutomationRunner::handleError);
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &AutomationRunner::handleFinished);

    // Startup participates in the same asynchronous failure/timeout path as script execution.
    // In particular, FailedToStart has no finished() signal, including after requirements installation.
    m_timeoutTimer->start(automationTimeoutMs);
    m_process->start(command.program, arguments);
}

void AutomationRunner::handleStarted()
{
    if (m_process != nullptr) {
        const QString phaseText = m_phase == RunPhase::InstallRequirements
                                      ? QCoreApplication::translate("AutomationService", "Installing requirements")
                                      : QCoreApplication::translate("AutomationService", "Running script");
        emit standardOutputReceived(phaseText + QLatin1Char('\n'));
    }
}

void AutomationRunner::handleFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_phase == RunPhase::RunScript && m_environmentOverrides.isEmpty())
        appendProcessOutput();
    if (m_timeoutTimer != nullptr) {
        m_timeoutTimer->stop();
    }

    if (m_cancelRequested) {
        AutomationRunResult result;
        result.error = QStringLiteral("Automation script was canceled.");
        finishWithResult(result);
        return;
    }

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        m_lastFailure.error =
            m_phase == RunPhase::InstallRequirements
                ? QCoreApplication::translate("AutomationService",
                                              "Failed to install automation requirements with exit code %1.")
                      .arg(exitCode)
                : QStringLiteral("Automation script failed with exit code %1.").arg(exitCode);
        finishWithResult(m_lastFailure);
        return;
    }

    if (m_phase == RunPhase::InstallRequirements) {
        startProcess(RunPhase::RunScript);
        return;
    }

    const auto output = BoundedJsonIo::read(
        m_outputPath, {BoundedJsonIo::SnapshotBytes, 120000},
        QCoreApplication::translate("AutomationController",
                                    "The script returned invalid or unauthorized changes. No changes were applied."));
    if (!output) {
        m_lastFailure.error = output.error();
        finishWithResult(m_lastFailure);
        return;
    }
    const auto parsedResult = AutomationProtocol::result(
        *output, m_script.isCommand() ? AutomationProtocol::commandVersion : AutomationProtocol::version);
    if (!parsedResult.has_value()) {
        m_lastFailure.error = parsedResult.error();
        finishWithResult(m_lastFailure);
        return;
    }

    if (parsedResult->taskId != m_taskId || parsedResult->sessionId != m_sessionId) {
        m_lastFailure.error = QCoreApplication::translate(
            "AutomationController", "The script returned invalid or unauthorized changes. No changes were applied.");
        finishWithResult(m_lastFailure);
        return;
    }
    AutomationRunResult result;
    result.success = true;
    result.output = *parsedResult;
    result.standardOutput = m_lastFailure.standardOutput;
    result.standardError = m_lastFailure.standardError;
    finishWithResult(result);
}

void AutomationRunner::handleError(QProcess::ProcessError error)
{
    if (m_process == nullptr || sender() != m_process || !m_running) {
        return;
    }
    m_lastFailure.error = m_process->errorString();
    if (error == QProcess::FailedToStart) {
        m_timeoutTimer->stop();
        emit standardErrorReceived(m_lastFailure.error + QLatin1Char('\n'));
        startNextCandidate();
    }
}

void AutomationRunner::handleTimeout()
{
    if (m_process != nullptr && m_process->state() != QProcess::NotRunning) {
        m_lastFailure.error = QStringLiteral("Automation script timed out.");
        emit standardErrorReceived(m_lastFailure.error + QLatin1Char('\n'));
        m_process->kill();
    }
}

void AutomationRunner::appendProcessOutput()
{
    if (m_process == nullptr) {
        return;
    }

    const QString standardOutput = QString::fromUtf8(m_process->readAllStandardOutput());
    if (!standardOutput.isEmpty()) {
        appendLog(&m_lastFailure.standardOutput, standardOutput);
        emit standardOutputReceived(standardOutput);
    }

    const QString standardError = QString::fromUtf8(m_process->readAllStandardError());
    if (!standardError.isEmpty()) {
        appendLog(&m_lastFailure.standardError, standardError);
        emit standardErrorReceived(standardError);
    }
}

void AutomationRunner::finishWithResult(AutomationRunResult result)
{
    if (!m_running && !result.success && result.error.isEmpty()) {
        return;
    }

    if (m_timeoutTimer != nullptr) {
        m_timeoutTimer->stop();
    }
    if (m_process != nullptr) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
            m_process->kill();
        }
        m_process->deleteLater();
        m_process = nullptr;
    }

    m_running = false;
    m_input = {};
    m_environmentOverrides.clear();
    m_temporaryDirectory.reset();
    emit finished(result);
}

} // namespace labelqt::services
