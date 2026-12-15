#include "ui/MainWindow.h"
#include "ui/widgets/ThemeManager.h"

#include "core/AppPreferences.h"
#include "core/TranslationManager.h"
#include "services/proofread/TextDiffService.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QTranslator>

namespace {
void installTranslator(QApplication& app, const QString& language)
{
    auto* translator = new QTranslator(&app);

    if (labelqt::core::loadApplicationTranslator(*translator, language)) {
        app.installTranslator(translator);
        return;
    }

    translator->deleteLater();
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("LabelQt");
    QApplication::setOrganizationName("LabelQt");
    QApplication::setApplicationVersion(QStringLiteral(LABELQT_VERSION));
    const labelqt::core::AppPreferencesLoadResult preferences =
        labelqt::core::AppPreferences::loadWithDiagnostics();
    labelqt::services::TextDiffService::setCleanupMode(preferences.preferences.textDiffCleanupMode());
    labelqt::ui::initializeAppearance(preferences.preferences.applicationStyle());
    installTranslator(app, preferences.preferences.applicationLanguage());

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "LabelPlus text project editor."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("project"),
                                 QCoreApplication::translate("main", "LabelPlus text project to open."));
    parser.process(app);

    MainWindow window;
    window.show();

    const QStringList positionalArguments = parser.positionalArguments();
    if (!positionalArguments.isEmpty()) {
        window.openProjectFile(QFileInfo(positionalArguments.first()).absoluteFilePath());
    }
    else {
        window.openMostRecentProject();
    }

    return QApplication::exec();
}
