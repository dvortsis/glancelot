// CLIPBOARD-FIX: cut, copy and paste in the shipped Main.qml agree with the system's clipboard, and nothing moves that the person doesn't
// expect to. On generated photos in folders made here, with the real journal and decoder. One window for all cases.
#include "culling_ui_support.hpp"
#include "file_clipboard.hpp"
#include "main_thread_warnings.hpp"
#include "glancelot/copy_move_service.hpp"
#include <QMimeData>

class ClipboardUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    std::unique_ptr<Photos> photos;      // the folder in which things are cut
    std::unique_ptr<QTemporaryDir> there; // and the other one
    QString other(const QString& name = {}) const { return there->filePath(name.isEmpty() ? "other" : "other/" + name); }
    static const QMimeData* clipboard() { return QGuiApplication::clipboard()->mimeData(); }
    QObject* flow() const { return h->object("transferFlow"); }
    CopyMoveService* service() const { return h->viewer.copyMoveService(); }
    bool asks() const { return h->object("transferConfirmation")->property("opened").toBool(); }
    void choose(const QList<int>& which) { for (int i = 0; i < which.size(); ++i) h->fileGrid.select(h->fileGrid.rowOf(photos->path(which[i])), i ? DirectoryEntryModel::Toggle : DirectoryEntryModel::Replace); }
    bool visit(const QString& folder) {
        h->viewer.navigateDirectory(folder);
        return QTest::qWaitFor([&] { return QDir::cleanPath(QDir::fromNativeSeparators(h->viewer.directory())) == QDir::cleanPath(folder) && !h->viewer.navigating() && !h->viewer.directoryPending() && !h->fileGrid.loading(); }, kWait);
    }
    void pasteInto(const QString& folder) { QMetaObject::invokeMethod(flow(), "paste", Q_ARG(QVariant, folder)); } // as with the folder tree in use
    static bool says(QQuickItem* item, const QString& text) { // somewhere in it, in view
        if (!item->isVisible()) return false;
        if (item->property("text").toString() == text) return true;
        return std::ranges::any_of(item->childItems(), [&](QQuickItem* child) { return says(child, text); });
    }
    bool marked(int photo) const { return showsOnTile(photos->path(photo), "gridCutMark"); }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"Ctrl+C", "Ctrl+X", "Ctrl+V", "Ctrl+Shift+C"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(PhotoGrid|TransferFlow)\\.qml:.*[Bb]inding loop"));
        if (flag(*h, "gridMode")) h->viewer.trigger("view-preview");
        photos = std::make_unique<Photos>(4); there = std::make_unique<QTemporaryDir>(); QVERIFY(there->isValid() && QDir(there->path()).mkdir("other"));
        QVERIFY(openGrid(*photos, 4)); clearNotices();
    }
    void cleanup() {
        FileClipboard::refusesForTesting = false; h->viewer.setTreeVisible(false);
        QMetaObject::invokeMethod(h->object("transferConfirmation"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && !service()->active(), kWait);
        QGuiApplication::clipboard()->clear();
    }
    void cleanupTestCase() { closeWindow(); }

    void theKeysAreTheDecidedOnes() {
        for (const auto& [id, key] : {std::pair{"copy-file", "Ctrl+C"}, std::pair{"copy-path", "Ctrl+Shift+C"}}) { QCOMPARE(h->viewer.bindingFor(id), QString(key)); QCOMPARE(h->viewer.bindingConflict(id, key), QString()); }
        choose({1});
        press(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(clipboard()->urls().size(), 1); QCOMPARE(QFileInfo(clipboard()->urls().first().toLocalFile()), QFileInfo(photos->path(1)));
        press(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(!clipboard()->hasUrls()); QCOMPARE(clipboard()->text(), QDir::toNativeSeparators(photos->path(1)));
    }
    void cutTilesAreMarkedUntilSomethingElseIsCopied_data() { QTest::addColumn<bool>("details"); QTest::newRow("tiles") << false; QTest::newRow("details") << true; }
    void cutTilesAreMarkedUntilSomethingElseIsCopied() {
        QFETCH(bool, details);
        const auto back = qScopeGuard([&] { if (details) h->viewer.trigger("view-details"); });
        if (details) h->viewer.trigger("view-details");
        QTRY_VERIFY_WITH_TIMEOUT(tile(photos->path(2)), kWait);
        choose({0, 1}); press(Qt::Key_X, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(marked(0) && marked(1), kWait); QVERIFY(!marked(2));
        QVERIFY2(spoken(tile(photos->path(0))).endsWith(", cut"), qPrintable(spoken(tile(photos->path(0))))); QVERIFY(!spoken(tile(photos->path(2))).contains("cut"));
        QVERIFY(!clipboard()->hasUrls() && !clipboard()->hasText()); // another program can't move them, nor paste what was copied before
        QGuiApplication::clipboard()->setText("from another program");
        QTRY_VERIFY_WITH_TIMEOUT(!marked(0) && !marked(1), kWait); QVERIFY(!service()->hasClipboardTargets());
        pasteInto(other()); QCOMPARE(flow()->property("phase").toString(), QString());
        QCOMPARE(clipboard()->text(), QString("from another program")); QVERIFY(photos->untouched());
    }
    // Ctrl+X, then Ctrl+C on another photo: Ctrl+V copies that one, and what was cut stays.
    void aCopyTakesThePlaceOfTheCut() {
        choose({0}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait);
        choose({1}); press(Qt::Key_C, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(!marked(0), kWait);
        QVERIFY(visit(other())); press(Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(other("p2.png")) && !service()->active(), kWait);
        QVERIFY(!QFile::exists(other("p1.png"))); QVERIFY(photos->untouched());
    }
    void aFreshCutMovesAtOnce() {
        choose({0}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait);
        pasteInto(other());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(other("p1.png")) && !QFile::exists(photos->path(0)) && !service()->active(), kWait);
        QVERIFY(!asks()); QVERIFY(!service()->hasClipboardTargets()); const auto* left = clipboard(); QVERIFY(!left || left->formats().isEmpty());
    }
    void anOldCutAsksFirst_data() {
        QTest::addColumn<bool>("back"); QTest::addColumn<bool>("agrees");
        QTest::newRow("in the next folder") << false << true;
        QTest::newRow("away and back") << true << true;
        QTest::newRow("and the answer is no") << false << false;
    }
    void anOldCutAsksFirst() {
        QFETCH(bool, back); QFETCH(bool, agrees);
        choose({0}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait);
        QVERIFY(visit(other()));
        if (back) { QVERIFY(visit(photos->dir.path())); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait); pasteInto(other()); }
        else press(Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(asks(), kWait);
        QVERIFY(photos->untouched()); QVERIFY(!QFile::exists(other("p1.png")));
        const auto names = [&](const char* line) { auto* label = part(line); return label && label->isVisible() ? QDir::fromNativeSeparators(label->property("text").toString()) : QString(); };
        QVERIFY2(names("transferOrigin").contains(QFileInfo(photos->dir.path()).fileName()), qPrintable(names("transferOrigin")));
        QVERIFY2(names("transferDestination").endsWith("/other"), qPrintable(names("transferDestination")));
        QVERIFY(says(part("transferTargets"), "p1.png")); QVERIFY(!says(part("transferTargets"), "p2.png"));
        QMetaObject::invokeMethod(part(agrees ? "transferConfirm" : "transferCancel"), "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(!asks(), kWait);
        if (agrees) { QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(other("p1.png")) && !QFile::exists(photos->path(0)) && !service()->active(), kWait); return; }
        QVERIFY(photos->untouched()); QCOMPARE(service()->clipboardMode(), QString("cut")); // it can still be pasted
    }
    void aCutFileThatWasReplacedStays() {
        choose({0}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait);
        const QByteArray another = contentOf(photos->path(3)) + "another";
        QVERIFY(QFile::remove(photos->path(0)) && writeAll(photos->path(0), another));
        pasteInto(other()); QTRY_VERIFY_WITH_TIMEOUT(asks(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(part("transferRejected") && part("transferRejected")->isVisible(), kWait); QCOMPARE(contentOf(photos->path(0)), another); QVERIFY(QDir(other()).isEmpty());
    }
    void aCutWhoseFilesAreGoneMovesNothing() {
        choose({0, 1}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0) && marked(1), kWait);
        QVERIFY(QFile::remove(photos->path(0)) && QFile::remove(photos->path(1)));
        pasteInto(other()); QTRY_VERIFY_WITH_TIMEOUT(asks(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(h->object("transferConfirmation")->property("title").toString(), QString("Nothing can be moved"), kWait); // it may open before the check is done
        QVERIFY(part("transferRejected")->isVisible()); QVERIFY(!part("transferConfirm")->isEnabled() || !part("transferConfirm")->isVisible());
        QVERIFY(QDir(other()).isEmpty()); QCOMPARE(contentOf(photos->path(2)), photos->bytes.at(photos->path(2)));
    }
    // Another program keeps the clipboard, so nothing was copied. What was cut before is gone from it too, and its tiles say so.
    void aCopyThatFailsLeavesNoMarks_data() { QTest::addColumn<bool>("cut"); QTest::newRow("after a cut") << true; QTest::newRow("after a copy") << false; }
    void aCopyThatFailsLeavesNoMarks() {
        QFETCH(bool, cut);
        choose({0}); press(cut ? Qt::Key_X : Qt::Key_C, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(service()->hasClipboardTargets() && marked(0) == cut, kWait);
        choose({1}); FileClipboard::refusesForTesting = true; press(Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.status().contains("another program is using the clipboard"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!marked(0), kWait); QVERIFY(!service()->hasClipboardTargets());
        clearNotices(); pasteInto(other()); QCOMPARE(flow()->property("phase").toString(), QString()); QVERIFY(QDir(other()).isEmpty()); QVERIFY(photos->untouched());
        QVERIFY2(!canvasNotice().contains("aste"), qPrintable(canvasNotice())); // neither other window nor other program has anything there
    }
    // Each window is a program of its own. What another one cut or copied has the same kind of mark, but not this window's.
    void anotherWindowsFilesArePastedThere_data() { QTest::addColumn<bool>("cut"); QTest::newRow("cut") << true; QTest::newRow("copied") << false; }
    void anotherWindowsFilesArePastedThere() {
        QFETCH(bool, cut);
        auto* theirs = new QMimeData; theirs->setData("application/x-glancelot-files", "another window"); if (!cut) theirs->setUrls({QUrl::fromLocalFile(photos->path(1))});
        QGuiApplication::clipboard()->setMimeData(theirs);
        QVERIFY(visit(other())); press(Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(canvasNotice(), QString("Paste in the window where you cut or copied the files."), kWait);
        QCOMPARE(flow()->property("phase").toString(), QString()); QVERIFY(QDir(other()).isEmpty()); QVERIFY(photos->untouched());
        QVERIFY(clipboard()->hasFormat("application/x-glancelot-files")); // it can still be pasted there
    }
    // A folder in the tree has no tile that could show it, also with the grid open.
    void aFolderCutInTheTreeIsSaid() {
        QVERIFY(QDir().mkpath(other("outer/inner"))); QVERIFY(visit(other())); // the grid shows "outer" only
        h->viewer.setTreeVisible(true); auto* list = part("folderList"); QVERIFY(list); QVERIFY(activate(*h));
        const auto row = [&](const QString& folder) { for (int i = 0; i < h->folders.count(); ++i) if (fs_watch::key(h->folders.rowInfo(i).value("path").toString()) == fs_watch::key(folder)) return i; return -1; };
        QVERIFY(QTest::qWaitFor([&] { h->folders.expand(row(other())); h->folders.expand(row(other("outer"))); return row(other("outer/inner")) > 0; }, kWait));
        list->forceActiveFocus(Qt::TabFocusReason); list->setProperty("currentIndex", row(other("outer/inner")));
        QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus() && h->window->property("focusRegion").toString() == "tree", kWait);
        press(Qt::Key_X, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().startsWith("Cut."), kWait);
        QCOMPARE(service()->clipboardMode(), QString("cut")); QVERIFY(QDir(other("outer/inner")).exists());
    }
    void filesOfAnotherProgramAreNotPasted() {
        choose({0}); press(Qt::Key_X, Qt::ControlModifier); QTRY_VERIFY_WITH_TIMEOUT(marked(0), kWait);
        auto* theirs = new QMimeData; theirs->setUrls({QUrl::fromLocalFile(photos->path(1))}); QGuiApplication::clipboard()->setMimeData(theirs);
        QVERIFY(visit(other())); press(Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("only what was cut or copied in Glancelot"), kWait);
        QCOMPARE(flow()->property("phase").toString(), QString()); QVERIFY(QDir(other()).isEmpty()); QVERIFY(photos->untouched()); QVERIFY(clipboard()->hasUrls());
    }
};

QTEST_MAIN(ClipboardUiTests)
#include "clipboard_ui_tests.moc"
