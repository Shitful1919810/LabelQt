#include "ui/widgets/LicenseDialog.h"
#include "ui/widgets/DialogWindowUtils.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QTextDocument>
#include <QVBoxLayout>

namespace labelqt::ui {
namespace {

struct Notice {
    QString title;
    QString path;
};

QList<Notice> notices()
{
    QList<Notice> entries{
        {QStringLiteral("Qt %1 · LGPLv3").arg(QString::fromLatin1(qVersion())), ":/notices/LICENSES/Qt/NOTICE.txt"},
        {"GNU LGPL v3", ":/notices/LICENSES/Qt/LGPL-3.0-only.txt"},
        {"GNU GPL v3", ":/notices/LICENSES/Qt/GPL-3.0-only.txt"},
        {QStringLiteral("LabelQt · MIT"), ":/notices/LICENSE.txt"},
        {QCoreApplication::translate("labelqt::ui::LicenseDialog", "Third-party notices"),
         ":/notices/THIRD_PARTY_NOTICES.md"},
        {QStringLiteral("Qlementine · MIT"), ":/notices/third_party/qlementine/LICENSE"},
        {QStringLiteral("Inter · OFL 1.1"), ":/notices/resources/themes/Inter-OFL.txt"},
        {QStringLiteral("Lucide · ISC"), ":/icons/LICENSE"},
        {"Apache 2.0", ":/notices/third_party/diff-match-patch/LICENSE"},
    };
    const QString prefix = QStringLiteral(":/notices/native/");
    QDirIterator files(prefix, QDir::Files, QDirIterator::Subdirectories);
    QStringList paths;
    while (files.hasNext())
        paths.append(files.next());
    paths.sort(Qt::CaseInsensitive);
    for (const auto& path : paths) {
        QString title = path.sliced(prefix.size());
        if (title.endsWith("/copyright"))
            title.truncate(title.lastIndexOf('/'));
        entries.append(Notice{title, path});
    }
    return entries;
}

QByteArray readNotice(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

} // namespace

QByteArray LicenseDialog::licenseText()
{
    QByteArray text;
    for (const auto& notice : notices()) {
        const auto body = readNotice(notice.path);
        if (body.isEmpty())
            return {};
        text += "=== " + notice.title.toUtf8() + " ===\n" + body + "\n\n";
    }
    return text;
}

LicenseDialog::LicenseDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Open Source Licenses"));
    configureLargeDialogWindow(*this, QSize(880, 560), false);
    auto* layout = new QVBoxLayout(this);
    auto* summary = new QLabel(tr("LabelQt %1 uses Qt %2 under the GNU LGPL v3.")
                                   .arg(QCoreApplication::applicationVersion(), QString::fromLatin1(qVersion())), this);
    summary->setWordWrap(true);
    layout->addWidget(summary);

    auto* split = new QSplitter(this);
    split->setChildrenCollapsible(false);
    split->setHandleWidth(8);
    auto* list = new QListWidget(split);
    list->setSpacing(2);
    auto* text = new QPlainTextEdit(split);
    text->document()->setDocumentMargin(12);
    text->setReadOnly(true);
    text->setTabChangesFocus(true);
    list->setTextElideMode(Qt::ElideMiddle);
    for (const auto& notice : notices()) {
        auto* item = new QListWidgetItem(notice.title, list);
        item->setData(Qt::UserRole, notice.path);
        item->setToolTip(notice.title);
    }
    connect(list, &QListWidget::currentItemChanged, text, [text](QListWidgetItem* item) {
        if (!item)
            return;
        const auto body = readNotice(item->data(Qt::UserRole).toString());
        text->setPlainText(body.isEmpty() ? tr("Could not load this license.") : QString::fromUtf8(body));
    });
    list->setCurrentRow(0);
    split->setSizes({200, 640});
    layout->addWidget(split, 1);
    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    auto* source = new QLabel(QStringLiteral("<a href=\"https://github.com/Shitful1919810/LabelQt/releases/tag/v%1\">%2</a>")
                                  .arg(QCoreApplication::applicationVersion().toHtmlEscaped(),
                                       tr("Source and rebuild instructions").toHtmlEscaped()), this);
    source->setOpenExternalLinks(true);
    source->setTextInteractionFlags(Qt::TextBrowserInteraction);
    auto* footer = new QHBoxLayout;
    footer->addWidget(source, 1);
    footer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addLayout(footer);
}

} // namespace labelqt::ui
