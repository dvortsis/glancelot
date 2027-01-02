// LONG-PATHS: what the delete, move and rename dialogs say about a path that Windows can't handle safely, through the shipped
// Main.qml and the real services. Nothing here is ever confirmed, and the trash only counts.
#include "glancelot/copy_move_service.hpp"
#include "ui_test_support.hpp"
#include "system_path_test_support.hpp"

using namespace glancelot;

namespace {
struct CountingTrash final : TrashBackend {
    int* calls;
    explicit CountingTrash(int* count) : calls(count) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++*calls; return {target.path, DeleteOutcome::Trashed, {}}; }
};
QString deepen(QString path, int length) { // folders inside `path`, up to `length` characters
    while (path.size() < length) {
        path += '/' + QString(std::min<int>(80, std::max<int>(1, length - int(path.size()) - 1)), 'n');
        if (!pathtest::makeFolder(path)) return {};
    }
    return path;
}
QStringList textsIn(QQuickItem* item) { // every text on screen inside `item`
    QStringList texts;
    if (!item || !item->isVisible()) return texts;
    if (const QVariant text = item->property("text"); text.isValid() && !text.toString().isEmpty()) texts << text.toString();
    for (QQuickItem* child : item->childItems()) texts << textsIn(child);
    return texts;
}
QQuickItem* fieldWith(QQuickItem* item, const QString& text) {
    if (!item->isVisible()) return nullptr;
    if (item->inherits("QQuickTextInput") && item->property("text").toString() == text) return item;
    for (QQuickItem* child : item->childItems()) if (QQuickItem* found = fieldWith(child, text)) return found;
    return nullptr;
}
}

class LongPathsUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    void deleting() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString deep = deepen(root.path(), 240), longPhoto = deep + '/' + QString(40, 'p') + ".png", odd = root.path("trip./a.png");
        const QString album = root.path("album"), shut = root.path("shut");
        const QString day(249 - album.size(), 'd'), inside = day + '/' + QString(40, 'q') + ".png"; // the folder fits, the photo in it doesn't
        QVERIFY(!deep.isEmpty() && pathtest::write(longPhoto, "1") && pathtest::makeFolder(root.path("trip.")) && pathtest::write(odd, "1"));
        QVERIFY(pathtest::makeFolder(album) && pathtest::makeFolder(album + '/' + day) && pathtest::write(album + '/' + inside, "1"));
        QVERIFY(pathtest::makeFolder(shut) && pathtest::makeFolder(shut + "/closed"));
        const pathtest::Closed closed(shut + "/closed");
        int calls = 0;
        Harness h(std::make_unique<CountingTrash>(&calls)); QVERIFY(h.window); h.window->resize(1180, 780);
        auto* flow = h.object("deleteFlow"); QVERIFY(flow);
        QVERIFY(QMetaObject::invokeMethod(flow, "request", Q_ARG(QVariant, QVariant(QStringList{longPhoto, odd, album, shut})), Q_ARG(QVariant, "grid"), Q_ARG(QVariant, root.path())));
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "deleteRejected") && named(h.window, "deleteRejected")->isVisible(), 10000);
        const QStringList texts = textsIn(named(h.window, "deleteRejected"));
        const QString all = texts.join('\n');
        QVERIFY2(texts.contains("Its path is too long for the Recycle Bin. Shorten the name of a folder above it, then try again."), qPrintable(all));
        QVERIFY2(texts.contains("A name in its path ends in a dot or a space. Rename it with the app or system that made it, then try again."), qPrintable(all));
        const QString shortened = inside.left(40) + u'…' + QDir::toNativeSeparators(inside).right(49);
        QVERIFY2(texts.contains("The path of “" + shortened + "” in it is too long for the Recycle Bin. Shorten a folder name in that path, then try again."), qPrintable(all));
        if (closed.valid()) QVERIFY2(texts.contains("Not everything in it could be checked, so it can't be moved. Make sure you can open every folder in it, then try again."), qPrintable(all));
        QCOMPARE(calls, 0);
    }
    void moving() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString deep = deepen(root.path(), 240), longPhoto = deep + '/' + QString(40, 'p') + ".png", odd = root.path("trip./a.png");
        QVERIFY(!deep.isEmpty() && pathtest::write(longPhoto, "1") && pathtest::makeFolder(root.path("trip.")) && pathtest::write(odd, "1")
                && pathtest::makeFolder(root.path("trip./day")) && pathtest::makeFolder(root.path("target")));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        auto* flow = h.object("transferFlow"); QVERIFY(flow);
        // As paste() does it, without the clipboard.
        flow->setProperty("request", QVariantMap{{"paths", QStringList{longPhoto, odd, root.path("trip./day")}}, {"destination", root.path("target")}, {"move", true}});
        flow->setProperty("phase", "planning");
        QVERIFY(QMetaObject::invokeMethod(flow, "plan"));
        QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "transferRejected") && named(h.window, "transferRejected")->isVisible(), 15000);
        const QStringList texts = textsIn(named(h.window, "transferRejected"));
        const QString all = texts.join('\n');
        QVERIFY2(texts.contains("Its path is too long to move it. Copy it, or shorten the name of a folder above it, then try again."), qPrintable(all));
        QVERIFY2(texts.contains("A name in its path ends in a dot or a space, so it can't be moved. Copy it instead."), qPrintable(all));
        QVERIFY2(texts.contains("A name in its path or the destination ends in a dot or a space. Rename it with the app or system that made it, then try again."), qPrintable(all));
        QVERIFY(pathtest::exists(longPhoto) && pathtest::exists(odd));
    }
    void renaming() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString deep = deepen(root.path(), 240), longPhoto = deep + '/' + QString(40, 'p') + ".png", photo = deep + "/a.png";
        QVERIFY(!deep.isEmpty() && pathtest::write(longPhoto, "1") && pathtest::write(photo, "2"));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        auto* flow = h.object("renameFlow"); QVERIFY(flow);
        const auto error = [&] { auto* label = named(h.window, "renameError"); return label && label->isVisible() ? label->property("text").toString() : QString(); };
        const auto confirm = [&] { return named(h.window, "renameConfirm"); };
        // The reason is there at once, before anything is typed.
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, longPhoto)));
        QTRY_COMPARE_WITH_TIMEOUT(error(), QString("The path is too long to rename this here. Shorten the name of a folder above it, then try again."), 10000);
        QQuickItem* field = fieldWith(h.window->contentItem(), QString(40, 'p') + ".png");
        QVERIFY(field);
        field->setProperty("text", "new.png");
        QVERIFY(error().startsWith("The path is too long"));
        QVERIFY(!confirm()->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(flow, "executeRename", Q_ARG(QVariant, true))); // even so, nothing is renamed
        QVERIFY(pathtest::exists(longPhoto) && !pathtest::exists(deep + "/new.png"));
        QTRY_VERIFY_WITH_TIMEOUT(!flow->property("modal").toBool(), 10000);

        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, photo)));
        QTRY_VERIFY_WITH_TIMEOUT(field = fieldWith(h.window->contentItem(), "a.png"), 10000);
        field->setProperty("text", QString(QString(40, 'b') + ".png"));
        QCOMPARE(error(), QString("This name makes the path too long. Choose a shorter one."));
        QVERIFY(!confirm()->isEnabled());
        field->setProperty("text", "b.png");
        QCOMPARE(error(), QString());
        QVERIFY(confirm()->isEnabled());
    }
};

QTEST_MAIN(LongPathsUiTests)
#include "long_paths_ui_tests.moc"
