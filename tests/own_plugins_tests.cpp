// OWN-PLUGINS-FIRST: the viewer and the decoder use the image plugins that ship with the app, also when QT_PLUGIN_PATH
// names another folder, and the viewer still finds plugins of other kinds there. cmake/OwnPluginsTests.cmake builds this
// file as the plugins of that other folder, which note each use in a log, and as the test.
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

namespace {
[[maybe_unused]] void note(const QByteArray& what) {
    QFile log(qEnvironmentVariable("OWN_PLUGINS_LOG"));
    if (log.open(QIODevice::Append))
        log.write(what + " in " + QFileInfo(QCoreApplication::applicationFilePath()).baseName().toUtf8() + "\n");
}
}

#if defined(OWN_PLUGINS_IMAGEFORMATS)
#include <QImageIOPlugin>
#include <QList>
class OtherImageHandler final : public QImageIOHandler { // only stands in for a reader
public:
    bool canRead() const override { return true; }
    bool read(QImage*) override { return false; }
};
class OtherImagePlugin final : public QImageIOPlugin { // first: TIFF; second: PNG and BMP; third: a key of its own, and any content
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "keys.json")
public:
    OtherImagePlugin() { note(OWN_PLUGINS_NAME); }
    Capabilities capabilities(QIODevice* device, const QByteArray& format) const override {
        const QByteArray name = OWN_PLUGINS_NAME;
        const auto formats = name == "first" ? QList<QByteArray>{"tiff", "tif"} : name == "second" ? QList<QByteArray>{"png", "bmp"} : QList<QByteArray>{"ownpluginstest"};
        if (!format.isEmpty()) return formats.contains(format) ? CanRead : Capabilities();
        if (!device) return {};
        const auto start = device->peek(4);
        const bool fits = name == "first" ? start == QByteArray("II*\0", 4) : name == "second" ? start == "\x89PNG" || start.startsWith("BM") : true;
        return fits ? CanRead : Capabilities();
    }
    QImageIOHandler* create(QIODevice* device, const QByteArray& format) const override {
        auto* handler = new OtherImageHandler;
        handler->setDevice(device);
        handler->setFormat(format);
        return handler;
    }
};

#elif defined(OWN_PLUGINS_GENERIC)
#include <QAccessible>
#include <QGenericPlugin>
#include <QLibrary>
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>
#include <cstdio>
#include <qpa/qwindowsysteminterface.h>
// Inside the viewer, for lateLookups(): switches the screen-reader interface on, presses Ctrl+O, and notes the file dialog.
class Driver final : public QObject {
    QTimer timer;
    bool pressed = false;
public:
    Driver() {
        std::fputs("own-plugins: started\n", stderr);
        std::fflush(stderr);
        connect(&timer, &QTimer::timeout, this, [this] { step(); });
        timer.start(100);
    }
    void step() {
        auto* window = QGuiApplication::focusWindow();
        if (!pressed) {
            if (!window) {
                for (auto* candidate : QGuiApplication::topLevelWindows()) if (candidate->isVisible()) candidate->requestActivate();
                return;
            }
            pressed = true;
            QAccessible::setActive(true);
            if (auto* root = QAccessible::queryAccessibleInterface(window)) root->childCount();
            QWindowSystemInterface::handleKeyEvent(window, QEvent::KeyPress, Qt::Key_O, Qt::ControlModifier, "\x0f");
            QWindowSystemInterface::handleKeyEvent(window, QEvent::KeyRelease, Qt::Key_O, Qt::ControlModifier, "\x0f");
            return;
        }
        for (auto* parent : QGuiApplication::topLevelWindows())
            for (auto* child : parent->findChildren<QObject*>())
                if (child->inherits("QQuickFileDialogImpl") && child->property("visible").toBool()) {
                    note("dialog");
                    timer.stop();
                    return;
                }
    }
};
class OtherKindPlugin final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "keys.json")
public:
    QObject* create(const QString&, const QString&) override {
        note(OWN_PLUGINS_NAME);
        QFile folder(qEnvironmentVariable("OWN_PLUGINS_LOG") + ".folder"); // the first one that Qt searches during startup
        if (folder.open(QIODevice::WriteOnly)) folder.write(QCoreApplication::libraryPaths().value(0).toUtf8());
        if (qEnvironmentVariableIsSet("OWN_PLUGINS_OUT")) { // once the window is there
            auto* look = new QTimer;
            QObject::connect(look, &QTimer::timeout, look, [look] {
                if (QGuiApplication::topLevelWindows().isEmpty()) return;
                look->stop();
                for (const char* name : {"QT_OPENGL_DLL", "QT_VULKAN_LIB", "QML_DISK_CACHE"}) if (qEnvironmentVariableIsSet(name)) note(name);
                if (QLibrary("ownpluginstest_folder").load()) note("another library");
                note("looked");
            });
            look->start(50);
            return look;
        }
        if (qEnvironmentVariableIsSet("OWN_PLUGINS_KEPT")) { // what a program that is opened from the viewer gets
            auto* look = new QTimer;
            QObject::connect(look, &QTimer::timeout, look, [look] {
                if (qEnvironmentVariable("QT_QPA_PLATFORM_PLUGIN_PATH") != qEnvironmentVariable("OWN_PLUGINS_KEPT") || qEnvironmentVariable("QT_LOAD_TESTABILITY") != "1") return;
                note("environment");
                look->stop();
            });
            look->start(50);
            return look;
        }
        return qEnvironmentVariableIsSet("OWN_PLUGINS_DRIVE") ? new Driver : new QObject;
    }
};

