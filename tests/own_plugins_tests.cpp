// OWN-PLUGINS-FIRST: the viewer and the decoder use the image plugins that ship with the app, also when QT_PLUGIN_PATH
// names another folder, and the viewer still finds plugins of other kinds there. cmake/OwnPluginsTests.cmake builds this
// file three times: as the two plugins of that other folder, which note each use in a log, and as the test.
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

namespace {
[[maybe_unused]] void note(const char* what) {
    QFile log(qEnvironmentVariable("OWN_PLUGINS_LOG"));
    if (log.open(QIODevice::Append))
        log.write(QByteArray(what) + " in " + QFileInfo(QCoreApplication::applicationFilePath()).baseName().toUtf8() + "\n");
}
}

#if defined(OWN_PLUGINS_IMAGEFORMATS)
#include <QImageIOPlugin>
class OtherTiffHandler final : public QImageIOHandler { // takes every TIFF and reads none
public:
    bool canRead() const override { setFormat("tiff"); return true; }
    bool read(QImage*) override { return false; }
};
class OtherTiffPlugin final : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "imageformats.json")
public:
    OtherTiffPlugin() { note("image"); }
    Capabilities capabilities(QIODevice* device, const QByteArray& format) const override {
        return format == "tiff" || (device && device->peek(4) == QByteArray("II*\0", 4)) ? CanRead : Capabilities();
    }
    QImageIOHandler* create(QIODevice* device, const QByteArray&) const override {
        auto* handler = new OtherTiffHandler;
        handler->setDevice(device);
        return handler;
    }
};

#elif defined(OWN_PLUGINS_GENERIC)
#include <QGenericPlugin>
class OtherKindPlugin final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "generic.json")
public:
    QObject* create(const QString&, const QString&) override { note("generic"); return new QObject; }
};

#else
#include <QtTest>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPluginLoader>
#include <QProcess>
#include <QTemporaryDir>

class OwnPluginsTests final : public QObject {
    Q_OBJECT
    QTemporaryDir work;
    QString picture;

    QString logPath() const { return work.filePath("log.txt"); }
    QByteArray log() const {
        QFile file(logPath());
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    void prepare(QProcess& process) const {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("QT_PLUGIN_PATH", QDir::toNativeSeparators(OWN_PLUGINS_FOLDER));
        environment.insert("QT_QPA_GENERIC_PLUGINS", "ownpluginstest"); // Qt loads these while the application object starts
        environment.insert("OWN_PLUGINS_LOG", logPath());
        environment.insert("GLANCELOT_CONFIG_DIR", work.filePath("config"));
        process.setProcessEnvironment(environment);
    }

private slots:
    void initTestCase() {
        QVERIFY(work.isValid());
        picture = work.filePath("picture.tif");
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(picture, "TIFF"));
    }
    void init() { QFile::remove(logPath()); }

    // The other folder's image plugin is one that Qt accepts, so its absence from the log below means something.
    void otherImagePluginLoads() {
        qputenv("OWN_PLUGINS_LOG", QFile::encodeName(logPath()));
        QPluginLoader loader(QStringLiteral(OWN_PLUGINS_IMAGE_FILE));
        QVERIFY2(loader.instance(), qPrintable(loader.errorString()));
        qunsetenv("OWN_PLUGINS_LOG");
        QCOMPARE(log(), QByteArray("image in own_plugins_tests\n"));
    }

    void decoder() {
        QProcess process;
        prepare(process);
        process.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--thumbnail-server"});
        QVERIFY(process.waitForStarted(30000));
        process.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", picture}, {"edge", 64}}).toJson(QJsonDocument::Compact) + '\n');
        process.closeWriteChannel();
        const bool finished = process.waitForFinished(30000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        QVERIFY(finished);
        const auto output = process.readAllStandardOutput();
        const auto reply = QJsonDocument::fromJson(output.left(output.indexOf('\n'))).object();
        QCOMPARE(log(), QByteArray());
        QCOMPARE(reply.value("phase").toString(), QStringLiteral("thumb"));
    }

    // The viewer reads the file in its own process too (AnimationController, metadata). Its decoders inherit the variable.
    void viewer_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("normal") << QStringList{"--no-resume"};
        QTest::newRow("safe mode") << QStringList{"--safe-mode"};
    }
    void viewer() {
        QFETCH(QStringList, arguments);
        QProcess process;
        prepare(process);
        const auto reportPath = work.filePath("report.json");
        QFile::remove(reportPath);
        process.start(QStringLiteral(GLANCELOT_APP_PATH), arguments + QStringList{"--report", reportPath, "--quit-after", "2500", picture});
        const bool finished = process.waitForFinished(60000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        QVERIFY(finished);
        QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());
        QCOMPARE(log(), QByteArray("generic in glancelot\n"));
        QFile report(reportPath);
        QVERIFY(report.open(QIODevice::ReadOnly));
        const auto values = QJsonDocument::fromJson(report.readAll()).object();
        QCOMPARE(QFileInfo(values.value("image_path").toString()).fileName(), QStringLiteral("picture.tif"));
        QVERIFY(values.value("decoded_ms").toDouble(-1) >= 0);
    }
};

QTEST_GUILESS_MAIN(OwnPluginsTests)
#endif

#include "own_plugins_tests.moc"
