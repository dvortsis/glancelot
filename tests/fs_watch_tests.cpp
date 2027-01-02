#include <QtTest>
#include "budget_assert.hpp"
#include <QProcess>
#include <QPointer>
#include <QTemporaryDir>
#include <QFile>
#include <QCryptographicHash>
#include "fs_revision.hpp"
#include "fs_source_token.hpp"
#include "fs_monitor.hpp"
#include "decode_client.hpp"
#include "io_job_lease.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "glancelot/metadata_model.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "file_grid_wiring.hpp"
#include "culling_controller.hpp"
#include <QSaveFile>
#include <QImage>
#include <QDateTime>
#include <QJsonDocument>
#include <QUuid>
#include <QBuffer>
#include <QDataStream>
#include <QScopeGuard>
#include <atomic>
#include <thread>
#include "../src/app/transfer_segment.hpp"

class FSWatchTests : public QObject {
    Q_OBJECT
    static bool write(const QString& path,const QByteArray& bytes) {
        QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size();
    }
    static QByteArray hash(const QString& path) {
        QFile file(path);if(!file.open(QIODevice::ReadOnly))return {};
        return QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256);
    }
    static bool directoryAlias(const QString& target,const QString& alias) {
#ifdef Q_OS_WIN
        QProcess junction;junction.start("cmd.exe",{"/d","/c","mklink","/J",QDir::toNativeSeparators(alias),QDir::toNativeSeparators(target)});
        if(!junction.waitForStarted(2000))return false;
        if(!junction.waitForFinished(5000)){junction.kill();junction.waitForFinished(1000);return false;}
        return junction.exitStatus()==QProcess::NormalExit&&junction.exitCode()==0;
#else
        std::error_code error;std::filesystem::create_directory_symlink(fs_watch::native(target),fs_watch::native(alias),error);return !error;
#endif
    }
    static bool removeAlias(const QString& path) {
#ifdef Q_OS_WIN
        return QDir().rmdir(path);
#else
        return QFile::remove(path);
#endif
    }
    struct HookScope {
        const fs_watch::ControllerTestHooks* previous{fs_watch::controllerTestHooks};
        explicit HookScope(const fs_watch::ControllerTestHooks& hooks){fs_watch::controllerTestHooks=&hooks;}
        ~HookScope(){fs_watch::controllerTestHooks=previous;}
    };
    // ---- a folder with more files than a look takes in. Here a look takes three
    struct Large {
        QTemporaryDir root;
        QDir dir{root.filePath("photos")};
        std::shared_ptr<std::atomic_int> looks=std::make_shared<std::atomic_int>(0); // at the folder, and not at the one above
        bool make(int files) const {
            if(!root.isValid()||!QDir().mkpath(dir.path()))return false;
            for(int i=0;i<files;++i)if(!write(dir.filePath(QString("%1.dat").arg(i,4,10,QChar('0'))),"generated"))return false;
            return true;
        }
        fs_watch::MonitorOptions options(bool native) const {
            fs_watch::MonitorOptions result;result.registerNative=native;
            result.read=[looks=looks,folder=dir.path()](const QString& path,std::stop_token stop) {
                if(path!=folder)return fs_watch::snapshot(path,stop);
                ++*looks;return fs_watch::snapshot(path,stop,3);
            };
            return result;
        }
        QString pastTheLimit() const { // a file that no look names
            const auto seen=fs_watch::snapshot(dir.path(),{},3);
            for(const auto& name:dir.entryList({"*.dat"},QDir::Files,QDir::Name))if(!seen.entries.contains(fs_watch::key(dir.filePath(name))))return dir.filePath(name);
            return {};
        }
    };
    static QString decoder(const QString& name="glancelot-decoder") {
        return QCoreApplication::applicationDirPath()+"/"+name+
#ifdef Q_OS_WIN
            ".exe";
#else
            "";
#endif
    }
    struct Fixture {
        QTemporaryDir media,control;
        fs_watch::ControllerTestHooks hooks;
        Fixture() {
            // IPC tests await the real baseline; the separate registration tests
            // exercise production's 100 ms fallback and late-baseline restart.
            hooks.baselineDeadlineMs=5000;
            hooks.decoderProgram=decoder("fs_watch_decoder_fixture");
            hooks.decoderArguments={"--fixture-config",control.filePath("worker.json")};
        }
        bool configure(const QJsonObject& object={}) {
            return write(control.filePath("worker.json"),QJsonDocument(object).toJson(QJsonDocument::Compact));
        }
        QString path(const char* name)const{return media.filePath(QString::fromLatin1(name));}
        bool prepare(){return media.isValid()&&control.isValid()&&configure()&&
            png(path("a.png"),Qt::red)&&png(path("b.png"),Qt::green)&&png(path("c.png"),Qt::blue);}
    };
    QTemporaryDir config;
    static bool png(const QString& path,Qt::GlobalColor color,QSize size=QSize(32,24)) {
        // EN-11: on Windows the atomic rename is refused while any handle on the
        // target is open: the viewer's own metadata/animation readers right after a
        // decode, or an external scanner (Defender, the indexer). Retry the whole
        // write for a bounded time and log every retry.
        QElapsedTimer elapsed;elapsed.start();
        for(int attempt=1,delay=10;;++attempt,delay=std::min(delay*2,200)) {
            QSaveFile target(path);if(!target.open(QIODevice::WriteOnly)) {
                qWarning()<<"generated PNG open failed"<<target.error()<<target.errorString();return false;
            }
            QImage image(size,QImage::Format_RGB32);image.fill(color);
            if(!image.save(&target,"PNG")) {
                qWarning()<<"generated PNG encoding failed"<<target.error()<<target.errorString();return false;
            }
            if(target.commit())return true;
            if(target.error()!=QFileDevice::RenameError||elapsed.elapsed()>=2000) {
                qWarning()<<"generated PNG atomic commit failed"<<target.error()<<target.errorString()<<"attempts"<<attempt;return false;
            }
            qInfo()<<"generated PNG atomic commit refused; retrying"<<attempt<<target.errorString();
            QThread::msleep(unsigned(delay));
        }
    }
