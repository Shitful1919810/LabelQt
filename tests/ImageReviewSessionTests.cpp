#include "core/LabelPlusDocument.h"
#include "services/imagereview/ImageReviewSession.h"
#include "services/imagereview/ReviewRevision.h"
#include "services/transfer/TransferSupport.h"
#include <QAbstractItemModelTester>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

using namespace labelqt;

class ImageReviewSessionTests final : public QObject {
    Q_OBJECT
    static services::ReviewSource source(const QStringList& names)
    {
        services::ReviewSource result;
        for (const auto& name : names)
            result.pages.append({name, "/private/" + name, QByteArray(32, 'x'), QSize(120, 160), {}});
        return result;
    }
private slots:
    void comparisonOnlyPersistsThePinnedSideBetweenPages()
    {
        services::ImageReviewSession session({});
        auto* pair = session.pair();
        pair->setPeeking(true);
        QVERIFY(!pair->originalOnTop());
        session.setSource(true, source({"01.jpg", "02.jpg"}));
        session.setSource(false, source({"01.jpg", "02.jpg"}));
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        pair->setOriginalPinned(true);
        pair->setPeeking(true);
        QVERIFY(!pair->originalOnTop());
        session.navigate(1);
        QVERIFY(pair->originalPinned());
        QVERIFY(pair->originalOnTop());
        session.setSource(false, source({"01.jpg", "02.jpg"}));
        QVERIFY(!pair->originalOnTop());
        pair->setOriginalPinned(true);
        session.clear();
        QVERIFY(!pair->originalPinned());
        QVERIFY(!pair->originalOnTop());
    }

    void lateDecoderPreservesExistingView()
    {
        services::ImageReviewPair pair;
        const QSizeF size{400, 800}, pane{320, 480};
        for (bool original : {true, false}) {
            pair.setImageSizes({}, {}, pane);
            pair.setImageSizes(original ? size : QSizeF{}, original ? QSizeF{} : size, pane);
            auto* first = original ? pair.original() : pair.result();
            first->moveTo({.6, .7}, 2.4);
            pair.setImageSizes(size, size, pane);
            QVERIFY(pair.linked());
            for (auto* view : {pair.original(), pair.result()}) {
                QCOMPARE(view->zoom(), 2.4);
                QCOMPARE(view->center(), QPointF(.6, .7));
            }
        }
    }

    void resumeRestoresOnlyTheSamePageAfterBothPreviewsAreReady()
    {
        using namespace services;
        QTemporaryDir directory;
        ImageReviewSession session(directory.path());
        const auto resolve = [](const ReviewOrigin& origin, bool) -> ImageReviewSession::Loader {
            return [origin](const auto&) -> ReviewSource::Result {
                auto src = source({"00.jpg", "01.jpg", "02.jpg"});
                src.title = origin.key();
                return src;
            };
        };
        QVERIFY(!session.resume("book", resolve));
        const auto setup = [&](bool original) {
            auto src = source({"01.jpg", "02.jpg"});
            src.origin = {ReviewOrigin::Workspace, {original ? "book" : "translation"}};
            session.setSource(original, src);
        };
        setup(true);
        setup(false);
        session.navigate(1);
        auto* pair = session.pair();
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        pair->setLinked(false);
        pair->original()->moveTo({0.2, 0.3}, 2.5);
        pair->result()->moveTo({0.7, 0.8}, 3.0);
        pair->setOriginalPinned(true);
        pair->setPeeking(true);
        session.setSideBySide(false);
        session.checkpoint();

        ImageReviewSession restored(directory.path());
        QVERIFY(!restored.resume("different", resolve));
        QVERIFY(restored.resume({}, resolve));
        QTRY_VERIFY(!restored.loading());
        QCOMPARE(restored.originalTitle(), "book");
        QCOMPARE(restored.resultTitle(), "translation");
        QCOMPARE(restored.index(), 2);
        QVERIFY(!restored.sideBySide());
        pair = restored.pair();
        QVERIFY(pair->originalOnTop());
        pair->setImageSizes({}, {100, 200}, {100, 100});
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        QVERIFY(!pair->linked());
        QCOMPARE(pair->original()->zoom(), 2.5);
        QCOMPARE(pair->original()->center(), QPointF(0.2, 0.3));
        QCOMPARE(pair->result()->zoom(), 3.0);
        QCOMPARE(pair->result()->center(), QPointF(0.7, 0.8));

        QVERIFY(restored.resume("book", resolve));
        QTRY_VERIFY(!restored.loading());
        pair->setImageSizes({}, {100, 200}, {100, 100});
        pair->result()->moveTo({.6, .7}, 2.4);
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        QCOMPARE(pair->result()->zoom(), 2.4);
        QCOMPARE(pair->result()->center(), QPointF(.6, .7));

        QVERIFY(restored.resume("book", resolve));
        QTRY_VERIFY(!restored.loading());
        restored.navigate(0);
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        QCOMPARE(pair->original()->zoom(), 1.0);
        QVERIFY(restored.resume("book", [](const ReviewOrigin&, bool original) -> ImageReviewSession::Loader {
            return [original](const auto&) -> ReviewSource::Result {
                auto src = source({"01.jpg", "02.jpg"});
                if (!original)
                    src.pages.last().digest = "changed";
                return src;
            };
        }));
        QTRY_VERIFY(!restored.loading());
        pair->setImageSizes({100, 200}, {}, {100, 100});
        pair->setImageSizes({100, 200}, {100, 200}, {100, 100});
        QCOMPARE(pair->original()->zoom(), 2.5);
        QCOMPARE(pair->result()->zoom(), 1.0);
        QVERIFY(!pair->linked());

        QVERIFY(restored.resume("book", [&](const ReviewOrigin& origin, bool original) {
            return original ? ImageReviewSession::Loader{} : resolve(origin, false);
        }));
        QTRY_VERIFY(!restored.loading());
        QCOMPARE(restored.resultName(), "02.jpg");
        QVERIFY(!restored.hasOriginal());
        QVERIFY(!restored.error().isEmpty());
        pair->setImageSizes({}, {100, 200}, {100, 100});
        QCOMPARE(pair->result()->zoom(), 3.0);

        QVERIFY(restored.resume("book", resolve));
        restored.setSource(true, source({"manual.jpg"}));
        QCoreApplication::processEvents();
        QCOMPARE(restored.originalName(), "manual.jpg");
        QVERIFY(!restored.hasResult());
        restored.resetSources();
        QVERIFY(!restored.resume({}, resolve));
    }

