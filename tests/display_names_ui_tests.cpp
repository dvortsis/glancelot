// CLEAN-TEXT: names with unusual characters through the shipped ui/Main.qml: every place shows them in the same way, and the commands work
// with the true name. One window for all cases. Generated files only, and nothing is ever confirmed here.
#include "b1_followup_test_folder.hpp"
#include "display_text.hpp"
#include "glancelot/settings_file.hpp"
#include <QAccessible>
#include <QFile>
#include <QJsonObject>
#include <QProcess>
#include <memory>

namespace {
constexpr int kWait = 15000;
// Allowed in a name on Windows and on Linux.
const QString kPhoto = QString("ab") + QChar(0x202E) + "cd" + QChar(0x200B) + "ef.png", kPhotoShown = QString("ab") + QChar(0xFFFD) + "cd" + QChar(0xFFFD) + "ef.png";
const QString kTitle = QString(" ") + QChar(0x2014) + " Glancelot";
const QString kFolder = QString("trip") + QChar(0x2066) + " 1", kFolderShown = QString("trip") + QChar(0xFFFD) + " 1";
const QChar kOther(0x2067); // only in the folders of theLastFolderIsNamedTheSameWay
bool linked(const QString& link, const QString& folder) {
#ifdef Q_OS_WIN
    QProcess made;
    made.start("cmd.exe", {"/d", "/c", "mklink", "/J", QDir::toNativeSeparators(link), QDir::toNativeSeparators(folder)});
    return made.waitForFinished(kWait) && made.exitStatus() == QProcess::NormalExit && made.exitCode() == 0;
#else
    return QFile::link(folder, link);
#endif
}
bool usual(const QString& text) { return !text.contains(QChar(0x202E)) && !text.contains(QChar(0x200B)) && !text.contains(QChar(0x2066)); }
}

class DisplayNamesUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config, files;
    std::unique_ptr<Harness> h;

    QString folder() const { return files->filePath(kFolder); }
    QString path(const QString& name) const { return folder() + '/' + name; }
    bool open(const QString& name) {
        h->viewer.open(path(name));
        return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(path(name)) && h->viewer.imageReady() && !h->viewer.navigating(); }, kWait);
    }
    // Every text that is drawn below `from`, and what a screen reader gets for each item.
    QStringList said(QQuickItem* from) const {
        QStringList all;
        QList<QQuickItem*> pending{from};
        while (!pending.isEmpty()) {
            auto* item = pending.takeFirst();
            if (!item->isVisible()) continue;
            if (item->inherits("QQuickText")) all << item->property("text").toString();
            if (auto* access = QAccessible::queryAccessibleInterface(item)) all << access->text(QAccessible::Name) << access->text(QAccessible::Description);
            pending << item->childItems();
        }
        all.removeAll(QString());
        return all;
    }
    QString unusual() const {
        for (const QString& text : said(h->window->contentItem())) if (!usual(text)) return text;
        return usual(h->window->title()) ? QString() : h->window->title();
    }
    bool says(const char* part, const QString& text) const {
        auto* item = named(h->window, part);
        return item && item->isVisible() && said(item).join('\n').contains(text);
    }