#elif defined(OWN_PLUGINS_PLATFORMINPUTCONTEXTS)
#include <qpa/qplatforminputcontext.h>
#include <qpa/qplatforminputcontextplugin_p.h>
class OtherInputPlugin final : public QPlatformInputContextPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformInputContextFactoryInterface_iid FILE "keys.json")
public:
    QPlatformInputContext* create(const QString&, const QStringList&) override { note(OWN_PLUGINS_NAME); return new QPlatformInputContext; }
};

#elif defined(OWN_PLUGINS_PLATFORMS)
#include <qpa/qplatformintegrationplugin.h>
class OtherPlatformPlugin final : public QPlatformIntegrationPlugin { // a key that isn't shipped. It notes that it was asked, and leaves the work to the next one
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformIntegrationFactoryInterface_iid FILE "keys.json")
public:
    QPlatformIntegration* create(const QString&, const QStringList&) override { note(OWN_PLUGINS_NAME); return nullptr; }
};

#else
#include <QtTest>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QPluginLoader>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

class OwnPluginsTests final : public QObject {
    Q_OBJECT
    QTemporaryDir work;
    QProcess xvfb;
    QString display;

    QString logPath() const { return work.filePath("log.txt"); }
    static QByteArray contents(const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    // Which plugins of the other folder were used, and by which program.
    QStringList log() const {
        auto lines = QString::fromUtf8(contents(logPath())).split('\n', Qt::SkipEmptyParts);
        lines.sort();
        lines.removeDuplicates();
        return lines;
    }
    QProcessEnvironment environment() const {
        auto values = QProcessEnvironment::systemEnvironment();
        values.insert("QT_PLUGIN_PATH", QDir::toNativeSeparators(OWN_PLUGINS_FOLDER));
        values.insert("QT_QPA_PLATFORM", "offscreen"); // never on the user's screen
        values.insert("QT_QPA_GENERIC_PLUGINS", "ownpluginstest"); // Qt loads these while the application object starts
        values.insert("QT_IM_MODULE", "ownpluginstest");
        values.remove("QT_IM_MODULES");
        values.insert("OWN_PLUGINS_LOG", logPath());
        values.insert("GLANCELOT_CONFIG_DIR", work.filePath("config"));
        return values;
    }
    void usePlatform(QProcessEnvironment& values, const QString& platform) const {
        if (platform != "xcb") return;
        values.insert("QT_QPA_PLATFORM", platform);
        values.insert("DISPLAY", display); // the test's own Xvfb
        values.insert("LIBGL_ALWAYS_SOFTWARE", "1");
        values.remove("WAYLAND_DISPLAY");
    }
    static void pictures() {
        QTest::addColumn<QString>("picture");
        for (const char* name : {"picture.tif", "picture.png", "picture.bmp"}) QTest::newRow(name) << QString(name);
    }
    struct Ended { int code; QByteArray errors; };
    static Ended run(const QProcessEnvironment& values, const QStringList& arguments, const QString& folder = {}) {
        QProcess process;
        if (!folder.isEmpty()) process.setWorkingDirectory(folder);
        process.setProcessEnvironment(values);
        process.start(QStringLiteral(GLANCELOT_APP_PATH), arguments);
        const bool finished = process.waitForFinished(60000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        return {finished && process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1, process.readAllStandardError()};
    }
    // The stand-in comes first, and the app's own plugin does the work if it isn't found.
    static void askForOtherPlatform(QProcessEnvironment& values) { values.insert("QT_QPA_PLATFORM", "ownpluginstest;offscreen"); }

private slots:
    void initTestCase() {
        QVERIFY(work.isValid());
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        for (const char* name : {"tif", "png", "bmp"}) {
            QVERIFY(QDir(work.path()).mkpath(name));
            QVERIFY(image.save(work.filePath(QStringLiteral("%1/picture.%1").arg(name))));
        }
#ifdef Q_OS_LINUX
        if (const auto program = QStandardPaths::findExecutable("Xvfb"); !program.isEmpty()) {
            xvfb.start(program, {"-displayfd", "1", "-screen", "0", "1280x900x24", "-nolisten", "tcp"});
            QByteArray number;
            while (!number.contains('\n') && xvfb.waitForReadyRead(30000)) number += xvfb.readAllStandardOutput();
            QVERIFY2(number.contains('\n'), xvfb.readAllStandardError().constData());
            display = ":" + QString::fromLatin1(number.trimmed());
        }
#endif
    }
    void cleanupTestCase() {
        if (xvfb.state() == QProcess::NotRunning) return;
        xvfb.terminate();
        if (!xvfb.waitForFinished(10000)) { xvfb.kill(); xvfb.waitForFinished(10000); }
    }
    void init() { QFile::remove(logPath()); QFile::remove(logPath() + ".folder"); }

    // Qt accepts the other folder's image plugins, so their absence from the logs below means something.
    void otherImagePluginsLoad() {
        qputenv("OWN_PLUGINS_LOG", QFile::encodeName(logPath()));
        for (const auto& file : QDir(OWN_PLUGINS_FOLDER "/imageformats").entryInfoList(QDir::Files)) {
            if (!QLibrary::isLibrary(file.fileName())) continue;
            QPluginLoader loader(file.filePath());
            QVERIFY2(loader.instance(), qPrintable(loader.errorString()));
        }
        qunsetenv("OWN_PLUGINS_LOG");
        QCOMPARE(log(), QStringList({"first in own_plugins_tests", "second in own_plugins_tests", "third in own_plugins_tests"}));
    }

    void decoder_data() { pictures(); }
    void decoder() {
        QFETCH(QString, picture);
        const auto path = work.filePath(QFileInfo(picture).suffix() + "/" + picture);
        QProcess process;
        process.setProcessEnvironment(environment());
        process.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--thumbnail-server"});
        QVERIFY(process.waitForStarted(30000));
        process.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", path}, {"edge", 64}}).toJson(QJsonDocument::Compact) + '\n');
        process.closeWriteChannel();
        const bool finished = process.waitForFinished(30000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        QVERIFY(finished);
        const auto output = process.readAllStandardOutput();
        const auto reply = QJsonDocument::fromJson(output.left(output.indexOf('\n'))).object();
        QCOMPARE(log(), QStringList());
        QCOMPARE(reply.value("phase").toString(), QStringLiteral("thumb"));
    }

    // The viewer reads images in its own process too: its icons, animations, metadata. Its decoders inherit the variable.
    void viewer_data() {
        QTest::addColumn<QString>("platform");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("picture");
        for (const char* mode : {"--no-resume", "--safe-mode"}) {
            for (const char* picture : {"picture.tif", "picture.png", "picture.bmp"})
                QTest::addRow("offscreen %s %s", mode, picture) << "offscreen" << mode << picture;
#ifdef Q_OS_LINUX
            QTest::addRow("xcb %s", mode) << "xcb" << mode << "picture.png";
#endif
        }
    }
    void viewer() {
        QFETCH(QString, platform);
        QFETCH(QString, mode);
        QFETCH(QString, picture);
        if (platform == "xcb" && display.isEmpty()) QSKIP("Xvfb is not installed");
        auto values = environment();
        usePlatform(values, platform);
        QProcess process;
        process.setProcessEnvironment(values);
        const auto reportPath = work.filePath("report.json");
        QFile::remove(reportPath);
        process.start(QStringLiteral(GLANCELOT_APP_PATH), {mode, "--report", reportPath, "--quit-after", "2500", work.filePath(QFileInfo(picture).suffix() + "/" + picture)});
        const bool finished = process.waitForFinished(60000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        QVERIFY(finished);
        QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());
        QCOMPARE(log(), QStringList({"generic in glancelot", "input in glancelot"}));
        const auto folder = QString::fromUtf8(contents(logPath() + ".folder"));
        QVERIFY2(QFileInfo(folder) == QFileInfo(QStringLiteral(OWN_PLUGINS_SHIPPED)), qPrintable(folder));
        const auto report = QJsonDocument::fromJson(contents(reportPath)).object();
        QCOMPARE(QFileInfo(report.value("image_path").toString()).fileName(), picture);
        QVERIFY(report.value("decoded_ms").toDouble(-1) >= 0);
    }

    // The folder for platform plugins is left out, whether or not QT_PLUGIN_PATH is there as well, and stays in the environment.
    void platformPlugin_data() {
        QTest::addColumn<bool>("both");
        QTest::newRow("alone") << false;
        QTest::newRow("with QT_PLUGIN_PATH") << true;
    }
    void platformPlugin() {
        QFETCH(bool, both);
        auto values = environment();
        askForOtherPlatform(values);
        values.insert("QT_QPA_PLATFORM_PLUGIN_PATH", QDir::toNativeSeparators(OWN_PLUGINS_PLATFORM_FOLDER));
        values.insert("OWN_PLUGINS_KEPT", values.value("QT_QPA_PLATFORM_PLUGIN_PATH"));
        values.insert("QT_LOAD_TESTABILITY", "1");
        values.insert("QT_FORCE_STDERR_LOGGING", "1");
        if (!both) values.remove("QT_PLUGIN_PATH");
        const auto ended = run(values, {"--no-resume", "--quit-after", "2500", work.filePath("png/picture.png")});
        QVERIFY2(ended.code == 0, ended.errors.constData());
        QCOMPARE(log(), both ? QStringList({"environment in glancelot", "generic in glancelot", "input in glancelot"}) : QStringList());
        QVERIFY2(!ended.errors.contains("qttestability"), ended.errors.constData()); // Qt would say that it can't load it
    }
    // What Qt would read later stays out for as long as the app runs, and libraries come from the app and the system.
    void leftOutForTheRun() {
        const QDir folder(work.filePath("working")); QVERIFY(QDir().mkpath(folder.path()));
        int copied = 0;
        for (const auto& file : QDir(OWN_PLUGINS_FOLDER "/generic").entryInfoList(QDir::Files)) {
            if (QLibrary::isLibrary(file.fileName()) && QFile::copy(file.filePath(), folder.filePath("ownpluginstest_folder." + file.suffix()))) ++copied;
        }
        QVERIFY(copied > 0);
        auto values = environment();
        values.insert("OWN_PLUGINS_OUT", "1");
        for (const char* name : {"QT_OPENGL_DLL", "QT_VULKAN_LIB"}) values.insert(name, "ownpluginstest_missing");
        values.insert("QML_DISK_CACHE", "aot");
        const auto ended = run(values, {"--no-resume", "--quit-after", "2500", work.filePath("png/picture.png")}, folder.path());
        QVERIFY2(ended.code == 0, ended.errors.constData());
        QCOMPARE(log(), QStringList({"generic in glancelot", "input in glancelot", "looked in glancelot"}));
    }
    // Files and the values of other options are no options of Qt.
    void onlyQtsOptionsReachQt_data() {
        QTest::addColumn<QStringList>("arguments");
        const QString picture = work.filePath("png/picture.png");
        QTest::newRow("-plugin among the files") << QStringList{"--", picture, "-plugin", "ownpluginstest"};
        QTest::newRow("-platform among the files") << QStringList{"--", picture, "-platform", "ownpluginstest_missing"};
        QTest::newRow("-testability among the files") << QStringList{"--", picture, "-testability"};
        QTest::newRow("-testability as a value") << QStringList{"--theme", "-testability", picture};
        QTest::newRow("-testability as a value of Qt") << QStringList{"-name", "-testability", picture};
    }
    void onlyQtsOptionsReachQt() {
        QFETCH(QStringList, arguments);
        auto values = environment();
        values.remove("QT_QPA_GENERIC_PLUGINS");
        values.insert("QT_FORCE_STDERR_LOGGING", "1");
        const auto ended = run(values, QStringList{"--no-resume", "--quit-after", "1500"} + arguments);
        QVERIFY2(ended.code == 0, ended.errors.constData());
        QCOMPARE(log(), QStringList{"input in glancelot"});
        QVERIFY2(!ended.errors.contains("qttestability"), ended.errors.constData());
        QVERIFY2(!ended.errors.contains("not expecting values"), ended.errors.constData()); // --no-resume has none
    }
    void qtsOptionsStillWork() {
        auto values = environment();
        values.insert("QT_QPA_PLATFORM", "ownpluginstest_missing"); values.remove("QT_QPA_GENERIC_PLUGINS");
        const auto ended = run(values, {"-platform", "offscreen", "-plugin", "ownpluginstest", "--no-resume", "--quit-after", "1500", work.filePath("png/picture.png")});
        QVERIFY2(ended.code == 0, ended.errors.constData());
        QCOMPARE(log(), QStringList({"generic in glancelot", "input in glancelot"}));
    }
    void aNameWithADashOpens() {
        const QDir folder(work.filePath("dash")); QVERIFY(QDir().mkpath(folder.path()));
        QVERIFY(QFile::copy(work.filePath("png/picture.png"), folder.filePath("-plugin.png")));
        const auto ended = run(environment(), {"--no-resume", "--report", folder.filePath("report.json"), "--quit-after", "2500", "--", "-plugin.png"}, folder.path());
        QVERIFY2(ended.code == 0, ended.errors.constData());
        QCOMPARE(QFileInfo(QJsonDocument::fromJson(contents(folder.filePath("report.json"))).object().value("image_path").toString()).fileName(), QString("-plugin.png"));
    }
    // Nor does it come as an argument: it is no option, and among the files it is a file's name.
    void platformPluginArgument_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<int>("code");
        const QString folder = QDir::toNativeSeparators(OWN_PLUGINS_PLATFORM_FOLDER), picture = work.filePath("png/picture.png");
        QTest::newRow("as an option") << QStringList{"--no-resume", "--quit-after", "1500", "-platformpluginpath", folder, picture} << 2;
        QTest::newRow("with two dashes") << QStringList{"--no-resume", "--quit-after", "1500", "--platformpluginpath", folder, picture} << 2;
        QTest::newRow("among the files") << QStringList{"--no-resume", "--quit-after", "1500", "--", picture, "-platformpluginpath", folder} << 0;
    }
    void platformPluginArgument() {
        QFETCH(QStringList, arguments);
        QFETCH(int, code);
        auto values = environment();
        askForOtherPlatform(values);
        values.remove("QT_PLUGIN_PATH");
        const auto ended = run(values, arguments);
        QVERIFY2(ended.code == code, ended.errors.constData());
        QCOMPARE(log(), QStringList());
    }
    // The QML modules are the app's own as well. The stand-ins can't be loaded, so the window wouldn't open with them.
    void qmlModules_data() {
        QTest::addColumn<bool>("plugins");
        QTest::newRow("QML_IMPORT_PATH") << false;
        QTest::newRow("QML2_IMPORT_PATH") << false;
        QTest::newRow("QML_PLUGIN_PATH") << true;
    }
    void qmlModules() {
        QFETCH(bool, plugins);
        const auto write = [](const QString& path, const QByteArray& text) {
            QFile file(path);
            return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
        };
        const auto folder = work.filePath(plugins ? "qml-plugins" : "qml-modules");
        if (plugins) {
            for (const char* name : {"libqtquickcontrols2plugin.so", "qtquickcontrols2plugin.dll", "qtquickcontrols2plugind.dll"})
                QVERIFY(write(folder + "/" + name, "not a library"));
        } else {
            for (const char* name : {"Controls", "Layouts", "Dialogs"})
                QVERIFY(write(folder + "/QtQuick/" + name + "/qmldir", QByteArray("module QtQuick.") + name + "\nplugin ownpluginstest_missing\n"));
        }
        auto values = environment();
        for (const char* name : {"QML_IMPORT_PATH", "QML2_IMPORT_PATH", "QML_PLUGIN_PATH"}) values.remove(name);
        values.insert(QTest::currentDataTag(), QDir::toNativeSeparators(folder));
        const auto ended = run(values, {"--no-resume", "--quit-after", "1500", work.filePath("png/picture.png")});
        QVERIFY2(ended.code == 0, ended.errors.constData());
    }

    // What Qt looks up once the application object exists, with a file dialog open and a screen reader's interface on, it
    // looks up in the app's folder only. The kinds are printed, because they are what QT_PLUGIN_PATH can't add.
    void lateLookups_data() {
        QTest::addColumn<QString>("platform");
        QTest::newRow("offscreen") << "offscreen";
#ifdef Q_OS_LINUX
        QTest::newRow("xcb") << "xcb";
#endif
    }
    void lateLookups() {
        QFETCH(QString, platform);
        if (platform == "xcb" && display.isEmpty()) QSKIP("Xvfb is not installed");
        auto values = environment();
        usePlatform(values, platform);
        values.insert("OWN_PLUGINS_DRIVE", "1");
        values.insert("QT_DEBUG_PLUGINS", "1");
        values.insert("QT_FORCE_STDERR_LOGGING", "1");
        QProcess process;
        process.setProcessEnvironment(values);
        process.start(QStringLiteral(GLANCELOT_APP_PATH), {"--no-resume", "--quit-after", "8000", work.filePath("png/picture.png")});
        const bool finished = process.waitForFinished(60000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        QVERIFY(finished);
        const auto lines = QString::fromUtf8(process.readAllStandardError()).split('\n');
        const auto started = lines.indexOf(QRegularExpression("own-plugins: started\\s*"));
        QVERIFY(started >= 0);
        QStringList early, late, elsewhere;
        for (qsizetype i = 0; i < lines.size(); ++i) {
            static const QRegularExpression lookup("checking directory path \"?([^\"]+?)/([a-z]+)\"? ");
            const auto match = lookup.match(lines[i]);
            if (!match.hasMatch()) continue;
            auto& kinds = i < started ? early : late;
            if (!kinds.contains(match.captured(2))) kinds << match.captured(2);
            if (i > started && match.captured(1).endsWith("own-plugins")) elsewhere << lines[i].trimmed();
        }
        qInfo("During startup: %s", qPrintable(early.join(", ")));
        qInfo("Later: %s", qPrintable(late.join(", ")));
        QVERIFY(late.contains("imageformats"));
        QCOMPARE(elsewhere, QStringList());
        QCOMPARE(log(), QStringList({"dialog in glancelot", "generic in glancelot", "input in glancelot"}));
    }
};

QTEST_GUILESS_MAIN(OwnPluginsTests)
#endif

#include "own_plugins_tests.moc"
