// EN-12: the decoder worker session shared by the viewer's decode and prefetch paths.
// This executable is also the fake worker: `--fake-worker <scenario> <file>` scripts one session of the
// worker protocol (src/worker/main.cpp) with generated pixels and no media IO.
#include "decode_client.hpp"
#include "../src/worker/decode_protocol.hpp"
#include <QColorSpace>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <vector>
#include <algorithm>
#include <utility>
#ifndef Q_OS_WIN
#include <signal.h>
#endif

using glancelot::detail::DecodeClient;
using glancelot::detail::DecodeFailure;
using glancelot::IoScheduler;
using glancelot::JobPriority;

namespace {
const QString kToken=QStringLiteral("r1:")+QString(64,QLatin1Char('a'));
constexpr int kWidth=4,kHeight=3;

bool send(const QByteArray& bytes) {
    return std::fwrite(bytes.constData(),1,size_t(bytes.size()),stdout)==size_t(bytes.size())&&std::fflush(stdout)==0;
}
bool send(QJsonObject object,int protocol=glancelot::detail::kDecodeProtocolVersion) {
    if(protocol)object["protocol"]=protocol;
    return send(QJsonDocument(object).toJson(QJsonDocument::Compact)+'\n');
}
// The fields that name the tier; the photo is as large as the tier unless given otherwise.
QJsonObject tiered(QJsonObject message,const char* tier="full",QSize whole={kWidth,kHeight}) {
    message["tier"]=tier;message["sourceWidth"]=whole.width();message["sourceHeight"]=whole.height();
    message["final"]=std::strcmp(tier,"fit")!=0;
    return message;
}
QByteArray receive() {
    char buffer[8194]{};
    if(!std::fgets(buffer,sizeof(buffer),stdin))return {};
    return QByteArray(buffer);
}
// Blocks until the parent closes stdin or kills this process; never returns data.
int waitForParent() { while(!receive().isEmpty()){} return 0; }

int fakeWorker(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const QString scenario=QString::fromLocal8Bit(argv[2]);
    if(scenario=="malformed"){send(QByteArray("this is not json\n"));return waitForParent();}
    if(scenario=="array"){send(QByteArray("[1,2]\n"));return waitForParent();}
    if(scenario=="oversized"){send(QByteArray(int(DecodeClient::kMaxControlBytes)+1,'x')+'\n');return waitForParent();}
    // A worker from before the protocol had a version, given arguments it doesn't know; and one from a later version.
    if(scenario=="unversioned"){send(QJsonObject{{"phase","error"},{"error","Expected one image path."}},0);return 1;}
    if(scenario=="newer"){send(QJsonObject{{"phase","probe"},{"width",kWidth},{"height",kHeight},{"bytes",kWidth*kHeight*4}},glancelot::detail::kDecodeProtocolVersion+1);return waitForParent();}
    if(scenario=="quit")return 0;
    // argv: --fake-worker <scenario> [--source-revision] <file>, as DecodeClient::workerArguments() builds it.
    const bool revisionMode=argc==5&&std::strcmp(argv[3],"--source-revision")==0;
    if(scenario=="revision")return revisionMode&&send(QJsonObject{{"phase","revision"},{"sourceToken",kToken}})?0:3;
    if(revisionMode||argc!=4)return 2;
    // The decode scenarios: probe, then the admission key.
    if(!send(tiered({{"phase","probe"},{"width",kWidth},{"height",kHeight},{"bytes",kWidth*kHeight*4}})))return 3;
    const auto key=QJsonDocument::fromJson(receive()).object().value("key").toString();
    if(key.isEmpty())return 3;
    if(scenario=="hang")return waitForParent();
    if(scenario=="crash"){send(QByteArray("{\"phase\":\"deco"));std::_Exit(9);}
    glancelot::detail::TransferSegment memory(key);
    if(!memory.attach()||memory.size()<kWidth*kHeight*4)return 3;
    const auto colour=scenario.section(':',1,1);
    QImage image(kWidth,kHeight,QImage::Format_RGBA8888);image.fill(QColor(colour));
    std::memcpy(memory.data(),image.constBits(),size_t(image.sizeInBytes()));
    if(!send(tiered({{"phase","decoded"},{"width",kWidth},{"height",kHeight},{"stride",kWidth*4},
                     {"color",colour},{"sourceToken",kToken}})))return 3;
    if(scenario.startsWith("noack:"))return 0;
    return receive()=="ok\n"?0:4;
}

// The operating system's view of a process, held from the moment it runs, so that a reused id can't confuse the test.
class Watched {
public:
    explicit Watched(qint64 id):id(id) {
#ifdef Q_OS_WIN
        handle=OpenProcess(SYNCHRONIZE,FALSE,DWORD(id));
#endif
    }
    Watched(Watched&& other) noexcept:id(other.id) {
#ifdef Q_OS_WIN
        handle=std::exchange(other.handle,nullptr);
#endif
    }
    Watched& operator=(Watched&&)=delete;
    bool gone() const {
#ifdef Q_OS_WIN
        return !handle||WaitForSingleObject(handle,0)==WAIT_OBJECT_0;
#else
        return ::kill(pid_t(id),0)!=0;
#endif
    }
#ifdef Q_OS_WIN
    ~Watched(){if(handle)CloseHandle(handle);}
private:
    HANDLE handle{};
#else
private:
#endif
    qint64 id;
};

// What one session delivered to its handlers.
struct Record {
    std::optional<DecodeFailure> failure;
    std::optional<QImage> pixels;
    QString colour,token;
    std::optional<int> exitCode;
    std::optional<QProcess::ExitStatus> exitStatus;
    bool timedOut{};
    int calls{};
};
}

