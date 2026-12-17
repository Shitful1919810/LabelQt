#include "DesktopTestTheme.h"
#include "ui/imagereview/ImageReviewWindow.h"
#include "ui/imagereview/ReviewCanvas.h"
#include "ui/imagereview/ReviewIssuePanel.h"
#include "ui/imagereview/ReviewPairingDialog.h"
#include "ui/widgets/GroupFilterComboBox.h"
#include <QDialogButtonBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTableView>
#ifdef LABELQT_DESKTOP_ARCHIVES
#include "services/transfer/ReviewArchive.h"
#include "services/transfer/TransferSupport.h"
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QGraphicsPixmapItem>
#include <QImageReader>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTranslator>
#include <QWheelEvent>

using labelqt::core::Label;
using labelqt::services::ImageReviewPair;

class ImageReviewTests final : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;
private slots:
    void initTestCase()
    {
        desktoptest::initializeTheme();
        QCoreApplication::setOrganizationName("LabelQtReviewTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }

    void pairingWorkspace()
    {
        using namespace labelqt::services;
        const auto samples = qEnvironmentVariable("LABELQT_PAIRING_SAMPLES");
        const auto shots = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        QTemporaryDir directory;
        QTranslator translator;
        if (!samples.isEmpty()) {
            QVERIFY(translator.load(QCoreApplication::applicationDirPath() + "/../src/labelqt_zh_CN.qm"));
            QCoreApplication::installTranslator(&translator);
        }
        ImageReviewSession session(directory.path());
        QImage sheet(120, 160, QImage::Format_RGB32);
        sheet.fill(Qt::white);
        for (bool original : {true, false}) {
            QStringList files;
            for (int i = 0; i < 16; ++i) {
                auto name =
                    original ? QString("53746064_p%1.jpg").arg(i) : QString("p%1.png").arg(i, 3, 10, QLatin1Char('0'));
                const auto path = samples.isEmpty() ? directory.filePath(name)
                                                    : samples + (original ? "/original/" : "/result/") + name;
                if (samples.isEmpty())
                    QVERIFY(sheet.save(path));
                files.append(path);
            }
            auto source = ReviewSource::files(files, std::make_shared<std::atomic_bool>(false));
            QVERIFY(source);
            session.setSource(original, *source);
        }
        session.navigate(8);
        auto* draft = session.pairing();
        draft->begin();
        QCOMPARE(draft->paired(), 16);
        QCOMPARE(draft->rows().at(8).basis, labelqt::core::MatchBasis::Number);
        draft->pin({6}, true);
        QVERIFY(draft->apply(8));
        draft->discard();
        QTimer::singleShot(100, this, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* table = dialog->findChild<QTableView*>("pairingTable");
            QVERIFY(table);
            QCOMPARE(table->currentIndex().row(), 8);
            // Status glyphs share the thumbnail view but must stay small and
            // retain their selected mode against the highlight background.
            const auto status = table->model()->index(8, 1).data(Qt::DecorationRole).value<QIcon>();
            QVERIFY(!status.isNull());
            QStyleOptionViewItem option;
            option.initFrom(table);
            option.decorationSize = {70, 88};
            const auto link = table->model()->index(8, 1);
            const auto hint = table->itemDelegateForIndex(link)->sizeHint(option, link);
            QVERIFY(hint.width() <= table->columnWidth(1));
            QVERIFY(status.pixmap(18, QIcon::Normal).toImage() != status.pixmap(18, QIcon::Selected).toImage());
            QVERIFY(draft->pair(8, 9, 1, false));
            table->scrollTo(table->currentIndex(), QAbstractItemView::PositionAtCenter);
            if (!shots.isEmpty()) {
                QDir().mkpath(shots);
                QTest::qWait(1300);
                QVERIFY(dialog->grab().save(shots + "/desktop-pair.png"));
            }
            const auto selected = table->model()->index(8, 0);
            QTRY_VERIFY(table->viewport()->rect().contains(table->visualRect(selected).center()));
            QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, table->visualRect(selected).center());
            QTRY_VERIFY(table->hasFocus());
            QVERIFY(table->selectionModel()->isRowSelected(8));
            QTest::keyClick(table, Qt::Key_Delete);
            QTRY_COMPARE(draft->missingB(), 2);
            QTest::keyClick(table, Qt::Key_Z, Qt::ControlModifier);
            QTRY_COMPARE(draft->missingB(), 1);
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            QVERIFY(buttons);
            for (auto* button : buttons->buttons())
                if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole) {
                    button->click();
                    close.dismiss();
                    return;
                }
            QFAIL("No apply button");
        });
        showReviewPairing(nullptr, session);
        QCOMPARE(session.resultName(), "p009.png");
        session.undo();
        QCOMPARE(session.resultName(), "p008.png");
    }

    void reportExport()
    {
        using namespace labelqt::services;
        using Service = ImageReviewReportService;
        QTemporaryDir directory;
        QImage image(320, 480, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::black);
        painter.drawRect(20, 40, 210, 400);
        painter.end();
        const auto first = directory.filePath("one.png"), second = directory.filePath("two.png");
        QVERIFY(image.save(first));
        QVERIFY(image.save(second));
        auto images = ReviewSource::files({first, second}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(images);
        images->title = "Book <01>";
        const auto longText = QStringLiteral("selected <tag> & 译文\n").repeated(80) + "last-line";
        images->layers.append({"draft", {"g"}, {{0, {Label("never-export", "g", {}), Label(longText, "g", {})}}}});
        ImageReviewSession session(directory.path());
        session.setSource(true, *images);
        session.setSource(false, *images);
        auto* f = session.feedback();
        auto* report = session.report();
        for (int i : {1, 0}) {
            session.navigate(i);
            session.pair()->setImageSizes(image.size(), image.size(), {320, 480});
            f->mark();
            f->select({.25, .25, .3, .2});
            QVERIFY(f->save(i, i ? "Resolved typo" : "<script> & note", i != 0));
        }
        QCOMPARE(f->issues().size(), 2);
        ReviewIssuePanel panel(session, nullptr);
        panel.show();
        auto* open = panel.findChild<QPushButton*>("openReviewReport");
        QVERIFY(open && open->isVisible());
        bool visited = false;
        QTimer::singleShot(100, &panel, [&] {
            auto* dialog = panel.findChild<QDialog*>("reviewReportDialog");
            if (!dialog)
                return;
            QTimer::singleShot(0, dialog, &QDialog::reject);
            auto* resolved = dialog->findChild<QCheckBox*>("includeResolved");
            QVERIFY(resolved);
            auto* layout = dialog->findChild<QComboBox*>("reviewReportLayout");
            auto* overview = dialog->findChild<QCheckBox*>("reportOverview");
            QVERIFY(layout && overview);
            layout->setCurrentIndex(1);
            QVERIFY(!overview->isHidden());
            layout->setCurrentIndex(0);
            QVERIFY(overview->isHidden());
            resolved->click();
            QCOMPARE(report->count(), 1);
            const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
            if (!dir.isEmpty())
                QVERIFY(dialog->grab().save(QDir(dir).filePath("report-dialog.png")));
            visited = true;
        });
        open->click();
        QVERIFY(visited);
        report->reset();
        QCOMPARE(report->count(), 2);
        report->filter(2, "2-1", -1, 3, false, false, false);
        QCOMPARE(report->count(), 0);
        QVERIFY(!report->error().isEmpty());
        report->filter(1, {}, 1, 2, false, false, false);
        QCOMPARE(report->count(), 0);
        report->filter(2, "1,1-2", 1, 1, false, false, false);
        QCOMPARE(report->count(), 1);
        QSignalSpy checked(report, &ReviewReport::ready);
        report->prepare();
        QTRY_COMPARE(checked.size(), 1);
        const auto plain = report->take(false);
        QVERIFY(plain && plain->pages.size() == 1);
        QVERIFY(!report->preferAnnotated());
        const auto& item = plain->pages.first().entries.first();
        QVERIFY(!item.original && item.result && item.translation.isEmpty());
        QCOMPARE(item.issue.number, 2);
        report->filter(0, {}, -1, 3, true, true, false);
        report->select(0, 2);
        QVERIFY(report->translations(0).at(2).size() < 90);
        QVERIFY(report->preview(0).endsWith("last-line"));
        QCOMPARE(report->attached(), 1);
        report->prepare();
        QTRY_COMPARE(checked.size(), 2);
        const auto content = report->take(false);
        QVERIFY(content);
        QCOMPARE(content->pages.size(), 2);
        const auto html = directory.filePath("report.html"), pdf = directory.filePath("report.pdf");
        const auto keepGoing = [] { return false; };
        QVERIFY(Service::save(html, *content, Service::Format::Html, false, keepGoing));
        QFile file(html);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto data = file.readAll();
        QVERIFY(data.contains("&lt;script&gt; &amp; note") && !data.contains("<script>"));
        QVERIFY(!data.contains("never-export") && !data.contains(directory.path().toUtf8()));
        QVERIFY(data.contains("selected &lt;tag&gt;") && data.contains("last-line"));
        QCOMPARE(data.count("data:image/jpeg;base64,"), 6);
        QVERIFY(data.indexOf("#2</b>") < data.indexOf("#1</b>"));
        QVERIFY(data.contains("class=items") && data.contains("--cols:2"));
        QVERIFY(!Service::save(html, *content, Service::Format::Html, false, keepGoing));
        QVERIFY(file.seek(0));
        QCOMPARE(file.readAll(), data);
        QVERIFY(Service::save(pdf, *content, Service::Format::Pdf, false, keepGoing));
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QFile::copy(pdf, QDir(dir).filePath("review.pdf"));
            QFile::copy(html, QDir(dir).filePath("review.html"));
        }
        const auto extractor = QStandardPaths::findExecutable("pdftotext");
        if (!extractor.isEmpty()) {
            QProcess read;
            read.start(extractor, {pdf, "-"});
            QVERIFY(read.waitForFinished());
            const auto text = read.readAllStandardOutput();
            QVERIFY(text.contains("last-line") && text.contains("Resolved typo") && !text.contains("never-export"));
            QVERIFY(text.count("one.png") > 1);
        }
        for (const auto format : {Service::Format::Pdf, Service::Format::Html}) {
            int checks = 0;
            const auto path = directory.filePath("cancel");
            QVERIFY(!Service::save(path, *content, format, false, [&] { return ++checks >= 5; }));
            QVERIFY(!QFileInfo::exists(path));
        }
        auto annotated = *content;
        annotated.layout = ReviewReportLayout::Annotated;
        annotated.overview = false;
        annotated.original = false;
        QVERIFY(Service::check(annotated, {}));
        auto annotatedFile = directory.filePath("annotated.html");
        QVERIFY(Service::save(annotatedFile, annotated, Service::Format::Html, false, {}));
        QFile sheet(annotatedFile);
        QVERIFY(sheet.open(QIODevice::ReadOnly));
        const auto whole = sheet.readAll();
        QCOMPARE(whole.count("data:image/jpeg;base64,"), 2);
        QCOMPARE(whole.count("class=spread"), 2);
        QVERIFY(whole.contains("mark2") && whole.contains("last-line"));
        QVERIFY(Service::save(directory.filePath("annotated.pdf"), annotated, Service::Format::Pdf, false, {}));

        // Old reports must survive failed/canceled replacements and concurrent external edits.
        const auto target = directory.filePath("existing.pdf");
        const auto replaceBytes = [&](const QByteArray& bytes) {
            QFile f(target);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.flush();
        };
        const auto readTarget = [&] {
            QFile f(target);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
        };
        QVERIFY(replaceBytes("old"));
        QFileInfo approved(target);
        approved.stat();
        QVERIFY(!Service::save(target, *content, Service::Format::Pdf, false, {}));
        QLockFile concurrent(target + ".lock");
        QVERIFY(concurrent.tryLock());
        QVERIFY(!Service::save(target, *content, Service::Format::Pdf, false, {}, approved));
        QCOMPARE(readTarget(), "old");
        concurrent.unlock();
        int checks = 0;
        QVERIFY(!Service::save(target, *content, Service::Format::Pdf, false, [&] { return ++checks >= 5; }, approved));
        QCOMPARE(readTarget(), "old");
        checks = 0;
        QVERIFY(!Service::save(
            target, *content, Service::Format::Pdf, false,
            [&] {
                if (++checks == 4)
                    replaceBytes("external");
                return false;
            },
            approved));
        QCOMPARE(readTarget(), "external");
        QVERIFY(!Service::save(target, *content, Service::Format::Pdf, false, {}, approved));
        approved.refresh();
        approved.stat();
        QVERIFY(Service::save(target, *content, Service::Format::Pdf, false, {}, approved));
        QVERIFY(readTarget().startsWith("%PDF"));
        QVERIFY(readTarget().contains("%%EOF"));

        using Issue = labelqt::core::ReviewIssue;
        auto stale = *content;
        auto& old = stale.pages.first().entries.first();
        old.issue.previous = Issue::Evidence{"old.png", QByteArray(32, 'z'), old.issue.region};
        QVERIFY(Service::check(stale, {}));
        QVERIFY(!old.result && !old.original && old.translation.isEmpty());
        QVERIFY(!stale.warnings.isEmpty());
        auto incomplete = *content;
        auto& noResult = incomplete.pages.first();
        noResult.b = {};
        auto& entry = noResult.entries.first();
        entry.issue.category = Issue::Missing;
        entry.issue.region = {};
        QVERIFY(Service::check(incomplete, {}));
        QVERIFY(!entry.result && entry.original && !entry.translation.isEmpty());
        QVERIFY(incomplete.warnings.isEmpty());
        incomplete.original = false;
        QVERIFY(Service::check(incomplete, {}));
        QVERIFY(!entry.original);

        image.fill(Qt::red);
        QVERIFY(image.save(first));
        const auto gap = directory.filePath("missing.html");
        QVERIFY(!Service::save(gap, *content, Service::Format::Html, false, keepGoing));
        QVERIFY(!QFileInfo::exists(gap));
        report->prepare();
        QTRY_COMPARE(checked.size(), 3);
        QVERIFY(!report->warnings().isEmpty());
        QVERIFY(!report->take(false));
        const auto checkedGaps = report->take(true);
        QVERIFY(checkedGaps);
        const auto& missing = checkedGaps->pages.first().entries.first();
        QVERIFY(!missing.result && !missing.original && missing.translation.isEmpty());
        QVERIFY(Service::save(gap, *checkedGaps, Service::Format::Html, true, keepGoing));
        report->prepare();
        session.undo();
        QVERIFY(!report->count());
        QVERIFY(!report->take(true));
    }

    void reportLayouts()
    {
        using namespace labelqt::services;
        using Service = ImageReviewReportService;
        QTemporaryDir directory;
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        QTranslator translator;
        const auto qm = qEnvironmentVariable("LABELQT_REVIEW_QM");
        if (!qm.isEmpty()) {
            QVERIFY(translator.load(qm));
            QCoreApplication::installTranslator(&translator);
        }
        auto file = qEnvironmentVariable("LABELQT_REVIEW_PAGE");
        if (file.isEmpty()) {
            file = directory.filePath("p001.png");
            QImage image(860, 1214, QImage::Format_RGB32);
            image.fill(Qt::white);
            QVERIFY(image.save(file));
        }
        auto source = ReviewSource::files({file}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(source);
        ImageReviewSession session(directory.path());
        session.setSource(true, *source);
        session.setSource(false, *source);
        session.navigate(0);
        session.pair()->setImageSizes(source->pages.first().size, source->pages.first().size, {480, 720});
        auto* feedback = session.feedback();
        struct Sample {
            QRect rect;
            int category;
            const char* text;
            bool resolved;
        };
        const Sample samples[] = {{{644, 101, 68, 170}, 2, "上半句和下半句之间的间隔偏大，建议把两列稍微收紧。", false},
                                  {{81, 327, 41, 163}, 1, "核对专有名词「文花帖」，与前一页的写法保持一致。", true},
                                  {{659, 347, 83, 70}, 4, "拟声词「飘」换用手写体，保留原来的白色描边。", false},
                                  {{683, 492, 77, 221}, 2, "末尾的逗号离气泡边缘太近，整段文字向左挪一点。", false},
                                  {{144, 529, 60, 166}, 2, "「谁能想到」这一段和左边的文字字号不一致，请统一。", false},
                                  {{267, 790, 62, 143}, 3, "检查「在哪里」周围的网点，补齐文字边缘的背景线条。", true}};
        for (const auto& sample : samples) {
            feedback->mark();
            const auto r = sample.rect;
            feedback->select({r.x() / 860., r.y() / 1214., r.width() / 860., r.height() / 1214.});
            QVERIFY(feedback->save(sample.category, QString::fromUtf8(sample.text), sample.resolved));
        }
        auto* report = session.report();
        report->reset();
        for (bool whole : {true, false}) {
            report->filter(0, {}, -1, 3, false, false, whole);
            QSignalSpy checked(report, &ReviewReport::ready);
            report->prepare();
            QTRY_COMPARE(checked.size(), 1);
            const auto content = report->take(false);
            QVERIFY(content && content->count == 6 && content->annotated() == whole);
            QCOMPARE(report->preferAnnotated(), whole);
            const auto base = directory.filePath(whole ? "annotated" : "details");
            QVERIFY(Service::save(base + ".pdf", *content, Service::Format::Pdf, false, {}));
            QVERIFY(Service::save(base + ".html", *content, Service::Format::Html, false, {}));
            if (!dir.isEmpty())
                for (const auto* ext : {".pdf", ".html"})
                    QFile::copy(base + ext, QDir(dir).filePath(QFileInfo(base).fileName() + ext));
            QFile html(base + ".html");
            QVERIFY(html.open(QIODevice::ReadOnly));
            auto data = html.readAll();
            QCOMPARE(data.count("data:image/jpeg;base64,"), whole ? 1 : 6);
            QCOMPARE(data.count("<article "), 6);
            QCOMPARE(data.count("id='mark"), whole ? 6 : 0);
            QVERIFY(data.contains("p001.png"));
            const auto extractor = QStandardPaths::findExecutable("pdftotext");
            if (!extractor.isEmpty()) {
                QProcess read;
                read.start(extractor, {base + ".pdf", "-"});
                QVERIFY(read.waitForFinished());
                const auto text = read.readAllStandardOutput();
                QCOMPARE(text.count('\f'), 1);
                for (int i = 1; i <= 6; ++i)
                    QVERIFY(text.contains("#" + QByteArray::number(i)));
            }
        }
    }

    void confirmReportOverwrite()
    {
        using namespace labelqt::services;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(100, 160, QImage::Format_RGB32);
        image.fill(Qt::white);
        const auto path = directory.filePath("one.png");
        QVERIFY(image.save(path));
        auto source = ReviewSource::files({path}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(source);
        ImageReviewSession session(directory.path());
        session.setSource(true, *source);
        session.setSource(false, *source);
        session.pair()->setImageSizes(image.size(), image.size(), {320, 480});
        session.feedback()->mark();
        session.feedback()->select({.25, .25, .3, .2});
        QVERIFY(session.feedback()->save(0, "Test", false));
        ReviewIssuePanel panel(session, nullptr);
        panel.show();
        auto* open = panel.findChild<QPushButton*>("openReviewReport");
        QVERIFY(open && open->isVisible());
        const auto base = directory.filePath("existing");
        QFile destination(base + ".pdf");
        QVERIFY(destination.open(QIODevice::WriteOnly));
        QCOMPARE(destination.write("old"), 3);
        destination.close();
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        for (auto answer : {QMessageBox::Cancel, QMessageBox::Yes}) {
            QTimer responder;
            QElapsedTimer elapsed;
            elapsed.start();
            bool submitted = false;
            int confirmations = 0;
            QSignalSpy saved(session.report(), &ReviewReport::saved);
            connect(&responder, &QTimer::timeout, &panel, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                if (elapsed.hasExpired(5000)) {
                    dialog->reject();
                    return;
                }
                if (auto* picker = qobject_cast<QFileDialog*>(dialog)) {
                    if (auto* name = picker->findChild<QLineEdit*>("fileNameEdit")) {
                        name->setText(base); // Extension added after the picker closes.
                        dialog->accept();
                    }
                }
                else if (auto* box = qobject_cast<QMessageBox*>(dialog)) {
                    if (box->informativeText() == QDir::toNativeSeparators(destination.fileName()) &&
                        box->defaultButton() == box->button(QMessageBox::Cancel))
                        ++confirmations;
                    if (auto* button = box->button(answer))
                        button->click();
                    else
                        box->reject();
                }
                else if (!submitted) {
                    if (auto* submit = dialog->findChild<QPushButton*>("exportReviewReport")) {
                        submitted = true;
                        submit->click();
                    }
                }
                else if (confirmations && answer == QMessageBox::Cancel)
                    dialog->reject();
            });
            responder.start(10);
            open->click();
            responder.stop();
            QCOMPARE(confirmations, 1);
            QCOMPARE(saved.count(), answer == QMessageBox::Yes ? 1 : 0);
            QVERIFY(destination.open(QIODevice::ReadOnly));
            QCOMPARE(destination.read(4), answer == QMessageBox::Yes ? QByteArray("%PDF") : QByteArray("old"));
            destination.close();
            QVERIFY(!QFileInfo::exists(base));
        }
    }

    void reportPageFlow()
    {
        using namespace labelqt::services;
        using Service = ImageReviewReportService;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(480, 720, QImage::Format_RGB32);
        image.fill(Qt::white);
        const auto path = directory.filePath("sample.png");
        QVERIFY(image.save(path));
        auto source = ReviewSource::files({path}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(source);
        ReviewReportContent content;
        content.title = "Image review";
        content.summary = "4 pages, 6 issues";
        content.filters = "All issues";
        for (int n : {6, 8, 29, 32}) {
            ReviewReportPage page;
            page.row = n - 1;
            page.b = source->pages.first();
            page.b.name = QString("image-%1.png").arg(n);
            for (int i = 0; i < (n == 29 ? 3 : 1); ++i) {
                ReviewReportEntry entry;
                entry.name = page.b.name;
                entry.category = "Layout";
                entry.status = "Open";
                entry.issue.number = ++content.count;
                entry.issue.image = page.row;
                entry.issue.region = {.12 + i * .2, .3, .1, .14};
                if (n >= 29)
                    entry.issue.note = QString("Note %1").arg(content.count);
                page.entries.append(entry);
            }
            content.pages.append(page);
        }
        QVERIFY(Service::check(content, {}));
        const auto extractor = QStandardPaths::findExecutable("pdftotext");
        for (bool whole : {false, true}) {
            content.layout = whole ? ReviewReportLayout::Annotated : ReviewReportLayout::Details;
            const auto file = directory.filePath(whole ? "whole.pdf" : "flow.pdf");
            QVERIFY(Service::save(file, content, Service::Format::Pdf, false, {}));
            const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
            if (!dir.isEmpty())
                QFile::copy(file, QDir(dir).filePath(QFileInfo(file).fileName()));
            if (extractor.isEmpty())
                continue;
            QProcess read;
            read.start(extractor, {file, "-"});
            QVERIFY(read.waitForFinished());
            const auto sheets = read.readAllStandardOutput().split('\f');
            QCOMPARE(sheets.size() - 1, whole ? 4 : 2);
            for (int i = 0; i < content.pages.size(); ++i) {
                const auto& group = content.pages.at(i);
                const auto& sheet = sheets.at(whole ? i : i / 2);
                QVERIFY(sheet.contains(group.b.name.toUtf8()));
                for (const auto& entry : group.entries)
                    QVERIFY(sheet.contains("#" + QByteArray::number(entry.issue.number)));
            }
        }
    }

    void feedbackRendering()
    {
        using namespace labelqt::services;
        QTemporaryDir directory;
        const auto path = directory.filePath("test.png");
        QImage image(320, 480, QImage::Format_RGB32);
        image.fill(Qt::white);
        image.setText("Description", "private");
        QVERIFY(image.save(path));
        const auto images = ReviewSource::files({path}, std::make_shared<std::atomic_bool>(false));
        QVERIFY(images);
        ImageReviewSession session(directory.path());
        session.setSource(true, *images);
        session.setSource(false, *images);
        session.pair()->setImageSizes(image.size(), image.size(), {320, 480});
        auto* f = session.feedback();
        f->mark();
        f->select({0.2, 0.3, 0.2, 0.4});
        QVERIFY(f->render(0, "Hello", false, true));
        QTRY_VERIFY(!f->busy());
        const auto result = QImage::fromData(f->png());
        QCOMPARE(result.width(), 1300);
        QVERIFY(!result.textKeys().contains("Description"));
        QVERIFY(!session.canUndo());
        QVERIFY(f->render(0, "Changed", false, false));
        f->cancel();
        QTRY_VERIFY(!f->busy());
        QVERIFY(f->png().isEmpty());
        image.fill(Qt::blue);
        QVERIFY(image.save(path));
        f->mark();
        f->select({0.1, 0.2, 0, 0});
        QVERIFY(f->render(0, {}, false, false));
        QTRY_VERIFY(!f->busy());
        QVERIFY(!session.error().isEmpty());
        QVERIFY(f->png().isEmpty());
    }

    void reopenLastComparison()
    {
        QTemporaryDir directory;
        QStringList paths;
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (const auto* name : {"1.png", "2.png"}) {
            paths.append(directory.filePath(name));
            QVERIFY(page.save(paths.last()));
        }
        QPointF center;
        qreal scale{};
        {
            ImageReviewWindow window({}, nullptr, directory.path());
            window.begin({}, -1);
            window.show();
            window.openImages(true, paths);
            window.openImages(false, paths);
            auto* next = window.findChild<QToolButton*>("reviewNextPage");
            auto* split = window.findChild<QToolButton*>("reviewSplit");
            auto* swap = window.findChild<QToolButton*>("reviewSwitch");
            auto* linked = window.findChild<QToolButton*>("reviewLink");
            auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
            QVERIFY(next && split && swap && linked && a);
            QTRY_VERIFY(linked->isEnabled() && next->isEnabled());
            next->click();
            QTRY_VERIFY(linked->isEnabled());
            split->click();
            swap->click();
            QTRY_VERIFY(a->isVisible());
            QCoreApplication::processEvents();
            const auto anchor = a->viewport()->rect().center() + QPoint(-60, 120);
            QWheelEvent wheel(anchor, a->viewport()->mapToGlobal(anchor), {}, {0, 360}, Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QApplication::sendEvent(a->viewport(), &wheel);
            center = a->normalizedViewCenter();
            scale = a->transform().m11();
            QVERIFY(window.close());
        }
        ImageReviewWindow window({}, nullptr, directory.path());
        window.begin({}, -1);
        window.show();
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        QVERIFY(list && a && b);
        QTRY_COMPARE(list->currentIndex().row(), 1);
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTRY_COMPARE(a->transform().m11(), scale);
        QTRY_VERIFY(QLineF(a->normalizedViewCenter(), center).length() < 0.005);
    }

    void sidebarAndTheme()
    {
        QTemporaryDir directory;
        const auto previous = qApp->palette();
        const auto restore = qScopeGuard([&] { qApp->setPalette(previous); });
        qApp->setPalette(QPalette(QColor("#282c34")));
        ImageReviewWindow window({});
        window.resize(980, 660);
        window.show();
        QStringList names;
        QImage page(400, 600, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (int i = 0; i < 10; ++i) {
            names.append(directory.filePath(QStringLiteral("%1.png").arg(i + 1, 3, 10, QLatin1Char('0'))));
            QVERIFY(page.save(names.last()));
        }
        window.openImages(true, names);
        names.removeAt(3);
        window.openImages(false, names);
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* next = window.findChild<QToolButton*>("reviewNextPage");
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(list && next && correct);
        QTRY_VERIFY(correct->isEnabled());
        QCOMPARE(list->model()->rowCount(), 10);
        list->setCurrentIndex(list->model()->index(2, 0));
        next->click();
        QCOMPARE(list->currentIndex().row(), 3);
        QVERIFY(!list->currentIndex().data(labelqt::services::ReviewPageList::Paired).toBool());
        next->click();
        QCOMPARE(list->currentIndex().row(), 4);
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QVERIFY(QDir().mkpath(dir));
            QTest::qWait(150);
            QVERIFY(window.grab().save(QDir(dir).filePath("review-dark.png")));
        }
    }

#ifdef LABELQT_DESKTOP_ARCHIVES
    void reportFromLocalArchives()
    {
        using namespace labelqt::services;
        const auto a = qEnvironmentVariable("LABELQT_REVIEW_ORIGINAL_ARCHIVE");
        const auto b = qEnvironmentVariable("LABELQT_REVIEW_RESULT_ARCHIVE");
        if (a.isEmpty() || b.isEmpty())
            QSKIP("Optional local pair of review archives");
        const auto stop = std::make_shared<std::atomic_bool>(false);
        const auto original = ReviewArchive::open(a, stop, true), result = ReviewArchive::open(b, stop, false);
        QVERIFY(original && result);
        QTemporaryDir directory;
        ImageReviewSession session(directory.path());
        session.setSource(true, *original);
        session.setSource(false, *result);
        session.navigate(0);
        if (!session.hasResult()) {
            session.pairing()->begin();
            const auto count = session.pairing()->range(0, 0)["count"].toInt();
            QVERIFY(session.pairing()->pair(0, 0, count, false));
            if (session.pairing()->dirty())
                QVERIFY(session.pairing()->apply(0));
        }
        auto* feedback = session.feedback();
        for (int i = 0; i < session.pageCount() && feedback->issues().size() < 3; ++i) {
            session.navigate(i);
            if (!session.hasOriginal() || !session.hasResult())
                continue;
            session.pair()->setImageSizes(session.page(true)->size, session.page(false)->size, {480, 720});
            feedback->mark();
            feedback->select({.36, .42, .18, .12});
            QVERIFY(feedback->save(0, QStringLiteral("图校测试"), false));
        }
        QVERIFY(!feedback->issues().isEmpty());
        auto* report = session.report();
        report->reset();
        report->filter(0, {}, -1, 3, true, true, false);
        QSignalSpy checked(report, &ReviewReport::ready);
        report->prepare();
        QTRY_COMPARE_WITH_TIMEOUT(checked.size(), 1, 30000);
        const auto content = report->take(true);
        QVERIFY(content && content->pages.first().entries.first().result);
        using Service = ImageReviewReportService;
        const auto pdf = directory.filePath("sample.pdf");
        QVERIFY(Service::save(pdf, *content, Service::Format::Pdf, true, [] { return false; }));
        QVERIFY(Service::save(directory.filePath("sample.html"), *content, Service::Format::Html, true,
                              [] { return false; }));
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty())
            QFile::copy(pdf, QDir(dir).filePath("sample.pdf"));
    }

    void archiveSourcesAndLabelSelection()
    {
        using namespace labelqt::services;
        QTemporaryDir directory;
        const auto root = directory.path();
        const auto archive = directory.filePath("book.cbz");
        QImage image(80, 120, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(directory.filePath("p.png")));
        const QByteArray text(
            "1,0\n-\ng\n-\n>>>>>>>>[p.png]<<<<<<<<\n----------------[1]----------------[0.4,0.5,1]\n");
        transfer::writeFile(directory.filePath("original.txt"), text + "first");
        transfer::writeFile(directory.filePath("revision.txt"), text + "second");
        transfer::writeZip(root, {"p.png", "original.txt", "revision.txt"}, archive, {});
        const auto stop = std::make_shared<std::atomic_bool>(false);
        auto source = ReviewArchive::open(archive, stop, true);
        QVERIFY2(source, qPrintable(source ? QString{} : source.error()));
        QCOMPARE(source->layers.size(), 2);
        auto folder = ReviewSource::directory(root, stop);
        QVERIFY(folder);
        QCOMPARE(folder->names(), source->names());
        QCOMPARE(folder->pages.first().digest, source->pages.first().digest);
        const auto extracted = source->pages.first().path;
        QVERIFY(QFileInfo::exists(extracted));
        QVERIFY(!QFileInfo::exists(QFileInfo(extracted).absolutePath() + "/original.txt"));
        auto lease = source->pages.first().storage;
        source->pages.clear();
        QVERIFY(QFileInfo::exists(extracted));
        lease.reset();
        QVERIFY(!QFileInfo::exists(extracted));
        stop->store(true);
        QVERIFY(!ReviewArchive::open(archive, stop, true));

        ImageReviewWindow window({});
        window.show();
        window.openArchive(true, archive);
        window.openArchive(false, archive);
        auto* selector = window.findChild<QComboBox*>("reviewLabelSource");
        auto* labels = window.findChild<QCheckBox*>("reviewShowLabels");
        auto* next = window.findChild<QToolButton*>("reviewNextLabel");
        auto* pages = window.findChild<QListView*>("reviewPages");
        QVERIFY(selector && labels && next && pages);
        QTRY_VERIFY(selector->isVisible());
        QCOMPARE(selector->count(), 2);
        QCOMPARE(selector->currentIndex(), -1);
        QVERIFY(!labels->isVisible());
        selector->activated(1);
        QTRY_VERIFY(labels->isChecked() && next->isEnabled());
        QCOMPARE(selector->currentText(), "revision.txt");
        QTRY_COMPARE(pages->model()->rowCount(), 1);
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(correct);
        window.openArchive(true, directory.filePath("original.txt"));
        QTRY_VERIFY(correct->isEnabled());
        QCOMPARE(selector->currentText(), "revision.txt");
        QVERIFY(labels->isChecked());
        QVERIFY(QFileInfo::exists(archive));
    }
#endif

    void continuousZoomAndIndependentViews()
    {
        ImageReviewPair pair;
        auto* a = pair.original();
        auto* b = pair.result();
        const QSizeF pane{400, 600};
        pair.setImageSizes({1600, 4800}, {2400, 7200}, pane);
        QVERIFY(pair.linked());
        QCOMPARE(a->center(), QPointF(0.5, 0.25));
        const QPointF offset{30, 60};
        const QPointF anchor{0.575, 0.30};
        for (int i = 0; i < 500; ++i) {
            a->zoomAt(anchor, offset, 2.0, {400, 1200});
            QCOMPARE(b->center(), QPointF(0.5375, 0.275));
            b->zoomAt(anchor, offset, 1.0, {800, 2400});
        }
        QCOMPARE(a->center(), QPointF(0.5, 0.25));
        pair.setImageSizes({1600, 4800}, {2400, 2400}, pane);
        QVERIFY(!pair.linked());
        b->moveTo({0.8, 0.4}, 4);
        QCOMPARE(a->zoom(), 1.0);
        pair.setLinked(true);
        QCOMPARE(a->center(), b->center());
        pair.setImageSizes({1600, 4800}, {}, pane);
        QVERIFY(!pair.ready() && !pair.linked());
        pair.setLinked(true);
        QVERIFY(!pair.linked());
    }

    void filteredReadOnlyProjection()
    {
        ImageReviewPair pair;
        const Label first("text", "a", {0.1, 0.2}), second("other", "b", {0.7, 0.9});
        Label removed("removed", "b", {0.7, 0.9});
        removed.setDeleted(true);
        pair.setLabels({first, removed, second}, {"a", "b"});
        pair.setImageSizes({300, 400}, {600, 800}, {300, 500});
        pair.result()->moveTo({0.2, 0.3}, 3);
        QCOMPARE(pair.count(), 0);
        pair.setShowLabels(true);
        QCOMPARE(pair.count(), 2);
        pair.setFilter({"b"});
        QCOMPARE(pair.count(), 1);
        pair.select(second.id().toString());
        QCOMPARE(pair.sourceIndex(), 2);
        QCOMPARE(pair.selectedText(), second.text());
        QCOMPARE(pair.original()->center(), QPointF(0.2, 0.3));
        pair.locate(0);
        QCOMPARE(pair.result()->center(), second.position());
        QCOMPARE(pair.result()->zoom(), 3.0);
        pair.locate(0, {300, 500});
        QCOMPARE(pair.original()->center(), QPointF(0.7, 1.0 - 250.0 / 1200.0));
        QCOMPARE(pair.result()->center(), pair.original()->center());
        pair.fitWidth({300, 300});
        pair.locate(0, {300, 300});
        QCOMPARE(pair.original()->center(), QPointF(0.5, 0.625));
        QCOMPARE(pair.result()->zoom(), 1.0);
        pair.setShowLabels(false);
        QCOMPARE(pair.row(), -1);
        QVERIFY(pair.selectedKey().isEmpty());
        pair.setShowLabels(true);
        QCOMPARE(pair.count(), 1);
        pair.setLabels({}, {});
        QCOMPARE(pair.count(), 0);
        QVERIFY(!pair.showLabels());
    }

    void keyboardPanAndReviewActions()
    {
        QTemporaryDir directory;
        QStringList paths;
        QImage page(400, 900, QImage::Format_RGB32);
        page.fill(Qt::white);
        for (const auto* name : {"1.png", "2.png"}) {
            paths.append(directory.filePath(name));
            QVERIFY(page.save(paths.last()));
        }
        ImageReviewWindow window({}, nullptr, directory.path());
        window.show();
        window.openImages(true, paths);
        window.openImages(false, paths);
        auto* a = window.findChild<ReviewCanvas*>("reviewOriginal");
        auto* b = window.findChild<ReviewCanvas*>("reviewResult");
        auto* linked = window.findChild<QToolButton*>("reviewLink");
        auto* mark = window.findChild<QToolButton*>("reviewMark");
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* note = window.findChild<QPlainTextEdit*>("reviewNote");
        QVERIFY(a && b && linked && mark && list && note);
        QTRY_VERIFY(linked->isChecked() && mark->isEnabled());
        a->setFocus();
        QTRY_VERIFY(a->hasFocus());
        const auto start = a->normalizedViewCenter();
        QTest::keyClick(a, Qt::Key_Down);
        QVERIFY(a->normalizedViewCenter().y() > start.y());
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        b->setFocus();
        QTest::keyClick(b, Qt::Key_Right);
        QVERIFY(b->normalizedViewCenter().x() > start.x());
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        linked->click();
        const auto frozen = b->normalizedViewCenter();
        a->setFocus();
        QTest::keyClick(a, Qt::Key_Up);
        QVERIFY(a->normalizedViewCenter().y() < frozen.y());
        QCOMPARE(b->normalizedViewCenter(), frozen);
        QTest::keyClick(a, Qt::Key_M);
        QVERIFY(mark->isChecked());
        QTest::mouseClick(b->viewport(), Qt::LeftButton, Qt::NoModifier, b->viewport()->rect().center());
        QTRY_VERIFY(note->hasFocus());
        auto* category = window.findChild<QComboBox*>("reviewCategory");
        QVERIFY(category && category->isEnabled());
        const int initial = category->currentIndex();
        QTest::keyClick(note, Qt::Key_A, Qt::AltModifier);
        QTest::keyClick(note, Qt::Key_Return);
        QCOMPARE(note->toPlainText(), QStringLiteral("♡"));
        note->undo();
        QVERIFY(note->hasFocus());
        QTest::keyClicks(note, "m");
        for (int i = 1; i <= category->count(); ++i) {
            QTest::keyClick(note, Qt::Key_Tab);
            QCOMPARE(category->currentIndex(), (initial + i) % category->count());
            QVERIFY(note->hasFocus());
        }
        QTest::keyClick(note, Qt::Key_PageDown);
        QCOMPARE(note->toPlainText(), "m");
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(note, Qt::Key_Return);
        QTest::keyClicks(note, "next");
        QCOMPARE(note->toPlainText(), "m\nnext");
        QTest::keyClick(note, Qt::Key_Tab);
        QTest::keyClick(note, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!note->isVisible());
        auto* issues = window.findChild<QListWidget*>("reviewIssueList");
        QVERIFY(issues && issues->count() == 1);
        QTest::mouseClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier,
                          issues->visualItemRect(issues->item(0)).center());
        QTRY_VERIFY(note->hasFocus());
        QCOMPARE(note->toPlainText(), "m\nnext");
        QCOMPARE(category->currentIndex(), (initial + 1) % category->count());
        QTest::keyClick(note, Qt::Key_Enter, Qt::ControlModifier | Qt::KeypadModifier);
        QTRY_VERIFY(!note->isVisible());
        QCOMPARE(issues->count(), 1);
        QTest::mouseClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier,
                          issues->visualItemRect(issues->item(0)).center());
        QTRY_VERIFY(note->hasFocus());
        QTest::keyClick(note, Qt::Key_Escape);
        QTRY_VERIFY(!note->isVisible());
        b->setFocus();
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 1);
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 1);
        QTRY_VERIFY(mark->isEnabled());
        auto values = labelqt::core::AppPreferences{}.values();
        values.imageReviewSaveIssueShortcut = QKeySequence("Ctrl+S");
        values.imageReviewNextCategoryShortcut = QKeySequence("F6");
        values.imageReviewMarkShortcut = QKeySequence("Ctrl+J");
        values.imageReviewNextPageShortcut = QKeySequence("N");
        values.imageReviewPreviousPageShortcut = QKeySequence("P");
        window.applyPreferences(labelqt::core::AppPreferences::fromValues(values));
        QTest::keyClick(b, Qt::Key_M);
        QVERIFY(!mark->isChecked());
        QTest::keyClick(b, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(mark->isChecked());
        QTest::keyClick(b, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(!mark->isChecked());
        QTest::keyClick(b, Qt::Key_PageUp);
        QCOMPARE(list->currentIndex().row(), 1);
        QTest::keyClick(b, Qt::Key_P);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_PageDown);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(b, Qt::Key_N);
        QCOMPARE(list->currentIndex().row(), 1);
        QTRY_VERIFY(mark->isEnabled());
        QTest::keyClick(b, Qt::Key_J, Qt::ControlModifier);
        QTest::mouseClick(b->viewport(), Qt::LeftButton, Qt::NoModifier, b->viewport()->rect().center());
        QTRY_VERIFY(note->hasFocus());
        const int previous = category->currentIndex();
        QTest::keyClick(note, Qt::Key_F6);
        QCOMPARE(category->currentIndex(), (previous + 1) % category->count());
        QTest::keyClick(note, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(note->isVisible());
        QTest::keyClick(note, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!note->isVisible());
        QCOMPARE(issues->count(), 2);
    }

    void deactivationCancelsIssueRegion()
    {
        QTemporaryDir directory;
        auto path = directory.filePath("one.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow w({}, nullptr, directory.path());
        w.show();
        w.openImages(true, {path});
        w.openImages(false, {path});
        auto* c = w.findChild<ReviewCanvas*>("reviewResult");
        auto* mark = w.findChild<QToolButton*>("reviewMark");
        QVERIFY(c && mark);
        QTRY_VERIFY(mark->isEnabled());
        mark->click();
        QSignalSpy sel(c, &ReviewCanvas::selected);
        auto* v = c->viewport();
        auto p = v->rect().center();
        QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, p);
        QTest::mouseMove(v, p + QPoint(18, 18));
        QEvent event(QEvent::WindowDeactivate);
        QApplication::sendEvent(&w, &event);
        QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, p + QPoint(118, 118));
        QCOMPARE(sel.size(), 0);
        QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, p);
        QCOMPARE(sel.size(), 1);
    }
    void dragWhileComparing_data()
    {
        QTest::addColumn<Qt::MouseButton>("button");
        QTest::addColumn<bool>("redirect");
        QTest::newRow("left-redirect") << Qt::LeftButton << true;
        QTest::newRow("middle-redirect") << Qt::MiddleButton << true;
        QTest::newRow("left-grab") << Qt::LeftButton << false;
        QTest::newRow("middle-grab") << Qt::MiddleButton << false;
    }

    void dragWhileComparing()
    {
        QFETCH(Qt::MouseButton, button);
        QFETCH(bool, redirect);
        QTemporaryDir directory;
        const auto path = directory.filePath("page.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow window({}, nullptr, directory.path());
        window.show();
        window.openImages(true, {path});
        window.openImages(false, {path});
        auto* a = window.findChild<ReviewCanvas*>("reviewOriginal");
        auto* b = window.findChild<ReviewCanvas*>("reviewResult");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* link = window.findChild<QToolButton*>("reviewLink");
        QVERIFY(a && b && split && link);
        QTRY_VERIFY(link->isChecked());
        split->click();
        QTRY_VERIFY(b->isVisible() && !a->isVisible());
        QCoreApplication::processEvents();
        const auto start = b->viewport()->rect().center();
        const auto anchor = b->mapToScene(start);
        auto pointer = b->viewport()->mapToGlobal(start);
        // Hiding the pressed widget can redirect moves and the release to the other viewport.
        auto send = [&](ReviewCanvas* canvas, QEvent::Type type, Qt::MouseButtons held) {
            auto* target = canvas->viewport();
            QMouseEvent event(type, target->mapFromGlobal(pointer), pointer,
                              type == QEvent::MouseMove ? Qt::NoButton : button, held, Qt::NoModifier);
            QApplication::sendEvent(target, &event);
        };
        send(b, QEvent::MouseButtonPress, button);
        for (int step = 0; step < 8; ++step) {
            auto* visible = step % 2 ? a : b;
            QVERIFY(visible->isVisible());
            pointer += QPoint(-13, -9);
            send(redirect ? visible : b, QEvent::MouseMove, button);
            const auto mapped = visible->viewport()->mapToGlobal(visible->mapFromScene(anchor));
            QVERIFY2((mapped - pointer).manhattanLength() <= 2, "The grabbed image point left the cursor");
            if (step == 7)
                break;
            if (visible == b)
                QTest::keyPress(&window, Qt::Key_Space);
            else
                QTest::keyRelease(&window, Qt::Key_Space);
            QCoreApplication::processEvents();
        }
        send(redirect ? a : b, QEvent::MouseButtonRelease, Qt::NoButton);
        QTest::keyRelease(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        const auto end = b->normalizedViewCenter();
        pointer += QPoint(100, 50);
        send(b, QEvent::MouseMove, Qt::NoButton);
        QCOMPARE(b->normalizedViewCenter(), end);

        // Independent views keep their own centres, even under the original mouse grab.
        link->click();
        send(b, QEvent::MouseButtonPress, button);
        QTest::keyPress(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        const auto previous = a->normalizedViewCenter();
        pointer += QPoint(30, 20);
        send(redirect ? a : b, QEvent::MouseMove, button);
        QVERIFY(a->normalizedViewCenter() != previous);
        QTest::keyRelease(&window, Qt::Key_Space);
        QCoreApplication::processEvents();
        send(b, QEvent::MouseButtonRelease, Qt::NoButton);
        QCOMPARE(b->normalizedViewCenter(), end);
    }

    void singlePaneComparison()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("page.png");
        QImage page(400, 800, QImage::Format_RGB32);
        page.fill(Qt::white);
        QVERIFY(page.save(path));
        ImageReviewWindow window({});
        window.show();
        window.openImages(true, {path});
        window.openImages(false, {path});
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* hold = window.findChild<QToolButton*>("reviewHold");
        auto* swap = window.findChild<QToolButton*>("reviewSwitch");
        QVERIFY(a && b && split && hold && swap);
        QTRY_VERIFY(split->isEnabled() && hold->isEnabled());
        QTest::mouseClick(split, Qt::LeftButton);
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        b->setFocus();
        QTRY_VERIFY(b->hasFocus());
        QTest::keyPress(b, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(QApplication::focusWidget(), Qt::Key_Space);
        QVERIFY(!a->isVisible() && b->isVisible());

        // Opening a menu can redirect key release away from the review window.
        swap->setFocus();
        QTRY_VERIFY(swap->hasFocus());
        QTest::keyPress(swap, Qt::Key_Space);
        QVERIFY(a->isVisible());
        QMenu menu(&window);
        menu.addAction("item");
        // On small offscreen displays the toolbar can extend past the screen.
        // A zero-height menu can report visible without ever taking popup focus.
        menu.popup(window.screen()->availableGeometry().center());
        QTRY_COMPARE(QApplication::activePopupWidget(), &menu);
        QTest::keyRelease(&menu, Qt::Key_Space);
        menu.hide();
        QVERIFY(!a->isVisible() && b->isVisible());

        const auto defaultText = hold->text();
        QTest::mouseClick(swap, Qt::LeftButton);
        QVERIFY(a->isVisible() && !b->isVisible());
        QVERIFY(hold->text() != defaultText);
        QTest::mousePress(hold, Qt::LeftButton);
        QVERIFY(!a->isVisible() && b->isVisible());
        QTest::keyPress(&window, Qt::Key_Space);
        QTest::mouseRelease(hold, Qt::LeftButton);
        QVERIFY(!a->isVisible() && b->isVisible());
        QKeyEvent repeat(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier, {}, true);
        QApplication::sendEvent(&window, &repeat);
        QVERIFY(!a->isVisible() && b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());

        auto bindings = labelqt::core::AppPreferences{}.values();
        bindings.imageReviewHoldShortcut = QKeySequence("Ctrl+J");
        window.applyPreferences(labelqt::core::AppPreferences::fromValues(bindings));
        QTest::keyPress(&window, Qt::Key_Space);
        QVERIFY(a->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Control);
        QTest::keyRelease(&window, Qt::Key_J);
        QVERIFY(a->isVisible());
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        QVERIFY(b->isVisible());
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(&window, &deactivate);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_J, Qt::ControlModifier);
        split->click();
        QVERIFY(a->isVisible() && b->isVisible() && !swap->isVisible());
        QTest::keyPress(&window, Qt::Key_J, Qt::ControlModifier);
        split->click();
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_J, Qt::ControlModifier);
        bindings.imageReviewHoldShortcut = {};
        window.applyPreferences(labelqt::core::AppPreferences::fromValues(bindings));
        QTest::keyPress(&window, Qt::Key_Space);
        QVERIFY(a->isVisible() && !b->isVisible());
        QTest::keyRelease(&window, Qt::Key_Space);
    }

    void desktopCanvasAndSourceReplacement()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        labelqt::core::ImageEntry page;
        page.path = directory.filePath("original.png");
        page.labels.append(Label("translation", "a", {0.4, 0.3}));
        const auto result = directory.filePath("result.png");
        QImage grid(600, 900, QImage::Format_RGB32);
        grid.fill(Qt::white);
        QPainter painter(&grid);
        painter.drawRect(20, 20, 560, 860);
        painter.drawLine(0, 450, 600, 450);
        painter.end();
        QVERIFY(grid.save(page.path));
        QVERIFY(grid.scaled(1200, 1800).save(result));
        ImageReviewWindow window({});
        labelqt::core::Project project;
        project.images().append(page);
        project.setGroups({"a", "b"});
        window.setProject(project, 0);
        window.show();
        window.openImages(false, {page.path});
        window.openImages(false, {result});
        auto* a = window.findChild<ImageCanvas*>("reviewOriginal");
        auto* b = window.findChild<ImageCanvas*>("reviewResult");
        auto* toggle = window.findChild<QCheckBox*>("reviewShowLabels");
        auto* next = window.findChild<QToolButton*>("reviewNextLabel");
        auto* filter = window.findChild<GroupFilterComboBox*>();
        QVERIFY(a && b && toggle && next && filter);
        QVERIFY(a->isReadOnly() && b->isReadOnly());
        const auto pixmap = [](ImageCanvas* canvas) {
            for (auto* item : canvas->scene()->items())
                if (auto* image = qgraphicsitem_cast<QGraphicsPixmapItem*>(item))
                    return image->pixmap();
            return QPixmap{};
        };
        QTRY_COMPARE(pixmap(a).width(), 600);
        QTRY_COMPARE(pixmap(b).width(), 1200);
        auto* correct = window.findChild<QPushButton*>("reviewCorrect");
        QVERIFY(correct && correct->isEnabled());
        bool opened = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (auto* table = dialog->findChild<QTableView*>("pairingTable"))
                opened = table->model()->rowCount() > 0;
            dialog->reject();
        });
        correct->click();
        QVERIFY(opened);
        auto* list = window.findChild<QListView*>("reviewPages");
        auto* collapse = window.findChild<QToolButton*>("reviewTogglePages");
        auto* split = window.findChild<QToolButton*>("reviewSplit");
        auto* hold = window.findChild<QToolButton*>("reviewHold");
        auto* open = window.findChild<QToolButton*>("reviewChooseOriginal");
        QVERIFY(list && collapse && split && hold && open && open->menu());
        if (QImageReader::supportedImageFormats().contains("svg"))
            QVERIFY(!split->icon().isNull());
        QCOMPARE(list->currentIndex().row(), 0);
        const auto key = pixmap(a).cacheKey();
        const int half = b->width();
        collapse->click();
        QTRY_VERIFY(!list->isVisible() && b->width() > half);
        split->click();
        QTRY_VERIFY(!a->isVisible() && b->isVisible() && hold->isVisible());
        QTest::mousePress(hold, Qt::LeftButton);
        QTRY_VERIFY(a->isVisible() && !b->isVisible());
        QTest::mouseRelease(hold, Qt::LeftButton);
        QTRY_VERIFY(!a->isVisible() && b->isVisible());
        split->click();
        collapse->click();
        QTRY_VERIFY(list->isVisible() && a->isVisible() && b->isVisible() && !hold->isVisible());
        QTRY_COMPARE(b->width(), half);
        QCOMPARE(pixmap(a).cacheKey(), key);
        const auto size = a->scene()->items().size();
        const auto center = a->normalizedViewCenter();
        toggle->click();
        QTRY_VERIFY(a->scene()->items().size() > size);
        QCOMPARE(b->scene()->items().size(), size);
        QCOMPARE(a->normalizedViewCenter(), center);
        QCOMPARE(pixmap(a).cacheKey(), key);
        filter->setSelectedGroups({"b"});
        QCOMPARE(a->scene()->items().size(), size);
        QVERIFY(!next->isEnabled());
        filter->setSelectedGroups({"a"});
        QVERIFY(next->isEnabled());
        next->click();
        const auto pane = a->viewport()->size();
        const QPointF target(0.5, std::clamp(pane.height() / (3.0 * pane.width()), 0.3, 0.5));
        QVERIFY(QLineF(a->normalizedViewCenter(), target).length() < 0.005);
        QVERIFY(QLineF(b->normalizedViewCenter(), target).length() < 0.005);
        const auto dir = qEnvironmentVariable("LABELQT_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QVERIFY(QDir().mkpath(dir));
            QVERIFY(window.grab().save(QDir(dir).filePath("review-desktop.png")));
        }
        const auto middle = a->viewport()->rect().center();
        QSignalSpy edited(a, &ImageCanvas::labelTextEditRequested);
        QSignalSpy removed(a, &ImageCanvas::labelDeleteRequested);
        QTest::mouseDClick(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseClick(a->viewport(), Qt::RightButton, Qt::NoModifier, middle);
        QVERIFY(edited.isEmpty() && removed.isEmpty());
        toggle->click();
        QCOMPARE(a->scene()->items().size(), size);
        QCOMPARE(pixmap(a).cacheKey(), key);
        const auto zoom = b->transform().m11();
        const auto anchor = middle + QPoint(40, -30);
        const auto before = a->mapToScene(anchor);
        QWheelEvent wheel(anchor, a->viewport()->mapToGlobal(anchor), {}, {0, 120}, Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(a->viewport(), &wheel);
        QVERIFY(b->transform().m11() > zoom);
        QVERIFY(QLineF(a->mapToScene(anchor), before).length() < 3);
        const auto oldCenter = a->normalizedViewCenter();
        QTest::mousePress(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseMove(a->viewport(), middle + QPoint(-50, 25));
        QTest::mouseRelease(a->viewport(), Qt::LeftButton, Qt::NoModifier, middle + QPoint(-50, 25));
        QVERIFY(QLineF(oldCenter, a->normalizedViewCenter()).length() > 0.02);
        QVERIFY(QLineF(a->normalizedViewCenter(), b->normalizedViewCenter()).length() < 0.005);
        window.openImages(false, {directory.filePath("missing.png")});
        QTRY_VERIFY(pixmap(b).isNull());
        window.openImages(true, {result});
        QTRY_COMPARE(pixmap(a).width(), 1200);
        QVERIFY(!toggle->isVisible());
        QCOMPARE(a->scene()->items().size(), size);
    }
};

QTEST_MAIN(ImageReviewTests)
#include "ImageReviewTests.moc"
