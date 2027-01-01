// OPEN-BEFORE-THUMBNAILS: the photo that somebody opens goes before the thumbnails, and what the codec holds for a thumbnail counts
// in the ledger. This program is also the worker: it holds each thumbnail until there is a file "go", so that no order depends on time.
#include <QtTest>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <cstring>
#include "glancelot/io_scheduler.hpp"
#include "glancelot/resource_ledger.hpp"
#include "glancelot/thumbnail_service.hpp"

using glancelot::IoScheduler;
using glancelot::JobPriority;

namespace {
constexpr int kWait = 20000;
constexpr qint64 kTakes = 100'000'000;

// "takes...": it says what it takes. "twice...": and says it again. "toomuch...": more than any picture has.
int fakeWorker() {
    const QString go = qEnvironmentVariable("GLANCELOT_FAKE_FOLDER") + "/go";
    const auto say = [](const QJsonObject& message, const QByteArray& pixels = {}) {
        const QByteArray out = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n' + pixels;
        std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
        std::fflush(stdout);
    };
    char line[8192];
    while (std::fgets(line, sizeof(line), stdin)) {
        const auto request = QJsonDocument::fromJson(QByteArray(line)).object();
        const QString name = QFileInfo(request.value("path").toString()).fileName();
        const QJsonObject takes{{"id", request.value("id")}, {"phase", "takes"}, {"bytes", name.startsWith("toomuch") ? 1e12 : double(kTakes)}};
        if (name.startsWith("takes") || name.startsWith("twice") || name.startsWith("toomuch")) say(takes);
        if (name.startsWith("twice")) say(takes);
        while (!QFile::exists(go)) QThread::msleep(5); // sleep-ok: polls for the file, and the service ends this process
        say({{"id", request.value("id")}, {"phase", "thumb"}, {"width", 1}, {"height", 1}, {"bytes", 4}}, QByteArray(4, 'x'));
    }
    return 0;
}

struct Strip {
    QTemporaryDir folder;
    IoScheduler& scheduler = IoScheduler::instance();
    ThumbnailService service{QCoreApplication::applicationFilePath()};
    QList<quint64> ready, failed;
    QList<int> besides; // how many others ran as each was ready
    quint64 photo{};
    Strip() {
        qputenv("GLANCELOT_FAKE_FOLDER", folder.path().toUtf8());
        scheduler.reset();
        scheduler.setPathOverride("C:/fake", glancelot::StorageDeviceType::Ssd);
        service.setWorkerCount(2);
        service.setPhotoFirstMs(600000); // as good as for ever
        QObject::connect(&service, &ThumbnailService::ready, &service, [this](quint64 id) { ready << id; besides << service.active(); });
        QObject::connect(&service, &ThumbnailService::failed, &service, [this](quint64 id) { failed << id; });
    }
    ~Strip() {
        service.shutdown();
        scheduler.reset();
        qunsetenv("GLANCELOT_FAKE_FOLDER");
    }
    quint64 request(const QString& name) { return service.request("C:/fake/" + name, 64, 1); }
    bool go() { QFile file(folder.filePath("go")); return file.open(QIODevice::WriteOnly); }
    bool openPhoto() { photo = glancelot::allocateIoJobId(); return scheduler.tryAdmit(photo, JobPriority::Foreground, 0, "C:/fake/photo.jpg"); }
    void photoDone() { scheduler.release(photo); }
};
qint64 counted() { return glancelot::resource::ResourceLedger::instance().snapshot().aggregate; }
}

class ThumbnailOrderTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { glancelot::resource::ResourceLedger::instance(); }

    void thePhotoGoesFirst() {
        Strip strip; QVERIFY(strip.folder.isValid());
        const auto running = strip.request("1.jpg");
        QCOMPARE(strip.service.active(), 1);
        QVERIFY(strip.openPhoto());
        for (int i = 2; i < 6; ++i) QVERIFY(strip.request(QString("%1.jpg").arg(i)));
        QCOMPARE(strip.service.active(), 1); QCOMPARE(strip.service.pending(), 4);
        // Another job ends, which wakes the queue, and the one that had begun is done. Still none follows.
        QSignalSpy room(&strip.scheduler, &IoScheduler::admissionAvailable);
        const auto other = glancelot::allocateIoJobId();
        QVERIFY(strip.scheduler.tryAdmit(other, JobPriority::Thumbnail, 0, "C:/fake/tags.jpg"));
        strip.scheduler.release(other);
        QTRY_VERIFY_WITH_TIMEOUT(room.count() > 0, kWait);
        QVERIFY(strip.go());
        QTRY_COMPARE_WITH_TIMEOUT(strip.ready, QList<quint64>{running}, kWait);
        bool reached = false; QTimer::singleShot(0, this, [&] { reached = true; });
        QTRY_VERIFY_WITH_TIMEOUT(reached, kWait);
        QCOMPARE(strip.service.active(), 0); QCOMPARE(strip.service.pending(), 4);
        strip.photoDone();
        QTRY_COMPARE_WITH_TIMEOUT(strip.ready.size(), 5, kWait);
        QVERIFY(strip.failed.isEmpty());
    }
    // Somebody steps through photos without a pause, or one takes very long.
    void butNotForEver() {
        Strip strip; QVERIFY(strip.folder.isValid() && strip.go());
        QVERIFY(strip.openPhoto());
        strip.service.setPhotoFirstMs(100);
        for (int i = 0; i < 6; ++i) QVERIFY(strip.request(QString("%1.jpg").arg(i)));
        QTRY_COMPARE_WITH_TIMEOUT(strip.ready.size(), 6, kWait);
        QCOMPARE(strip.besides, QList<int>(6, 0)); // one at a time
        QCOMPARE(strip.scheduler.activeForegroundJobs(), 1);
        strip.photoDone();
    }
    void itsMemoryCounts_data() {
        QTest::addColumn<bool>("stopped");
        QTest::newRow("until it is made") << false; QTest::newRow("until it is stopped") << true;
    }
    void itsMemoryCounts() {
        QFETCH(bool, stopped);
        Strip strip; QVERIFY(strip.folder.isValid());
        const qint64 before = counted(), thumbnail = 64 * 64 * 4;
        QVERIFY(strip.request("takes.png"));
        QCOMPARE(counted() - before, thumbnail);
        QTRY_COMPARE_WITH_TIMEOUT(counted() - before, thumbnail + kTakes, kWait);
        QCOMPARE(strip.scheduler.admittedBytes(), thumbnail); // a photo that is opened has all the room that it had
        if (stopped) strip.service.shutdown();
        else {
            QVERIFY(strip.go());
            QTRY_COMPARE_WITH_TIMEOUT(strip.ready.size(), 1, kWait);
        }
        QTRY_COMPARE_WITH_TIMEOUT(counted(), before, kWait);
    }
    void aWorkerThatCountsWrongIsStopped_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("twice") << "twice.png"; QTest::newRow("too much") << "toomuch.png";
    }
    void aWorkerThatCountsWrongIsStopped() {
        QFETCH(QString, name);
        Strip strip; QVERIFY(strip.folder.isValid());
        const qint64 before = counted();
        const auto id = strip.request(name);
        QTRY_COMPARE_WITH_TIMEOUT(strip.failed, QList<quint64>{id}, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(counted(), before, kWait);
        QVERIFY(strip.go()); QVERIFY(strip.request("good.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(strip.ready.size(), 1, kWait);
    }
    // The decoder of the app: a PNG is read as a whole.
    void theDecoderSaysWhatItTakes_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qint64>("takes");
        QTest::newRow("12 megapixels") << QSize(4000, 3000) << qint64(48'000'000);
        QTest::newRow("small") << QSize(400, 300) << qint64(0);
    }
    void theDecoderSaysWhatItTakes() {
        QFETCH(QSize, size); QFETCH(qint64, takes);
        QTemporaryDir folder; QVERIFY(folder.isValid());
        const QString path = folder.filePath("photo.png");
        QImage picture(size, QImage::Format_Mono); picture.fill(0);
        QVERIFY(picture.save(path, "PNG"));
        QProcess decoder;
        decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--thumbnail-server"});
        decoder.write(QJsonDocument(QJsonObject{{"id", 7}, {"path", path}, {"edge", 64}}).toJson(QJsonDocument::Compact) + '\n');
        decoder.closeWriteChannel();
        QVERIFY(decoder.waitForFinished(kWait));
        auto message = QJsonDocument::fromJson(decoder.readLine()).object();
        if (takes > 0) {
            QCOMPARE(message, (QJsonObject{{"id", 7}, {"phase", "takes"}, {"bytes", takes}}));
            message = QJsonDocument::fromJson(decoder.readLine()).object();
        }
        QCOMPARE(message.value("phase").toString(), QString("thumb"));
        QCOMPARE(message.value("width").toInt(), 64);
    }
};

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--thumbnail-server") == 0) return fakeWorker();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    ThumbnailOrderTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "thumbnail_order_tests.moc"