class DecodeClientTests:public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString file() const { return dir.filePath("fixture.png"); }
    DecodeClient::Request request(const QString& scenario,quint64 generation,JobPriority priority=JobPriority::Foreground) const {
        DecodeClient::Request value{file(),generation,priority};
        value.program=QCoreApplication::applicationFilePath();
        value.leadingArguments={"--fake-worker",scenario};
        return value;
    }
    // Handlers that record everything; failures, timeouts and crashes cancel the session as both callers do.
    static DecodeClient::Handlers recording(DecodeClient& client,Record& record) {
        DecodeClient::Handlers handlers;
        handlers.failed=[&client,&record](DecodeFailure failure,const QString&){++record.calls;record.failure=failure;client.cancel();};
        handlers.timedOut=[&client,&record]{++record.calls;record.timedOut=true;client.cancel();};
        handlers.exited=[&record](int code,QProcess::ExitStatus status){++record.calls;record.exitCode=code;record.exitStatus=status;};
        handlers.revision=[&client,&record](const QString& token){++record.calls;record.token=token;client.cancel();};
        handlers.decoded=[&client,&record](DecodeClient::Result result) {
            ++record.calls;record.pixels=result.pixels;record.token=result.sourceToken;
            record.colour=result.message.value("color").toString();client.acknowledge();
        };
        return handlers;
    }
    static int activeJobs() { return IoScheduler::instance().activeJobCount(); }

