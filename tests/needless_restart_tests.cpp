// NO-NEEDLESS-RESTART: a photo is decoded after 100 ms even if the watcher hasn't looked at its folder yet. When that first look
// comes while the decode runs, the decode goes on, and at its end it is known whether it read the file that the watcher saw.
// The scripted decoder is held by a file, and the first look by a gate, so that no order depends on time.
#include <QtTest>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <atomic>
#include <memory>
#include "decode_ladder.hpp"
#include "fs_monitor.hpp"
#include "fs_revision.hpp"
#include "fs_source_token.hpp"
#include "glancelot/viewer_controller.hpp"

using glancelot::detail::DecodeLadder;

class NeedlessRestartTests : public QObject {
    Q_OBJECT
    static constexpr int kWait=15000;
    enum Change { Nothing, Edited, OtherFile, GoodAtLast, StillBad };
    static QString fixture() {
        return QCoreApplication::applicationDirPath()+"/fs_watch_decoder_fixture"
#ifdef Q_OS_WIN
            ".exe"
#endif
            ;
    }
    static bool write(const QString& path,const QByteArray& bytes) {
        QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size();
    }
    QTemporaryDir config;
private slots:
    void initTestCase() { QVERIFY(config.isValid());qputenv("GLANCELOT_CONFIG_DIR",config.path().toUtf8()); }
    void cleanup() { fs_watch::controllerTestHooks=nullptr;DecodeLadder::instance()={}; }

    void aLateFirstLook_data() {
        QTest::addColumn<int>("change");QTest::addColumn<int>("decodes");QTest::addColumn<QString>("colour");
        QTest::newRow("the same file")<<int(Nothing)<<1<<"red";
        QTest::newRow("edited since")<<int(Edited)<<2<<"blue";
        QTest::newRow("another file with the same size and time")<<int(OtherFile)<<2<<"blue";
        QTest::newRow("unreadable at first")<<int(GoodAtLast)<<2<<"red";
        QTest::newRow("unreadable")<<int(StillBad)<<2<<"";
    }
    void aLateFirstLook() {
        QFETCH(int,change);QFETCH(int,decodes);QFETCH(QString,colour);
        QTemporaryDir root;QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkdir("album")&&QDir(root.path()).mkdir("begun"));
        const auto album=root.filePath("album"),photo=album+"/p.png",worker=root.filePath("worker.json"),go=root.filePath("go"),begun=root.filePath("begun");
        QVERIFY(write(photo,"red "));
        if(fs_watch::probeSourceToken(photo).isEmpty())QSKIP("This file system gives files no identity, so nothing can be proven.");
        const bool bad=change==GoodAtLast||change==StillBad;
        QJsonObject script{{"color","file"},{"sourceToken","file"},{"holdMarker",go},{"markerDir",begun}};
        if(bad)script["omitSourceToken"]=true; // a reply that the viewer refuses
        QVERIFY(write(worker,QJsonDocument(script).toJson(QJsonDocument::Compact)));
        DecodeLadder::instance().enabled=!bad; // or a second decode would follow a failed first one in any case

        const auto looked=std::make_shared<std::atomic_bool>(false);
        fs_watch::ControllerTestHooks hooks;
        hooks.options.read=[looked,album](const QString& path,std::stop_token stop) {
            while(path==album&&!looked->load()&&!stop.stop_requested())QThread::msleep(2); // sleep-ok: a gate that the test opens
            return fs_watch::snapshot(path,stop);
        };
        hooks.decoderProgram=fixture();hooks.decoderArguments={"--fixture-config",worker};
        QList<QPointer<QProcess>> workers;
        hooks.workerStarted=[&](QProcess* process,const QString& purpose,const QString&){if(purpose=="decode")workers<<process;};
        bool baseline=false;hooks.pending=[&](const fs_watch::Observation& value){baseline=baseline||value.baseline;};
        fs_watch::controllerTestHooks=&hooks;
        ViewerController viewer;
        const auto open=qScopeGuard([looked]{looked->store(true);});
        QStringList shown;int failures=0;
        connect(&viewer,&ViewerController::imageChanged,this,[&]{if(!viewer.image().isNull())shown<<viewer.image().pixelColor(0,0).name();});
        connect(&viewer,&ViewerController::viewCommand,this,[&](const QString& id){failures+=id=="open-failed";});
        viewer.setBoundaryMode("stop");viewer.open(photo);
        // The first decoder has read its script and the photo, and waits.
        QTRY_VERIFY_WITH_TIMEOUT(!QDir(begun).isEmpty(),kWait);
        QCOMPARE(workers.size(),1);QVERIFY(!baseline);

        if(change==Edited)QVERIFY(write(photo,"blue   "));
        if(change==OtherFile) {
            const auto other=root.filePath("other.png");const auto time=QFileInfo(photo).lastModified();
            QVERIFY(write(other,"blue"));
            {QFile file(other);QVERIFY(file.open(QIODevice::ReadWrite)&&file.setFileTime(time,QFileDevice::FileModificationTime));}
            QVERIFY(QFile::remove(photo)&&QFile::rename(other,photo));
            QCOMPARE(QFileInfo(photo).size(),4);QCOMPARE(QFileInfo(photo).lastModified(),time);
        }
        if(change==GoodAtLast){script.remove("omitSourceToken");QVERIFY(write(worker,QJsonDocument(script).toJson(QJsonDocument::Compact)));}
        looked->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(baseline,kWait);
        QCOMPARE(workers.size(),1);
        QVERIFY(workers.first()&&workers.first()->state()==QProcess::Running);QVERIFY(viewer.loading());

        QVERIFY(write(go,"go"));
        QTRY_VERIFY2_WITH_TIMEOUT(!viewer.loading(),qPrintable(viewer.status()),kWait);
        QCOMPARE(workers.size(),decodes);QCOMPARE(viewer.imageReady(),!colour.isEmpty());
        QCOMPARE(shown,colour.isEmpty()?QStringList():QStringList{QColor(colour).name()}); // never what the file no longer holds
        QCOMPARE(failures,change==StillBad?1:0);
        QTRY_VERIFY_WITH_TIMEOUT(!workers.last()||workers.last()->state()==QProcess::NotRunning,kWait);
        QCOMPARE(workers.size(),decodes);
    }
};

QTEST_MAIN(NeedlessRestartTests)
#include "needless_restart_tests.moc"
