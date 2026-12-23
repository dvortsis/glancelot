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
#include <QGenericPlugin>
class OtherKindPlugin final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "keys.json")
public:
    QObject* create(const QString&, const QString&) override {
        note(OWN_PLUGINS_NAME);
        QFile folder(qEnvironmentVariable("OWN_PLUGINS_LOG") + ".folder"); // the first one that Qt searches during startup
        if (folder.open(QIODevice::WriteOnly)) folder.write(QCoreApplication::libraryPaths().value(0).toUtf8());
        return new QObject;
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

#else
#include <QtTest>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QPluginLoader>
#include <QProcess>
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
    static void pictures() {
        QTest::addColumn<QString>("picture");
        for (const char* name : {"picture.tif", "picture.png", "picture.bmp"}) QTest::newRow(name) << QString(name);
    }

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
        auto values = environment();
        if (platform == "xcb") {
            if (display.isEmpty()) QSKIP("Xvfb is not installed");
            values.insert("QT_QPA_PLATFORM", platform);
            values.insert("DISPLAY", display);
            values.insert("LIBGL_ALWAYS_SOFTWARE", "1");
            values.remove("WAYLAND_DISPLAY");
        }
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
};

QTEST_GUILESS_MAIN(OwnPluginsTests)
#endif

#include "own_plugins_tests.moc"