private slots:
    void initTestCase(){QVERIFY(config.isValid());qputenv("GLANCELOT_CONFIG_DIR",config.path().toUtf8());}
    void metadataOnlyRefreshPreservesPersistentRowsAndSelection() {
        QTemporaryDir media;QVERIFY(media.isValid());
        const auto selected=media.filePath("b.dat");
        QVERIFY(write(media.filePath("a.dat"),"first"));QVERIFY(write(selected,"old"));
        DirectoryEntryModel grid;grid.setActive(true);grid.setDirectory(media.path());
        QTRY_VERIFY(!grid.loading()&&grid.count()==2);
        grid.select(grid.rowOf(selected));
        const QPersistentModelIndex retained(grid.index(grid.rowOf(selected)));
        QSignalSpy resets(&grid,&QAbstractItemModel::modelReset),changed(&grid,&QAbstractItemModel::dataChanged);
        QVERIFY(write(selected,"updated metadata bytes"));grid.refresh();
        QTRY_VERIFY(!grid.loading());
        QVERIFY(retained.isValid());QCOMPARE(resets.count(),0);QVERIFY(changed.count()>0);
        QCOMPARE(retained.data(DirectoryEntryModel::PathRole).toString(),selected);
        QCOMPARE(retained.data(DirectoryEntryModel::SizeRole).toLongLong(),qint64(22));
        QCOMPARE(grid.selectedPaths(),QStringList{selected});QCOMPARE(grid.selectedBytes(),qint64(22));
        QCOMPARE(grid.cursorRow(),retained.row());
    }
    void malformedRevisionReply_data() {
        QTest::addColumn<QJsonObject>("reply");
        QTest::newRow("missing")<<QJsonObject{{"omitRevisionToken",true}};
        QTest::newRow("number")<<QJsonObject{{"revisionToken",17}};
        QTest::newRow("null")<<QJsonObject{{"revisionToken",QJsonValue(QJsonValue::Null)}};
        QTest::newRow("version")<<QJsonObject{{"revisionToken","r2:"+QString(64,'a')}};
        QTest::newRow("length")<<QJsonObject{{"revisionToken","r1:aaa"}};
        QTest::newRow("uppercase")<<QJsonObject{{"revisionToken","r1:"+QString(64,'A')}};
    }
    void malformedRevisionReply() {
        QFETCH(QJsonObject,reply);Fixture fixture;QVERIFY(fixture.prepare());
        int revisions=0;fixture.hooks.workerStarted=[&](QProcess*,const QString& purpose,const QString&){if(purpose=="revision")++revisions;};
        HookScope scope(fixture.hooks);ViewerController viewer;viewer.setBoundaryMode("stop");
        viewer.open(fixture.path("a.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QVERIFY(fixture.configure({{"color","#00ff00"}}));viewer.open(fixture.path("b.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::green));
        QTemporaryDir traces;const auto traceFile=traces.filePath("trace.txt");const auto oldTrace=qgetenv("GLANCELOT_TRACE_FILE");
        qputenv("GLANCELOT_TRACE_FILE",traceFile.toUtf8());
        const auto restoreTrace=qScopeGuard([&]{if(oldTrace.isEmpty())qunsetenv("GLANCELOT_TRACE_FILE");else qputenv("GLANCELOT_TRACE_FILE",oldTrace);});
        QVERIFY(fixture.configure(reply));viewer.previous();
        QTRY_COMPARE_WITH_TIMEOUT(revisions,1,5000);QTRY_VERIFY_WITH_TIMEOUT(!viewer.loading(),5000);
        QVERIFY(!viewer.imageReady());QVERIFY(!viewer.isLastDecodeCacheHit());
        // FAILED-OPEN-CLEAR: previous() went to a.png while b.png was on screen, so this is a failed open: b.png's pixels go.
        QVERIFY(viewer.image().isNull());
        QCOMPARE(viewer.status(),QString("Something went wrong while opening this photo. Open it again, or choose another photo."));
        // Several failures share that sentence; the trace says that the revision check is the one that refused.
        QFile trace(traceFile);QVERIFY(trace.open(QIODevice::ReadOnly));
        QVERIFY(trace.readAll().contains("failure detail: "+QByteArray::number(int(glancelot::detail::DecodeFailure::InvalidRevision))+" "));
        QVERIFY(fixture.configure({{"color","blue"}}));viewer.open(fixture.path("c.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));
    }
    void emptyRevisionDecodesWithoutCacheAdmission() {
        Fixture fixture;QVERIFY(fixture.prepare());int revisions=0;
        fixture.hooks.workerStarted=[&](QProcess*,const QString& purpose,const QString&){if(purpose=="revision")++revisions;};
        HookScope scope(fixture.hooks);ViewerController viewer;viewer.setBoundaryMode("stop");
        viewer.open(fixture.path("a.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        viewer.open(fixture.path("b.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QCOMPARE(viewer.decodedCacheCount(),2);
        QVERIFY(fixture.configure({{"sourceToken",""},{"color","blue"}}));viewer.previous();
        QTRY_COMPARE_WITH_TIMEOUT(revisions,1,5000);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));QVERIFY(!viewer.isLastDecodeCacheHit());
        QCOMPARE(viewer.decodedCacheCount(),1);
    }
    void revisionWorkerSupersededOrTimedOut_data() {
        QTest::addColumn<bool>("timeout");QTest::newRow("superseded")<<false;QTest::newRow("deadline")<<true;
    }
    void revisionWorkerSupersededOrTimedOut() {
        QFETCH(bool,timeout);Fixture fixture;QVERIFY(fixture.prepare());QPointer<QProcess> held;
        fixture.hooks.foregroundDeadlineMs=timeout?500:5000;
        fixture.hooks.workerStarted=[&](QProcess* process,const QString& purpose,const QString&){if(purpose=="revision")held=process;};
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        HookScope scope(fixture.hooks);ViewerController viewer;viewer.setBoundaryMode("stop");
        viewer.open(fixture.path("a.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        viewer.open(fixture.path("b.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QVERIFY(fixture.configure({{"revisionDelayMs",timeout?60000:600}}));viewer.previous();
        QTRY_VERIFY_WITH_TIMEOUT(held&&held->state()==QProcess::Running,5000);
        if(timeout) {
            QTRY_VERIFY_WITH_TIMEOUT(!viewer.loading(),3000);QVERIFY(viewer.status().contains("timed out"));
            QVERIFY(viewer.image().isNull()); // FAILED-OPEN-CLEAR: a failed open of a.png, so b.png's pixels are gone
        }
        QVERIFY(fixture.configure({{"color","blue"}}));viewer.open(fixture.path("c.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(!held||held->state()==QProcess::NotRunning,3000);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),0,3000);
        QTest::qWait(750);QCOMPARE(viewer.filePath(),fixture.path("c.png"));
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));QVERIFY(!viewer.isLastDecodeCacheHit());
    }
    // A large picture is only made into a thumbnail if the PC has the memory for it. The others are made, and it can be asked for again.
    void largeThumbnailNeedsFreeMemory() {
        QTemporaryDir media;QVERIFY(media.isValid());const auto path=media.filePath("large.png"),other=media.filePath("a.png");QVERIFY(png(other,Qt::red));
        QImage picture(6000,6000,QImage::Format_Mono);picture.fill(0);QVERIFY(picture.save(path)); // 137 MiB once it is read
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        using glancelot::detail::DecodeClient;
        const auto cleanup=qScopeGuard([&]{scheduler.reset();DecodeClient::testMemory.reset();});
        const quint64 mib=1024*1024;
        DecodeClient::testMemory=DecodeClient::MemoryFigures{16384*mib,256*mib,8192*mib};
        ThumbnailService service(decoder());QSignalSpy ready(&service,&ThumbnailService::ready),failed(&service,&ThumbnailService::failed);
        const auto first=service.request(path,64,service.epoch()),second=service.request(other,64,service.epoch());
        QTRY_VERIFY_WITH_TIMEOUT(ready.count()+failed.count()==2,20000);
        QCOMPARE(failed.count(),1);QCOMPARE(failed.first().first().toULongLong(),first);
        QCOMPARE(ready.first().first().toULongLong(),second);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),0,20000);
        DecodeClient::testMemory=DecodeClient::MemoryFigures{16384*mib,8192*mib,8192*mib};
        service.request(path,64,service.epoch());
        QTRY_VERIFY_WITH_TIMEOUT(ready.count()+failed.count()==3,20000);
        QCOMPARE(failed.count(),1);service.shutdown();
    }
    void thumbnailMemoryReleaseWakesPendingWork() {
        QTemporaryDir media;QVERIFY(media.isValid());const auto path=media.filePath("a.png");QVERIFY(png(path,Qt::red));
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        scheduler.setProfile(glancelot::StorageProfile::Ssd);scheduler.setMemoryLimit(4096);
        const auto id=glancelot::allocateIoJobId();QVERIFY(scheduler.tryAdmit(id,glancelot::JobPriority::Foreground,4096,path));
        ThumbnailService service(decoder());QSignalSpy ready(&service,&ThumbnailService::ready),failed(&service,&ThumbnailService::failed);
        QVERIFY(service.request(path,32,service.epoch()));QTest::qWait(50);
        QCOMPARE(service.active(),0);QCOMPARE(service.pending(),1);QCOMPARE(ready.count(),0);
        scheduler.release(id);QTRY_COMPARE_WITH_TIMEOUT(ready.count(),1,5000);QCOMPARE(failed.count(),0);
        QCOMPARE(scheduler.activeJobCount(),0);QCOMPARE(scheduler.admittedBytes(),qint64(0));service.shutdown();
    }
    void prefetchWorkerSupersededOrTimedOut_data() {
        QTest::addColumn<bool>("timeout");QTest::newRow("superseded")<<false;QTest::newRow("deadline")<<true;
    }
    void prefetchWorkerSupersededOrTimedOut() {
        QFETCH(bool,timeout);Fixture fixture;QVERIFY(fixture.prepare());
        QVERIFY(QDir(fixture.media.path()).mkdir("next"));const auto target=fixture.path("next/z.png");QVERIFY(png(target,Qt::green));
        QVERIFY(fixture.configure({{"files",QJsonObject{{"z.png",QJsonObject{{"decodeDelayMs",60000}}}}}}));
        fixture.hooks.prefetchDeadlineMs=timeout?500:5000;
        fixture.hooks.discover=[target](int,std::stop_token){return fs_watch::native(target);};
        QPointer<QProcess> held;fixture.hooks.workerStarted=[&](QProcess* process,const QString& purpose,const QString&){if(purpose=="prefetch")held=process;};
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        HookScope scope(fixture.hooks);ViewerController viewer;viewer.setBoundaryMode("continue");viewer.open(fixture.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(held&&held->state()==QProcess::Running,5000);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.admittedBytes(),qint64(3072),3000);
        if(timeout)QTRY_VERIFY_WITH_TIMEOUT(!held||held->state()==QProcess::NotRunning,3000);
        viewer.setBoundaryMode("stop");QVERIFY(fixture.configure({{"color","blue"}}));viewer.open(fixture.path("c.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(!held||held->state()==QProcess::NotRunning,3000);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),0,3000);
        QTest::qWait(600);QCOMPARE(viewer.decodedCacheCount(),2);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));QCOMPARE(viewer.filePath(),fixture.path("c.png"));
    }
    void lookaheadDiscoveryKeepsOnlyLatestPendingRequest() {
        Fixture fixture;QVERIFY(fixture.prepare());
        QVERIFY(QDir(fixture.media.path()).mkdir("next"));const auto target=fixture.path("next/z.png");QVERIFY(png(target,Qt::green));
        std::atomic_bool release{};std::atomic_int calls{},running{},maxRunning{};
        fixture.hooks.discover=[&](int,std::stop_token) -> std::optional<std::filesystem::path> {
            ++calls;const int active=++running;maxRunning.store(std::max(maxRunning.load(),active));
            while(!release.load())QThread::msleep(2);
            --running;return fs_watch::native(target);
        };
        int maxActive=0,maxPending=0,prefetches=0;std::function<void()> request;
        fixture.hooks.lookaheadState=[&](int active,int pending){maxActive=std::max(maxActive,active);maxPending=std::max(maxPending,pending);};
        fixture.hooks.captureLookaheadRequest=[&](std::function<void()> callback){request=std::move(callback);};
        fixture.hooks.workerStarted=[&](QProcess*,const QString& purpose,const QString&){if(purpose=="prefetch")++prefetches;};
        HookScope scope(fixture.hooks);
        {
            ViewerController viewer;
            const auto unblock=qScopeGuard([&]{release.store(true);});
            viewer.setBoundaryMode("continue");viewer.open(fixture.path("a.png"));
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
            QTRY_COMPARE_WITH_TIMEOUT(calls.load(),1,5000);QVERIFY(bool(request));
            for(int i=0;i<200;++i)request();
            QCOMPARE(calls.load(),1);QCOMPARE(maxActive,1);QCOMPARE(maxPending,1);QCOMPARE(prefetches,0);
            release.store(true);QTRY_COMPARE_WITH_TIMEOUT(calls.load(),2,5000);
            QTRY_COMPARE_WITH_TIMEOUT(prefetches,1,5000);QTRY_COMPARE_WITH_TIMEOUT(viewer.decodedCacheCount(),2,5000);
            QCOMPARE(maxRunning.load(),1);QTest::qWait(150);QCOMPARE(calls.load(),2);QCOMPARE(prefetches,1);
        }
        // The exposed closure cannot retain or dereference a destroyed controller.
        request();
    }
    void blockedLookaheadDoesNotRetainControllerOnClose() {
        Fixture fixture;QVERIFY(fixture.prepare());
        struct Gate {std::atomic_bool entered{},release{},finished{};};
        auto gate=std::make_shared<Gate>();
        fixture.hooks.discover=[gate](int,std::stop_token) -> std::optional<std::filesystem::path> {
            gate->entered.store(true);
            while(!gate->release.load())QThread::msleep(2);
            gate->finished.store(true);return std::nullopt;
        };
        HookScope scope(fixture.hooks);
        const auto unblock=qScopeGuard([gate]{gate->release.store(true);});
        auto viewer=std::make_unique<ViewerController>();viewer->setBoundaryMode("continue");viewer->open(fixture.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load(),5000);
        QElapsedTimer close;close.start();viewer.reset();
        const auto elapsed=close.elapsed();qInfo()<<"blocked discovery controller close ms"<<elapsed;
        GLANCELOT_BUDGET_VERIFY2(elapsed<2000,"Controller shutdown must remain bounded while discovery is blocked");
        QVERIFY(!gate->finished.load());gate->release.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(gate->finished.load(),3000);
    }
    void aStepNeverWaitsForLookahead_data() {
        QTest::addColumn<QByteArray>("from");QTest::addColumn<QByteArray>("to");
        QTest::newRow("in the folder")<<QByteArray("1/a.png")<<QByteArray("1/b.png");
        QTest::newRow("into the next folder")<<QByteArray("1/b.png")<<QByteArray("2/c.png");
    }
    // F-123: the search for the next folder hangs, as on a slow drive, and steps go on.
    void aStepNeverWaitsForLookahead() {
        QFETCH(QByteArray,from);QFETCH(QByteArray,to);
        Fixture fixture;QVERIFY(fixture.media.isValid()&&fixture.configure());
        for(const char* folder:{"1","2"})QVERIFY(QDir(fixture.media.path()).mkdir(folder));
        QVERIFY(png(fixture.path("1/a.png"),Qt::red)&&png(fixture.path("1/b.png"),Qt::green)&&png(fixture.path("2/c.png"),Qt::blue));
        struct Gate {std::atomic_bool entered{},release{true};};
        auto gate=std::make_shared<Gate>();
        fixture.hooks.discover=[gate](int,std::stop_token) -> std::optional<std::filesystem::path> {
            gate->entered.store(true);
            while(!gate->release.load())QThread::msleep(2); // sleep-ok: a gate the test opens
            return std::nullopt;
        };
        HookScope scope(fixture.hooks);ViewerController viewer;
        const auto unblock=qScopeGuard([gate]{gate->release.store(true);});
        viewer.setBoundaryMode("continue");viewer.open(fixture.path(from.constData()));
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load()&&viewer.imageReady()&&!viewer.navigating(),10000);
        gate->release.store(false);gate->entered.store(false);
        viewer.raiseRoot(); // an opened photo's own folder is all that steps cover at first, so "2" comes in here. It starts a new search
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load()&&!viewer.navigating(),10000);
        viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.filePath()==fixture.path(to.constData())&&viewer.imageReady()&&!viewer.navigating(),qPrintable(viewer.filePath()+": "+viewer.status()),10000);
        QVERIFY(!gate->release.load());
    }
    void metadataAdapterKeepsLatestSelectionAndClosesSafely() {
        Fixture fixture;QVERIFY(fixture.prepare());
        struct Gate {std::atomic_bool release{},finished{};std::atomic_int calls{};};
        auto gate=std::make_shared<Gate>();
        fixture.hooks.beforeMetadataParse=[gate](const QString&){
            ++gate->calls;while(!gate->release.load())QThread::msleep(2);
            gate->finished.store(true);
        };
        HookScope scope(fixture.hooks);const auto unblock=qScopeGuard([gate]{gate->release.store(true);});
        {
            ViewerController viewer;viewer.setBoundaryMode("stop");viewer.open(fixture.path("a.png"));
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
            QTRY_COMPARE_WITH_TIMEOUT(gate->calls.load(),1,3000);
            viewer.open(fixture.path("b.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
            viewer.open(fixture.path("c.png"));QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
            QCOMPARE(gate->calls.load(),1);gate->release.store(true);
            QTRY_COMPARE_WITH_TIMEOUT(viewer.metadataModel()->filePath(),fixture.path("c.png"),5000);
            QCOMPARE(gate->calls.load(),2); // Superseded B never starts.
        }
        gate->release.store(false);gate->finished.store(false);gate->calls.store(0);
        auto viewer=std::make_unique<ViewerController>();viewer->setBoundaryMode("stop");viewer->open(fixture.path("a.png"));
        QTRY_COMPARE_WITH_TIMEOUT(gate->calls.load(),1,5000);
        QElapsedTimer close;close.start();viewer.reset();GLANCELOT_BUDGET_VERIFY(close.elapsed()<2000);
        QVERIFY(!gate->finished.load());gate->release.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(gate->finished.load(),3000);QTest::qWait(100);
    }
    void mutationAdapterRearmsMonitorAndPreservesNewestOpen() {
        QTemporaryDir media;QVERIFY(media.isValid());const auto a=media.filePath("a.png"),renamed=media.filePath("renamed.png"),c=media.filePath("c.png");
        QVERIFY(png(a,Qt::red));QVERIFY(png(c,Qt::blue));
        ViewerController viewer;viewer.setBoundaryMode("stop");viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),5000);
        QVERIFY(QFile::rename(a,renamed));viewer.reconcileRenamedPath(a,renamed);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()==renamed&&viewer.imageReady()&&!viewer.loading(),5000);
        QVERIFY(png(renamed,Qt::green));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.image().pixelColor(0,0),QColor(Qt::green),8000);
        viewer.reconcileRenamedPath(renamed,media.filePath("missing.png"));viewer.open(c);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()==c&&viewer.imageReady()&&!viewer.loading(),5000);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));
    }
    void thumbnailServicesOwnDistinctAdmissions_data() {
        QTest::addColumn<bool>("rotational");QTest::newRow("ssd")<<false;QTest::newRow("rotational")<<true;
    }
    void thumbnailServicesOwnDistinctAdmissions() {
        QFETCH(bool,rotational);QTemporaryDir media;QVERIFY(media.isValid());
        const auto a=media.filePath("a.png"),b=media.filePath("b.png");QVERIFY(png(a,Qt::red));QVERIFY(png(b,Qt::blue));
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        scheduler.setProfile(rotational?glancelot::StorageProfile::Rotational:glancelot::StorageProfile::Ssd);
        ThumbnailService one(decoder()),two(decoder());
        QSignalSpy first(&one,&ThumbnailService::ready),second(&two,&ThumbnailService::ready);
        QSignalSpy failOne(&one,&ThumbnailService::failed),failTwo(&two,&ThumbnailService::failed);
        QCOMPARE(one.request(a,32,one.epoch()),quint64(1));QCOMPARE(two.request(b,32,two.epoch()),quint64(1));
        QCOMPARE(scheduler.activeJobCount(),rotational?1:2);
        QCOMPARE(scheduler.admittedBytes(),qint64(rotational?4096:8192));
        QTRY_COMPARE_WITH_TIMEOUT(first.count(),1,5000);QTRY_COMPARE_WITH_TIMEOUT(second.count(),1,5000);
        QCOMPARE(failOne.count(),0);QCOMPARE(failTwo.count(),0);
        QCOMPARE(scheduler.activeJobCount(),0);QCOMPARE(scheduler.admittedBytes(),qint64(0));one.shutdown();two.shutdown();
    }
    void admissionIdentityCannotOverwriteAnotherJob() {
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        QVERIFY(scheduler.tryAdmit(17,glancelot::JobPriority::Foreground,1024,config.path()));
        const bool duplicate=scheduler.tryAdmit(17,glancelot::JobPriority::Thumbnail,2048,config.path());
        qInfo()<<"duplicate admitted"<<duplicate<<"bytes"<<scheduler.admittedBytes()
               <<"jobs"<<scheduler.activeJobCount()<<"foreground"<<scheduler.activeForegroundJobs();
        QVERIFY2(!duplicate,"A second job cannot overwrite the first job's admission identity");
        QCOMPARE(scheduler.admittedBytes(),qint64(1024));QCOMPARE(scheduler.activeJobCount(),1);
        scheduler.release(17);QCOMPARE(scheduler.admittedBytes(),qint64(0));
        QCOMPARE(scheduler.activeJobCount(),0);QCOMPARE(scheduler.activeForegroundJobs(),0);
    }
    void retiredWorkerReleasesAdmissionExactlyOnce_data() {
        QTest::addColumn<bool>("unstartable");QTest::addColumn<bool>("destroyOwner");
        QTest::newRow("failed-start")<<true<<false;
        QTest::newRow("running")<<false<<false;
        QTest::newRow("closed-owner")<<false<<true;
    }
    void retiredWorkerReleasesAdmissionExactlyOnce() {
        QFETCH(bool,unstartable);QFETCH(bool,destroyOwner);
        Fixture fixture;QVERIFY(fixture.prepare());
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto reset=qScopeGuard([&]{scheduler.reset();});
        auto lease=glancelot::detail::admitIoJob(glancelot::JobPriority::Foreground,3072,fixture.media.path());QVERIFY(lease);
        std::weak_ptr<glancelot::detail::IoJobLease> weak=lease;
        auto owner=std::make_unique<QObject>();int released=0;
        auto* process=new QProcess;QPointer<QProcess> observed(process);
        const auto cleanup=qScopeGuard([&]{if(observed)delete observed.data();});
        process->start(unstartable?fixture.control.filePath("no-such-decoder"):fixture.hooks.decoderProgram,
            unstartable?QStringList{}:fixture.hooks.decoderArguments+QStringList{fixture.path("a.png")});
        if(!unstartable)QVERIFY(process->waitForStarted(2000));
        qInfo()<<"retired worker state"<<process->state()<<"unstartable"<<unstartable;
#ifdef Q_OS_UNIX
        if(unstartable)QCOMPARE(process->state(),QProcess::Starting);
#endif
        glancelot::detail::retireIoProcess(process,std::move(lease),owner.get(),[&]{++released;});
        if(destroyOwner)owner.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!observed,3000);QVERIFY(weak.expired());
        QTRY_COMPARE_WITH_TIMEOUT(released,destroyOwner?0:1,3000);
        QTest::qWait(25);QCOMPARE(released,destroyOwner?0:1);
        QCOMPARE(scheduler.activeJobCount(),0);QCOMPARE(scheduler.activeForegroundJobs(),0);QCOMPARE(scheduler.admittedBytes(),qint64(0));
    }
    void admissionRejectsInvalidEstimates() {
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        QVERIFY(!scheduler.tryAdmit(17,glancelot::JobPriority::Foreground,-1,config.path()));
        QVERIFY(!scheduler.tryAdmit(0,glancelot::JobPriority::Foreground,1,config.path()));
        scheduler.setMemoryLimit(std::numeric_limits<qint64>::max());
        QVERIFY(scheduler.tryAdmit(18,glancelot::JobPriority::Foreground,std::numeric_limits<qint64>::max(),config.path()));
        QVERIFY(!scheduler.tryAdmit(19,glancelot::JobPriority::Foreground,1,config.path()));
        scheduler.release(18);QCOMPARE(scheduler.admittedBytes(),qint64(0));QCOMPARE(scheduler.activeJobCount(),0);
    }
    void admissionAvailabilityIsQueuedAndCoalesced() {
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        QSignalSpy available(&scheduler,&glancelot::IoScheduler::admissionAvailable);
        bool readUnlocked=false;QObject receiver;
        QObject::connect(&scheduler,&glancelot::IoScheduler::admissionAvailable,&receiver,[&]{
            readUnlocked=scheduler.activeJobCount()==0&&scheduler.admittedBytes()==0;
        });
        for(int i=0;i<32;++i) {
            const auto id=glancelot::allocateIoJobId();QVERIFY(id);
            QVERIFY(scheduler.tryAdmit(id,glancelot::JobPriority::Foreground,0,config.path()));scheduler.release(id);
        }
        QCOMPARE(available.count(),0);QTRY_COMPARE_WITH_TIMEOUT(available.count(),1,2000);
        QVERIFY(readUnlocked);QCOMPARE(scheduler.activeForegroundJobs(),0);
    }
    void controllerCannotReleaseForeignAdmissions() {
        // Exercise verified cache reuse, not the separately tested late-baseline fallback.
        fs_watch::ControllerTestHooks cacheHooks;cacheHooks.baselineDeadlineMs=5000;
        HookScope awaitBaseline(cacheHooks);
        auto& scheduler=glancelot::IoScheduler::instance();scheduler.reset();
        const auto cleanup=qScopeGuard([&]{scheduler.reset();});
        QTemporaryDir files;QVERIFY(files.isValid());const auto a=files.filePath("a.png"),b=files.filePath("b.png");
        QVERIFY(png(a,Qt::red));QVERIFY(png(b,Qt::green));
        QVERIFY(scheduler.tryAdmit(1,glancelot::JobPriority::Thumbnail,1024,files.path()));
        {
            ViewerController viewer;viewer.open(a);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),10000);
            viewer.next();QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()==b&&viewer.imageReady()&&!viewer.loading(),10000);
            QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeForegroundJobs(),0,5000);
            QCOMPARE(scheduler.activeJobCount(),1);QCOMPARE(scheduler.admittedBytes(),qint64(1024));
            // IDs1 and3 match the independent counters the old controller released.
            QVERIFY(scheduler.tryAdmit(3,glancelot::JobPriority::Foreground,2048,files.path()));
            viewer.previous();QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()==a&&viewer.imageReady()&&!viewer.loading(),10000);
            QVERIFY(viewer.isLastDecodeCacheHit());
            QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),2,5000);
            QCOMPARE(scheduler.activeForegroundJobs(),1);QCOMPARE(scheduler.admittedBytes(),qint64(3072));
        }
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),2,5000);
        QCOMPARE(scheduler.admittedBytes(),qint64(3072));QCOMPARE(scheduler.activeForegroundJobs(),1);
        scheduler.release(1);scheduler.release(3);QCOMPARE(scheduler.activeJobCount(),0);
    }
    void revisionOnlyWorkerDistinguishesAtomicReplacement() {
        QTemporaryDir files;QVERIFY(files.isValid());
        const auto path=files.filePath("a.png");
        QString program=QCoreApplication::applicationDirPath()+"/glancelot-decoder";
#ifdef Q_OS_WIN
        program+=".exe";
#endif
        const auto invoke=[&](const QStringList& arguments,int expectedExit=0) {
            QProcess process;process.setWorkingDirectory(files.path());process.start(program,arguments);
            if(!process.waitForStarted(2000)||!process.waitForFinished(5000)) {
                process.kill();process.waitForFinished(1000);return QJsonObject{};
            }
            const auto output=process.readAllStandardOutput();
            if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=expectedExit||output.size()>65536||output.count('\n')!=1)return QJsonObject{};
            return QJsonDocument::fromJson(output).object();
        };
        const auto run=[&](const QString& source,int expectedExit=0){return invoke({"--source-revision",source},expectedExit);};
        const auto missing=run(path);QCOMPARE(missing.value("phase").toString(),QString("revision"));
        QVERIFY(missing.value("sourceToken").isString());QVERIFY(missing.value("sourceToken").toString().isEmpty());
        QVERIFY(!missing.contains("width"));QVERIFY(!missing.contains("bytes"));
        QCOMPARE(run("relative.png",1).value("phase").toString(),QString("error"));
        QCOMPARE(run(QString{},1).value("phase").toString(),QString("error"));
        // A malformed mode must not decode a same-named file from its working directory.
        QVERIFY(png(files.filePath("--source-revision"),Qt::green));
        QCOMPARE(invoke({"--source-revision"},1).value("phase").toString(),QString("error"));
        const auto directory=run(files.path());QCOMPARE(directory.value("phase").toString(),QString("revision"));
        QVERIFY(directory.value("sourceToken").isString());QVERIFY(directory.value("sourceToken").toString().isEmpty());
