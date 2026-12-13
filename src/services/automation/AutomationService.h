#pragma once

#include "services/automation/AutomationProtocol.h"

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>

#include <expected>
#include <memory>

class QTemporaryDir;
class QTimer;

namespace labelqt::services {

struct AutomationParameter {
    QString key;
    QString label;
    QString type;
    QString defaultValue;
    QStringList options;
    QString secretKey;
    int minimum{0};
    int maximum{100};
};

struct AutomationSecret {
    QString key;
    QString label;
    QString environment;
    bool required{true};
};

struct AutomationPythonSettings {
    QString command;
    QStringList arguments;
    bool autoInstallRequirements{false};
    QString pipIndexUrl;
};

struct AutomationPythonCommand {
    QString program;
    QStringList arguments;
};

struct AutomationScript {
    QString id;
    QString name;
    QString description;
    QString directoryName;
    QString directoryPath;
    QString entryPath;
    QByteArray packageFingerprint;
    AutomationTaskSpec task;
    QString function;
    QString version;
    QVector<AutomationScope> targets;
    bool isCommand() const
    {
        return !function.isEmpty();
    }
    QVector<AutomationParameter> parameters;
    QVector<AutomationSecret> secrets;
    QMap<QString, QString> environment;
    bool official{false};
    int directoryOrder{0};
    int scriptOrder{0};
};

struct AutomationRunResult {
    bool success{false};
    AutomationTaskResult output;
    QString standardOutput;
    QString standardError;
    QString error;
};

class AutomationService final {
public:
    static QVector<AutomationScript> discoverScripts(QStringList* warnings = nullptr);
    static QString secretAccount(const AutomationScript& script, const QString& alias);
    static std::expected<void, QString> tryStoreParameterSecrets(const AutomationScript& script,
                                                                 const QMap<QString, QString>& secrets);
    static bool storeParameterSecrets(const AutomationScript& script, const QMap<QString, QString>& secrets,
                                      QString* error);
    static std::expected<QMap<QString, QString>, QString> trySecretEnvironment(const AutomationScript& script);
    static bool secretEnvironment(const AutomationScript& script, QMap<QString, QString>* environment, QString* error);
};

class AutomationRunner final : public QObject {
    Q_OBJECT

public:
    explicit AutomationRunner(QObject* parent = nullptr);
    ~AutomationRunner() override;

    void start(const AutomationScript& script, const ProjectTaskSnapshot& snapshot, const QJsonObject& parameters = {},
               const QJsonObject& selection = {}, const QMap<QString, QString>& environmentOverrides = {},
               AutomationPythonSettings pythonSettings = {});
    void cancel();
    bool isRunning() const noexcept;

signals:
    void standardOutputReceived(const QString& text);
    void standardErrorReceived(const QString& text);
    void finished(const labelqt::services::AutomationRunResult& result);

private:
    enum class RunPhase {
        InstallRequirements,
        RunScript,
    };

    void startNextCandidate();
    void startProcess(RunPhase phase);
    void handleStarted();
    void handleFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleError(QProcess::ProcessError error);
    void handleTimeout();
    void appendProcessOutput();
    void finishWithResult(AutomationRunResult result);

    AutomationScript m_script;
    QMap<QString, QString> m_environmentOverrides;
    AutomationPythonSettings m_pythonSettings;
    QVector<AutomationPythonCommand> m_pythonCandidates;
    RunPhase m_phase{RunPhase::RunScript};
    int m_candidateIndex{-1};
    QJsonObject m_input;
    QString m_outputPath;
    QUuid m_taskId;
    QUuid m_sessionId;
    AutomationRunResult m_lastFailure;
    std::unique_ptr<QTemporaryDir> m_temporaryDirectory;
    QProcess* m_process{nullptr};
    QTimer* m_timeoutTimer{nullptr};
    bool m_running{false};
    bool m_cancelRequested{false};
};

} // namespace labelqt::services