    void resumeKeepsSingleResultOnItsOriginalAnchor()
    {
        using namespace services;
        QTemporaryDir directory;
        ImageReviewSession s(directory.path());
        auto a = source({"first.jpg", "second.jpg"});
        a.origin = {ReviewOrigin::Workspace, {"book"}};
        auto b = source({"retouched.png"});
        b.origin = {ReviewOrigin::Files, {"retouched.png"}};
        b.singleFile = true;
        s.setSource(true, a);
        s.navigate(1);
        s.setSource(false, b);
        QVERIFY(s.hasBoth() && s.hasResult());
        s.navigate(0);
        s.checkpoint();
        QVERIFY(s.resume({}, [&](const ReviewOrigin&, bool original) {
            return [src = original ? a : b](const auto&) -> ReviewSource::Result { return src; };
        }));
        QTRY_VERIFY(!s.loading());
        QCOMPARE(s.index(), 0);
        QVERIFY(!s.hasResult());
        s.navigate(1);
        QCOMPARE(s.resultName(), "retouched.png");
    }

    void pageListReflectsMappingNotSelection()
    {
        services::ImageReviewSession session({});
        auto* pages = session.pages();
        QAbstractItemModelTester tester(pages, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto original = source({"book/01.png", "book/02.png"});
        original.pages[1].size = {};
        session.setSource(true, original);
        session.setSource(false, source({"book/01.jpg", "book/extra.png"}));
        QCOMPARE(pages->rowCount(), 3);
        QCOMPARE(pages->index(0, 0).data(), "book/01.png");
        QVERIFY(pages->index(0, 0).data(services::ReviewPageList::Paired).toBool());
        QVERIFY(pages->index(0, 0).data(Qt::ToolTipRole).toString().contains("book/01.jpg"));
        QVERIFY(pages->index(1, 0).data(services::ReviewPageList::Unreadable).toBool());
        QVERIFY(!pages->index(2, 0).data(services::ReviewPageList::Paired).toBool());
        QCOMPARE(pages->index(2, 0).data(), "book/extra.png");
        QSignalSpy reset(pages, &QAbstractItemModel::modelReset);
        session.navigate(2);
        QCOMPARE(reset.count(), 0);
        session.clear();
        QCOMPARE(pages->rowCount(), 0);
    }

    void discoverLabelLayersWithoutChangingPageOrder()
    {
        QTemporaryDir directory;
        const auto root = directory.path();
        const auto path = [&](const QString& name) { return directory.filePath(name); };
        QVERIFY(QDir().mkpath(path("book/art")));
        QVERIFY(QDir().mkpath(path("book/_history/1")));
        QImage image(20, 30, QImage::Format_RGB32);
        image.fill(Qt::blue);
        for (const auto& name : {"book/art/2.png", "book/art/10.png", "book/_history/1/2.png", "2.png"})
            QVERIFY(image.save(path(name)));
        const auto cancel = std::make_shared<std::atomic_bool>(false);
        const auto scan = [&] { return services::ReviewSource::directory(root, cancel); };
        const auto write = [&](const QString& file, const QByteArray& data) {
            services::transfer::writeFile(path(file), data);
        };
        write("book/readme.txt", "instructions");
        write("book/broken.txt", QByteArray::fromHex("312c300aff"));
        write("book/missing.txt",
              "1,0\n-\ng\n-\n>>>>>>>>[missing.png]<<<<<<<<\n----------------[1]----------------[0.5,0.5,1]\nmissing");
        write("book/escape.txt",
              "1,0\n-\ng\n-\n>>>>>>>>[../2.png]<<<<<<<<\n----------------[1]----------------[0.5,0.5,1]\noutside");
        auto plain = scan();
        QVERIFY(plain && plain->layers.isEmpty());
        QCOMPARE(plain->names(), QStringList({"2.png", "book/art/2.png", "book/art/10.png"}));

        core::Project project;
        project.setFilePath(path("book/first.txt"));
        project.setGroups({"notes", "dialogue"});
        // The metadata path, not the legacy name or a file with the same basename elsewhere, owns this marker.
        project.images().append({"alias.png", path("book/art/10.png"), {core::Label("one", "dialogue", {0.4, 0.6})}});
        write("book/first.txt", core::LabelPlusDocument::serialize(project).toUtf8());
        auto single = scan();
        QVERIFY(single && single->layers.size() == 1);
        QCOMPARE(single->names(), plain->names());
        services::ImageReviewSession session({});
        session.setSource(true, *single);
        QCOMPARE(session.labelSource(), 0);
        auto* pair = session.pair();
        pair->setShowLabels(true);
        QCOMPARE(pair->count(), 0);
        session.navigate(2);
        QCOMPARE(pair->count(), 1);
        QCOMPARE(pair->groups(), project.groups());
        pair->locate(0);
        QCOMPARE(pair->selectedText(), "one");

        write("book/second.TXT",
              "1,0\n-\ng\n-\n>>>>>>>>[art/10.PNG]<<<<<<<<\n----------------[1]----------------[0.1,0.2,1]\ntwo");
        auto multi = scan();
        QVERIFY(multi);
        session.setSource(true, *multi);
        QCOMPARE(session.labelSource(), -1);
        QCOMPARE(session.labelSources(), QStringList({"book/first.txt", "book/second.TXT"}));
        QVERIFY(pair->groups().isEmpty());
        session.navigate(2);
        pair->original()->moveTo({0.7, 0.2}, 2.5);
        QSignalSpy changed(&session, &services::ImageReviewSession::currentChanged);
        session.selectLabelSource(1);
        QCOMPARE(pair->count(), 1);
        QCOMPARE(pair->labels().first().text(), "two");
        session.selectLabelSource(0);
        QCOMPARE(pair->labels().first().text(), "one");
        QCOMPARE(pair->original()->center(), QPointF(0.7, 0.2));
        QCOMPARE(pair->original()->zoom(), 2.5);
        QCOMPARE(changed.count(), 0);
        session.setSource(false, *multi);
        QCOMPARE(session.labelSource(), 0);
        QVERIFY(session.page(false));
        session.setSource(true, *plain);
        QVERIFY(pair->groups().isEmpty());
        QVERIFY(!pair->showLabels());
    }

    void gapsAndAmbiguities()
    {
        const auto rows = core::matchReviewPages({"1.jpg", "2.jpg", "3.jpg", "4.jpg"},
                                                 {"out/cover.png", "out/1.jpg", "out/3.png", "out/4.jpg"});
        QVERIFY(core::validReviewMapping(rows, 4, 4));
        QCOMPARE(rows.size(), 5);
        QCOMPARE(rows[0].b, 1);
        QCOMPARE(rows[1].b, -1);
        QCOMPARE(rows[2].basis, core::MatchBasis::Stem);
        QCOMPARE(rows[4].b, 0);
        const auto ambiguous = core::matchReviewPages({"a.png", "b.png", "c.png", "d.png"},
                                                      {"A.png", "a.png", "B.jpg", "b.bmp", "C.png", "D.png"});
        QCOMPARE(ambiguous[0].b, -1);
        QCOMPARE(ambiguous[1].b, -1);
        QCOMPARE(ambiguous[2].b, 4);
        QCOMPARE(core::matchReviewPages({"a/1.png", "b/1.png"}, {"b/1.png", "a/1.png"})[0].b, 1);
        auto locked = core::pairReviewPages(rows, 2, 2);
        locked[2].basis = core::MatchBasis::Manual;
        const auto sequence = core::pairReviewPages(locked, 0, 0, 4);
        QCOMPARE(sequence[1].b, 1);
        QCOMPARE(sequence[2], locked[2]);
        const auto partial = core::pairReviewPages(rows, 0, 0, 2);
        QCOMPARE(partial[1].b, 1);
        QCOMPARE(partial[2], rows[2]);
        QVERIFY(core::validReviewMapping(sequence, 4, 4));
        for (int i = 0; i < rows.size(); ++i)
            for (int j = -1; j < 5; ++j)
                for (int range : {1, 2, 4})
                    QVERIFY(core::validReviewMapping(core::pairReviewPages(rows, i, j, range), 4, 4));
    }
    void initialMatching()
    {
        using namespace core;
        const QStringList a{"book/cover.jpg", "book/53746064_p0.jpg", "book/53746064_p1.jpg", "book/53746064_p2.jpg"};
        const QStringList b{"002.png", "COVER.png", "001.png", "003.png"};
        auto rows = initialReviewMapping(a, b);
        QVERIFY(validReviewMapping(rows, 4, 4));
        QCOMPARE(rows[0].basis, MatchBasis::Stem);
        QCOMPARE(rows[1].basis, MatchBasis::Number);
        QCOMPARE(rows[1].b, 2);
        QCOMPARE(rows[2].b, 0);
        QCOMPARE(rows[3].b, 3);

        rows = initialReviewMapping({"010.jpg", "p11.jpg", "p12.jpg"}, {"12.png", "10.png"});
        QCOMPARE(rows[0].b, 1);
        QCOMPARE(rows[1].b, -1);
        QCOMPARE(rows[2].b, 0);
        rows = initialReviewMapping({"1.jpg", "2.jpg", "3.jpg"}, {"2.jpg", "r3.png", "r4.png"});
        QCOMPARE(rows[0].b, -1);
        QCOMPARE(rows[1].basis, MatchBasis::Path);
        QCOMPARE(rows[2].b, 1);
        QCOMPARE(rows[3].a, -1);

        rows = initialReviewMapping({"p10.jpg", "p2.jpg"}, {"apple.png", "banana.png"});
        QCOMPARE(rows[0].basis, MatchBasis::Order);
        QCOMPARE(rows[0].b, 1);
        QCOMPARE(rows[1].b, 0);
        QCOMPARE(initialReviewMapping({"a.jpg", "b.jpg"}, {"x.jpg"}).size(), 3);
        QCOMPARE(initialReviewMapping({"a1.jpg", "b1.jpg"}, {"1.jpg", "2.jpg"}).size(), 4);
        QCOMPARE(initialReviewMapping({"a.png", "b.png"}, {"A.jpg", "a.JPG"}).size(), 4);
        QCOMPARE(initialReviewMapping({"a0.png", "a1.png"}, {"2147483647.png", "2147483646.png"})[0].b, 1);
        QCOMPARE(initialReviewMapping({"ch1/a.png", "ch2/b.png"}, {"1.jpg", "2.jpg"})[0].basis, MatchBasis::Order);
        // A patch or record migration needs identity, not an inferred match.
        QCOMPARE(matchReviewPages(a, b)[1].b, -1);
        QVERIFY(!services::ReviewRevision::overlay(source(a), source(b)));
        QCOMPARE(bindReviewImages(a, {}, b, {}).at(1), -1);
    }

    void inferredPairsSurviveReload()
    {
        QTemporaryDir directory;
        const auto init = [](services::ImageReviewSession& session) {
            session.setSource(true, source({"p0.jpg", "p1.jpg", "p2.jpg"}));
            session.setSource(false, source({"001.png", "002.png", "003.png"}));
        };
        services::ImageReviewSession session(directory.path());
        init(session);
        QCOMPARE(session.resultName(), "001.png");
        auto* draft = session.pairing();
        draft->begin();
        QCOMPARE(draft->paired(), 3);
        draft->detach({0});
        draft->matchNames();
        QCOMPARE(draft->paired(), 2);
        QVERIFY(draft->apply(0));
        services::ImageReviewSession restored(directory.path());
        init(restored);
        QVERIFY(!restored.hasResult());
        restored.pairing()->begin();
        QCOMPARE(restored.pairing()->rows()[1].basis, core::MatchBasis::Number);
        QCOMPARE(restored.pairing()->missingA(), 1);
    }

    void pairingDraft()
    {
        QTemporaryDir dir;
        services::ImageReviewSession s(dir.path());
        s.setSource(true, source({"1.jpg", "2.jpg", "3.jpg", "4.jpg"}));
        s.setSource(false, source({"1.png", "2.png", "3.png", "4.png"}));
        auto* d = s.pairing();
        d->begin();
        QCOMPARE(d->source(false, 1).toLocalFile(), "/private/2.png");
        QCOMPARE(d->filtered(0, "3.jpg"), QList<int>{2});
        QVERIFY(d->pair(0, 1, 1, false));
        QCOMPARE(d->filtered(2, {}).size(), 3);
        QCOMPARE(d->missingA(), 1);
        QCOMPARE(d->missingB(), 1);
        QCOMPARE(d->candidates(false, 0, 1, {}), QList<int>{0});
        QVERIFY(!s.canUndo());
        d->undo();
        QVERIFY(!d->dirty());
        d->redo();
        d->discard();
        QCOMPARE(s.resultName(), "1.png");
        d->begin();
        d->pin({2}, true);
        QCOMPARE(d->range(0, 0)["count"].toInt(), 2);
        QCOMPARE(d->range(0, 1)["blockedBy"].toInt(), 2);
        QVERIFY(!d->pair(0, 1, 2, false));
        QVERIFY(!d->pair(2, 1, 1, false));
        QVERIFY(d->pair(0, 1, 1, true));
        QCOMPARE(d->owner(0), 1);
        d->detach({0, 1, 2});
        QCOMPARE(d->missingA(), 2);
        d->matchNames();
        QCOMPARE(d->paired(), 4);
        QVERIFY(d->pair(0, 1, 1, true));
        QVERIFY(d->apply(0));
        QCOMPARE(s.resultName(), "2.png");
        auto path = dir.filePath("draft.labelqt-qc.json");
        QVERIFY(s.exportRecord(path));
        auto copy = services::ReviewRecord::inspect(path);
        QVERIFY(copy);
        QCOMPARE(copy->state.rows[2].basis, core::MatchBasis::Manual);
        QCOMPARE(copy->state.rows[1].basis, core::MatchBasis::Adjusted);
        s.undo();
        QCOMPARE(s.resultName(), "1.png");
        QVERIFY(!s.canUndo());
        d->begin();
        QVERIFY(d->pair(0, 1, 3, false));
        s.setSource(false, source({"other.png"}));
        QVERIFY(!d->apply(0));
        QVERIFY(d->rows().isEmpty());
    }

    void draftAndConflict()
    {
        QTemporaryDir dir;
        const auto init = [](services::ImageReviewSession& session) {
            session.setSource(true, source({"1.jpg", "2.jpg"}));
            session.setSource(false, source({"1.png", "2.png"}));
        };
        services::ImageReviewSession s(dir.path()), other(dir.path());
        init(s);
        init(other);
        s.pairing()->begin();
        QVERIFY(s.pairing()->pair(0, 1, 1, false));
        QVERIFY(s.pairing()->apply(0));
        QVERIFY2(s.error().isEmpty(), qPrintable(s.error()));
        QCOMPARE(s.resultName(), "2.png");
        QCOMPARE(s.pageCount(), 3);
        s.undo();
        QCOMPARE(s.resultName(), "1.png");
        s.redo();
        QCOMPARE(s.resultName(), "2.png");
        other.pairing()->begin();
        other.pairing()->detach({0});
        QVERIFY(!other.pairing()->apply(0));
        QVERIFY(other.pairing()->dirty());
        QVERIFY(!other.error().isEmpty());
        QCOMPARE(other.resultName(), "1.png");
        init(other);
        QCOMPARE(other.resultName(), "2.png");
        const auto path = dir.filePath("export.labelqt-qc.json");
        QVERIFY(s.exportRecord(path));
        QVERIFY(!s.exportRecord(path));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(!bytes.contains("/private/"));
        file.close();
        QVERIFY(s.intake()->open(path));
        other.pairing()->begin();
        other.pairing()->detach({0});
        QVERIFY(other.pairing()->apply(0));
        QVERIFY(!other.hasResult());
        QVERIFY(!s.intake()->apply());
        QVERIFY(s.intake()->copies().isEmpty());
        s.intake()->discard();
        QVERIFY(other.intake()->open(path));
        QVERIFY(other.intake()->apply());
        QCOMPARE(other.resultName(), "2.png");
        s.undo();
        QVERIFY(!s.error().isEmpty());
        QCOMPARE(s.resultName(), "2.png");
        auto different = source({"1.png", "2.png"});
        different.pages[0].digest = "changed";
        other.setSource(false, different);
        QVERIFY(other.intake()->open(path));
        other.intake()->discard();
        QCOMPARE(other.resultName(), "1.png");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes.left(25));
        file.close();
        QVERIFY(!other.intake()->open(path));
    }
    void revisionAndPatchRecovery()
    {
        using namespace services;
        QTemporaryDir directory;
        QStringList names;
        for (int i = 0; i < 32; ++i)
            names.append(QString::number(i) + ".png");
        auto a = source(names), b = source(names), patch = source({"1.png", "15.png"});
        a.origin = {ReviewOrigin::Workspace, {"a"}};
        b.origin = {ReviewOrigin::Pack, {"b"}};
        patch.origin = {ReviewOrigin::Pack, {"c"}};
        patch.pages[0].digest = QByteArray(32, '1');
        patch.pages[1].digest = QByteArray(32, '2');
        ImageReviewSession s(directory.path());
        QAbstractItemModelTester tester(s.pages(), QAbstractItemModelTester::FailureReportingMode::QtTest);
        s.setSource(true, a);
        s.setSource(false, b);
        const auto ready = [&] { s.pair()->setImageSizes({100, 200}, {100, 200}, {100, 100}); };
        ready();
        s.feedback()->togglePass();
        ready();
        s.feedback()->togglePass();
        const auto before = s.recordBytes();
        auto* intake = s.intake();
        QVERIFY(intake->stage(patch));
        QCOMPARE(intake->changes().size(), 32);
        intake->setPatch(true);
        QCOMPARE(intake->changes().size(), 2);
        intake->discard();
        QCOMPARE(s.recordBytes(), before);
        QVERIFY(intake->stage(patch));
        intake->setPatch(true);
        QVERIFY(intake->apply());
        QVERIFY(!s.canUndo());
        QVERIFY(s.recheckOnly());
        QCOMPARE(s.pageCount(), 32);
        QCOMPARE(s.pages()->rowCount(), 2);
        QCOMPARE(s.index(), 1);
        QVERIFY(!s.feedback()->passed());
        QCOMPARE(s.nextIndex(), 15);
        QVERIFY(s.usesPack("b") && s.usesPack("c"));
        s.navigate(15);
        ready();
        s.feedback()->togglePass();
        QCOMPARE(s.index(), 1);
        QCOMPARE(s.recheckCount(), 1);
        s.setRecheckOnly(false);
        s.navigate(0);
        QVERIFY(s.feedback()->passed());
        s.checkpoint();
        ImageReviewSession interrupted(directory.path());
        QVERIFY(interrupted.resume({}, [&](const ReviewOrigin& origin, bool original) -> ImageReviewSession::Loader {
            if (origin.key() == "c")
                return {};
            return [src = original ? a : b](const auto&) -> ReviewSource::Result { return src; };
        }));
        QTRY_VERIFY(!interrupted.loading());
        QVERIFY(!interrupted.error().isEmpty());
        QVERIFY(!interrupted.hasResult());
        interrupted.pair()->setImageSizes({100, 200}, {}, {100, 100});
        interrupted.checkpoint();
        const auto saved = ReviewBookmark::read(directory.path());
        QVERIFY(saved);
        QCOMPARE(saved->patches.size(), 1);
        ImageReviewSession restored(directory.path());
        QVERIFY(restored.resume({}, [&](const ReviewOrigin& origin, bool original) -> ImageReviewSession::Loader {
            return [src = original              ? a
                          : origin.key() == "c" ? patch
                                                : b](const auto&) -> ReviewSource::Result { return src; };
        }));
        QTRY_VERIFY(!restored.loading());
        QCOMPARE(restored.pageCount(), 32);
        QCOMPARE(restored.recheckCount(), 1);
        QCOMPARE(restored.recordBytes(), s.recordBytes());
        QVERIFY(!intake->copies().isEmpty());
        QVERIFY(!intake->removeCopy("../last-view.json"));
        auto bad = source({"unknown.png"});
        QVERIFY(intake->stage(bad));
        intake->setPatch(true);
        QVERIFY(!intake->apply());
        intake->discard();
        QCOMPARE(s.recordBytes(), restored.recordBytes());
    }
    void revisionIssuesAndPortableBinding()
    {
        using namespace services;
        QTemporaryDir dir;
        auto a = source({"1.jpg", "2.jpg"}), b = source({"1.png", "2.png"});
        a.pages[0].digest = QByteArray(32, 'a');
        b.pages[0].digest = QByteArray(32, 'b');
        ImageReviewSession s(dir.path());
        s.setSource(true, a);
        s.setSource(false, b);
        s.pair()->setImageSizes({100, 200}, {100, 200}, {100, 100});
        auto* f = s.feedback();
        f->mark();
        f->select({0.2, 0.3, 0.1, 0.1});
        QVERIFY(f->save(core::ReviewIssue::Font, "note", false));
        const auto path = dir.filePath("export.labelqt-qc.json");
        QVERIFY(s.exportRecord(path));
        std::swap(a.pages[0], a.pages[1]);
        std::swap(b.pages[0], b.pages[1]);
        b.pages[1].name = "cover.png";
        s.setSource(true, a);
        s.setSource(false, b);
        auto* intake = s.intake();
        QVERIFY(intake->open(path));
        QVERIFY(intake->apply());
        QCOMPARE(s.recheckCount(), 0);
        QCOMPARE(f->issues().first().toMap()["row"].toInt(), 1);
        b.pages.removeLast();
        QVERIFY(intake->stage(b));
        QVERIFY(intake->apply());
        QCOMPARE(s.recheckCount(), 1);
        QCOMPARE(f->issues().first().toMap()["row"].toInt(), -1);
        auto copy = dir.filePath("new.labelqt-qc.json");
        QVERIFY(s.exportRecord(copy));
        auto snapshot = ReviewRecord::inspect(copy);
        QVERIFY(snapshot);
        const auto& issue = snapshot->state.issues.first();
        QVERIFY(issue.previous && issue.detached());
        QCOMPARE(issue.previous->digest, QByteArray(32, 'b'));
        QCOMPARE(issue.note, "note");
        s.setRecheckOnly(false);
        s.navigate(0);
        f->open(1);
        QVERIFY(f->save(core::ReviewIssue::Font, "updated", false));
        QCOMPARE(f->issues().first().toMap()["row"].toInt(), 0);
        s.undo();
        QCOMPARE(f->issues().first().toMap()["row"].toInt(), -1);
        const auto current = s.recordBytes();
        QFile file(copy);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto bytes = file.readAll();
        file.close();
        bytes.replace("cover.png", "../cover.png");
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(bytes) > 0);
        file.close();
        QVERIFY(!intake->open(copy));
        QCOMPARE(s.recordBytes(), current);
    }
    void issueLifecycle()
    {
        QTemporaryDir dir;
        services::ImageReviewSession s(dir.path());
        auto init = [&] {
            s.setSource(true, source({"1.jpg", "2.jpg"}));
            s.setSource(false, source({"1.png", "2.png"}));
        };
        auto ready = [&] { s.pair()->setImageSizes({120, 160}, {120, 160}, {200, 400}); };
        init();
        ready();
        auto* f = s.feedback();
        f->mark();
        f->select({0.1, 0.2, 0.4, 0.3});
        QVERIFY(!f->save(1, QString(241, 'a'), false));
        QVERIFY(f->save(1, "note", false));
        QCOMPARE(f->markers().size(), 1);
        QVERIFY(!f->canPass());
        f->open(1);
        QVERIFY(f->redraw(1, "fixed", true));
        f->select({0.7, 0.8, 0, 0});
        QVERIFY(f->save(1, "fixed", true));
        QCOMPARE(f->issues().size(), 1);
        QCOMPARE(f->issues().first().toMap()["region"].toRectF(), QRectF(0.7, 0.8, 0, 0));
        QVERIFY(f->canPass());
        f->togglePass();
        QCOMPARE(s.index(), 1);
        s.navigate(0);
        QVERIFY(f->passed());
        f->open(1);
        QVERIFY(f->save(1, "again", false));
        QVERIFY(!f->passed());
        s.undo();
        QVERIFY(f->passed());
        s.redo();
        QVERIFY(!f->passed());
        s.pairing()->begin();
        QVERIFY(s.pairing()->pair(0, 1, 1, false));
        QVERIFY(s.pairing()->apply(0));
        QVERIFY(f->markers().isEmpty());
        f->open(1);
        QCOMPARE(s.resultName(), "1.png");
        QVERIFY(!s.hasOriginal());
        QVERIFY(f->remove());
        QVERIFY(f->issues().isEmpty());
        s.undo();
        QCOMPARE(f->issues().size(), 1);
        init();
        QCOMPARE(f->issues().size(), 1);
        s.navigate(1);
        QVERIFY(!s.hasResult());
        s.pair()->setImageSizes({120, 160}, {}, {200, 400});
        f->mark();
        QVERIFY(f->save(core::ReviewIssue::Missing, {}, false));
        QCOMPARE(f->issues().size(), 2);
        s.pairing()->begin();
        QVERIFY(s.pairing()->pair(1, 0, 1, false));
        QVERIFY(s.pairing()->apply(1));
        ready();
        QVERIFY(!f->canPass());
        QCOMPARE(f->markers().size(), 1);
        QVERIFY(!s.canRedo());
    }
    void categoryCodes()
    {
        using Issue = core::ReviewIssue;
        QTemporaryDir dir;
        const auto a = source({"a.png", "b.png"}), b = source({"a.jpg"});
        services::ReviewRecord record(a, b);
        core::ReviewState state;
        state.rows = core::matchReviewPages(a.names(), b.names());
        for (auto category : {Issue::Other, Issue::Missing, Issue::Font}) {
            const int index = category == Issue::Missing ? 1 : 0;
            QVERIFY(state.put({QUuid::createUuid(), state.nextNumber, index, category, {0, 0, 1, 1}, {}, false},
                              state.rows[index]));
        }
        const auto path = dir.filePath("codes.labelqt-qc.json");
        QVERIFY(record.save(path, state));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto issues = QJsonDocument::fromJson(file.readAll()).object()["issues"].toArray();
        QCOMPARE(issues.size(), 3);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(issues.at(i).toObject()["category"].toInt(), 4 + i);
        const auto read = record.read(path);
        QVERIFY(read && *read == state);
    }

    void portableRecordRequiresReadableManifest()
    {
        using namespace services;
        QTemporaryDir directory;
        const auto path = directory.filePath("copy.labelqt-qc.json");
        auto a = source({"1.png"}), b = source({"1.jpg"});
        core::ReviewState state;
        state.rows = core::matchReviewPages(a.names(), b.names());
        b.pages[0].digest.clear();
        QVERIFY(!ReviewRecord(a, b).encode(state));
        b.pages[0].size = {};
        state.passed.insert(0, 0);
        QVERIFY(!ReviewRecord(a, b).encode(state));
        state.passed.clear();
        a.pages[0].name = "./1.png";
        QVERIFY(!ReviewRecord(a, b).encode(state));
        core::Project project;
        project.images().append(core::ImageEntry{"./1.png", directory.filePath("1.png"), {}});
        const auto safe = ReviewSource::project(project, 0, std::make_shared<std::atomic_bool>(false));
        QVERIFY(safe && ReviewPage::portableName(safe->pages.first().name));
        QVERIFY(ReviewRecord(*safe, b).save(path, state));
        auto snapshot = ReviewRecord::inspect(path);
        QVERIFY(snapshot && snapshot->state == state);
    }

    void recordCompatibility()
    {
        QTemporaryDir dir;
        const auto a = source({"a.png"}), b = source({"a.jpg"});
        services::ReviewRecord record(a, b);
        core::ReviewState state;
        state.rows = core::matchReviewPages(a.names(), b.names());
        const auto path = dir.filePath("test.labelqt-qc.json");
        QVERIFY(record.save(path, state));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto obj = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        const auto write = [&] {
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write(QJsonDocument(obj).toJson()) > 0);
            file.close();
        };
        obj["issues"] = QJsonArray{QJsonObject{}};
        write();
        QVERIFY(!record.read(path));
        obj.remove("issues");
        obj.remove("next");
        obj["version"] = 1;
        auto pair = obj["pairs"].toArray().first().toObject();
        pair.remove("passed");
        obj["pairs"] = QJsonArray{pair};
        write();
        auto old = record.read(path);
        QVERIFY(old && *old == state);
        QVERIFY(record.save(path, state));
        QVERIFY(record.read(path));
    }
    void scanAndCancel()
    {
        QTemporaryDir dir;
        QImage image(20, 30, QImage::Format_RGB32);
        image.fill(Qt::blue);
        for (const auto& name : {"10.png", "2.png"})
            QVERIFY(image.save(dir.filePath(name)));
        QFile bad(dir.filePath("3.png"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.close();
        auto flag = std::make_shared<std::atomic_bool>(false);
        auto scan = services::ReviewSource::directory(dir.path(), flag);
        QVERIFY(scan);
        QCOMPARE(scan->names(), QStringList({"2.png", "3.png", "10.png"}));
        QVERIFY(scan->pages[1].size.isEmpty());
        flag->store(true);
        QVERIFY(!services::ReviewSource::directory(dir.path(), flag));
        services::ImageReviewSession s(dir.path());
        auto blocker = std::make_shared<QSemaphore>();
        s.load(true, [blocker](const auto&) {
            blocker->acquire();
            return source({"old.png"});
        });
        s.cancel();
        s.setSource(true, source({"new.png"}));
        blocker->release();
        QVERIFY(QThreadPool::globalInstance()->waitForDone(3000));
        QCoreApplication::processEvents();
        QCOMPARE(s.originalName(), "new.png");
    }
};
QTEST_GUILESS_MAIN(ImageReviewSessionTests)
#include "ImageReviewSessionTests.moc"