#ifndef Q_OS_WIN
        const auto fifo=files.filePath("stream.png");QVERIFY(::mkfifo(fs_watch::native(fifo).c_str(),0600)==0);
        const auto stream=run(fifo);QCOMPARE(stream.value("phase").toString(),QString("revision"));
        QVERIFY(stream.value("sourceToken").isString());QVERIFY(stream.value("sourceToken").toString().isEmpty());
#endif
        const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
        const auto replace=[&](Qt::GlobalColor color) {
            if(!png(path,color))return false;
            QFile file(path);return file.open(QIODevice::ReadWrite)&&file.resize(4096)&&file.setFileTime(stamp,QFileDevice::FileModificationTime);
        };
        QVERIFY(replace(Qt::red));const auto originalHash=hash(path);
        const auto first=run(path).value("sourceToken").toString();
        QCOMPARE(hash(path),originalHash);
        if(first.isEmpty())QSKIP("Native identity unavailable: empty missing-source probe qualified, cache token comparison unqualified");
        QVERIFY(fs_watch::validSourceToken(first));QCOMPARE(run(path).value("sourceToken").toString(),first);
        QVERIFY(replace(Qt::blue));const auto replacementHash=hash(path);
        QCOMPARE(QFileInfo(path).size(),qint64(4096));QCOMPARE(QFileInfo(path).lastModified(),stamp);
        const auto second=run(path).value("sourceToken").toString();
        QVERIFY(fs_watch::validSourceToken(second));QVERIFY(second!=first);
        QCOMPARE(hash(path),replacementHash);QCOMPARE(QImage(path).pixelColor(0,0),QColor(Qt::blue));
    }
    void decodeRejectsSameTupleEditAfterAdmissionProbe() {
        QTemporaryDir files;QVERIFY(files.isValid());const auto path=files.filePath("a.png");
        const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
        const auto replace=[&](Qt::GlobalColor color) {
            if(!png(path,color))return false;
            QFile file(path);return file.open(QIODevice::ReadWrite)&&file.resize(4096)&&file.setFileTime(stamp,QFileDevice::FileModificationTime);
        };
        QVERIFY(replace(Qt::red));
        QString program=QCoreApplication::applicationDirPath()+"/glancelot-decoder";
#ifdef Q_OS_WIN
        program+=".exe";
#endif
        QProcess process;process.start(program,{path});
        const auto terminate=qScopeGuard([&]{if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(1000);}});
        QVERIFY(process.waitForStarted(2000));QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),5000);
        const auto probe=QJsonDocument::fromJson(process.readLine()).object();
        QCOMPARE(probe.value("phase").toString(),QString("probe"));
        QCOMPARE(probe.value("bytes").toInteger(),qint64(32*24*4));
        glancelot::detail::TransferSegment transfer("Glancelot-revision-test-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(transfer.create(32*24*4));
        // The worker has opened the old source and now waits for admission.
        // Its old size/mtime check alone would accept this in-place edit.
        QImage changed(32,24,QImage::Format_RGB32);changed.fill(Qt::blue);
        QByteArray bytes;QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(changed.save(&buffer,"PNG"));buffer.close();QVERIFY(bytes.size()<=4096);
        bytes.append(QByteArray(4096-bytes.size(),'\0'));
        QFile edit(path);QVERIFY(edit.open(QIODevice::ReadWrite));
        QCOMPARE(edit.write(bytes),qint64(4096));QVERIFY(edit.flush());
        QVERIFY(edit.setFileTime(stamp,QFileDevice::FileModificationTime));edit.close();
        const auto replacementHash=hash(path);
        QCOMPARE(QFileInfo(path).size(),qint64(4096));QCOMPARE(QFileInfo(path).lastModified(),stamp);
        const auto admission=QJsonDocument(QJsonObject{{"key",transfer.key()}}).toJson(QJsonDocument::Compact)+'\n';
        QCOMPARE(process.write(admission),qint64(admission.size()));
        QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),5000);
        const auto response=QJsonDocument::fromJson(process.readLine()).object();
        QCOMPARE(response.value("phase").toString(),QString("error"));
        QVERIFY(response.value("error").toString().contains("revision"));
        QTRY_COMPARE_WITH_TIMEOUT(process.state(),QProcess::NotRunning,5000);QCOMPARE(process.exitCode(),1);
        QVERIFY(!process.readAllStandardOutput().contains("\"decoded\""));
        QCOMPARE(hash(path),replacementHash);QCOMPARE(QImage(path).pixelColor(0,0),QColor(Qt::blue));
    }
    void failedDecodeNamesTheNewRevision_data() {
        QTest::addColumn<QString>("name");QTest::addColumn<bool>("changed");QTest::addColumn<bool>("scaled");
        for(const bool scaled:{false,true})for(const QString name:{"a.png","a.dng"})for(const bool changed:{false,true})
            QTest::addRow("%s, %s%s",qPrintable(name),changed?"changed":"unchanged",scaled?", first step":"")<<name<<changed<<scaled;
    }
    // The pixels are cut off, so the decode fails after the size is announced. Only a file that was written meanwhile is worth another try.
    void failedDecodeNamesTheNewRevision() {
        QFETCH(QString,name);QFETCH(bool,changed);QFETCH(bool,scaled);QTemporaryDir files;QVERIFY(files.isValid());const auto path=files.filePath(name);
        QImage image(64,64,QImage::Format_RGB32);for(int y=0;y<64;++y)for(int x=0;x<64;++x)image.setPixel(x,y,qRgb(x*31%256,y*57%256,x*y*13%256));
        QByteArray bytes;QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly));
        if(name.endsWith("png")) {
            QVERIFY(image.save(&buffer,"PNG"));buffer.close();bytes.truncate(bytes.size()/2);
        } else { // a preview without the tables for its numbers
            QVERIFY(image.save(&buffer,"JPEG"));buffer.close();
            for(qsizetype at=2;at+4<bytes.size()&&bytes[at+1]!='\xDA';at+=2+qFromBigEndian<quint16>(bytes.constData()+at+2))if(bytes[at+1]=='\xDB')bytes[at+1]='\xFE';
            if(bytes.size()<4096)bytes.insert(bytes.size()-2,QByteArray(4096-bytes.size(),'\0'));
            QByteArray raw;QDataStream stream(&raw,QIODevice::WriteOnly);stream.setByteOrder(QDataStream::LittleEndian);
            stream.writeRawData("II",2);stream<<quint16(42)<<quint32(8)<<quint16(2)<<quint16(0x201)<<quint16(4)<<quint32(1)<<quint32(38)
                <<quint16(0x202)<<quint16(4)<<quint32(1)<<quint32(bytes.size())<<quint32(0);
            bytes=raw+bytes;
        }
        QVERIFY(write(path,bytes));QProcess process;
        process.start(decoder(),scaled?QStringList{"--tier",name.endsWith("png")?"fit":"preview","--edge","1024",path}:QStringList{path});
        const auto terminate=qScopeGuard([&]{if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(1000);}});
        QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),10000);const auto probe=QJsonDocument::fromJson(process.readLine()).object();
        QCOMPARE(probe.value("phase").toString(),QString("probe"));QCOMPARE(probe.value("bytes").toInteger(),qint64(64*64*4));
        if(changed)QVERIFY(write(path,bytes+"more"));
        glancelot::detail::TransferSegment transfer("Glancelot-failed-test-"+QUuid::createUuid().toString(QUuid::WithoutBraces));QVERIFY(transfer.create(64*64*4));
        process.write(QJsonDocument(QJsonObject{{"key",transfer.key()}}).toJson(QJsonDocument::Compact)+'\n');
        QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),10000);const auto reply=QJsonDocument::fromJson(process.readLine()).object();
        QCOMPARE(reply.value("phase").toString(),QString("error"));const auto error=reply.value("error").toString();
        QCOMPARE(error.contains("changed while decoding"),changed);QCOMPARE(error.contains("decode failed"),!changed);
    }
    void rawWorkerRevisionProtocol_data() {
        QTest::addColumn<bool>("changed");QTest::newRow("unchanged")<<false;QTest::newRow("replaced-after-probe")<<true;
    }
    void rawWorkerRevisionProtocol() {
        QFETCH(bool,changed);QTemporaryDir media;QVERIFY(media.isValid());const auto path=media.filePath("sample.dng");
        const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
        const auto raw=[&](Qt::GlobalColor color) {
            QImage image(32,24,QImage::Format_RGB32);image.fill(color);
            QByteArray jpeg;QBuffer buffer(&jpeg);if(!buffer.open(QIODevice::WriteOnly)||!image.save(&buffer,"JPEG"))return false;
            buffer.close();if(jpeg.size()<1024)jpeg.append(QByteArray(1024-jpeg.size(),'\0'));
            QByteArray bytes;QDataStream stream(&bytes,QIODevice::WriteOnly);stream.setByteOrder(QDataStream::LittleEndian);
            stream.writeRawData("II",2);stream<<quint16(42)<<quint32(8)<<quint16(2);
            stream<<quint16(0x201)<<quint16(4)<<quint32(1)<<quint32(38);
            stream<<quint16(0x202)<<quint16(4)<<quint32(1)<<quint32(jpeg.size())<<quint32(0);
            bytes+=jpeg;if(bytes.size()>4096)return false;bytes.append(QByteArray(4096-bytes.size(),'\0'));
            if(!write(path,bytes))return false;
            QFile file(path);return file.open(QIODevice::ReadWrite)&&file.setFileTime(stamp,QFileDevice::FileModificationTime);
        };
        QVERIFY(raw(Qt::red));const auto initial=fs_watch::probeSourceToken(path);QVERIFY(fs_watch::validSourceToken(initial));
        QProcess process;process.start(decoder(),{path});
        const auto terminate=qScopeGuard([&]{if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(1000);}});
        QVERIFY(process.waitForStarted(2000));QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),5000);
        const auto probe=QJsonDocument::fromJson(process.readLine()).object();QCOMPARE(probe.value("phase").toString(),QString("probe"));
        QCOMPARE(probe.value("bytes").toInteger(),qint64(3072));
        if(changed){QVERIFY(raw(Qt::blue));QCOMPARE(QFileInfo(path).size(),qint64(4096));QCOMPARE(QFileInfo(path).lastModified(),stamp);}
        const auto sourceHash=hash(path);
        glancelot::detail::TransferSegment transfer("Glancelot-raw-test-"+QUuid::createUuid().toString(QUuid::WithoutBraces));QVERIFY(transfer.create(3072));
        process.write(QJsonDocument(QJsonObject{{"key",transfer.key()}}).toJson(QJsonDocument::Compact)+'\n');
        QTRY_VERIFY_WITH_TIMEOUT(process.canReadLine(),5000);const auto reply=QJsonDocument::fromJson(process.readLine()).object();
        if(changed) {
            QCOMPARE(reply.value("phase").toString(),QString("error"));QVERIFY(reply.value("error").toString().contains("revision"));
        } else {
            QCOMPARE(reply.value("phase").toString(),QString("decoded"));QCOMPARE(reply.value("sourceToken").toString(),initial);
            QImage image(static_cast<const uchar*>(transfer.constData()),32,24,128,QImage::Format_RGBA8888);
            const auto pixel=image.pixelColor(0,0);QVERIFY(pixel.red()>200&&pixel.green()<30&&pixel.blue()<30);
            process.write("ok\n");
        }
        QTRY_COMPARE_WITH_TIMEOUT(process.state(),QProcess::NotRunning,5000);QCOMPARE(process.exitCode(),changed?1:0);
        QCOMPARE(hash(path),sourceHash);
    }
    void unavailableNativeRegistrationFallsBack() {
        QTemporaryDir dir;QVERIFY(dir.isValid());QVector<fs_watch::Observation> values;
        fs_watch::MonitorOptions options;options.registerNative=false;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),{});QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty(),5000);
        QVERIFY(!values.last().coverage);const auto file=dir.filePath("external.png");QVERIFY(write(file,"generated"));
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->entries.contains(fs_watch::key(file)),5000);
        QVERIFY(!values.last().fileEvent);QCOMPARE(monitor.stats().maxHandles,0);
    }
    void controllerPendingPrefersCompleteWorkerBaseline() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto image=dir.filePath("a.png");QVERIFY(png(image,Qt::red));
        auto partial=std::make_shared<std::atomic_bool>(true);
        QVector<fs_watch::Observation> pending;
        fs_watch::ControllerTestHooks hooks;
        hooks.options.registerNative=false;
        hooks.options.read=[partial,folder=dir.path()](const QString& path,std::stop_token stop){
            auto result=fs_watch::snapshot(path,stop);if(path==folder&&partial->load())result.complete=false;return result;
        };
        hooks.deferReconciliation=[] {return true;};
        hooks.pending=[&](const auto& value){pending.push_back(value);};
        HookScope override(hooks);ViewerController viewer;viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(!pending.isEmpty(),5000);QVERIFY(!pending.last().after->complete);
        partial->store(false);viewer.trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(pending.size()>=2&&pending.last().after->complete,5000);
        const int delivered=pending.size();viewer.trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(pending.size()>delivered,5000);
        QVERIFY(pending.last().before);QVERIFY(pending.last().before->complete);
        QVERIFY(pending.last().before->entries.contains(fs_watch::key(image)));
    }
    void ancestorAliasNavigationResetsSelection() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkpath("target/sub"));
        const auto target=root.filePath("target"),alias=root.filePath("alias");
        QVERIFY(png(target+"/sub/a.png",Qt::red));QVERIFY(directoryAlias(target,alias));
        DirectoryEntryModel grid;grid.setDirectory(alias+"/sub");grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.count()==1,5000);grid.select(0);
        QVERIFY(!grid.selectedPaths().isEmpty());grid.setDirectory(target+"/sub");
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.rowOf(target+"/sub/a.png")>=0,5000);
        QVERIFY(grid.selectedPaths().isEmpty());QCOMPARE(grid.cursorRow(),-1);
    }
    void hiddenSelectedRenameUsesUnfilteredIdentityBaseline() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto keep=dir.filePath("keep.png"),hidden=dir.filePath("hidden.png"),renamed=dir.filePath("renamed.png");
        QVERIFY(png(keep,Qt::red));QVERIFY(png(hidden,Qt::blue));const auto original=hash(hidden);
        DirectoryEntryModel grid;grid.setDirectory(dir.path());grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.count()==2,5000);
        grid.select(grid.rowOf(hidden));grid.setFilter("keep",true);
        QCOMPARE(grid.count(),1);QCOMPARE(grid.selectedCount(),0);
        QVERIFY(QFile::rename(hidden,renamed));grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(),5000);
        QCOMPARE(grid.count(),1);QCOMPARE(grid.filterPattern(),QString("keep"));QVERIFY(grid.isFilterPersistent());
        grid.clearFilter();QCOMPARE(grid.count(),2);
        QCOMPARE(grid.selectedPaths(),QStringList{renamed});QCOMPARE(grid.cursorRow(),grid.rowOf(renamed));
        QCOMPARE(hash(renamed),original);
    }
    void watchedCurrentRenameRetainsFilter_data() {
        QTest::addColumn<bool>("persistent");QTest::newRow("temporary")<<false;QTest::newRow("persistent")<<true;
    }
    void watchedCurrentRenameRetainsFilter() {
        QFETCH(bool,persistent);QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("keep.png"),b=dir.filePath("keep-renamed.png");
        QVERIFY(png(a,Qt::red));QVERIFY(png(dir.filePath("hidden.png"),Qt::blue));const auto original=hash(a);
        ViewerController viewer;DirectoryEntryModel grid;file_grid_wiring::followViewer(viewer,grid);grid.setActive(true);
        viewer.open(a);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!grid.loading()&&grid.count()==2,10000);
        viewer.setFilter("keep",persistent);QCOMPARE(grid.count(),1);
        QVERIFY(QFile::rename(a,b));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()==b&&viewer.imageReady()&&!grid.loading()&&grid.rowOf(b)>=0,10000);
        QCOMPARE(viewer.filterPattern(),QString("keep"));QCOMPARE(viewer.isFilterPersistent(),persistent);
        QCOMPARE(grid.filterPattern(),QString("keep"));QCOMPARE(grid.isFilterPersistent(),persistent);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));QCOMPARE(hash(b),original);
    }
    void renamedDirectorySelectionWithFormerPathReuse_data() {
        QTest::addColumn<int>("reuse");
        QTest::newRow("missing-old-name")<<0;QTest::newRow("different-object")<<1;QTest::newRow("alias-to-renamed-object")<<2;
    }
    void renamedDirectorySelectionWithFormerPathReuse() {
        QFETCH(int,reuse);QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("A"));
        const auto a=root.filePath("A"),b=root.filePath("B");
        QVERIFY(png(a+"/a.png",Qt::red));QVERIFY(png(a+"/selected.png",Qt::blue));
        if(fs_watch::probe(fs_watch::native(a)).identity().isEmpty())QSKIP("native directory identity unavailable; no rename qualification");
        const auto original=hash(a+"/selected.png");
        DirectoryEntryModel grid;grid.setDirectory(a);grid.setCurrentImage(a+"/a.png");grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.count()==2,5000);grid.select(grid.rowOf(a+"/selected.png"));
        QVERIFY(QDir().rename(a,b));
        if(reuse==1){QVERIFY(QDir().mkdir(a));QVERIFY(png(a+"/selected.png",Qt::green));}
        else if(reuse==2)QVERIFY(directoryAlias(b,a));
        grid.setDirectory(b);QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.rowOf(b+"/selected.png")>=0,5000);
        if(reuse==2){QVERIFY(grid.selectedPaths().isEmpty());QCOMPARE(grid.cursorRow(),-1);}
        else {QCOMPARE(grid.selectedPaths(),QStringList{b+"/selected.png"});QCOMPARE(grid.cursorRow(),grid.rowOf(b+"/selected.png"));}
        QCOMPARE(hash(b+"/selected.png"),original);
    }
    void controllerCoalescedIncompleteStillInvalidates() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto image=dir.filePath("a.png");QVERIFY(png(image,Qt::red));
        int arrivals=0;bool defer=true;
        fs_watch::ControllerTestHooks hooks;
        hooks.options.registerNative=false;
        hooks.options.read=[folder=dir.path()](const QString& path,std::stop_token stop){
            auto result=fs_watch::snapshot(path,stop);if(path==folder)result.complete=false;return result;
        };
        hooks.deferReconciliation=[&]{return defer;};
        hooks.pending=[&](const auto&){if(++arrivals>=2)defer=false;};
        HookScope override(hooks);ViewerController viewer;viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(arrivals==1&&viewer.imageReady(),10000);
        QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        QVERIFY(write(dir.filePath("external.dat"),"generated"));
        QTRY_VERIFY_WITH_TIMEOUT(arrivals>=2,6000);
        // No forced refresh: both incomplete scans coalesced with the initial marker.
        QTRY_VERIFY_WITH_TIMEOUT(invalidations.count()>0,5000);
        QCOMPARE(viewer.filePath(),image);QVERIFY(viewer.imageReady());
    }
    void theChecksumSeesWhatTwoLooksWouldSee_data() {
        QTest::addColumn<int>("what");
        int what=0;
        for(const char* row:{"nothing","a new file","a file goes","a new name","another size, same time","another time, same size","another file, same name, size and time"})
            QTest::newRow(row)<<what++;
    }
    void theChecksumSeesWhatTwoLooksWouldSee() {
        QFETCH(int,what);
        Large large;QVERIFY(large.make(8));
        const auto one=large.dir.filePath("0005.dat");
        const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
        const auto put=[&](const QString& path,const QByteArray& bytes,const QDateTime& when) {
            QFile file(path);return file.open(QIODevice::ReadWrite)&&file.write(bytes)==bytes.size()&&file.flush()&&file.setFileTime(when,QFileDevice::FileModificationTime);
        };
        QVERIFY(put(one,"generated",stamp));
        const bool numbers=fs_watch::numbersLast(large.dir.path());
        const auto before=fs_watch::checksum(large.dir.path(),numbers);QVERIFY(before);
        switch(what) {
        case 1:QVERIFY(write(large.dir.filePath("new.dat"),"generated"));break;
        case 2:QVERIFY(QFile::remove(one));break;
        case 3:QVERIFY(QFile::rename(one,large.dir.filePath("renamed.dat")));break;
        case 4:QVERIFY(put(one,"generated and more",stamp));break;
        case 5:QVERIFY(put(one,"GENERATED",stamp.addSecs(2)));break;
        case 6:QVERIFY(put(large.root.filePath("other"),"GENERATED",stamp)&&QFile::remove(one)&&QFile::rename(large.root.filePath("other"),one));break;
        default:break;
        }
        const auto after=fs_watch::checksum(large.dir.path(),numbers);QVERIFY(after);
        QCOMPARE(*after==*before,what==0);
    }
    void theChecksumIsWholeOrNothing() {
        Large large;QVERIFY(large.make(40));
        QVERIFY(fs_watch::checksum(large.dir.path(),false).has_value());
        std::stop_source stop;stop.request_stop();
        QVERIFY(!fs_watch::checksum(large.dir.path(),false,stop.get_token()).has_value());
        QVERIFY(!fs_watch::checksum(large.dir.filePath("nowhere"),false).has_value());
    }
    // Such a folder was listed again, and its ratings read again, after every look, although nothing had changed.
    void aLargeFolderIsToldOfOnlyWhenItChanges() {
        Large large;QVERIFY(large.make(8));
        const auto image=large.dir.filePath("a.png");QVERIFY(png(image,Qt::red));
        fs_watch::ControllerTestHooks hooks;hooks.options=large.options(false);
        int looks=0;hooks.pending=[&](const auto& value){looks+=value.looked;};
        HookScope override(hooks);ViewerController viewer;viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(looks>0&&viewer.imageReady(),10000);
        QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        const int first=looks;
        QTRY_VERIFY_WITH_TIMEOUT(looks>first,20000);QCOMPARE(invalidations.count(),0);
        QFile file(large.pastTheLimit());QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::Append)&&file.write("more")==4);file.close();
        QTRY_VERIFY_WITH_TIMEOUT(invalidations.count()>0,30000);
        QCOMPARE(viewer.filePath(),image);QVERIFY(viewer.imageReady());
    }
    void aLookSaysOnlyWhatItKnows() {
        Large large;QVERIFY(large.make(8));
        using fs_watch::Change;
        QVector<fs_watch::Observation> values;
        std::function<void()> meanwhile; // on the watcher's thread, in the middle of its next look
        std::atomic_bool interrupt{};
        auto options=large.options(false);
        options.read=[&,read=options.read](const QString& path,std::stop_token stop) {
            if(path==large.dir.path()&&interrupt.exchange(false))meanwhile();
            return read(path,stop);
        };
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        meanwhile=[&]{monitor.refresh();};
        const auto next=[&]{const auto before=values.size();monitor.refresh();return QTest::qWaitFor([&]{return values.size()>before;},10000);};
        const auto edit=[&]{QFile file(large.pastTheLimit());return file.open(QIODevice::WriteOnly|QIODevice::Append)&&file.write("more")==4;};
        monitor.setScope(large.dir.path(),{});
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty(),10000);QVERIFY(values[0].change==Change::Later); // there was no look before it
        QVERIFY(next());QVERIFY(next());QVERIFY(values.last().change==Change::None);
        QVERIFY(edit());
        QVERIFY(next());QVERIFY(values.last().change==Change::Seen);
        QVERIFY(next());QVERIFY(values.last().change==Change::None);
        // A new file is seen without the checksum. What is written while that is told could be missing later, so the next look tells once more.
        QVERIFY(write(large.dir.filePath("new.dat"),"generated"));
        QVERIFY(next());QVERIFY(values.last().change==Change::Seen);
        QVERIFY(next());QVERIFY(values.last().change==Change::Unknown);
        QVERIFY(next());QVERIFY(values.last().change==Change::None);
        // Somebody needs the watcher in the middle of a look. The look says nothing then, and the next one still finds the change.
        QVERIFY(edit());
        const auto from=values.size();interrupt=true;monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.size()>from&&values.last().change==Change::Seen,10000);
        for(auto i=from;i<values.size();++i)QVERIFY(values[i].change==Change::Later||values[i].change==Change::Seen);
    }
    // Only a folder that is too large for a look waits longer when a look takes long. One that is away is looked at as before, or nobody would
    // know for minutes that it is back.
    void theWaitForTheNextLook() {
        fs_watch::Snapshot whole,away,large;
        whole.complete=true;whole.end=fs_watch::Snapshot::End::Whole;large.end=fs_watch::Snapshot::End::Limit;
        QCOMPARE(fs_watch::nextWait(16000,60000,true,whole),2000);
        QCOMPARE(fs_watch::nextWait(2000,60000,false,whole),4000);
        QCOMPARE(fs_watch::nextWait(2000,30000,false,away),4000);
        QCOMPARE(fs_watch::nextWait(300000,30000,false,away),30000); // it was large and slow before
        QCOMPARE(fs_watch::nextWait(2000,100,true,large),4000);
        QCOMPARE(fs_watch::nextWait(2000,6000,true,large),60000);
        QCOMPARE(fs_watch::nextWait(2000,60000,true,large),300000);
    }
    void aFolderThatIsAwayIsLookedAtAgainSoon_data() {
        QTest::addColumn<bool>("listed");
        QTest::newRow("it can't be reached")<<false;
        QTest::newRow("it goes in the middle of its listing")<<true;
    }
    void aFolderThatIsAwayIsLookedAtAgainSoon() {
        QFETCH(bool,listed);
        QTemporaryDir dir;QVERIFY(dir.isValid()&&write(dir.filePath("a.dat"),"generated"));
        auto looks=std::make_shared<std::atomic_int>(0);
        fs_watch::MonitorOptions options;options.registerNative=false;
        options.read=[looks,listed,folder=dir.path()](const QString& path,std::stop_token stop) {
            if(path!=folder)return fs_watch::snapshot(path,stop);
            ++*looks;
            const QDeadlineTimer network(3000); // the time after which the system gives up, which is longer
            while(!network.hasExpired()&&!stop.stop_requested())QThread::msleep(20); // sleep-ok: the look itself takes that long
            fs_watch::Snapshot result;result.directory=path;
            if(listed){result=fs_watch::snapshot(path,stop);result.complete=false;result.end=fs_watch::Snapshot::End::Broken;}
            return result;
        };
        fs_watch::Monitor monitor(this,[](auto){},options);
        monitor.setScope(dir.path(),{});
        // The second look begins 4 s after the end of the first one, so after about 7 s. With ten times the time it would be 33 s.
        QTRY_VERIFY_WITH_TIMEOUT(*looks>=2,20000);
    }
    // A complete look is compared with the last complete one. It says more only if that isn't enough.
    void aCompleteLookIsComparedWithTheLastOne_data() {
        QTest::addColumn<int>("between");QTest::addColumn<bool>("based");QTest::addColumn<bool>("seen");
        QTest::newRow("something was written during a look")<<1<<true<<false;
        QTest::newRow("it was too large meanwhile")<<2<<true<<true;
        QTest::newRow("it was away meanwhile")<<3<<true<<true;
        QTest::newRow("there is no complete one")<<1<<false<<true;
    }
    void aCompleteLookIsComparedWithTheLastOne() {
        QFETCH(int,between);QFETCH(bool,based);QFETCH(bool,seen);
        QTemporaryDir dir;QVERIFY(dir.isValid()&&write(dir.filePath("a.dat"),"generated")&&write(dir.filePath("b.dat"),"generated"));
        auto kind=std::make_shared<std::atomic_int>(based?0:between);
        fs_watch::MonitorOptions options;options.registerNative=false;
        options.read=[kind,folder=dir.path()](const QString& path,std::stop_token stop) {
            const int now=path==folder?kind->load():0;
            auto result=fs_watch::snapshot(path,stop,now==2?1:20000);
            if(now!=0)result.complete=false;
            if(now==3)result.end=fs_watch::Snapshot::End::Broken;
            return result;
        };
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),{});
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty(),10000);QCOMPARE(values.last().after->complete,based);
        if(based) {
            *kind=between;monitor.refresh();
            QTRY_VERIFY_WITH_TIMEOUT(!values.last().after->complete,10000);
            QVERIFY(values.last().change>=fs_watch::Change::Unknown); // told, as it can be the last look for a while
        }
        const auto from=values.size();*kind=0;monitor.refresh();
        const auto complete=[&]{return std::find_if(values.cbegin()+from,values.cend(),[](const auto& value){return value.after->complete;});};
        QTRY_VERIFY_WITH_TIMEOUT(complete()!=values.cend(),10000);
        const auto next=*complete();
        QCOMPARE(next.change==fs_watch::Change::Seen,seen);
        QVERIFY(seen||(next.before&&next.before->complete));
    }
    // Somebody marks photos while their folder is looked at. The photos that are decoded already stay: only the marks are read again.
    void aMarkDuringALookKeepsTheDecodedPhotos_data() {
        QTest::addColumn<bool>("busy");
        QTest::newRow("the look is told")<<false;
        QTest::newRow("the next look comes before it is told")<<true;
    }
    void aMarkDuringALookKeepsTheDecodedPhotos() {
        QFETCH(bool,busy);
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto image=dir.filePath("a.png"),other=dir.filePath("b.png"),sidecar=dir.filePath("a.xmp");
        QVERIFY(png(image,Qt::red)&&png(other,Qt::blue));
        auto armed=std::make_shared<std::atomic_bool>(false),written=std::make_shared<std::atomic_bool>(false);
        bool defer=false,coverage=false;int after=0;              // the looks after the one during which it was written
        fs_watch::ControllerTestHooks hooks;hooks.baselineDeadlineMs=5000; // so that a decoded photo is kept
        hooks.options.read=[armed,written,sidecar,folder=dir.path()](const QString& path,std::stop_token stop) {
            if(path!=folder||!armed->exchange(false))return fs_watch::snapshot(path,stop);
            auto result=fs_watch::snapshot(path,stop,20000,fs_watch::IdentityByteBudget,[sidecar] {
                write(sidecar,"<x:xmpmeta xmlns:x='adobe:ns:meta/'><rdf:RDF xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#'>"
                    "<rdf:Description rdf:about='' xmlns:xmp='http://ns.adobe.com/xap/1.0/' xmp:Rating='4'/></rdf:RDF></x:xmpmeta>");
            });
            result.complete=false;written->store(true);return result; // as the folder's new time says, where the drive keeps it up to date
        };
        hooks.deferReconciliation=[&]{return defer;};
        hooks.pending=[&](const auto& value) {
            coverage=value.coverage&&value.after->complete;
            if(*written&&value.after->complete&&value.after->entries.contains(fs_watch::key(sidecar))){++after;defer=false;}
        };
        HookScope override(hooks);ViewerController viewer;viewer.open(other);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading(),10000);
        viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(coverage&&viewer.imageReady()&&!viewer.loading(),10000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.decodedCacheCount()>=2,10000);
        auto* culling=qobject_cast<glancelot::CullingController*>(viewer.culling());QVERIFY(culling);
        QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        int least=viewer.decodedCacheCount();
        connect(&viewer,&ViewerController::cacheChanged,this,[&]{least=std::min(least,viewer.decodedCacheCount());});
        const auto disconnected=qScopeGuard([&]{disconnect(&viewer,&ViewerController::cacheChanged,this,nullptr);});
        defer=busy;armed->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(after>=2,20000); // the second one comes when the first has been dealt with
        QTRY_COMPARE_WITH_TIMEOUT(culling->marksOf(image).value("rating").toInt(),4,10000);
        QVERIFY2(least>=2,qPrintable(QString("%1 decoded photos were left").arg(least)));
        QVERIFY(invalidations.count()<=(busy?0:1));             // the look during which it was written can't say what it was
    }
    // What the watch on the folder above is for. The regular look comes half a minute later, so it isn't what finds it.
    void aLargeFolderThatMovesIsFoundAtOnce_data() {
        QTest::addColumn<QString>("what");
        for(const char* row:{"renamed","moved away","deleted","replaced","back again"})QTest::newRow(row)<<QString(row);
    }
    void aLargeFolderThatMovesIsFoundAtOnce() {
        QFETCH(QString,what);
        Large large;QVERIFY(large.make(8)&&QDir(large.root.path()).mkdir("elsewhere"));
        const auto folder=large.dir.path(),away=large.root.filePath("elsewhere/photos"),renamed=large.root.filePath("renamed");
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},large.options(true));
        monitor.setScope(folder,{});
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().coverage,10000);
        QVERIFY(!values.last().after->complete);
        const auto original=values.last().after->revision;
        if(what=="back again") {
            QVERIFY(QDir().rename(folder,away));
            QTRY_VERIFY_WITH_TIMEOUT(!values.last().after->revision.known,10000);
        }
        for(int i=0;i<4;++i) { // each look makes the wait for the next one longer
            const auto before=values.size();monitor.refresh();QTRY_VERIFY_WITH_TIMEOUT(values.size()>before,10000);
        }
        const auto from=values.size();
        const auto later=[&](const auto& says){return std::any_of(values.cbegin()+from,values.cend(),says);};
        if(what=="renamed") {
            if(original.identity().isEmpty())QSKIP("this drive doesn't say which folder it is");
            QVERIFY(QDir().rename(folder,renamed));
            QTRY_VERIFY_WITH_TIMEOUT(later([&](const auto& value){return value.renamedDirectory==renamed;}),15000);
        } else if(what=="back again") {
            QVERIFY(QDir().rename(away,folder));
            QTRY_VERIFY_WITH_TIMEOUT(later([](const auto& value){return value.after->revision.known&&value.change==fs_watch::Change::Seen;}),15000);
        } else if(what=="replaced") {
            QVERIFY(QDir().rename(folder,away)&&large.make(8));
            QTRY_VERIFY_WITH_TIMEOUT(later([&](const auto& value){return value.after->revision.known&&!(value.after->revision==original)&&value.change==fs_watch::Change::Seen;}),15000);
        } else {
            QVERIFY(what=="deleted"?QDir(folder).removeRecursively():QDir().rename(folder,away));
            QTRY_VERIFY_WITH_TIMEOUT(later([](const auto& value){return !value.after->revision.known;}),15000);
        }
    }
    // Other programs make files in the folder above, one after the other, while the marks of a large folder are read. Each of them had it
    // looked at, and its marks read from the beginning. Counted, because a time would say nothing on a busy machine.
    void aBusyFolderAboveLeavesALargeOneAlone() {
        Large large;QVERIFY(large.make(8));
        const auto image=large.dir.filePath("a.png");QVERIFY(png(image,Qt::red));
        for(int i=0;i<600;++i)QVERIFY(QFile::copy(image,large.dir.filePath(QString("b%1.png").arg(i,4,10,QChar('0')))));
        fs_watch::ControllerTestHooks hooks;hooks.options=large.options(true);
        int told=0;bool coverage=false;hooks.pending=[&](const auto& value){++told;coverage=value.coverage;};
        HookScope override(hooks);ViewerController viewer;viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(coverage&&viewer.imageReady()&&viewer.fileCount()==601,10000);
        auto* culling=qobject_cast<glancelot::CullingController*>(viewer.culling());QVERIFY(culling);
        QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        const int before=*large.looks;
        culling->setFilter("rejected");
        constexpr int kFiles=20;
        for(int i=0;i<kFiles;++i) {
            const int known=told;
            QVERIFY(write(large.root.filePath(QString("temporary-%1").arg(i)),"generated"));
            QTRY_VERIFY_WITH_TIMEOUT(told>known,10000);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling(),30000);
        QCOMPARE(invalidations.count(),0);
        QVERIFY2(*large.looks-before<kFiles/2,qPrintable(QString("%1 looks at the folder for %2 files above it").arg(*large.looks-before).arg(kFiles)));
    }
    void permanentlyIncompleteScopeStillRefreshesAutomatically() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto image=dir.filePath("a.png");QVERIFY(png(image,Qt::red));
        fs_watch::ControllerTestHooks hooks;hooks.options.registerNative=false;
        hooks.options.read=[folder=dir.path()](const QString& path,std::stop_token stop){
            auto result=fs_watch::snapshot(path,stop);if(path==folder)result.complete=false;return result;
        };
        HookScope override(hooks);ViewerController viewer;QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        viewer.open(image);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        const auto prior=invalidations.count();QVERIFY(png(dir.filePath("external.png"),Qt::blue));
        // No F5: the degraded periodic observation must still invalidate listings.
        QTRY_VERIFY_WITH_TIMEOUT(invalidations.count()>prior,10000);
        QCOMPARE(viewer.filePath(),image);QVERIFY(viewer.imageReady());
        QVERIFY(!viewer.directoryError().isEmpty());
    }
    void noncurrentSameTupleReplacementInvalidatesCache() {
        // Match the IPC fixture's baseline wait so this asserts the cached revision path.
        fs_watch::ControllerTestHooks cacheHooks;cacheHooks.baselineDeadlineMs=5000;
        HookScope awaitBaseline(cacheHooks);
        QTemporaryDir files;QVERIFY(files.isValid());QVERIFY(QDir(files.path()).mkpath("sub/leaf"));
        const auto a=files.filePath("a.png"),b=files.filePath("sub/leaf/b.png");
        const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
        const auto replace=[&](Qt::GlobalColor color) {
            if(!png(a,color))return false;
            QFile file(a);
            return file.open(QIODevice::ReadWrite)&&file.size()<=4096&&file.resize(4096)&&
                file.setFileTime(stamp,QFileDevice::FileModificationTime);
        };
        QVERIFY(replace(Qt::red));QVERIFY(png(b,Qt::green));const auto bHash=hash(b);
        ViewerController viewer;viewer.setBoundaryMode("continue");viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!viewer.loading()&&viewer.fileCount()==1,10000);
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
        const auto awaitPath=[&](const QString& expected) {
            return viewer.filePath()==QFileInfo(expected).absoluteFilePath()&&viewer.imageReady()&&!viewer.loading();
        };
        viewer.next();QTRY_VERIFY_WITH_TIMEOUT(awaitPath(b),10000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.decodedCacheCount()>=2,5000);
        viewer.previous();QTRY_VERIFY_WITH_TIMEOUT(awaitPath(a),10000);
        QVERIFY(viewer.isLastDecodeCacheHit()); // Preserve genuine unchanged-source hits.
        viewer.next();QTRY_VERIFY_WITH_TIMEOUT(awaitPath(b),10000);
        QTest::qWait(400);
        // A is outside current directory, parent and image watches, even with FS enabled.
        QVERIFY(replace(Qt::blue));const auto replacementHash=hash(a);
        QCOMPARE(QFileInfo(a).size(),qint64(4096));QCOMPARE(QFileInfo(a).lastModified(),stamp);
        QCOMPARE(QImage(a).pixelColor(0,0),QColor(Qt::blue));
        viewer.previous();QTRY_VERIFY_WITH_TIMEOUT(awaitPath(a),10000);
        QCOMPARE(hash(a),replacementHash);QCOMPARE(hash(b),bHash);
        qInfo()<<"noncurrent replacement: source"<<QImage(a).pixelColor(0,0)
               <<"display"<<viewer.image().pixelColor(0,0)<<"cache hit"<<viewer.isLastDecodeCacheHit();
        QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));
        QVERIFY(!viewer.isLastDecodeCacheHit());
    }
    void retargetDuringEnumerationRefusesCompleteMembership_data() {
        QTest::addColumn<bool>("backToA");QTest::newRow("A-B")<<false;QTest::newRow("A-B-A")<<true;
    }
    void retargetDuringEnumerationRefusesCompleteMembership() {
        QFETCH(bool,backToA);QTemporaryDir root;QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkdir("A"));QVERIFY(QDir(root.path()).mkdir("B"));
        const auto a=root.filePath("A"),b=root.filePath("B"),alias=root.filePath("alias");
        QVERIFY(write(a+"/a.dat","A"));QVERIFY(write(b+"/b.dat","B"));QVERIFY(directoryAlias(a,alias));
        const auto before=fs_watch::snapshot(alias);QVERIFY(before.complete);bool changed=false;
        const auto after=fs_watch::snapshot(alias,{},20000,fs_watch::IdentityByteBudget,[&] {
            QThread::msleep(20);changed=removeAlias(alias)&&directoryAlias(b,alias);
            if(changed&&backToA){QThread::msleep(20);changed=removeAlias(alias)&&directoryAlias(a,alias);}
        });
        QVERIFY(changed);QVERIFY(!after.complete);QVERIFY(fs_watch::renames(before,after).isEmpty());
        QVERIFY(fs_watch::snapshot(alias).complete);
    }
    void retargetRearmsNativeAliasWatch_data() {
        QTest::addColumn<int>("kind");QTest::newRow("directory")<<0;QTest::newRow("image")<<1;QTest::newRow("parent")<<2;
    }
    void retargetRearmsNativeAliasWatch() {
        QFETCH(int,kind);
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("A"));QVERIFY(QDir(root.path()).mkdir("B"));
        const auto a=root.filePath("A"),b=root.filePath("B"),alias=root.filePath("alias");
        if(kind==2){QVERIFY(QDir().mkdir(a+"/sub"));QVERIFY(QDir().mkdir(b+"/sub"));}
        if(kind==1){QVERIFY(write(a+"/current.dat","A"));QVERIFY(write(b+"/current.dat","B"));}
        const auto scope=kind==2?alias+"/sub":alias;
        const auto expected=fs_watch::snapshot(kind==2?b+"/sub":b).revision.identity();
        QVERIFY(directoryAlias(a,alias));QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));});
        monitor.setScope(scope,kind==1?alias+"/current.dat":QString{});
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().coverage,5000);
        QVERIFY(removeAlias(alias));QVERIFY(directoryAlias(b,alias));monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->revision.identity()==expected&&values.last().coverage,5000);
        const auto count=values.size();QVERIFY(write(b+(kind==1?"/current.dat":"/native-event.dat"),"generated changed bytes"));
        // Strictly shorter than the healthy 2s polling interval: native B delivery.
        QTRY_VERIFY_WITH_TIMEOUT(values.size()>count&&(kind==1?values.last().fileEvent:
            (kind==2?values.last().parentAfter:values.last().after)->entries.contains(fs_watch::key(alias+"/native-event.dat"))),1500);
        QVERIFY(values.last().coverage);QVERIFY(monitor.stats().maxHandles<=3);
    }
    void controllerLateCoalescedBaselineDecodesOnce_data() {
        QTest::addColumn<bool>("newerOpen");
        QTest::newRow("fresh-pixels")<<false;QTest::newRow("newer-open-wins")<<true;
    }
    void controllerLateCoalescedBaselineDecodesOnce() {
        QFETCH(bool,newerOpen);QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("a.png"),b=dir.filePath("b.png"),traceFile=dir.filePath("trace.txt");
        QVERIFY(png(a,Qt::red));QVERIFY(png(b,Qt::green));
        const bool hadTrace=qEnvironmentVariableIsSet("GLANCELOT_TRACE_FILE");const auto oldTrace=qgetenv("GLANCELOT_TRACE_FILE");
        qputenv("GLANCELOT_TRACE_FILE",traceFile.toUtf8());
        const auto restoreTrace=qScopeGuard([&]{if(hadTrace)qputenv("GLANCELOT_TRACE_FILE",oldTrace);else qunsetenv("GLANCELOT_TRACE_FILE");});
        auto gate=std::make_shared<std::atomic_bool>(false);auto reads=std::make_shared<std::atomic_int>(0);
        const auto release=qScopeGuard([gate]{gate->store(true);});
        fs_watch::ControllerTestHooks hooks;hooks.options.registerNative=false;
        hooks.options.read=[gate,reads,folder=dir.path()](const QString& path,std::stop_token stop){
            if(path==folder&&reads->fetch_add(1)==0)
                while(!gate->load()&&!stop.stop_requested())QThread::msleep(2);
            return fs_watch::snapshot(path,stop);
        };
        HookScope override(hooks);ViewerController viewer;viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
        QVERIFY(png(a,Qt::blue));
        if(newerOpen){viewer.open(b);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);QCOMPARE(viewer.filePath(),b);}
        gate->store(true);
        // Do not dispatch receiver events until the worker has scanned twice.
        QElapsedTimer timeout;timeout.start();while(reads->load()<2&&timeout.elapsed()<6000)QThread::msleep(5);
        QVERIFY(reads->load()>=2);QThread::msleep(100);
        const auto expected=newerOpen?QColor(Qt::green):QColor(Qt::blue);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&viewer.image().pixelColor(0,0)==expected,10000);
        QCOMPARE(viewer.filePath(),newerOpen?b:a);QTest::qWait(2300);
        QFile trace(traceFile);QVERIFY(trace.open(QIODevice::ReadOnly));
        // EN-11: b's late baseline registers the revision b was decoded from, which
        // proves b current, so it costs no third decode unless b has no source token.
        const bool bProvable=!fs_watch::sourceToken(fs_watch::probe(fs_watch::native(b))).isEmpty();
        QCOMPARE(trace.readAll().count("decode:begin\n"),newerOpen?(bProvable?2:3):2);
        QCOMPARE(viewer.image().pixelColor(0,0),expected);
    }
    void delayedOldScopeAndStormAreBounded() {
        QTemporaryDir a,b;QVERIFY(a.isValid()&&b.isValid());
        auto entered=std::make_shared<std::atomic_bool>(false);
        fs_watch::MonitorOptions options;
        options.read=[entered,slow=a.path()](const QString& path,std::stop_token stop) {
            if(path==slow&&!entered->exchange(true))QThread::msleep(300);
            return fs_watch::snapshot(path,stop);
        };
        QVector<fs_watch::Observation> accepted;
        fs_watch::Monitor* current=nullptr;
        fs_watch::Monitor monitor(this,[&](auto value){if(value.scope==current->generation())accepted.push_back(std::move(value));},options);
        current=&monitor;monitor.setScope(a.path(),{});QTRY_VERIFY_WITH_TIMEOUT(entered->load(),5000);
        for(int i=0;i<1000;++i)monitor.setScope(i%2?a.path():b.path(),{});
        const auto newest=monitor.setScope(b.path(),{});
        QTRY_VERIFY_WITH_TIMEOUT(!accepted.isEmpty()&&accepted.last().scope==newest,5000);
        for(const auto& value:accepted)QCOMPARE(value.scope,newest);
        QVERIFY(monitor.stats().snapshots<=4);QVERIFY(monitor.stats().maxHandles<=3);
    }
    void firstUnacknowledgedBaselineRetainsRenameIdentity_data() {
        QTest::addColumn<bool>("renameDirectory");
        QTest::newRow("image")<<false;QTest::newRow("directory")<<true;
    }
    void firstUnacknowledgedBaselineRetainsRenameIdentity() {
        QFETCH(bool,renameDirectory);
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("album"));
        const auto directory=root.filePath("album"),moved=root.filePath("moved");
        const auto original=directory+"/a.png",renamed=directory+"/b.png";
        QVERIFY(write(original,"original generated bytes"));
        const auto identity=fs_watch::probe(fs_watch::native(original)).identity();
        if(identity.isEmpty())QSKIP("filesystem has no unambiguous native identity; refusal cases are covered separately");
        fs_watch::MonitorOptions options;options.manualBaseline=true;
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(directory,original);
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().after->complete,5000);
        QVERIFY(!values.last().before);
        // Navigation is busy from the first delivery: deliberately never acknowledge it.
        if(renameDirectory)QVERIFY(QDir().rename(directory,moved));
        else {QVERIFY(QFile::rename(original,renamed));QVERIFY(write(original,"replacement at old name"));}
        monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.size()>1,5000);
        QVERIFY(values.last().before);
        QVERIFY(values.last().before->entries.contains(fs_watch::key(original)));
        if(renameDirectory)QCOMPARE(values.last().renamedDirectory,moved);
        else QCOMPARE(values.last().renamedImage,renamed);
        QVERIFY(monitor.stats().maxHandles<=3);
    }
    void firstBaselineMarkerSurvivesPublicationCoalescing() {
        QTemporaryDir dir;QVERIFY(dir.isValid());QVector<fs_watch::Observation> values;
        fs_watch::MonitorOptions options;options.manualBaseline=true;options.registerNative=false;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),{});
        QElapsedTimer timeout;timeout.start();
        // Deliberately do not dispatch receiver events until both scans publish.
        while(monitor.stats().snapshots<1&&timeout.elapsed()<5000)QThread::msleep(5);
        QVERIFY(monitor.stats().snapshots>=1);QVERIFY(values.isEmpty());monitor.refresh();
        while(monitor.stats().snapshots<2&&timeout.elapsed()<5000)QThread::msleep(5);
        QVERIFY(monitor.stats().snapshots>=2);QVERIFY(values.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(values.size(),1,5000);
        QVERIFY(values.last().before);QVERIFY(values.last().baseline);
    }
    void incompleteMonitorObservationRetainsCompleteBaseline_data() {
        QTest::addColumn<bool>("manual");QTest::addColumn<bool>("firstIncomplete");
        QTest::newRow("automatic-middle-partial")<<false<<false;
        QTest::newRow("manual-middle-partial")<<true<<false;
        QTest::newRow("automatic-first-partial")<<false<<true;
        QTest::newRow("manual-first-partial")<<true<<true;
    }
    void incompleteMonitorObservationRetainsCompleteBaseline() {
        QFETCH(bool,manual);QFETCH(bool,firstIncomplete);
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto a=dir.filePath("a.png"),b=dir.filePath("b.png");
        QVERIFY(write(a,"generated original"));
        if(fs_watch::probe(fs_watch::native(a)).identity().isEmpty())QSKIP("native identity is unavailable; refusal cases are separate");
        auto partial=std::make_shared<std::atomic_bool>(firstIncomplete);
        fs_watch::MonitorOptions options;options.manualBaseline=manual;options.registerNative=false;
        options.read=[partial,folder=dir.path()](const QString& path,std::stop_token stop) {
            auto result=fs_watch::snapshot(path,stop);if(path==folder&&partial->load())result.complete=false;return result;
        };
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),a);QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty(),5000);
        if(firstIncomplete) {
            QVERIFY(!values.last().after->complete);partial->store(false);monitor.refresh();
            QTRY_VERIFY_WITH_TIMEOUT(values.last().after->complete,5000);
            // The first complete publication is also left unacknowledged.
        } else {
            QVERIFY(values.last().after->complete);if(manual)monitor.acknowledge(values.last());
            partial->store(true);monitor.refresh();
            QTRY_VERIFY_WITH_TIMEOUT(!values.last().after->complete,5000);
            if(manual)monitor.acknowledge(values.last());partial->store(false);
        }
        QVERIFY(QFile::rename(a,b));monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->complete&&values.last().after->entries.contains(fs_watch::key(b)),5000);
        QVERIFY(values.last().before&&values.last().before->complete);
        QCOMPARE(values.last().renamedImage,b);
    }
    void deferredBaselineRetainsOriginalRenameIdentity() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("a.png"),b=dir.filePath("b.png"),c=dir.filePath("c.png");
        QVERIFY(write(a,"generated original"));
        const auto identity=fs_watch::probe(fs_watch::native(a)).identity();
        fs_watch::MonitorOptions options;options.manualBaseline=true;
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),a);
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().after->complete,5000);
        monitor.acknowledge(values.last());
        QVERIFY(QFile::rename(a,b));monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->entries.contains(fs_watch::key(b)),5000);
        if(!identity.isEmpty())QCOMPARE(values.last().renamedImage,b);
        // Simulate a controller busy with navigation: this delivery is not yet
        // reconciled, so the next worker result must still match from a.
        QVERIFY(QFile::rename(b,c));monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->entries.contains(fs_watch::key(c)),5000);
        QVERIFY(values.last().before);
        QVERIFY(values.last().before->entries.contains(fs_watch::key(a)));
        if(!identity.isEmpty())QCOMPARE(values.last().renamedImage,c);
        monitor.acknowledge(values.last());QVERIFY(monitor.stats().maxHandles<=3);
    }
    void linkedScopeMonitorsTargetAndPreservesRenameSelection() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("target directory"));
        const auto target=root.filePath("target directory"),alias=root.filePath("linked scope");
        QVERIFY(png(target+"/a.png",Qt::red));
        QVERIFY(directoryAlias(target,alias));
        QVERIFY(fs_watch::probe(fs_watch::native(alias)).link);
        QVERIFY(fs_watch::snapshot(alias).complete);
        const auto a=alias+"/a.png",b=alias+"/b.png";
        const auto identity=fs_watch::probe(fs_watch::native(a)).identity();const auto original=hash(a);
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));});
        monitor.setScope(alias,a);
        QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().after->complete&&values.last().coverage,5000);
        ViewerController viewer;viewer.open(a);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        QCOMPARE(viewer.filePath(),a);QVERIFY(viewer.directoryError().isEmpty());
        QSignalSpy invalidations(&viewer,&ViewerController::filesInvalidated);
        QTest::qWait(2300);QCOMPARE(invalidations.count(),0);
        DirectoryEntryModel grid;grid.setDirectory(alias);grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.count()==1,5000);grid.select(grid.rowOf(a));
        QVERIFY(QFile::rename(a,b));monitor.refresh();grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->entries.contains(fs_watch::key(b)),5000);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.rowOf(b)>=0,5000);
        if(!identity.isEmpty()) {
            QCOMPARE(values.last().renamedImage,b);QCOMPARE(grid.selectedPaths(),QStringList{b});
            QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),b,10000);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
            QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
        } else QWARN("Native identity unavailable: linked-scope rename inference is unqualified on this filesystem");
        QVERIFY(viewer.directoryError().isEmpty());QCOMPARE(hash(b),original);QVERIFY(monitor.stats().maxHandles<=3);
        grid.setDirectory(target);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.rowOf(target+"/b.png")>=0,5000);
        QVERIFY(grid.selectedPaths().isEmpty());QCOMPARE(grid.cursorRow(),-1);
    }
    void danglingDirectoryAliasNeverProvesCompleteMembership() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("target"));
        const auto target=root.filePath("target"),alias=root.filePath("alias");
        QVERIFY(directoryAlias(target,alias));QVERIFY(fs_watch::snapshot(alias).complete);
        QVERIFY(QDir().rmdir(target));const auto result=fs_watch::snapshot(alias);
        QVERIFY(!result.complete);QVERIFY(result.entries.isEmpty());
    }