private slots:
    void initTestCase() {
        b1_followup::testFolder.use();
        config = std::make_unique<QTemporaryDir>(); files = std::make_unique<QTemporaryDir>();
        QVERIFY(config->isValid() && files->isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QVERIFY(QDir().mkpath(folder()));
        QImage image(320, 200, QImage::Format_RGB32); image.fill(QColor("#4c8dff"));
        for (const QString& name : {kPhoto, QString("plain.png"), QString::fromUcs4(U"\u05EA\u05DE\u05D5\u05E0\u05D4 2026.png"), QString::fromUcs4(U"\U0001F468\u200D\U0001F469\u200D\U0001F467.png")})
            QVERIFY2(image.save(path(name), "PNG") && QDir(folder()).entryList(QDir::Files).contains(name), qPrintable(name));
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->window->resize(1180, 780);
        h->layout.setVisible("filmstrip", true); h->layout.setVisible("tree", true); h->viewer.setFilmstripVisible(true);
        QVERIFY(open(kPhoto) && activate(*h));
        QTRY_COMPARE_WITH_TIMEOUT(h->viewer.fileCount(), 4, kWait);
    }
    void cleanup() {
        h->viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "combinedMode") && !flag(*h, "gridMode"), kWait);
    }
    void cleanupTestCase() { h.reset(); files.reset(); config.reset(); }

    void everyPlaceShowsItTheSameWay() {
        QVERIFY(open(kPhoto));
        QMetaObject::invokeMethod(h->window, "wakeHud");
        QCOMPARE(h->window->title(), kPhotoShown + kTitle);
        QTRY_VERIFY_WITH_TIMEOUT(says("topBarTitle", kPhotoShown), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(says("filmstripList", kPhotoShown), kWait);
        QVERIFY2(unusual().isEmpty(), qPrintable(unusual()));
        {   // The folder panel shows when the layout has it and the person has opened it. Pinned, it doesn't hide with the other controls.
            const auto closed = qScopeGuard([&] { h->viewer.setTreePinned(false); h->viewer.setTreeVisible(false); });
            h->viewer.setTreePinned(true); h->viewer.setTreeVisible(true);
            QTRY_VERIFY_WITH_TIMEOUT(named(h->window, "folderTree")->isVisible(), kWait);
            for (const char* part : {"folderList", "pathBreadcrumbs"}) QTRY_VERIFY2_WITH_TIMEOUT(says(part, kFolderShown), part, kWait);
            QVERIFY2(unusual().isEmpty(), qPrintable(unusual()));
        }
        h->viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode") && says("photoGridView", kPhotoShown), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(says("gridFolderName", kFolderShown), kWait);
        QVERIFY2(unusual().isEmpty(), qPrintable(unusual()));
    }
    // With two tabs: the tab of the folder.
    void aTabShowsItToo() {
        QVERIFY(open(kPhoto));
        h->viewer.trigger("tab-new");
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.tabs().size() == 2, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!namedAll(h->window, "tab-0").isEmpty() && named(h->window, "tab-0")->property("text").toString() == kFolderShown, kWait);
        QVERIFY2(unusual().isEmpty(), qPrintable(unusual()));
        h->viewer.closeTab(1);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.tabs().size() < 2, kWait);
    }
    // A window that can't show its last folder again says why, with the folder. The saved place keeps the true name.
    void theLastFolderIsNamedTheSameWay_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("before"); QTest::addColumn<QString>("after");
        QTest::newRow("gone") << "gone" << "Your last folder for this window is unavailable: " << ". Open a photo to continue; the saved location is kept.";
        QTest::newRow("a link") << "link" << "Your last folder for this window cannot be read (no access, or it is a link): " << ". The saved location is kept.";
        QTest::newRow("without photos") << "empty" << "Your last folder for this window has no supported images: " << ". The saved location is kept.";
    }
    void theLastFolderIsNamedTheSameWay() {
        QFETCH(QString, name); QFETCH(QString, before); QFETCH(QString, after);
        const QString last = files->filePath(name + kOther + " 1"), shown = files->filePath(name + QChar(0xFFFD) + " 1");
        QVERIFY(b1_followup::testFolder.holds(last));
        if (name == "empty") QVERIFY(QDir().mkpath(last));
        if (name == "link" && !linked(last, folder())) QSKIP("A link to a folder can't be made here");
        QTRY_VERIFY_WITH_TIMEOUT(glancelot::updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"7", QJsonObject{{"folder", last}, {"image", last + "/gone.png"}}}}; }).ok(), kWait);
        bool said = false;
        QString status;
        {
            ViewerController window;
            window.setWindowSlot(7);
            window.restoreWindow();
            said = QTest::qWaitFor([&] { status = window.status(); return status == before + shown + after; }, kWait);
        }
        if (name == "link") QVERIFY(QDir().rmdir(last) || QFile::remove(last)); // the link, not what is in it
        QVERIFY2(said, qPrintable(status));
        QJsonObject settings;
        QVERIFY(glancelot::readSettings(settings).ok());
        QCOMPARE(settings.value("windows").toObject().value("7").toObject().value("folder").toString(), last);
    }
    // Hebrew reads as before, and an emoji that is made of several stays whole.
    void otherNamesStayAsTheyAre() {
        for (const QString& name : QDir(folder()).entryList(QDir::Files)) {
            if (name == kPhoto) continue;
            QVERIFY(open(name));
            QCOMPARE(h->window->title(), name + kTitle);
            QTRY_VERIFY_WITH_TIMEOUT(says("filmstripList", name), kWait);
        }
    }
    void copyingGivesTheTrueName() {
        QVERIFY(open(kPhoto));
        QVERIFY(h->viewer.copyFilePath({path(kPhoto)}));
        QCOMPARE(QGuiApplication::clipboard()->text(), QDir::toNativeSeparators(path(kPhoto)));
    }
    void theQuestionNamesItAndMeansTheFile() {
        QVERIFY(open(kPhoto));
        QVERIFY(b1_followup::testFolder.allows(*h));
        QObject* flow = h->object("deleteFlow");
        focusCanvas(*h);
        h->viewer.trigger("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), kWait);
        const QStringList wanted = flow->property("requestPaths").toStringList();
        QCOMPARE(wanted.size(), 1); QCOMPARE(QFileInfo(wanted.first()).fileName(), kPhoto);
        QTRY_VERIFY_WITH_TIMEOUT(says("deleteTargets", kPhotoShown), kWait);
        const QString found = unusual();
        QMetaObject::invokeMethod(flow, "closeConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && flow->property("phase").toString().isEmpty(), kWait);
        QVERIFY2(found.isEmpty(), qPrintable(found));
        QVERIFY(QFileInfo::exists(path(kPhoto)));
    }
};

QTEST_MAIN(DisplayNamesUiTests)
#include "display_names_ui_tests.moc"
