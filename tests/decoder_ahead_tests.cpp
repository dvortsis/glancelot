// DECODER-AHEAD: one decoder process waits for the next photo, serves that one and ends. At most one waits for all windows, and a
// photo opens as ever when none waits or the one that waited dies.
#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QWindow>
#include <optional>
#include "decoder_ahead.hpp"
#include "fs_monitor.hpp"
#include "glancelot/viewer_controller.hpp"

using namespace glancelot::detail;
using glancelot::resource::ResourceLedger;

class DecoderAheadTests : public QObject {
    Q_OBJECT
    static constexpr int kWait=15000;
    QTemporaryDir config,root;
    QString red,blue;
    static bool running(const QProcess* process) { return process&&process->state()==QProcess::Running; }
    static QStringList fit(const QString& path) { return {"--tier","fit","--edge",QString::number(glancelot::kFitBucketMinEdge),path}; }
    QString lockFile() const { return config.filePath("ahead.lock"); }
private slots:
    void initTestCase() {
        QVERIFY(config.isValid()&&root.isValid());qputenv("GLANCELOT_CONFIG_DIR",config.path().toUtf8());
        red=root.filePath("red.png");blue=root.filePath("blue.png");
        for(const auto& [path,colour]:{std::pair{red,Qt::red},std::pair{blue,Qt::blue}}) {
            QImage picture(64,48,QImage::Format_RGB32);picture.fill(colour);QVERIFY(picture.save(path));
        }
    }
    void cleanup() { fs_watch::controllerTestHooks=nullptr; }

    void theWorkerTakesOnlyAScaledPhoto_data() {
        QTest::addColumn<QByteArray>("line");QTest::addColumn<QString>("phase");
        QTest::newRow("a photo")<<DecoderAhead::requestLine(fit(red))<<"probe";
        QTest::newRow("the viewer has gone")<<QByteArray()<<"";
        QTest::newRow("no request")<<QByteArray("nonsense\n")<<"error";
        QTest::newRow("numbers")<<QByteArray("{\"arguments\":[1,2]}\n")<<"error";
        QTest::newRow("nothing")<<DecoderAhead::requestLine({})<<"error";
        QTest::newRow("itself")<<DecoderAhead::requestLine({"--ahead"})<<"error";
        QTest::newRow("another mode")<<DecoderAhead::requestLine({"--source-revision",red})<<"error";
        QTest::newRow("a whole photo")<<DecoderAhead::requestLine({red})<<"error";
        QTest::newRow("no full path")<<DecoderAhead::requestLine(fit("red.png"))<<"error";
    }
    void theWorkerTakesOnlyAScaledPhoto() {
        QFETCH(QByteArray,line);QFETCH(QString,phase);
        QProcess worker;worker.setWorkingDirectory(root.path());worker.start(DecodeClient::defaultProgram(),{"--ahead"});
        QVERIFY(worker.waitForStarted(kWait));
        worker.write(line);
        if(line.isEmpty())worker.closeWriteChannel();
        QByteArray said;
        QTRY_VERIFY_WITH_TIMEOUT((said+=worker.readAllStandardOutput()).contains('\n')||worker.state()==QProcess::NotRunning,kWait);
        const auto answer=QJsonDocument::fromJson(said.left(said.indexOf('\n'))).object();
        QCOMPARE(answer.value("phase").toString(),phase);
        if(phase.isEmpty())QVERIFY(said.isEmpty());
        else QCOMPARE(answer.value("protocol").toInt(),kDecodeProtocolVersion);
        worker.closeWriteChannel();
        QTRY_COMPARE_WITH_TIMEOUT(worker.state(),QProcess::NotRunning,kWait);
        QCOMPARE(worker.exitStatus(),QProcess::NormalExit);
        if(phase.isEmpty())QCOMPARE(worker.exitCode(),0);
    }