#ifndef Q_OS_WIN
    void directoryAliasToRegularFileNeverProvesMembership() {
        QTemporaryDir root;QVERIFY(root.isValid());const auto target=root.filePath("file"),alias=root.filePath("alias");
        QVERIFY(write(target,"generated"));QVERIFY(directoryAlias(target,alias));
        const auto result=fs_watch::snapshot(alias);QVERIFY(!result.complete);QVERIFY(result.entries.isEmpty());
    }
#endif
    void establishedWatchLossAndRearm() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        auto gate=std::make_shared<std::atomic_bool>(true);
        fs_watch::MonitorOptions options;options.registrationGate=gate;
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));},options);
        monitor.setScope(dir.path(),{});QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty()&&values.last().coverage,5000);
        gate->store(false);QTRY_VERIFY_WITH_TIMEOUT(!values.last().coverage,5000);
        const auto file=dir.filePath("missed-event.png");QVERIFY(write(file,"disposable"));
        QTRY_VERIFY_WITH_TIMEOUT(values.last().after->entries.contains(fs_watch::key(file)),5000);
        QVERIFY(!values.last().fileEvent);QVERIFY(!values.last().coverage);
        gate->store(true);QTRY_VERIFY_WITH_TIMEOUT(values.last().coverage,10000);
        QVERIFY(monitor.stats().maxHandles<=3);
    }
    void continuousNativeChangesCannotStarvePublication() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto path=dir.filePath("storm.bin");QVERIFY(write(path,"initial"));
        QVector<fs_watch::Observation> values;
        fs_watch::Monitor monitor(this,[&](auto value){values.push_back(std::move(value));});
        monitor.setScope(dir.path(),path);QTRY_VERIFY_WITH_TIMEOUT(!values.isEmpty(),5000);
        const auto initial=values.size();QElapsedTimer elapsed;elapsed.start();
        std::jthread writer([path](std::stop_token stop){
            for(int i=0;i<150&&!stop.stop_requested();++i){write(path,QByteArray::number(i));QThread::msleep(10);}
        });
        QTRY_VERIFY_WITH_TIMEOUT(values.size()>initial,3000);
        GLANCELOT_BUDGET_VERIFY2(elapsed.elapsed()<1200,"continuous events postponed publication past maximum debounce plus scheduling allowance");
        writer.request_stop();writer.join();QVERIFY(monitor.stats().maxHandles<=3);
    }
    void blockedProbeDoesNotBlockClose() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        auto entered=std::make_shared<std::atomic_bool>(false),finished=std::make_shared<std::atomic_bool>(false);
        fs_watch::MonitorOptions options;
        options.read=[entered,finished](const QString& path,std::stop_token stop) {
            if(!entered->exchange(true)){QThread::msleep(1500);finished->store(true);}
            return fs_watch::snapshot(path,stop);
        };
        auto monitor=std::make_unique<fs_watch::Monitor>(this,[](auto){},options);
        monitor->setScope(dir.path(),{});QTRY_VERIFY_WITH_TIMEOUT(entered->load(),5000);
        QElapsedTimer elapsed;elapsed.start();monitor.reset();GLANCELOT_BUDGET_VERIFY(elapsed.elapsed()<750);
        QTRY_VERIFY_WITH_TIMEOUT(finished->load(),3000);
    }
    void rapidExplicitNavigationCannotRestoreOldPixels() {
        QTemporaryDir a,b;QVERIFY(a.isValid()&&b.isValid());
        const auto first=a.filePath("a.png"),last=b.filePath("b.png");QVERIFY(png(first,Qt::red));QVERIFY(png(last,Qt::blue));
        ViewerController viewer;
        for(int i=0;i<20;++i){viewer.open(first);viewer.open(last);}
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&viewer.filePath()==last,10000);
        QTest::qWait(500);QCOMPARE(viewer.filePath(),last);QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));
    }
    void liveLargeDecodeCancellationKeepsExplicitOpen() {
        QTemporaryDir media;QVERIFY(media.isValid());
        const auto large=media.filePath("large.png"),final=media.filePath("final.png");
        QVERIFY(png(large,Qt::red,QSize(4096,4096)));QVERIFY(png(final,Qt::blue));
        const auto largeHash=hash(large),finalHash=hash(final);
        ViewerController viewer;
        const auto liveWorker=[&] {
            for(auto* process:viewer.findChildren<QProcess*>())
                if(process->state()==QProcess::Running)return true;
            return false;
        };
        for(const int delay:{0,20,100}) {
            viewer.open(large);
            QTRY_VERIFY_WITH_TIMEOUT(liveWorker(),5000);
            if(delay)QTest::qWait(delay);
            QElapsedTimer cancellation;cancellation.start();viewer.open(final);
            GLANCELOT_BUDGET_VERIFY2(cancellation.elapsed()<750,"cancelling a live decoder blocked the GUI");
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&viewer.filePath()==final,10000);
            QTest::qWait(150);
            QCOMPARE(viewer.filePath(),final);QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::blue));
        }
        QCOMPARE(hash(large),largeHash);QCOMPARE(hash(final),finalHash);
    }
    void replacementAndUnrelatedChanges() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto image=dir.filePath("current.png");
        QVERIFY(png(image,Qt::red));ViewerController viewer;viewer.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
        QTest::qWait(250);QSignalSpy images(&viewer,&ViewerController::imageChanged),invalidated(&viewer,&ViewerController::filesInvalidated);
        QVERIFY(write(dir.filePath("unrelated.txt"),"generated"));
        QTRY_VERIFY_WITH_TIMEOUT(!invalidated.isEmpty(),5000);QTest::qWait(250);
        QCOMPARE(images.size(),0);QCOMPARE(viewer.filePath(),image);
        for(const auto color:{Qt::green,Qt::blue,Qt::yellow}) {
            QVERIFY(png(image,color));
            QTRY_COMPARE_WITH_TIMEOUT(viewer.image().pixelColor(0,0),QColor(color),10000);
        }
        const auto finalHash=hash(image);QTest::qWait(300);QCOMPARE(hash(image),finalHash);
    }
    void emptyFolderAndRenamedDirectoryRecover() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("album"));
        const auto album=root.filePath("album"),moved=root.filePath("moved");
        ViewerController viewer;DirectoryEntryModel grid;file_grid_wiring::followViewer(viewer,grid);grid.setActive(true);
        viewer.navigateDirectory(album);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.directoryPending()&&fs_watch::key(viewer.directory())==fs_watch::key(album),10000);
        QCOMPARE(viewer.fileCount(),0);QTest::qWait(250);
        const auto a=album+"/a.png",b=album+"/b.png";
        QVERIFY(png(a,Qt::red));QVERIFY(png(b,Qt::blue));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.fileCount()==2&&!grid.loading()&&grid.count()==2,5000);
        viewer.open(a);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        grid.select(grid.rowOf(b));QTest::qWait(250);
        const auto identity=fs_watch::probe(fs_watch::native(album)).identity();
        QVERIFY(QDir().rename(album,moved));
        if(!identity.isEmpty()) {
            QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),moved+"/a.png",10000);
            QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.rowOf(moved+"/b.png")>=0,5000);
            QCOMPARE(grid.selectedPaths(),QStringList{moved+"/b.png"});
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(viewer.filePath()!=a||!viewer.directoryError().isEmpty(),10000);
        }
    }
    void renamedDirectorySurvivesOldPathReuse() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("album"));
        const auto album=root.filePath("album"),moved=root.filePath("moved");
        const auto source=album+"/photo.png";QVERIFY(png(source,Qt::red));
        const auto identity=fs_watch::probe(fs_watch::native(album)).identity();
        const auto original=hash(source);
        ViewerController viewer;viewer.open(source);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);QTest::qWait(250);
        QVERIFY(QDir().rename(album,moved));QVERIFY(QDir(root.path()).mkdir("album"));
        QVERIFY(png(source,Qt::blue));
        if(!identity.isEmpty()) {
            QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),moved+"/photo.png",10000);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
            QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
        }
        QCOMPARE(hash(moved+"/photo.png"),original);
    }
    void selectedNoncurrentRenameAndCurrentRename() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto a=dir.filePath("a.png"),b=dir.filePath("b.png"),c=dir.filePath("c.png");
        QVERIFY(png(a,Qt::red));QVERIFY(png(b,Qt::blue));
        ViewerController viewer;DirectoryEntryModel grid;file_grid_wiring::followViewer(viewer,grid);grid.setActive(true);viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!grid.loading()&&grid.count()==2,10000);
        grid.select(grid.rowOf(b));QCOMPARE(grid.selectedPaths(),QStringList{b});
        const auto identity=fs_watch::probe(fs_watch::native(b)).identity();
        QTest::qWait(250);QVERIFY(QFile::rename(b,c));
        QTRY_VERIFY_WITH_TIMEOUT(grid.rowOf(c)>=0&&!grid.loading(),5000);
        if(!identity.isEmpty())QCOMPARE(grid.selectedPaths(),QStringList{c});
        QCOMPARE(viewer.filePath(),a);
        const auto moved=dir.filePath("renamed-current.png");const auto original=hash(a);
        const auto currentIdentity=fs_watch::probe(fs_watch::native(a)).identity();QVERIFY(QFile::rename(a,moved));
        if(!currentIdentity.isEmpty())QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),moved,10000);
        QCOMPARE(hash(moved),original);
    }
    void renamedCurrentSurvivesOldPathReuse() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto source=dir.filePath("current.png"),moved=dir.filePath("renamed.png");
        QVERIFY(png(source,Qt::red));
        const auto identity=fs_watch::probe(fs_watch::native(source)).identity();
        ViewerController viewer;DirectoryEntryModel grid;
        file_grid_wiring::followViewer(viewer,grid);grid.setActive(true);viewer.open(source);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!grid.loading()&&grid.count()==1,10000);
        grid.select(grid.rowOf(source));QTest::qWait(250);
        const auto original=hash(source);
        QVERIFY(QFile::rename(source,moved));QVERIFY(png(source,Qt::blue));
        if(!identity.isEmpty()) {
            QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),moved,10000);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&!grid.loading()&&grid.count()==2,10000);
            QCOMPARE(viewer.image().pixelColor(0,0),QColor(Qt::red));
            QCOMPARE(grid.selectedPaths(),QStringList{moved});
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(!grid.loading()&&grid.count()==2,10000);
        }
        QCOMPARE(hash(moved),original);
    }
    void currentCaseOnlyRenameRetainsNavigation() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto source=dir.filePath("photo.png"),target=dir.filePath("PHOTO.png");
        QVERIFY(png(source,Qt::red));const auto original=hash(source);
        ViewerController viewer;viewer.open(source);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);QTest::qWait(250);
        std::error_code error;std::filesystem::rename(fs_watch::native(source),fs_watch::native(target),error);QVERIFY2(!error,error.message().c_str());
        QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),target,10000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&viewer.snapshot().files.size()==1&&viewer.snapshot().files.front().filename()=="PHOTO.png",10000);
        QTRY_COMPARE_WITH_TIMEOUT(viewer.currentIndex(),1,10000);QCOMPARE(hash(target),original);
    }
    void localDeleteDoesNotAdvanceTwiceAndRefreshCommand() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("a.png"),b=dir.filePath("b.png"),c=dir.filePath("c.png");
        for(const auto& name:{a,b,c})QVERIFY(png(name,Qt::red));
        ViewerController viewer;viewer.open(b);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady()&&viewer.fileCount()==3,10000);
        QTest::qWait(250);QVERIFY(QFile::remove(b));viewer.reconcileRemovedPaths({b});
        QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),c,10000);QTest::qWait(700);QCOMPARE(viewer.filePath(),c);
        QCOMPARE(viewer.bindingFor("refresh"),QString("F5"));
        QSignalSpy invalidated(&viewer,&ViewerController::filesInvalidated);viewer.trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(!invalidated.isEmpty(),5000);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        QCOMPARE(viewer.filePath(),c);
    }
    void failedSourceAndRefreshPreserveWidenedRoot() {
        QTemporaryDir root;QVERIFY(root.isValid());QVERIFY(QDir(root.path()).mkdir("album"));
        const auto photo=root.filePath("album/photo.png");QVERIFY(png(photo,Qt::red));
        ViewerController viewer;viewer.open(photo);QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        viewer.raiseRoot();QTRY_COMPARE_WITH_TIMEOUT(fs_watch::key(fs_watch::display(viewer.snapshot().root)),fs_watch::key(root.path()),10000);
        viewer.open(root.filePath("album/missing.png"));QTRY_VERIFY_WITH_TIMEOUT(!viewer.loading(),10000);
        QCOMPARE(fs_watch::key(fs_watch::display(viewer.snapshot().root)),fs_watch::key(root.path()));
        viewer.trigger("refresh");QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(),photo,10000);
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(),10000);
        QCOMPARE(fs_watch::key(fs_watch::display(viewer.snapshot().root)),fs_watch::key(root.path()));
    }
    void nativeEventsRefreshAndScopeIsolation() {
        QTemporaryDir a,b;QVERIFY(a.isValid()&&b.isValid());
        const auto image=a.filePath("current.png");QVERIFY(write(image,"old generated"));
        QVector<fs_watch::Observation> observations;
        fs_watch::Monitor monitor(this,[&](auto value){observations.push_back(std::move(value));});
        const auto first=monitor.setScope(a.path(),image);
        QTRY_VERIFY_WITH_TIMEOUT(!observations.isEmpty(),5000);
        QVERIFY(observations.last().coverage);QCOMPARE(observations.last().scope,first);
        const auto baseline=observations.size();
        QVERIFY(write(image,"replacement generated pixels"));
        QTRY_VERIFY_WITH_TIMEOUT(observations.size()>baseline,5000);
        QVERIFY(observations.last().fileEvent);
        const auto second=monitor.setScope(b.path(),{});QVERIFY(second>first);
        QTRY_COMPARE_WITH_TIMEOUT(observations.last().scope,second,5000);
        monitor.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(observations.last().forced,5000);
        QCOMPARE(observations.last().directory,b.path());
        QVERIFY(monitor.stats().maxHandles<=3);
    }
    void identityRenameAndSourceIntegrity() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("generated-a.png"),b=dir.filePath("generated-b.png");
        QVERIFY(write(a,"disposable fixture bytes"));const auto original=hash(a);
        const auto before=fs_watch::snapshot(dir.path());QVERIFY(before.complete);
        QVERIFY(QFile::rename(a,b));const auto after=fs_watch::snapshot(dir.path());QVERIFY(after.complete);
        const auto id=before.entries[fs_watch::key(a)].revision.identity();
        // Filesystems lacking a native creation identity explicitly refuse rename inference.
        if(id.isEmpty())QVERIFY(fs_watch::renames(before,after).isEmpty());
        else QCOMPARE(fs_watch::renames(before,after).value(fs_watch::key(a)),b);
        QCOMPARE(hash(b),original);
    }
    void atomicReplacementHasNewIdentity() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto image=dir.filePath("image.png"),replacement=dir.filePath("replacement.tmp");
        QVERIFY(write(image,"old generated pixels"));const auto before=fs_watch::probe(fs_watch::native(image));
        QVERIFY(write(replacement,"new generated pixels"));QVERIFY(QFile::remove(image));QVERIFY(QFile::rename(replacement,image));
        const auto after=fs_watch::probe(fs_watch::native(image));QVERIFY(before.known&&after.known);
        if(!before.identity().isEmpty())QVERIFY(before.identity()!=after.identity());
        QVERIFY(!(before==after));
    }
    void sameSizeRestoredMtimeStillHasChangedRevision() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto file=dir.filePath("revision.png");
        QVERIFY(write(file,"old generated"));const auto path=fs_watch::native(file);
        const auto timestamp=std::filesystem::last_write_time(path);const auto before=fs_watch::probe(path);
        QTest::qWait(25);QVERIFY(write(file,"new generated"));std::filesystem::last_write_time(path,timestamp);
        const auto after=fs_watch::probe(path);QVERIFY(before.known&&after.known);
        QCOMPARE(before.size,after.size);QCOMPARE(before.modified,after.modified);
        QVERIFY(before.changed!=after.changed);
    }
    void hardLinksRefuseInference() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto a=dir.filePath("a.png"),b=dir.filePath("b.png");QVERIFY(write(a,"generated"));
        std::error_code error;std::filesystem::create_hard_link(fs_watch::native(a),fs_watch::native(b),error);
        QVERIFY2(!error,error.message().c_str());
        const auto before=fs_watch::snapshot(dir.path());QVERIFY(before.complete);
        QVERIFY(before.entries[fs_watch::key(a)].revision.identity().isEmpty());
        QVERIFY(QFile::rename(a,dir.filePath("c.png")));
        QVERIFY(fs_watch::renames(before,fs_watch::snapshot(dir.path())).isEmpty());
    }
    void boundedIncompleteAndCancelledSnapshots() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        for(int i=0;i<5;++i)QVERIFY(write(dir.filePath(QString::number(i)+".png"),"generated"));
        const auto complete=fs_watch::snapshot(dir.path());QVERIFY(complete.complete);QCOMPARE(complete.entries.size(),5);
        const auto limited=fs_watch::snapshot(dir.path(),{},2);QVERIFY(!limited.complete);QCOMPARE(limited.entries.size(),2);
        const auto byteLimited=fs_watch::snapshot(dir.path(),{},20000,128);QVERIFY(!byteLimited.complete);QVERIFY(byteLimited.entries.isEmpty());
        QVERIFY(fs_watch::renames(complete,limited).isEmpty());
        std::stop_source cancel;cancel.request_stop();
        const auto stopped=fs_watch::snapshot(dir.path(),cancel.get_token());QVERIFY(stopped.cancelled);QVERIFY(!stopped.complete);
        const auto absent=fs_watch::snapshot(dir.filePath("absent"));QVERIFY(absent.missing);QVERIFY(!absent.complete);
    }
    void ambiguousIdentitiesAndPartialSnapshots() {
        fs_watch::Snapshot a,b;a.complete=b.complete=true;
        fs_watch::Revision revision;revision.known=true;revision.volume=1;revision.object=2;revision.born=3;revision.links=1;
        a.entries.insert("a",{"a",revision});b.entries.insert("b",{"b",revision});
        QCOMPARE(fs_watch::renames(a,b).value("a"),QString("b"));
        b.entries.insert("c",{"c",revision});QVERIFY(fs_watch::renames(a,b).isEmpty());
        b.entries.remove("c");b.complete=false;QVERIFY(fs_watch::renames(a,b).isEmpty());
        b.complete=true;b.entries["b"].revision.born=4;QVERIFY(fs_watch::renames(a,b).isEmpty());
    }
};
QTEST_MAIN(FSWatchTests)
#include "fs_watch_tests.moc"
