#include "ui/MainWindow.h"
#include "ui/widgets/LicenseDialog.h"
#include "ui/widgets/ThemeManager.h"

#include "core/TranslationManager.h"
#include "services/preferences/PreferenceStore.h"
#include "services/proofread/TextDiffService.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTranslator>
#include <cstdio>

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
    const labelqt::core::AppPreferencesLoadResult preferences = labelqt::services::PreferenceStore::loadForStartup();
    labelqt::services::TextDiffService::setCleanupMode(preferences.preferences.textDiffCleanupMode());
    labelqt::ui::initializeAppearance(preferences.preferences.colorScheme());
    installTranslator(app, preferences.preferences.applicationLanguage());

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "LabelPlus text project editor."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("licenses"), QCoreApplication::translate("main", "Print open source licenses.")});
    parser.addPositionalArgument(QStringLiteral("project"),
                                 QCoreApplication::translate("main", "LabelPlus text project to open."));
    parser.process(app);
    if (parser.isSet(QStringLiteral("licenses"))) {
        const auto notices = labelqt::ui::LicenseDialog::licenseText();
        QFile output;
        if (notices.isEmpty() || !output.open(stdout, QIODevice::WriteOnly))
            return 1;
        return output.write(notices) == notices.size() && output.flush() ? 0 : 1;
    }

    MainWindow window(preferences);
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