    void oneWaitsForAllWindowsAndServesOnePhoto() {
        DecoderAhead mine,other;
        mine.enable(lockFile());other.enable(lockFile());
        mine.prepare();QVERIFY(!mine.waiting()); // the app isn't the one that the user works with
        mine.setActive(true);QVERIFY(mine.waiting());
        other.setActive(true);other.prepare();QVERIFY(!other.waiting());

        bool waitsAtOnce=false;
        DecodeClient client(this,[]{return quint64(1);});
        const auto decoded=[&](const QString& file,bool revision=false)->QColor {
            QColor colour;bool over=false;
            DecodeClient::Request request{file,1};
            request.tier=glancelot::DecodeTier::Fit;request.edge=glancelot::kFitBucketMinEdge;request.revisionOnly=revision;request.ahead=&mine;
            DecodeClient::Handlers handlers;
            handlers.failed=[&](DecodeFailure,const QString&){over=true;};
            handlers.exited=[&](int,QProcess::ExitStatus){over=true;};
            handlers.revision=[&](const QString&){over=true;};
            handlers.decoded=[&](DecodeClient::Result result){QTimer::singleShot(0,this,[&]{waitsAtOnce=mine.waiting()!=nullptr;});colour=result.pixels.pixelColor(0,0);client.acknowledge();};
            client.start(request,handlers);
            return QTest::qWaitFor([&]{return over;},kWait)?colour:QColor();
        };
        for(const auto& [file,colour]:{std::pair{red,Qt::red},std::pair{blue,Qt::blue}}) {
            QTRY_VERIFY_WITH_TIMEOUT(running(mine.waiting()),kWait);
            const QPointer<const QProcess> waited=mine.waiting();
            (void)decoded(file,true);client.cancel();
            QCOMPARE(mine.waiting(),waited.data()); // a look at the file's identity doesn't take it
            QCOMPARE(decoded(file),QColor(colour));
            QVERIFY(!waitsAtOnce); // the photo is drawn first
            QTRY_VERIFY_WITH_TIMEOUT(!waited,kWait); // that one has ended, and another one waits
            QTRY_VERIFY_WITH_TIMEOUT(mine.waiting(),kWait);
            QVERIFY(!other.waiting());
        }
        mine.setActive(false);QVERIFY(!mine.waiting());
        QTRY_VERIFY_WITH_TIMEOUT((other.prepare(),other.waiting()),kWait); // as soon as the other one has ended
        mine.setActive(true);QVERIFY(!mine.waiting());
    }

    // It has died, and the viewer hasn't noticed yet when the photo is opened: a fresh one makes the same scaled picture. After three
    // such losses in a row none waits any more, and a photo that one did serve begins the count again.
    void aDeadOneIsReplaced() {
        DecoderAhead ahead;ahead.enable(config.filePath("replaced.lock"));ahead.setActive(true);
        DecodeClient client(this,[]{return quint64(1);});
        const auto opens=[&](bool dead)->QString {
            if(!QTest::qWaitFor([&]{if(!ahead.waiting())ahead.prepare();return running(ahead.waiting());},kWait))return "none waits";
            const auto end=qScopeGuard([&]{client.cancel();});
            QStringList started;QColor colour;QString problem;bool over=false;
            DecodeClient::Request request{red,1};
            request.tier=glancelot::DecodeTier::Fit;request.edge=glancelot::kFitBucketMinEdge;request.admitBeforeStart=true;request.ahead=&ahead;
            DecodeClient::Handlers handlers;
            handlers.started=[&](QProcess* process){started<<process->arguments().value(0);};
            handlers.failed=[&](DecodeFailure,const QString& detail){problem="failed "+detail;over=true;};
            handlers.timedOut=[&]{problem="timed out";over=true;};
            handlers.processError=[&](QProcess::ProcessError error){problem="process error "+QString::number(error);};
            handlers.exited=[&](int,QProcess::ExitStatus){over=true;};
            handlers.decoded=[&](DecodeClient::Result result){colour=result.pixels.pixelColor(0,0);client.acknowledge();};
            if(dead)const_cast<QProcess*>(ahead.waiting())->kill(); // no event loop runs before it is taken, so nobody notices
            client.start(request,handlers);
            if(!QTest::qWaitFor([&]{return over;},kWait))return "no end";
            if(!problem.isEmpty())return problem;
            if(colour!=QColor(Qt::red))return "no picture";
            return started.last(); // what made the picture
        };
        const QString waited="--ahead",fresh="--tier";
        QCOMPARE(opens(true),fresh);QCOMPARE(opens(true),fresh);
        QCOMPARE(opens(false),waited);
        QCOMPARE(opens(true),fresh);QCOMPARE(opens(true),fresh);
        QCOMPARE(opens(true),fresh); // the third in a row
        ahead.prepare();QVERIFY(!ahead.waiting());
    }

