// OPEN-FILTER-STRINGS: the Open dialog and every text that names formats agree with the file types that folders show.
// The file types are found by asking isSupportedImage() about every short extension, not by reading the list behind it.
// Screenshots go to GLANCELOT_OPEN_FILTER_EVIDENCE when it names a directory.
#include "startup_intent.hpp"
#include "ui_test_support.hpp"
#include "glancelot/navigation.hpp"
#include <QAccessible>
#include <QCommandLineParser>
#include <QFile>
#include <functional>

namespace {
constexpr int kWait = 15000;

QStringList supportedExtensions() { // lower case, without the dot
    static const QStringList all = [] {
        QStringList found;
        const std::string characters = "abcdefghijklmnopqrstuvwxyz0123456789";
        std::function<void(const std::string&)> visit = [&](const std::string& start) {
            if (!start.empty() && glancelot::isSupportedImage("x." + start)) found << QString::fromStdString(start);
            if (start.size() < 4) for (const char c : characters) visit(start + c);
        };
        visit({});
        found.sort();
        return found;
    }();
    return all;
}
// What a sentence has to call each file type. A new type without a name here fails the test.
QString formatName(const QString& extension) {
    static const QHash<QString, QString> names{{"jpg", "JPEG"}, {"jpeg", "JPEG"}, {"png", "PNG"}, {"apng", "PNG"}, {"gif", "GIF"},
        {"webp", "WebP"}, {"tif", "TIFF"}, {"tiff", "TIFF"}, {"bmp", "BMP"}, {"tga", "TGA"}, {"ico", "ICO"}};
    if (glancelot::imageCategory("x." + extension.toStdString()) == glancelot::ImageFormatCategory::Raw) return "camera RAW";
    return names.value(extension, "no name for " + extension);
}
QStringList formatNames() {
    QStringList all;
    for (const auto& extension : supportedExtensions()) all << formatName(extension);
    all.removeDuplicates();
    return all;
}
QStringList patternsOf(const QString& filter) { // "Photos (*.jpg *.png)"
    return filter.mid(filter.lastIndexOf('(') + 1).chopped(1).split(' ');
}
// Empty if the sentence names every format; otherwise what is missing.
QString missingFormats(const QString& sentence) {
    QStringList missing;
    for (const auto& name : formatNames()) if (!sentence.contains(name)) missing << name;
    return missing.isEmpty() ? QString() : missing.join(", ") + " missing in: " + sentence;
}
// Empty if a sentence that gives examples gives them right: no list, and RAW as well as JPEG and PNG.
QString exampleProblem(const QString& sentence) {
    for (const char* wanted : {"JPEG", "PNG", "camera RAW"}) if (!sentence.contains(wanted)) return QString("no \"%1\" in: %2").arg(wanted, sentence);
    return {};
}
} // namespace

class OpenFilterUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    static QObject* openDialog(Harness& h) {
        for (auto* object : h.window->findChildren<QObject*>())
            if (object->property("nameFilters").isValid() && object->property("title").toString() == "Open a photo") return object;
        return nullptr;
    }
    static QStringList listedFiles(Harness& h) {
        QStringList files;
        auto* list = h.window->findChild<QQuickItem*>("fileDialogListView"); // by owner: the dialog can have a window of its own
        auto* model = list ? list->property("model").value<QObject*>() : nullptr;
        for (int row = 0; model && row < model->property("count").toInt(); ++row) {
            QVariant name;
            QMetaObject::invokeMethod(model, "get", Q_RETURN_ARG(QVariant, name), Q_ARG(int, row), Q_ARG(QString, QString("fileName")));
            files << name.toString();
        }
        files.sort();
        return files;
    }
    static bool shot(QQuickWindow* window, const char* name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_OPEN_FILTER_EVIDENCE");
        return folder.isEmpty() || window->grabWindow().save(QDir(folder).filePath(QString(name) + ".png"));
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QVERIFY(supportedExtensions().contains("jpg") && supportedExtensions().contains("cr2"));
    }
    void init() { config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { config.reset(); }

    void theDialogOffersEverySupportedPhoto() {
        Harness h; QVERIFY(h.window);
        auto* dialog = openDialog(h); QVERIFY(dialog);
        const auto filters = dialog->property("nameFilters").toStringList();
        QCOMPARE(filters.size(), 2);
        QStringList wanted, patterns = patternsOf(filters[0]);
        for (const auto& extension : supportedExtensions()) wanted << "*." + extension << "*." + extension.toUpper(); // both, for Linux
        wanted.sort(); patterns.sort();
        QCOMPARE(patterns, wanted);
        QCOMPARE(patternsOf(filters[1]), QStringList{"*"});
    }
    // Qt's own dialog, which Linux without a desktop's dialog uses too. It tells upper and lower case apart everywhere.
    void theDialogListsPhotosInUpperCaseToo() {
        QTemporaryDir folder; QVERIFY(folder.isValid());
        const QStringList photos{"a.JPG", "b.jpeg", "c.CR2", "d.tif", "e.WEBP", "f.dng"};
        for (const auto& name : photos + QStringList{"notes.txt"}) { QFile file(folder.filePath(name)); QVERIFY(file.open(QIODevice::WriteOnly)); }
        Harness h; QVERIFY(h.window);
        h.window->resize(1180, 780);
        auto* dialog = openDialog(h); QVERIFY(dialog);
        QVERIFY(dialog->setProperty("currentFolder", QUrl::fromLocalFile(folder.path())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_COMPARE_WITH_TIMEOUT(listedFiles(h), photos, kWait);
        QVERIFY(shot(h.window->findChild<QQuickItem*>("fileDialogListView")->window(), "dialog"));
        QMetaObject::invokeMethod(dialog, "close");
    }
    void theEmptyStateGivesTrueExamples() {
        Harness h; QVERIFY(h.window);
        auto* hint = named(h.window, "emptyStateHint"); QVERIFY(hint);
        QCOMPARE(exampleProblem(hint->property("text").toString()), QString());
        QCOMPARE(h.viewer.status(), QString("Open a photo to begin."));
        auto* toast = named(h.window, "statusToast"); QVERIFY(toast);
        QVERIFY(toast->property("defaultHint").toBool()); // Main.qml knows the text, and doesn't say the same thing twice
        QVERIFY(!toast->isVisible());
        QVERIFY(shot(h.window, "empty"));
    }
    // At the smallest window and normal text size, the bars cover none of it.
    void theEmptyStateFitsTheSmallestWindow() {
        Harness h; QVERIFY(h.window);
        h.window->resize(540, 360);
        auto* state = named(h.window, "emptyState"); auto* hint = named(h.window, "emptyStateHint"); QVERIFY(state && hint);
        const auto pane = [&](const char* name) { return h.window->property("workspace").toMap().value(name).toMap(); };
        const auto top = [&] { return state->mapToScene({0, 0}).y(); };
        const auto bottom = [&] { return hint->mapToScene({0, hint->height()}).y(); };
        QTRY_COMPARE_WITH_TIMEOUT(pane("statusbar").value("y").toDouble() + pane("statusbar").value("height").toDouble(), 360.0, kWait);
        const double from = pane("topbar").value("y").toDouble() + pane("topbar").value("height").toDouble(), to = pane("statusbar").value("y").toDouble();
        QVERIFY(from > 0 && to < 360 && hint->isVisible());
        QTRY_VERIFY2_WITH_TIMEOUT(top() >= from && bottom() <= to, qPrintable(QString("%1 to %2, between bars at %3 and %4").arg(top()).arg(bottom()).arg(from).arg(to)), kWait);
        QCOMPARE(hint->property("lineCount").toInt(), 1);
        QVERIFY(shot(h.window, "smallest"));
    }
    void anotherFileIsExplained() {
        QTemporaryDir folder; QVERIFY(folder.isValid());
        const QString photo = folder.filePath("photo.png"), path = folder.filePath("100%1 %2.txt"); // looks like a place for a word
        { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("text"); }
        { QImage image(40, 30, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(photo)); }
        Harness h; QVERIFY(h.window);
        h.window->resize(1180, 780);
        h.viewer.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), kWait);
        h.viewer.trigger("grid");
        auto* grid = named(h.window, "photoGrid"); QVERIFY(grid);
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 2, kWait);
        const int row = h.fileGrid.rowOf(path);
        QCOMPARE(h.fileGrid.kindAt(row), QString("file"));
        const auto cell = [&]() -> QQuickItem* {
            for (auto* item : namedAll(h.window, "photoGridCell")) if (item->isVisible() && item->property("path").toString() == h.fileGrid.pathAt(row)) return item;
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(cell(), kWait);
        auto* spoken = QAccessible::queryAccessibleInterface(cell()); QVERIFY(spoken);
        QCOMPARE(missingFormats(spoken->text(QAccessible::Description)), QString());
        QVERIFY(QMetaObject::invokeMethod(grid, "select", Q_ARG(QVariant, row), Q_ARG(QVariant, QVariant())));
        QVERIFY(QMetaObject::invokeMethod(grid, "activate"));
        const QString notice = grid->property("noticeText").toString();
        QVERIFY2(notice.contains("100%1 %2.txt"), qPrintable(notice));
        QCOMPARE(missingFormats(notice), QString());
        auto* timer = grid->findChild<QObject*>("gridNoticeTimer"); QVERIFY(timer);
        QCOMPARE(timer->property("interval").toInt(), int(60 * notice.size())); // time to read it
        QVERIFY(shot(h.window, "notice"));
        h.viewer.open(path); // as when it is dropped on the window
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.status().contains("this type of file"), qPrintable(h.viewer.status()), kWait);
        QCOMPARE(exampleProblem(h.viewer.status()), QString());
    }
    void settingsHaveNoAlphaSection() {
        Harness h; QVERIFY(h.window);
        auto* settings = h.object("settingsDialog"); QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settings, "openSection", Q_ARG(QVariant, QString("about")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("opened").toBool(), kWait);
        bool about = false;
        QList<QQuickItem*> items{h.window->contentItem()};
        for (qsizetype i = 0; i < items.size(); ++i) {
            items << items.at(i)->childItems();
            const QString text = items.at(i)->property("text").toString();
            about = about || text.contains("SIL Open Font License");
            QVERIFY2(!text.contains("alpha", Qt::CaseInsensitive) && !text.contains("JPEG and PNG"), qPrintable(text));
        }
        QVERIFY(about); // the page was there to look at
        QVERIFY(h.object("settingsSearch")->setProperty("text", "early alpha"));
        QVariant matches;
        QVERIFY(QMetaObject::invokeMethod(settings, "sectionMatches", Q_RETURN_ARG(QVariant, matches), Q_ARG(QVariant, QString("about"))));
        QVERIFY(!matches.toBool());
    }
    void theHelpTextNamesNoFormat() {
        QCommandLineParser parser;
        glancelot::startup::configure(parser);
        const QString help = parser.helpText();
        QVERIFY(help.contains("photo viewer"));
        for (const char* old : {"alpha", "JPEG"}) QVERIFY2(!help.contains(old, Qt::CaseInsensitive), qPrintable(help));
    }
};
QTEST_MAIN(OpenFilterUiTests)
#include "open_filter_ui_tests.moc"
