// MARKS-AT-FORCED-EXIT: the offer to save the marks that an earlier run couldn't write, in the shipped Main.qml with the real sidecar
// service and decoder. One window for all tests; each reads a settings folder of its own. What may be written is in kept_marks_tests.
#include "culling_ui_support.hpp"
#include "../src/core/read_target.hpp"
#include "../src/core/same_file.hpp"
#include "kept_marks.hpp"
#include "main_thread_warnings.hpp"

class KeptMarksUiTests final : public QObject, private CullingWindow {
    Q_OBJECT
    std::unique_ptr<Photos> media;
    QTemporaryDir folders;
    QString folder;                             // the settings folder of this test
    int number{};

    bool shown(const char* name) const { auto* item = part(name); return item && item->isVisible(); }
    QString text() const { return shown("deleteNotice") ? canvasNotice() : QString(); }
    QStringList files() const { return QDir(folder).entryList({"marks-to-save-*.json"}, QDir::Files); }
    bool dialogIs(bool open) const { return QTest::qWaitFor([&] { return h->object("keptMarksDialog")->property(open ? "opened" : "visible").toBool() == open; }, kWait); }
    QString blocked() const {
        QVariant reason;
        QMetaObject::invokeMethod(h->window, "routeBlockedReason", Q_RETURN_ARG(QVariant, reason), Q_ARG(QVariant, QString("kept-marks")));
        return reason.toString();
    }
    // What a run before this one has left: these stars for all photos.
    void leave(int stars, int daysAgo = 0, int count = 3) {
        kept_marks::Store store(folder);
        std::vector<kept_marks::Mark> marks;
        for (int i = 0; i < count; ++i) {
            std::error_code error;
            const auto target = glancelot::detail::readTarget(directory_scan::nativePath(media->path(i)), error); QVERIFY(target);
            kept_marks::Mark mark{media->path(i), {}, QDateTime::currentDateTime().addDays(-daysAgo).toMSecsSinceEpoch(), glancelot::detail::seenOf(*target), {}};
            mark.edit.stars = stars;
            const auto now = askFile(media->path(i)); QVERIFY(now.size() == 1 && now.front().known);
            const xmp::Marks& marked = now.front().marks;
            mark.before = {std::max(marked.stars, marked.starsBeforeReject), marked.flag, marked.labelText};
            marks.push_back(mark);
        }
        QVERIFY(store.save(nullptr, marks));
    }
    void begin() { // as the start of the app does
        h->object("keptMarks")->setProperty("asked", false);
        QSignalSpy read(culling, &CullingController::keptChanged);
        culling->keepIn(folder);
        QVERIFY(read.wait(kWait));
    }
private slots:
    void initTestCase() { openWindow(); if (QTest::currentTestFailed()) return; media = std::make_unique<Photos>(3); QVERIFY(folders.isValid()); }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(KeptMarks|SavingMarks|DeleteFlow)\\.qml:.*[Bb]inding loop"));
        folder = folders.filePath(QString("settings-%1").arg(++number)); QVERIFY(QDir().mkpath(folder));
        h->window->show(); QVERIFY(openPhotos(*media)); clearNotices(); QCOMPARE(text(), QString());
    }
    void cleanupTestCase() { QVERIFY(allWritten(*media)); QVERIFY(media->untouched()); closeWindow(); }

    // It takes no key away and stays while the photos go on. Its button saves the marks, and the keyboard is at the photo again.
    void itOffersAndSaves() {
        begin(); if (QTest::currentTestFailed()) return;
        QCOMPARE(text(), QString()); QCOMPARE(blocked(), QString("There are no marks that wait to be saved."));
        leave(4); if (QTest::currentTestFailed()) return;
        begin(); if (QTest::currentTestFailed()) return;
        const QString name = QFileInfo(QFileInfo(media->path(0)).path()).fileName();
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("The marks for 3 photos in “%1” weren't saved when Glancelot closed.").arg(name), kWait);
        QVERIFY(h->canvas()->hasActiveFocus()); QCOMPARE(blocked(), QString());
        QCOMPARE(part("deleteNoticeOffer")->property("text").toString(), QString("Save them now"));
        press(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(shownPath(), media->path(1), kWait);
        QVERIFY(shown("deleteNoticeOffer")); QCOMPARE(inFile(media->path(0)), -100); // nothing without an answer
        click("deleteNoticeOffer");
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("The marks for 3 photos are being saved."), kWait);
        for (int i = 0; i < 3; ++i) QTRY_COMPARE_WITH_TIMEOUT(inFile(media->path(i)), 4, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus() && shownStars() == 4 && files().isEmpty(), kWait);
        QCOMPARE(blocked(), QString("There are no marks that wait to be saved."));
    }
    // Closing the notice gives nothing up, and neither does Escape in the window that the command opens. Only its button does.
    void onlyAClearAnswerDiscardsThem() {
        leave(2, 30); if (QTest::currentTestFailed()) return;
        begin(); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(text().contains("They are from "), kWait);
        click("deleteNoticeClose");
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("Glancelot keeps these marks and asks again at the next start."), kWait);
        QCOMPARE(files().size(), 1);
        for (const bool discard : {false, true}) {
            h->viewer.trigger("kept-marks"); QVERIFY(dialogIs(true));
            QVERIFY(part("keptMarksText")->property("text").toString().endsWith("If you discard them, you can't get them back."));
            QTRY_VERIFY_WITH_TIMEOUT(part("keptMarksSave")->hasActiveFocus(), kWait);
            if (discard) click("keptMarksDiscard"); else press(Qt::Key_Escape);
            QVERIFY(dialogIs(false)); QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus(), kWait);
            if (!discard) { QCOMPARE(files().size(), 1); QCOMPARE(blocked(), QString()); }
        }
        QTRY_VERIFY_WITH_TIMEOUT(files().isEmpty(), kWait);
        QCOMPARE(blocked(), QString("There are no marks that wait to be saved."));
        for (int i = 0; i < 3; ++i) QVERIFY(inFile(media->path(i)) != 2);
    }
    void oneMarkHasItsOwnWords() {
        leave(1, 0, 1); if (QTest::currentTestFailed()) return;
        begin(); if (QTest::currentTestFailed()) return;
        const QFileInfo photo(media->path(0));
        const QString offer = QString::fromUtf8("The mark for %1 in “%2” wasn't saved when Glancelot closed.").arg(photo.fileName(), QFileInfo(photo.path()).fileName());
        QTRY_COMPARE_WITH_TIMEOUT(text(), offer, kWait);
        QCOMPARE(part("deleteNoticeOffer")->property("text").toString(), QString("Save it now"));
        click("deleteNoticeClose");
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("Glancelot keeps this mark and asks again at the next start."), kWait);
        h->viewer.trigger("kept-marks"); QVERIFY(dialogIs(true));
        QCOMPARE(part("keptMarksText")->property("text").toString(), offer + " If you discard it, you can't get it back.");
        QCOMPARE(part("keptMarksSave")->property("text").toString(), QString("Save it now")); QCOMPARE(part("keptMarksDiscard")->property("text").toString(), QString("Discard it"));
        click("keptMarksDiscard");
        QVERIFY(dialogIs(false)); QTRY_VERIFY_WITH_TIMEOUT(files().isEmpty(), kWait);
    }
    void aDamagedFileIsNamed() {
        QVERIFY(writeAll(folder + "/marks-to-save-1.json", "nonsense"));
        begin(); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(text().contains("is damaged") && text().contains("marks-to-save-1-damaged-1"), kWait);
        QVERIFY(!shown("deleteNoticeOffer")); QCOMPARE(contentOf(folder + "/marks-to-save-1-damaged-1"), QByteArray("nonsense"));
    }
    // The window that waits for marks promises the offer only once the file is there, and the file goes when they are saved after all.
    // Where the file can't be written, as here because its folder is a file, the window goes on saying that they may be lost.
    void theWaitingWindowSaysThatTheyAreKept_data() { QTest::addColumn<bool>("works"); QTest::newRow("the file is there") << true; QTest::newRow("the file can't be written") << false; }
    void theWaitingWindowSaysThatTheyAreKept() {
        QFETCH(bool, works);
        const int stars = works ? 5 : 3;                 // new to the photo in each row, or nothing would be written
        if (!works) { folder += "-file"; QVERIFY(writeAll(folder, "no folder")); }
        begin(); if (QTest::currentTestFailed()) return;
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_0 + stars); QTRY_COMPARE_WITH_TIMEOUT(shownStars(), stars, kWait);
        h->window->close(); QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarks")->property("opened").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(part("savingMarksText")->property("text").toString().endsWith(works ? "If you close it now, it offers to save them at the next start." : "If you close it now, they may be lost."), kWait);
        QCOMPARE(files().size(), works ? 1 : 0);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible() && files().isEmpty(), kWait);
        QCOMPARE(inFile(media->path(0)), stars);
    }
};

QTEST_MAIN(KeptMarksUiTests)
#include "kept_marks_ui_tests.moc"