    void noneWithoutMemory() {
        auto& ledger=ResourceLedger::instance();
        ledger.setEnforcement(glancelot::resource::Enforcement::Enforce);
        DecoderAhead ahead;ahead.enable(config.filePath("memory.lock"));ahead.setActive(true);
        ledger.setLedgerCeiling(glancelot::resource::Ledger::WorkerScratch,DecoderAhead::kCountedBytes-1);
        ahead.prepare();const bool refused=!ahead.waiting();
        ledger.setLedgerCeiling(glancelot::resource::Ledger::WorkerScratch,glancelot::resource::kUnknown);
        QVERIFY(refused);
        const auto counted=[&]{return ledger.snapshot().ledgers[size_t(glancelot::resource::Ledger::WorkerScratch)].charged;};
        const auto before=counted();
        ahead.prepare();QVERIFY(ahead.waiting());QCOMPARE(counted(),before+DecoderAhead::kCountedBytes);
        ahead.setActive(false);QCOMPARE(counted(),before);
    }

    // In the viewer: the second photo goes to the decoder that waits. If that one dies, the photo is shown all the same.
    void theNextPhotoUsesIt_data() { QTest::addColumn<bool>("dies");QTest::newRow("it works")<<false;QTest::newRow("it dies")<<true; }
    void theNextPhotoUsesIt() {
        QFETCH(bool,dies);
        QWindow window;window.show();window.requestActivate();
        QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::applicationState(),Qt::ApplicationActive,kWait);
        QStringList started;
        fs_watch::ControllerTestHooks hooks;
        hooks.workerStarted=[&](QProcess* process,const QString& purpose,const QString&) {
            if(purpose!="decode")return;
            started<<process->arguments().first();
            if(dies&&started.last()=="--ahead")process->kill();
        };
        fs_watch::controllerTestHooks=&hooks;
        ViewerController viewer;viewer.setBoundaryMode("stop");
        const auto shows=[&](Qt::GlobalColor colour){return !viewer.loading()&&viewer.imageReady()&&viewer.image().pixelColor(0,0)==QColor(colour);};
        viewer.keepDecoderReady(config.filePath(dies?"dies.lock":"works.lock"));
        viewer.open(red);
        QTRY_VERIFY2_WITH_TIMEOUT(shows(Qt::red),qPrintable(viewer.status()),kWait);
        QVERIFY(!started.contains("--ahead"));
        QVERIFY(DecoderAhead::latest);
        QTRY_VERIFY_WITH_TIMEOUT(running(DecoderAhead::latest->waiting()),kWait);
        started.clear();
        viewer.open(blue);
        QTRY_VERIFY2_WITH_TIMEOUT(shows(Qt::blue),qPrintable(viewer.status()),kWait);
        QCOMPARE(started.value(0),QString("--ahead"));
        QCOMPARE(started.size()>1,dies);
    }
};

QTEST_MAIN(DecoderAheadTests)
#include "decoder_ahead_tests.moc"