private slots:
    void initTestCase() { QVERIFY(dir.isValid()); }
    void cleanup() { QTRY_COMPARE_WITH_TIMEOUT(activeJobs(),0,10000); }

    void decodesThroughTheTransferSegment() {
        QObject owner;quint64 generation=1;int ioChanges=0;
        DecodeClient client(&owner,[&]{return generation;},[&]{++ioChanges;});
        Record record;
        auto req=request("decode:red",1);req.admitBeforeStart=true;
        client.start(req,recording(client,record));
        QVERIFY(client.active());
        QCOMPARE(activeJobs(),1);                       // the zero-byte lease taken before launch
        QTRY_VERIFY_WITH_TIMEOUT(record.exitCode.has_value(),10000);
        QVERIFY(!record.failure);
        QVERIFY(record.pixels&&!record.pixels->isNull());
        QCOMPARE(record.pixels->size(),QSize(kWidth,kHeight));
        QCOMPARE(record.pixels->pixelColor(0,0),QColor("red"));
        QCOMPARE(record.pixels->colorSpace(),QColorSpace(QColorSpace::SRgb));
        QCOMPARE(record.token,kToken);
        QCOMPARE(record.colour,QStringLiteral("red"));
        QCOMPARE(*record.exitCode,0);                   // 0 only if the worker read the acknowledgement
        QCOMPARE(ioChanges,2);                          // the launch lease, then the probe's
        QVERIFY(!client.active());
        QCOMPARE(activeJobs(),0);
    }

    void memoryAllowanceFollowsThePriority_data() {
        constexpr quint64 M=1024*1024,G=1024*M;
        QTest::addColumn<bool>("known");QTest::addColumn<quint64>("total");QTest::addColumn<quint64>("available");QTest::addColumn<quint64>("committable");
        QTest::addColumn<quint64>("opened");QTest::addColumn<quint64>("prefetch");
        QTest::newRow("no figures")<<false<<quint64(0)<<quint64(0)<<quint64(0)<<1280*M<<1024*M;
        QTest::newRow("plenty")<<true<<32*G<<16*G<<32*G<<1280*M<<1024*M;
        QTest::newRow("little free now")<<true<<16*G<<500*M<<8*G<<1280*M<<200*M;
        QTest::newRow("small PC, little free")<<true<<4*G<<500*M<<8*G<<1024*M<<200*M;
        QTest::newRow("commit low too")<<true<<16*G<<500*M<<600*M<<300*M<<200*M;
        QTest::newRow("commit lower than the free share")<<true<<16*G<<2000*M<<600*M<<800*M<<800*M;
        QTest::newRow("nothing left")<<true<<16*G<<quint64(0)<<quint64(0)<<quint64(0)<<quint64(0);
    }
    void memoryAllowanceFollowsThePriority() {
        QFETCH(bool,known);QFETCH(quint64,total);QFETCH(quint64,available);QFETCH(quint64,committable);QFETCH(quint64,opened);QFETCH(quint64,prefetch);
        const auto figures=known?std::optional(DecodeClient::MemoryFigures{total,available,committable}):std::nullopt;
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Foreground,figures),opened);
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Prefetch,figures),prefetch);
    }
    // The cap is for the pictures. What the codec keeps comes on top, but never more than the PC has.
    void whatTheCodecKeepsRaisesTheCap() {
        constexpr qint64 M=1024*1024,G=1024*M;
        const DecodeClient::MemoryFigures plenty{32*G,16*G,32*G},eight{8*G,1*G,6*G};
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Foreground,std::nullopt,G),quint64(2304*M));
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Foreground,plenty,G),quint64(2304*M));
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Prefetch,plenty,G),quint64(2048*M));
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Foreground,eight,G),quint64(2048*M));
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Foreground,eight,0),quint64(1280*M));
        QCOMPARE(DecodeClient::memoryAllowance(JobPriority::Prefetch,eight,G),quint64(G*4/10));
    }
    void theProbeAsksForItsOwnPriority() { // the caller's check gets the allowance of the request that is running
        for(const auto priority:{JobPriority::Foreground,JobPriority::Prefetch}) {
            QObject owner;quint64 generation=1,offered=0;
            DecodeClient client(&owner,[&]{return generation;});
            DecodeClient::testMemory=DecodeClient::MemoryFigures{quint64(16)<<30,quint64(500)<<20,quint64(8)<<30};
            const auto restore=qScopeGuard([]{DecodeClient::testMemory.reset();});
            Record record;auto handlers=recording(client,record);
            handlers.fits=[&](const DecodeClient::Need&,quint64 allowance){offered=allowance;return true;};
            client.start(request("noack:red",1,priority),std::move(handlers));
            QTRY_VERIFY_WITH_TIMEOUT(record.exitCode.has_value(),10000);
            QCOMPARE(offered,priority==JobPriority::Foreground?quint64(1280)<<20:quint64(200)<<20);
        }
    }

    void malformedLineIsRejected() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        Record record;
        client.start(request("malformed",1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.failure.has_value(),10000);
        QCOMPARE(*record.failure,DecodeFailure::InvalidResponse);
        QCOMPARE(record.calls,1);
        QVERIFY(!client.active());
    }

    void aLineThatIsNoObjectIsRejected() {
        QObject owner;
        DecodeClient client(&owner,[]{return quint64(1);});
        Record record;
        client.start(request("array",1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.failure.has_value(),10000);
        QCOMPARE(int(*record.failure),int(DecodeFailure::InvalidResponse));
    }

    void oversizedLineIsRejected() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        Record record;
        client.start(request("oversized",1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.failure.has_value(),10000);
        QCOMPARE(*record.failure,DecodeFailure::ControlLimit);
        QCOMPARE(record.calls,1);
        QVERIFY(!client.active());
    }

    void staleGenerationIsDropped() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        // Control: the current generation receives the revision reply.
        Record current;
        auto req=request("revision",1);req.revisionOnly=true;
        client.start(req,recording(client,current));
        QTRY_COMPARE_WITH_TIMEOUT(current.token,kToken,10000);
        // A newer selection before the reply: nothing of the old session reaches a handler.
        Record stale;
        client.start(req,recording(client,stale));
        const QPointer<QProcess> process=client.runningProcess();
        QVERIFY(process);
        QSignalSpy finished(process.data(),&QProcess::finished);
        generation=2;
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(),1,10000);
        QCOMPARE(stale.calls,0);
        client.cancel();
    }

    void staleDecodedResultIsDropped() {
        QObject owner;quint64 generation=1;
        Record stale;
        // The selection moves on while the probe is admitted: the decoded pixels that follow are never applied.
        DecodeClient client(&owner,[&]{return generation;},[&]{generation=2;});
        client.start(request("noack:red",1),recording(client,stale));
        const QPointer<QProcess> process=client.runningProcess();
        QSignalSpy finished(process.data(),&QProcess::finished);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(),1,10000);
        QCOMPARE(generation,quint64(2));
        QCOMPARE(stale.calls,0);
        QVERIFY(!stale.pixels);
        client.cancel();
    }

    void crashMidResponse() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        Record record;
        client.start(request("crash",1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.exitCode.has_value(),10000);
        QCOMPARE(*record.exitCode,9);
        QCOMPARE(record.calls,1);                       // the partial line is never parsed or delivered
        QVERIFY(!record.failure&&!record.pixels);
        QVERIFY(!client.active());
        QCOMPARE(activeJobs(),0);                       // the probe's lease went with the process
    }

    void deadlineExpiry() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        client.setDeadline(250);
        Record record;
        client.start(request("hang",1),recording(client,record));
        const QPointer<QProcess> process=client.runningProcess();
        QTRY_VERIFY_WITH_TIMEOUT(record.timedOut,10000);
        QCOMPARE(record.calls,1);
        QVERIFY(!client.active());
        QTRY_VERIFY_WITH_TIMEOUT(process.isNull(),10000); // killed, then released once it stopped
        QCOMPARE(activeJobs(),0);
    }

    void startRetiresALiveSession() {
        // The session that is replaced sits between its probe and its result, holding a lease and a transfer segment.
        QObject owner;quint64 generation=1;
        bool admitted=false;
        DecodeClient client(&owner,[&]{return generation;},[&]{admitted=true;});
        Record first,second;
        client.start(request("hang",1),recording(client,first));
        const QPointer<QProcess> old=client.runningProcess();
        QTRY_VERIFY_WITH_TIMEOUT(admitted,10000);
        const Watched worker(old->processId());
        QVERIFY(!worker.gone());
        client.start(request("decode:blue",1),recording(client,second)); // same generation: only start() can retire it
        QTRY_VERIFY_WITH_TIMEOUT(second.exitCode.has_value(),10000);
        QVERIFY(!second.failure);
        QCOMPARE(second.pixels->pixelColor(0,0),QColor("blue"));
        QTRY_VERIFY_WITH_TIMEOUT(old.isNull()&&worker.gone(),10000);
        QCOMPARE(first.calls,0);
        QCOMPARE(activeJobs(),0);
    }

    void startForgetsOutputOfAnEndedSession() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        Record crashed,next;
        client.start(request("crash",1),recording(client,crashed)); // leaves half a line behind
        QTRY_VERIFY_WITH_TIMEOUT(crashed.exitCode.has_value(),10000);
        client.start(request("decode:red",1),recording(client,next));
        QTRY_VERIFY_WITH_TIMEOUT(next.calls>0,10000);
        QVERIFY(!next.failure);
        QTRY_VERIFY_WITH_TIMEOUT(next.pixels.has_value(),10000);
    }

    void startFromTheDecodedHandlerLeavesNoWorker() {
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        constexpr int kRounds=100;
        int decoded=0,failures=0;
        std::vector<Watched> workers;workers.reserve(kRounds);
        std::function<void()> begin=[&]{
            DecodeClient::Handlers handlers;
            handlers.started=[&](QProcess* process){workers.emplace_back(process->processId());};
            handlers.failed=[&](DecodeFailure,const QString&){++failures;client.cancel();};
            handlers.timedOut=[&]{++failures;client.cancel();};
            // The worker still waits for its acknowledgement here, so its session is live.
            handlers.decoded=[&](DecodeClient::Result){if(++decoded<kRounds)begin();else client.cancel();};
            client.start(request("decode:red",1),std::move(handlers));
        };
        begin();
        QTRY_VERIFY_WITH_TIMEOUT(decoded==kRounds||failures,90000);
        QCOMPARE(failures,0);
        QCOMPARE(int(workers.size()),kRounds);
        QTRY_VERIFY_WITH_TIMEOUT(std::all_of(workers.begin(),workers.end(),[](const Watched& w){return w.gone();}),10000);
        QTRY_COMPARE_WITH_TIMEOUT(owner.findChildren<QProcess*>().size(),0,10000);
        QTRY_COMPARE_WITH_TIMEOUT(activeJobs(),0,10000); // each lease goes back when the event loop hears of its process's end
    }

    // The refusal belongs to the session that asked. The one that the handler started must not hear of it.
    void aRefusalNeverReachesTheSessionStartedMeanwhile() {
        QObject owner;
        DecodeClient client(&owner,[]{return quint64(1);});
        Record first,next;
        auto handlers=recording(client,first);
        handlers.fits=[&](const DecodeClient::Need&,quint64){client.start(request("decode:red",1),recording(client,next));return false;};
        client.start(request("decode:blue",1),std::move(handlers));
        QTRY_VERIFY_WITH_TIMEOUT(next.pixels.has_value()||next.failure.has_value(),10000);
        QVERIFY(!next.failure);QCOMPARE(next.colour,QString("red"));QCOMPARE(first.calls,0);
        QTRY_VERIFY_WITH_TIMEOUT(next.exitCode.has_value(),10000);
    }

    void anotherProtocolVersionIsNamed_data() {
        QTest::addColumn<QString>("scenario");
        QTest::newRow("older, refusing the arguments")<<"unversioned";
        QTest::newRow("newer")<<"newer";
    }
    void anotherProtocolVersionIsNamed() {
        QFETCH(QString,scenario);
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        Record record;
        client.start(request(scenario,1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.calls>0,10000);
        QVERIFY(record.failure.has_value());
        QCOMPARE(*record.failure,DecodeFailure::ProtocolMismatch);
        QVERIFY(!client.active());
    }

    void anEndedSessionNeverTimesOut() {
        // EN-12, open question 1: a worker that ended while nobody waited for it left the deadline running.
        QObject owner;quint64 generation=1;
        DecodeClient client(&owner,[&]{return generation;});
        client.setDeadline(3000);
        Record record;
        client.start(request("quit",1),recording(client,record));
        QTRY_VERIFY_WITH_TIMEOUT(record.exitCode.has_value()||record.timedOut,10000);
        if(record.timedOut)QSKIP("the worker needed over 3 s to start and end");
        QTest::qWait(3500); // sleep-ok: asserts that nothing fires once the deadline has passed
        QVERIFY(!record.timedOut);
        QCOMPARE(record.calls,1);
    }

    void decodeAndPrefetchDoNotCrossTalk() {
        // As in ViewerController: two clients on one owner, each fenced by its own generation.
        QObject owner;quint64 decodeGeneration=1,prefetchGeneration=1;
        DecodeClient decode(&owner,[&]{return decodeGeneration;});
        std::function<void()> prefetchLease;
        DecodeClient prefetch(&owner,[&]{return prefetchGeneration;},[&]{if(prefetchLease)prefetchLease();});
        // Concurrent sessions keep their own buffers, transfer segments and results. (IoScheduler refuses a
        // Prefetch-priority probe while a foreground job runs, so the second session runs as Thumbnail here.)
        Record red,blue;
        decode.start(request("decode:red",1),recording(decode,red));
        prefetch.start(request("decode:blue",1,JobPriority::Thumbnail),recording(prefetch,blue));
        QTRY_VERIFY_WITH_TIMEOUT(red.exitCode&&blue.exitCode,10000);
        QCOMPARE(red.pixels->pixelColor(0,0),QColor("red"));
        QCOMPARE(blue.pixels->pixelColor(0,0),QColor("blue"));
        QCOMPARE(*red.exitCode,0);QCOMPARE(*blue.exitCode,0);
        // A prefetch generation that moves on once its probe is admitted drops only the prefetch result.
        Record current,stale;
        prefetchLease=[&]{prefetchGeneration=2;};
        decode.start(request("noack:red",1),recording(decode,current));
        prefetch.start(request("noack:blue",1,JobPriority::Thumbnail),recording(prefetch,stale));
        QSignalSpy prefetchFinished(prefetch.runningProcess().data(),&QProcess::finished);
        QTRY_VERIFY_WITH_TIMEOUT(current.exitCode.has_value(),10000);
        QTRY_COMPARE_WITH_TIMEOUT(prefetchFinished.count(),1,10000);
        QCOMPARE(current.pixels->pixelColor(0,0),QColor("red"));
        QCOMPARE(stale.calls,0);
        QCOMPARE(prefetchGeneration,quint64(2));
        prefetch.cancel();prefetchLease={};
        // Cancelling the decode session leaves a running prefetch alone: the prefetch worker is still waiting for its
        // acknowledgement when the decode session is retired, and exits 0 only if it then receives it.
        Record hung,survivor;
        decode.start(request("hang",1),recording(decode,hung));
        auto holding=recording(prefetch,survivor);
        holding.decoded=[&survivor](DecodeClient::Result result){++survivor.calls;survivor.pixels=result.pixels;};
        prefetch.start(request("decode:blue",2,JobPriority::Thumbnail),std::move(holding));
        QTRY_VERIFY_WITH_TIMEOUT(survivor.pixels.has_value(),10000);
        const QPointer<QProcess> hungProcess=decode.runningProcess();
        QVERIFY(hungProcess&&prefetch.active());
        decode.cancel();
        QTRY_VERIFY_WITH_TIMEOUT(hungProcess.isNull(),10000);
        QVERIFY(prefetch.active());
        prefetch.acknowledge();
        QTRY_VERIFY_WITH_TIMEOUT(survivor.exitCode.has_value(),10000);
        QCOMPARE(*survivor.exitCode,0);
        QVERIFY(!survivor.failure&&!survivor.timedOut&&!hung.calls);
        QCOMPARE(survivor.pixels->pixelColor(0,0),QColor("blue"));
    }
};

int main(int argc,char** argv) {
    if(argc>=4&&std::strcmp(argv[1],"--fake-worker")==0)return fakeWorker(argc,argv);
    QCoreApplication app(argc,argv);
    DecodeClientTests tests;
    return QTest::qExec(&tests,argc,argv);
}

#include "decode_client_tests.moc"
