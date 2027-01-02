// D1A: a photo is decoded at the size of the window first and in full after that (docs/contracts/DECODE-TIER.md).
// Three layers: the real decoder process on generated photos; DecodeClient against a scripted worker that breaks the
// protocol; and ViewerController against the same scripted worker, where every order of events is forced and not timed.
#include <QtTest>
#include <QBuffer>
#include <QColorSpace>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWindow>
#include <atomic>
#include <QtEndian>
#include <memory>
#include <utility>
#include "animation_stream.hpp"
#include "decode_cache.hpp"
#include "decode_client.hpp"
#include "decode_ladder.hpp"
#include "fs_monitor.hpp"
#include "fs_revision.hpp"
#include "fs_source_token.hpp"
#include "transfer_segment.hpp"
#include "glancelot/viewer_controller.hpp"
#include "../src/render/image_canvas.hpp"
#include "picture_compare.hpp"
#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using glancelot::DecodeTier;
using glancelot::DisplayManager;
using glancelot::IoScheduler;
using glancelot::JobPriority;
using glancelot::detail::DecodeClient;
using glancelot::detail::DecodeFailure;
using glancelot::detail::DecodeLadder;

namespace {
constexpr int kDeadline=20000;

bool write(const QString& path,const QByteArray& bytes) {
    QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size();
}
QString fixtureProgram() {
    return QCoreApplication::applicationDirPath()+"/fs_watch_decoder_fixture"+
#ifdef Q_OS_WIN
        ".exe";
#else
        "";
#endif
}
QString token(char fill) { return "r1:"+QString(64,QLatin1Char(fill)); }

// The real decoder, driven as the viewer drives it but free to break the rules.
struct Reply { QJsonObject probe,last; QImage pixels; };
QJsonObject nextMessage(QProcess& process) {
    while(!process.canReadLine()&&process.waitForReadyRead(kDeadline)){}
    return QJsonDocument::fromJson(process.readLine()).object();
}
Reply decodeWith(const QStringList& arguments,const QString& admit=QString()) {
    Reply reply;
    QProcess process;process.start(QStringLiteral(GLANCELOT_DECODER_PATH),arguments);
    reply.last=reply.probe=nextMessage(process);
    if(reply.probe.value("phase").toString()=="probe") {
        const bool raised=!admit.isEmpty();
        const qint64 bytes=raised?qint64(reply.probe["sourceWidth"].toInt())*reply.probe["sourceHeight"].toInt()*4:reply.probe["bytes"].toInteger();
        glancelot::detail::TransferSegment memory(glancelot::detail::newTransferKey());
        if(memory.create(bytes)) {
            QJsonObject admission{{"key",memory.key()}};
            if(raised)admission["tier"]=admit;
            process.write(QJsonDocument(admission).toJson(QJsonDocument::Compact)+'\n');
            reply.last=nextMessage(process);
            if(reply.last.value("phase").toString()=="decoded")
                reply.pixels=QImage(static_cast<const uchar*>(memory.constData()),reply.last["width"].toInt(),reply.last["height"].toInt(),QImage::Format_RGBA8888).copy();
        }
    }
    process.write("ok\n");process.closeWriteChannel();process.waitForFinished(kDeadline);
    return reply;
}

const QString kNoRoomForFull=QStringLiteral("There isn't enough free memory for full detail. Close other programs, and it will appear by itself.");
// Figures that the viewer sees instead of this PC's. The photo on screen may count on what Windows frees for it; a decode
// beside it, or of a photo that is not on screen, may not.
constexpr quint64 kMiB=1024*1024,kGiB=1024*kMiB;
constexpr DecodeClient::MemoryFigures kAmplePc{16*kGiB,12*kGiB,12*kGiB},kBusyPc{16*kGiB,256*kMiB,8*kGiB},kFullPc{16*kGiB,256*kMiB,256*kMiB};
struct MemoryScope { // declared after the Bench, whose own number it takes away
    explicit MemoryScope(DecodeClient::MemoryFigures figures){DecodeLadder::instance().memoryLimit=0;DecodeClient::testMemory=figures;}
    ~MemoryScope(){DecodeClient::testMemory.reset();}
};

// Large patches of saturated and neutral colours, each different, plus a gradient: a turn, a mirror, a shift or a change
// of colour shows in the mean difference. No hard edges between far colours inside a patch.
QImage photo(QSize size) {
    QImage image(size,QImage::Format_RGB32);
    static const QColor patches[3][4]={{Qt::red,Qt::green,Qt::blue,Qt::white},{Qt::cyan,Qt::magenta,Qt::yellow,Qt::black},
                                       {QColor(200,120,40),QColor(40,90,200),QColor(120,200,90),QColor(128,128,128)}};
    for(int y=0;y<size.height();++y) {
        auto* line=reinterpret_cast<QRgb*>(image.scanLine(y));
        for(int x=0;x<size.width();++x) {
            const QColor& c=patches[y*3/size.height()][x*4/size.width()];
            const int shade=x*40/size.width()+y*20/size.height();
            line[x]=qRgb(qMax(0,c.red()-shade),qMax(0,c.green()-shade),qMax(0,c.blue()-shade));
        }
    }
    return image;
}
double meanDifference(const QImage& a,const QImage& b) {
    double sum=0;
    for(int y=0;y<a.height();++y) {
        const uchar* p=a.constScanLine(y);const uchar* q=b.constScanLine(y);
        for(int x=0;x<a.width()*4;++x)sum+=std::abs(int(p[x])-int(q[x]));
    }
    return sum/(double(a.width())*a.height()*4);
}
// A JPEG with an orientation in its EXIF data, as a camera writes it. (QImageWriter turns the pixels instead.)
bool saveTurned(const QString& path,const QImage& image,QImageIOHandler::Transformations turn) {
    using Handler=QImageIOHandler;
    static const QMap<int,quint16> exif{{Handler::TransformationNone,1},{Handler::TransformationMirror,2},{Handler::TransformationRotate180,3},{Handler::TransformationFlip,4},
        {Handler::TransformationMirrorAndRotate90,7},{Handler::TransformationRotate90,6},{Handler::TransformationFlipAndRotate90,5},{Handler::TransformationRotate270,8}};
    QByteArray jpeg;QBuffer buffer(&jpeg);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"JPEG",95))return false;
    QByteArray app1;QDataStream stream(&app1,QIODevice::WriteOnly); // one directory with one entry: Orientation
    stream<<quint16(0xFFE1)<<quint16(34);stream.writeRawData("Exif\0\0MM",8);
    stream<<quint16(42)<<quint32(8)<<quint16(1)<<quint16(0x112)<<quint16(3)<<quint32(1)<<exif.value(turn.toInt())<<quint16(0)<<quint32(0);
    return write(path,jpeg.insert(2,app1))&&QImageReader(path).transformation()==turn;
}
// A PNG that says in an eXIf chunk that it is shown turned clockwise (orientation 6).
bool saveTurnedPng(const QString& path,const QImage& image) {
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG",70))return false;
    QByteArray body;QDataStream data(&body,QIODevice::WriteOnly);
    data.writeRawData("eXIfMM",6);data<<quint16(42)<<quint32(8)<<quint16(1)<<quint16(0x112)<<quint16(3)<<quint32(1)<<quint16(6)<<quint16(0)<<quint32(0);
    quint32 crc=0xFFFFFFFF;
    for(const char byte:std::as_const(body)) { crc^=uchar(byte);for(int bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1)?0xEDB88320u:0u); }
    QByteArray chunk;QDataStream stream(&chunk,QIODevice::WriteOnly);
    stream<<quint32(body.size()-4);stream.writeRawData(body.constData(),int(body.size()));stream<<~crc;
    return write(path,png.insert(33,chunk)); // behind the header
}
// An icon (kind 1) or a cursor (2) with a small grey picture in front of this one and another behind it.
bool saveIcon(const QString& path,const QImage& image,int kind) {
    QImage grey(48,48,QImage::Format_ARGB32);grey.fill(Qt::gray);
    QList<QByteArray> pictures;
    for(const auto& one:{grey,image,grey}) {
        QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
        if(!one.save(&buffer,"PNG",70))return false;
        pictures<<png;
    }
    QByteArray file;QDataStream stream(&file,QIODevice::WriteOnly);stream.setByteOrder(QDataStream::LittleEndian);
    stream<<quint16(0)<<quint16(kind)<<quint16(pictures.size());
    quint32 at=6+16*quint32(pictures.size());
    for(int i=0;i<pictures.size();++i) {
        const quint8 side=i==1?0:48; // 0 is 256, the most that fits here
        stream<<side<<side<<quint8(0)<<quint8(0)<<quint16(kind==1?1:7)<<quint16(kind==1?32:9)<<quint32(pictures[i].size())<<at;
        at+=quint32(pictures[i].size());
    }
    return write(path,file+pictures.join());
}
QByteArray rawFileAround(QByteArray jpeg);
QByteArray rawFileWith(const QImage& preview) {
    QByteArray jpeg;QBuffer buffer(&jpeg);buffer.open(QIODevice::WriteOnly);preview.save(&buffer,"JPEG");buffer.close();
    return rawFileAround(jpeg);
}
// A small JPEG file whose header says that it is so large. What counts for a limit is in the header.
QByteArray jpegHeader(const QByteArray& kind,int side) {
    QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);
    const bool progressive=kind.startsWith("progressive");
    QImageWriter writer(&buffer,"jpeg");writer.setProgressiveScanWrite(progressive);
    if(!writer.write(photo(QSize(64,48))))return {};
    const auto frame=bytes.indexOf(QByteArray::fromHex(progressive?"ffc2":"ffc0"));
    if(frame<0)return {};
    for(const int at:{5,7})qToBigEndian<quint16>(quint16(side),bytes.data()+frame+at);
    if(kind=="colours apart")bytes.replace(bytes.indexOf(QByteArray::fromHex("ffda")),14,QByteArray::fromHex("ffda0008010100003f00")); // the first scan has one of the three
    if(kind=="markers without a length")bytes.insert(2,QByteArray::fromHex("ff01ffd0ffd7"));
    if(kind=="progressive, markers without a length") { // and a comment that looks like the header of another file
        QByteArray comment(65533,' ');
        const auto other=QByteArray::fromHex("ffc00011080010001003011100021100031100ffda000c03");
        comment.replace(4+0xFFE0-26,other.size(),other); // where the length would lead if the bytes behind the marker were one
        bytes=bytes.left(2)+QByteArray::fromHex("ff01")+bytes.mid(2,18)+QByteArray::fromHex("fffeffff")+comment+bytes.mid(20);
    }
    if(kind=="an unusual marker")bytes.insert(2,QByteArray::fromHex("ffdc00040000"));
    return bytes;
}
QByteArray rawFileAround(QByteArray jpeg) {
    if(jpeg.size()<1024)jpeg.append(QByteArray(1024-jpeg.size(),'\0'));
    QByteArray bytes;QDataStream stream(&bytes,QIODevice::WriteOnly);stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("II",2);stream<<quint16(42)<<quint32(8)<<quint16(2)<<quint16(0x201)<<quint16(4)<<quint32(1)<<quint32(38)
        <<quint16(0x202)<<quint16(4)<<quint32(1)<<quint32(jpeg.size())<<quint32(0);
    return bytes+jpeg;
}
}

class DecodeTierTests : public QObject {
    Q_OBJECT
    struct Gate { std::atomic_bool entered{},release{}; };

    // A viewer, three photos and a scripted worker. "tiers":{"fit":{...},"full":{...}} scripts one tier.
    struct Bench {
        QTemporaryDir media,control;
        fs_watch::ControllerTestHooks hooks;
        const fs_watch::ControllerTestHooks* previous{fs_watch::controllerTestHooks};
        std::unique_ptr<ViewerController> viewer;
        QStringList applied;          // imageTier at each imageChanged
        QList<bool> finals;
        QList<QPointer<QProcess>> workers;
        int overlaps{},revisions{};
        QList<QStringList> arguments; // of each decode
        std::function<void(const QString& purpose)> starting;
        QStringList purposes;QList<QPointer<QProcess>> held; // every process in order; those for a pinned photo
        explicit Bench(bool ladder=true) {
            DecodeLadder::instance().enabled=ladder;DecodeLadder::instance().viewEdge=1024;
            DecodeLadder::instance().beside=false;DecodeLadder::instance().settleMs=0; // most tests look at one step at a time
            // The free memory of the PC that runs this must not decide the result.
            if(!DecodeLadder::instance().memoryLimit)DecodeLadder::instance().memoryLimit=5*quint64(DecodeClient::kMaxPixelBytes);
            hooks.baselineDeadlineMs=5000;
            hooks.decoderProgram=fixtureProgram();
            hooks.decoderArguments={"--fixture-config",control.filePath("worker.json")};
            hooks.workerStarted=[this](QProcess* process,const QString& purpose,const QString&) {
                purposes<<purpose;
                if(starting)starting(purpose);
                if(purpose=="held")held.append(process);
                if(purpose=="revision")++revisions;
                if(purpose!="decode")return;
                arguments<<process->arguments();
                for(const auto& other:workers)if(other&&other->state()!=QProcess::NotRunning)++overlaps;
                workers.append(process);
            };
        }
        ~Bench(){viewer.reset();fs_watch::controllerTestHooks=previous;DecodeLadder::instance()={};}
        static QJsonObject large(QJsonObject more={}) { // the source of a Fit that pays: 4096x3072 through a 1024 bucket
            QJsonObject config{{"width",4096},{"height",3072},{"scales",true}};
            for(auto it=more.begin();it!=more.end();++it)config[it.key()]=it.value();
            return config;
        }
        bool script(const QJsonObject& config) { return write(control.filePath("worker.json"),QJsonDocument(config).toJson(QJsonDocument::Compact)); }
        QString path(const QString& name) const { return media.filePath(name); }
        bool start(const QJsonObject& config) {
            for(const char* name:{"a.jpg","b.jpg","c.jpg"})if(!write(path(name),QByteArray("generated ")+name))return false;
            if(!script(config))return false;
            fs_watch::controllerTestHooks=&hooks;
            viewer=std::make_unique<ViewerController>();
            viewer->setBoundaryMode("stop");
            QObject::connect(viewer.get(),&ViewerController::imageChanged,viewer.get(),[this]{applied<<viewer->imageTier();finals<<viewer->imageFinal();});
            return true;
        }
        bool shows(const QString& name) const { return viewer->fileName()==name&&viewer->imageReady(); }
        bool done(const QString& name) const { return shows(name)&&viewer->imageFinal()&&idle(); }
        // Four visits, 0 to 3: a.jpg, b.jpg, and both again, from the cache. Only a step takes a photo from there: open() reads it anew.
        static constexpr int kVisits=4;
        static QString visited(int visit) { return visit%2?QStringLiteral("b.jpg"):QStringLiteral("a.jpg"); }
        void startVisit(int visit) { if(visit==0)viewer->open(path("a.jpg"));else if(visit%2)viewer->next();else viewer->previous(); }
        bool arrived(int visit) const { return done(visited(visit))&&viewer->fileCount()==3&&!viewer->navigating(); }
        // Empty if the photo came from where it should: each has been decoded once, and only its revision was looked at since.
        QString wrongSource(int visit) const {
            const auto expected=QStringList{"decode","decode","revision","revision"}.first(visit+1);
            if(purposes==expected&&viewer->isLastDecodeCacheHit()==(visit>1))return {};
            return QString("visit %1, cache hit %2, processes: %3").arg(visit).arg(viewer->isLastDecodeCacheHit()).arg(purposes.join(' '));
        }
        // a.jpg (red, with these settings for its Full) becomes the reference while only its Fit is there; the user goes on to b.jpg.
        // b.jpg and c.jpg are blue; `next` changes them.
        bool pinFitAndLeave(QJsonObject full={},QJsonObject next={}) {
            QJsonObject red{{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",control.filePath("go")}}}}}};
            next["color"]="blue";
            config=large({{"files",QJsonObject{{"a.jpg",red},{"b.jpg",next},{"c.jpg",next}}}});
            if(!start(config))return false;
            viewer->open(path("a.jpg"));
            if(!QTest::qWaitFor([&]{return shows("a.jpg")&&workers.size()==2&&viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()>1024*768*4;},kDeadline))return false;
            if(!viewer->pinReference())return false;
            auto files=config["files"].toObject();red["tiers"]=QJsonObject{{"full",full}};files["a.jpg"]=red;config["files"]=files;
            if(!script(config))return false; // for the next decoder of a.jpg; the one that is held has read its settings
            viewer->next();
            return true;
        }
        QJsonObject config;
        glancelot::PhotoImage reference() const { return viewer->displayManager()->referencePhoto(); }
        bool referenceIsWhole() const { return reference().pixels.size()==QSize(4096,3072); }
        bool decodeRunning() const { for(const auto& worker:workers)if(worker&&worker->state()!=QProcess::NotRunning)return true; return false; }
        bool heldRunning() const { return !held.isEmpty()&&held.last()&&held.last()->state()!=QProcess::NotRunning; }
        bool idle() const { return !decodeRunning()&&IoScheduler::instance().activeJobCount()==0; }
    };
    static QColor centre(const ViewerController& viewer) {
        const auto image=viewer.image();return image.isNull()?QColor():image.pixelColor(image.width()/2,image.height()/2);
    }
    static fs_watch::ControllerTestHooks& holdFirstScan(fs_watch::ControllerTestHooks& hooks,std::shared_ptr<Gate> gate,const QString& folder) {
        hooks.baselineDeadlineMs=0; // the production fallback: decode without the baseline after 100 ms
        hooks.options.read=[gate,folder](const QString& path,std::stop_token stop){
            if(path==folder) {
                gate->entered.store(true);
                while(!gate->release.load()&&!stop.stop_requested())QThread::msleep(2); // sleep-ok: a gate the test opens
            }
            return fs_watch::snapshot(path,stop);
        };
        return hooks;
    }

    // One session of the client against the scripted worker.
    struct Session { std::optional<DecodeFailure> failure; std::optional<DecodeClient::Result> result; QList<qint64> asked,held; qint64 leased{},admitted{}; };
    Session run(const QJsonObject& config,DecodeTier tier,int edge,bool raise=false) {
        Session session;
        QTemporaryDir control;const auto script=control.filePath("worker.json");
        if(!write(script,QJsonDocument(config).toJson(QJsonDocument::Compact)))return session;
        QObject owner;
        DecodeClient client(&owner,[]{return quint64(1);});
        DecodeClient::Request request{control.filePath("photo.jpg"),1,JobPriority::Foreground};
        request.program=fixtureProgram();request.leadingArguments={"--fixture-config",script};request.tier=tier;request.edge=edge;
        DecodeClient::Handlers handlers;
        handlers.raiseToFull=[raise](const DecodeClient::Probe&){return raise;};
        handlers.fits=[&](const DecodeClient::Need& need,quint64){session.asked<<need.bytes;session.held<<need.held;return true;};
        handlers.failed=[&](DecodeFailure failure,const QString&){session.failure=failure;client.cancel();};
        handlers.decoded=[&](DecodeClient::Result result){session.leased=IoScheduler::instance().admittedBytes();session.admitted=client.admitted();session.result=std::move(result);client.acknowledge();client.cancel();};
        client.start(request,std::move(handlers));
        [&]{QTRY_VERIFY_WITH_TIMEOUT(session.failure||session.result,kDeadline);}();
        [&]{QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(),0,kDeadline);}();
        return session;
    }
    QTemporaryDir config;

private slots:
    void initTestCase() { QVERIFY(config.isValid());qputenv("GLANCELOT_CONFIG_DIR",config.path().toUtf8()); }
    void cleanup() { DecodeClient::testMemory.reset();DecodeLadder::instance()={};QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(),0,kDeadline); }

    // ---- the decoder process ----

    void tiersShowTheSamePicture_data() {
        QTest::addColumn<QByteArray>("format");QTest::addColumn<QSize>("size");QTest::addColumn<bool>("turnedAndTagged");
        QTest::newRow("JPEG, orientation 6, Display P3")<<QByteArray("jpeg")<<QSize(4000,3000)<<true;
        QTest::newRow("JPEG, size not a multiple of 8")<<QByteArray("jpeg")<<QSize(3997,2999)<<false;
        QTest::newRow("PNG, untagged")<<QByteArray("png")<<QSize(4000,3000)<<false;
        QTest::newRow("PNG, orientation 6, Display P3")<<QByteArray("png")<<QSize(4000,3000)<<true;
        QTest::newRow("CMYK JPEG")<<QByteArray("cmyk")<<QSize(4000,3000)<<false;
        QTest::newRow("CMYK JPEG without Adobe's marker")<<QByteArray("cmyk, no marker")<<QSize(3997,2999)<<false;
        QTest::newRow("grey JPEG")<<QByteArray("grey")<<QSize(3997,2999)<<false;
        QTest::newRow("icon with three pictures")<<QByteArray("ico")<<QSize(4000,3000)<<false;
        QTest::newRow("cursor with three pictures")<<QByteArray("cur")<<QSize(4000,3000)<<false;
    }
    void tiersShowTheSamePicture() {
        QFETCH(QByteArray,format);QFETCH(QSize,size);QFETCH(bool,turnedAndTagged);
        QTemporaryDir dir;const auto path=dir.filePath("photo."+QString::fromLatin1(format));
        QImage picture=photo(size);
        if(turnedAndTagged)picture.setColorSpace(QColorSpace::DisplayP3);
        if(format.startsWith("cmyk"))picture=picture.convertToFormat(QImage::Format_CMYK8888);
        if(format=="grey")picture=picture.convertToFormat(QImage::Format_Grayscale8);
        const bool icon=format=="ico"||format=="cur";
        if(icon)QVERIFY(saveIcon(path,picture,format=="ico"?1:2));
        else QVERIFY(format=="png"?(turnedAndTagged?saveTurnedPng(path,picture):picture.save(path,"PNG",70)):saveTurned(path,picture,turnedAndTagged?QImageIOHandler::TransformationRotate90:QImageIOHandler::TransformationNone));

        if(format=="cmyk, no marker") {
            QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));auto bytes=file.readAll();file.close();
            const auto marker=bytes.indexOf(QByteArray("\xFF\xEE\x00\x0E""Adobe",9));QVERIFY(marker>0);
            QVERIFY(write(path,bytes.remove(marker,16)));
        }

        const auto full=decodeWith({path}),fit=decodeWith({"--tier","fit","--edge","1024",path});
        QVERIFY2(!full.pixels.isNull(),qPrintable(full.last.value("error").toString()));
        QVERIFY2(!fit.pixels.isNull(),qPrintable(fit.last.value("error").toString()));
        const QSize shown=turnedAndTagged?size.transposed():size;
        QCOMPARE(full.pixels.size(),shown);
        QCOMPARE(full.last.value("tier").toString(),QString("full"));QCOMPARE(fit.last.value("tier").toString(),QString("fit"));
        QCOMPARE(full.last.value("final").toBool(),true);QCOMPARE(fit.last.value("final").toBool(true),false);
        for(const auto& message:{full.probe,full.last,fit.probe,fit.last})
            QCOMPARE(QSize(message["sourceWidth"].toInt(),message["sourceHeight"].toInt()),shown);
        QCOMPARE(QSize(fit.probe["width"].toInt(),fit.probe["height"].toInt()),fit.pixels.size());
        QCOMPARE(fit.probe.value("scales").toBool(),format!="png"&&!icon);
        QCOMPARE(std::max(fit.pixels.width(),fit.pixels.height()),1024); // every pixel that a view of this size shows
        QCOMPARE(fit.pixels.width()<fit.pixels.height(),turnedAndTagged);
        QCOMPARE(fit.last.value("tagged").toBool(),turnedAndTagged);QCOMPARE(fit.last.value("color"),full.last.value("color"));

        if(format!="grey"&&format!="cmyk, no marker")for(const auto& pixels:{full.pixels,fit.pixels}) { // the red patch is the first one, and turned clockwise it is on the right
            const QColor first=pixels.pixelColor(turnedAndTagged?pixels.width()*5/6:pixels.width()/8,turnedAndTagged?pixels.height()/8:pixels.height()/6);
            QVERIFY2(first.red()>200&&first.green()<60&&first.blue()<60,qPrintable(first.name()));
        }
        const QImage reference=full.pixels.scaled(fit.pixels.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
        const double difference=meanDifference(fit.pixels,reference);
        QVERIFY2(difference<=2.0,qPrintable(QString::number(difference)));
        for(int row=0;row<3;++row)for(int column=0;column<4;++column) { // the middle of each patch: no change of hue
            const QPoint at=turnedAndTagged?QPoint(fit.pixels.width()*(2*row+1)/6,fit.pixels.height()*(2*column+1)/8)
                                           :QPoint(fit.pixels.width()*(2*column+1)/8,fit.pixels.height()*(2*row+1)/6);
            const QColor a=fit.pixels.pixelColor(at),b=reference.pixelColor(at);
            const int off=std::max({std::abs(a.red()-b.red()),std::abs(a.green()-b.green()),std::abs(a.blue()-b.blue())});
            QVERIFY2(off<=4,qPrintable(QString("patch %1,%2 is off by %3").arg(row).arg(column).arg(off)));
        }
    }

    // An icon of the usual size is smaller than any view, so both steps give the same pixels, and those of the largest picture.
    void aSmallIconIsTheSameInBothSteps_data() { QTest::addColumn<int>("kind");QTest::newRow("icon")<<1;QTest::newRow("cursor")<<2; }
    void aSmallIconIsTheSameInBothSteps() {
        QFETCH(int,kind);QTemporaryDir dir;const auto path=dir.filePath(kind==1?"photo.ico":"photo.cur");
        const QImage largest=photo(QSize(256,192));QVERIFY(saveIcon(path,largest,kind));
        const auto full=decodeWith({path}),fit=decodeWith({"--tier","fit","--edge","1024",path});
        QVERIFY2(!full.pixels.isNull(),qPrintable(full.last.value("error").toString()));
        QVERIFY2(!fit.pixels.isNull(),qPrintable(fit.last.value("error").toString()));
        QCOMPARE(full.pixels,largest.convertToFormat(QImage::Format_RGBA8888));QCOMPARE(fit.pixels,full.pixels);
        QCOMPARE(QSize(fit.probe["sourceWidth"].toInt(),fit.probe["sourceHeight"].toInt()),largest.size());
    }

    // What the viewer does with an icon that is larger than its view: the first step, raised once its size is known.
    void aLargeIconIsRaisedToFullDetail_data() { QTest::addColumn<int>("kind");QTest::newRow("icon")<<1;QTest::newRow("cursor")<<2; }
    void aLargeIconIsRaisedToFullDetail() {
        QFETCH(int,kind);QTemporaryDir dir;const auto path=dir.filePath(kind==1?"photo.ico":"photo.cur");
        const QImage largest=photo(QSize(1600,1200));QVERIFY(saveIcon(path,largest,kind));
        const auto raised=decodeWith({"--tier","fit","--edge","1024",path},"full");
        QCOMPARE(raised.probe.value("tier").toString(),QString("fit"));
        QCOMPARE(QSize(raised.probe["width"].toInt(),raised.probe["height"].toInt()),QSize(1024,768));
        QVERIFY2(!raised.pixels.isNull(),qPrintable(raised.last.value("error").toString()));
        QCOMPARE(raised.last.value("tier").toString(),QString("full"));QCOMPARE(raised.last.value("final").toBool(),true);
        QCOMPARE(raised.pixels,largest.convertToFormat(QImage::Format_RGBA8888));
    }

    void aPhotoOverTheLimitGetsNoTier() {
        QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);
        QImage tiny(10,10,QImage::Format_RGB32);tiny.fill(Qt::red);QVERIFY(tiny.save(&buffer,"BMP"));
        for(int at:{18,22})qToLittleEndian<quint32>(10000,bytes.data()+at); // it says that it is 10000 by 10000
        QTemporaryDir dir;const auto path=dir.filePath("large.bmp");QVERIFY(write(path,bytes));
        for(const auto& arguments:{QStringList{path},QStringList{"--tier","fit","--edge","1024",path}})
            QCOMPARE(decodeWith(arguments).probe.value("error").toString(),QString("Image exceeds the 256 MiB decoded-image limit."));
    }

    // The decoder's own scaling neither moves nor tints the photo.
    // A photo that is too large to be decoded as a whole is scaled by the codec. What the codec gives stays within the limit too.
    void aLargePhotoIsScaledByTheCodec_data() {
        QTest::addColumn<int>("edge");QTest::addColumn<int>("side");
        QTest::newRow("window")<<1024<<1024;
        QTest::newRow("very large window")<<8192<<7875; // eight eighths would be 309 MiB
    }
    void aLargePhotoIsScaledByTheCodec() {
        QFETCH(int,edge);QFETCH(int,side);
        QImage picture(9000,9000,QImage::Format_Grayscale8);
        for(int y=0;y<picture.height();++y) {
            auto* line=picture.scanLine(y);
            for(int x=0;x<picture.width();++x)line[x]=uchar(20+x/50+y/250);
        }
        QTemporaryDir dir;const auto path=dir.filePath("large.jpg");QVERIFY(picture.save(path,"JPEG",80));picture={};
        const auto fit=decodeWith({"--tier","fit","--edge",QString::number(edge),path});
        QVERIFY2(!fit.pixels.isNull(),qPrintable(fit.last.value("error").toString()));
        QCOMPARE(fit.pixels.size(),QSize(side,side));
        QCOMPARE(QSize(fit.last["sourceWidth"].toInt(),fit.last["sourceHeight"].toInt()),QSize(9000,9000));
        QCOMPARE(fit.last.value("final").toBool(true),false);
        for(const QPoint at:{QPoint(1,1),QPoint(5,2),QPoint(9,9)}) {
            const int is=qGray(fit.pixels.pixel(at*side/10)),wanted=20+at.x()*900/50+at.y()*900/250;
            QVERIFY2(std::abs(is-wanted)<=4,qPrintable(QString("%1, not %2").arg(is).arg(wanted)));
        }
        if(edge>1024)return;
        const QString refusal="Image exceeds the 256 MiB decoded-image limit.";
        QCOMPARE(decodeWith({path}).probe.value("error").toString(),refusal);
        QCOMPARE(decodeWith({"--tier","fit","--edge","1024",path},"full").last.value("error").toString(),refusal);
    }
    // The size in the header is what counts, so small files stand for large ones here.
    void theLargestPhotoDependsOnItsKind_data() {
        QTest::addColumn<QByteArray>("kind");QTest::addColumn<int>("side");QTest::addColumn<QString>("error");QTest::addColumn<qint64>("held");
        const QString size="Image exceeds the 256 MiB decoded-image limit.";
        // The colours have half the width and height, so a group of 16 by 16 pixels has six blocks of 64 values of two bytes.
        const auto blocks=[](qint64 side){return ((side+15)/16)*((side+15)/16)*6*128;};
        QTest::newRow("144 megapixels")<<QByteArray("plain")<<12000<<QString()<<qint64(0);
        QTest::newRow("289 megapixels")<<QByteArray("plain")<<17000<<size<<qint64(0);
        QTest::newRow("121 megapixels, progressive")<<QByteArray("progressive")<<11000<<QString()<<blocks(11000);
        QTest::newRow("144 megapixels, progressive")<<QByteArray("progressive")<<12000<<size<<qint64(0);
        QTest::newRow("121 megapixels, colours apart")<<QByteArray("colours apart")<<11000<<QString()<<blocks(11000);
        QTest::newRow("144 megapixels, colours apart")<<QByteArray("colours apart")<<12000<<size<<qint64(0);
        QTest::newRow("144 megapixels, markers without a length")<<QByteArray("markers without a length")<<12000<<QString()<<qint64(0);
        QTest::newRow("144 megapixels, progressive, markers without a length")<<QByteArray("progressive, markers without a length")<<12000<<size<<qint64(0);
        QTest::newRow("121 megapixels, an unusual marker")<<QByteArray("an unusual marker")<<11000<<QString()<<qint64(11000)*11000*8;
        QTest::newRow("144 megapixels, an unusual marker")<<QByteArray("an unusual marker")<<12000<<size<<qint64(0);
        QTest::newRow("too long a side")<<QByteArray("plain")<<40000<<QString("Image exceeds 32768 pixels on one side.")<<qint64(0);
    }
    void theLargestPhotoDependsOnItsKind() {
        QFETCH(QByteArray,kind);QFETCH(int,side);QFETCH(QString,error);QFETCH(qint64,held);
        QTemporaryDir dir;const auto path=dir.filePath("header.jpg");
        const auto bytes=jpegHeader(kind,side);QVERIFY(!bytes.isEmpty()&&write(path,bytes));
        QProcess process;process.start(QStringLiteral(GLANCELOT_DECODER_PATH),{"--tier","fit","--edge","1024",path}); // its pixels don't matter
        const auto probe=nextMessage(process);
        process.closeWriteChannel();QVERIFY(process.waitForFinished(kDeadline));
        QCOMPARE(probe.value("error").toString(),error);
        QCOMPARE(probe.value("phase").toString(),QString(error.isEmpty()?"probe":"error"));
        if(error.isEmpty())QCOMPARE(probe.value("sourceWidth").toInt(),side);
        QCOMPARE(probe.value("held").toInteger(),held);
    }
    // The same limits for thumbnails.
    void aThumbnailHasTheSameLimits_data() {
        QTest::addColumn<QByteArray>("bytes");QTest::addColumn<QString>("name");QTest::addColumn<bool>("allowed");
        for(const bool raw:{false,true}) {
            const char* what=raw?"RAW preview":"photo";
            const QString name=raw?"photo.dng":"photo.jpg";
            const auto file=[raw](const QByteArray& jpeg){return raw?rawFileAround(jpeg):jpeg;};
            QTest::addRow("%s, 144 megapixels",what)<<file(jpegHeader("plain",12000))<<name<<true;
            QTest::addRow("%s, 289 megapixels",what)<<file(jpegHeader("plain",17000))<<name<<false;
            QTest::addRow("%s, 144 megapixels, progressive",what)<<file(jpegHeader("progressive",12000))<<name<<false;
        }
    }
    void aThumbnailHasTheSameLimits() {
        QFETCH(QByteArray,bytes);QFETCH(QString,name);QFETCH(bool,allowed);
        QTemporaryDir dir;const auto path=dir.filePath(name);QVERIFY(write(path,bytes));
        QProcess process;process.start(QStringLiteral(GLANCELOT_DECODER_PATH),{"--thumbnail-server"});
        process.write(QJsonDocument(QJsonObject{{"id",1},{"path",path},{"edge",256}}).toJson(QJsonDocument::Compact)+'\n');
        const auto answer=nextMessage(process);
        process.kill();QVERIFY(process.waitForFinished(kDeadline));
        QVERIFY(!answer.isEmpty());
        const auto error=answer.value("error").toString();
        QVERIFY2(error.contains("dimensions")!=allowed,qPrintable(error)); // the rest of such a file is missing, so it can fail later
    }

    void aThumbnailSaysIfTheCodecKeepsALot_data() {
        QTest::addColumn<QByteArray>("bytes");QTest::addColumn<QString>("name");QTest::addColumn<qint64>("held"); // 0: it says nothing
        const auto blocks=[](qint64 side){return ((side+15)/16)*((side+15)/16)*6*128;};
        for(const bool raw:{false,true}) {
            const char* what=raw?"RAW preview":"photo";
            const QString name=raw?"photo.dng":"photo.jpg";
            const auto file=[raw](const QByteArray& jpeg){return raw?rawFileAround(jpeg):jpeg;};
            QTest::addRow("%s, 121 megapixels",what)<<file(jpegHeader("plain",11000))<<name<<qint64(0);
            QTest::addRow("%s, 16 megapixels, progressive",what)<<file(jpegHeader("progressive",4000))<<name<<qint64(0);
            QTest::addRow("%s, 36 megapixels, progressive",what)<<file(jpegHeader("progressive",6000))<<name<<blocks(6000);
            QTest::addRow("%s, 121 megapixels, progressive",what)<<file(jpegHeader("progressive",11000))<<name<<blocks(11000);
            QTest::addRow("%s, 36 megapixels, colours apart",what)<<file(jpegHeader("colours apart",6000))<<name<<blocks(6000);
        }
        for(const char* format:{"PNG","TIFF"})for(const int side:{5000,6000}) { // these are read whole, with 4 bytes for a pixel
            QImage picture(side,side,QImage::Format_Mono);picture.fill(0);
            QByteArray bytes;QBuffer buffer(&bytes);QVERIFY(buffer.open(QIODevice::WriteOnly)&&picture.save(&buffer,format));
            QTest::addRow("%s, %d megapixels",format,side*side/1000000)<<bytes<<QString("photo.")+QString(format).toLower()<<(side==6000?qint64(side)*side*4:qint64(0));
        }
    }
    // Then it waits to be asked again, alone, and doesn't say so twice.
    void aThumbnailSaysIfTheCodecKeepsALot() {
        QFETCH(QByteArray,bytes);QFETCH(QString,name);QFETCH(qint64,held);
        QTemporaryDir dir;const auto path=dir.filePath(name);QVERIFY(write(path,bytes));
        QProcess process;process.start(QStringLiteral(GLANCELOT_DECODER_PATH),{"--thumbnail-server"});
        const auto ask=[&](bool alone) {
            QJsonObject request{{"id",1},{"path",path},{"edge",256}};if(alone)request["alone"]=true;
            process.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
            return nextMessage(process);
        };
        const auto first=ask(false);
        QCOMPARE(first.value("phase").toString()=="large",held>0);QCOMPARE(first.value("held").toInteger(),held);
        QString second=held>0?ask(true).value("phase").toString():QString("thumb");
        process.kill();QVERIFY(process.waitForFinished(kDeadline));
        QVERIFY2(second=="thumb"||second=="error",qPrintable(second)); // most of such a file is missing
    }

    void aDamagedFileIsNotAnUnknownOne_data() {
        QTest::addColumn<QByteArray>("bytes");QTest::addColumn<QString>("error");
        QByteArray png,jpeg;
        for(const auto& [bytes,format]:{std::pair{&png,"PNG"},std::pair{&jpeg,"JPEG"}}) {
            QBuffer buffer(bytes);buffer.open(QIODevice::WriteOnly);photo(QSize(64,48)).save(&buffer,format);
        }
        const QString damaged="Image decode failed: ",unknown="This alpha supports ";
        QTest::newRow("JPEG, cut in its header")<<jpeg.left(24)<<damaged;
        QTest::newRow("PNG, cut in its header")<<png.left(12)<<damaged;
        QTest::newRow("PNG, cut in its pixels")<<png.left(png.size()/2)<<damaged;
        QTest::newRow("GIF, signature only")<<QByteArray("GIF89a")<<damaged;
        QTest::newRow("GIF with an empty block")<<QByteArray("GIF89a\1\0\1\0\x80\0\0\0\0\0\xFF\xFF\xFF!\xF9\0",22)<<damaged;
        QTest::newRow("TIFF without a page")<<QByteArray("II*\0\x08\0\0\0",8)+QByteArray(32,'\0')<<damaged;
        QTest::newRow("WebP without a picture")<<QByteArray("RIFF\x20\0\0\0WEBP",12)+QByteArray(24,'x')<<damaged;
        QTest::newRow("text")<<QByteArray("just some notes, not a picture")<<unknown;
        QTest::newRow("a document")<<QByteArray("%PDF-1.7\n")+QByteArray(64,' ')<<unknown;
        QTest::newRow("nothing")<<QByteArray()<<unknown;
    }
    void aDamagedFileIsNotAnUnknownOne() {
        QFETCH(QByteArray,bytes);QFETCH(QString,error);
        QTemporaryDir dir;const auto path=dir.filePath("photo.jpg");QVERIFY(write(path,bytes));
        for(const auto& arguments:{QStringList{"--tier","fit","--edge","1024",path},QStringList{path}}) {
            const auto reply=decodeWith(arguments);
            QVERIFY2(reply.last.value("error").toString().startsWith(error),qPrintable(reply.last.value("error").toString()));
        }
    }

    // A file that is replaced before the decoder has found out what it is isn't an unknown one: the viewer tries it again.
    // The decoder opens a pipe, which holds it until the test has the other end, so the order of events is certain.
    void aFileReplacedWhileItsFormatIsReadCanPass_data() { QTest::addColumn<bool>("replaced");QTest::newRow("replaced")<<true;QTest::newRow("the same")<<false; }
    void aFileReplacedWhileItsFormatIsReadCanPass() {
#ifdef Q_OS_WIN
        QSKIP("Needs a pipe with a name in a folder.");
#else
        QFETCH(bool,replaced);QTemporaryDir dir;const auto path=dir.filePath("photo.ico");
        const auto name=fs_watch::native(path);QVERIFY(::mkfifo(name.c_str(),0600)==0);
        QProcess process;process.start(QStringLiteral(GLANCELOT_DECODER_PATH),{path});
        int writer=-1;const auto end=qScopeGuard([&]{if(writer>=0)::close(writer);});
        QVERIFY(QTest::qWaitFor([&]{writer=::open(name.c_str(),O_WRONLY|O_NONBLOCK|O_CLOEXEC);return writer>=0;},kDeadline)); // refused until the decoder has looked at the file and opens it
        if(replaced)QVERIFY(QFile::remove(path)&&write(path,"another file"));
        ::close(std::exchange(writer,-1)); // the decoder finds nothing in what it has open
        const auto error=nextMessage(process).value("error").toString();
        QVERIFY2(error.startsWith(replaced?"Source revision changed while decoding":"This alpha supports "),qPrintable(error));
        QVERIFY(process.waitForFinished(kDeadline));
#endif
    }

    void theProbeSaysWhetherThereAreMorePictures_data() {
        QTest::addColumn<QByteArray>("bytes");QTest::addColumn<int>("pictures");
        const auto gif=[](int count){return QByteArray("GIF89a\1\0\1\0\x80\0\0\0\0\0\xFF\xFF\xFF",19)+QByteArray(",\0\0\0\0\1\0\1\0\0\2\2\x44\1\0",15).repeated(count)+';';};
        const auto tiff=[](int pages,bool big) {
            QByteArray bytes;QDataStream stream(&bytes,QIODevice::WriteOnly);stream.setByteOrder(big?QDataStream::BigEndian:QDataStream::LittleEndian);
            stream.writeRawData(big?"MM":"II",2);stream<<quint16(42)<<quint32(8);
            constexpr quint32 directory=2+9*12+4;
            for(int page=0;page<pages;++page) {
                const quint32 at=8+quint32(page)*(directory+4);
                stream<<quint16(9);
                for(const auto& [tag,value]:std::initializer_list<std::pair<int,quint32>>{{256,2},{257,2},{258,8},{259,1},{262,1},{273,at+directory},{277,1},{278,2},{279,4}})
                    stream<<quint16(tag)<<quint16(4)<<quint32(1)<<value;
                stream<<quint32(page+1<pages?at+directory+4:0)<<quint32(0x00FF00FF);
            }
            return bytes;
        };
        QTest::newRow("GIF, one")<<gif(1)<<1;QTest::newRow("GIF, two")<<gif(2)<<2;QTest::newRow("GIF, five")<<gif(5)<<2;
        for(const bool big:{false,true}) {
            QTest::addRow("TIFF, one, %s",big?"MM":"II")<<tiff(1,big)<<1;
            QTest::addRow("TIFF, three, %s",big?"MM":"II")<<tiff(3,big)<<2;
        }
        const auto le=[](quint32 value,int size){QByteArray out;for(int i=0;i<size;++i)out+=char(value>>(i*8));return out;};
        const auto chunk=[&](const char* name,const QByteArray& data){return name+le(quint32(data.size()),4)+data+QByteArray(data.size()%2,'\0');};
        QByteArray still;QBuffer buffer(&still);buffer.open(QIODevice::WriteOnly);QVERIFY(photo(QSize(64,48)).save(&buffer,"webp",100));
        const QByteArray pixels=still.mid(still.indexOf("VP8L"));
        for(const int count:{1,3}) {
            const QByteArray frames=chunk("ANMF",QByteArray(6,'\0')+le(63,3)+le(47,3)+le(100,3)+le(0,1)+pixels).repeated(count);
            const QByteArray chunks=chunk("VP8X",le(2,4)+le(63,3)+le(47,3))+chunk("ANIM",QByteArray(6,'\0'))+frames;
            QTest::addRow("WebP, animated, %d",count)<<QByteArray("RIFF"+le(quint32(chunks.size()+4),4)+"WEBP"+chunks)<<(count>1?2:1);
        }
        for(const char* format:{"PNG","JPEG","WEBP","BMP"}) {
            QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);QVERIFY(photo(QSize(64,48)).save(&buffer,format));
            QTest::newRow(format)<<bytes<<1;
        }
    }
    void theProbeSaysWhetherThereAreMorePictures() {
        QFETCH(QByteArray,bytes);QFETCH(int,pictures);
        QTemporaryDir dir;const auto path=dir.filePath("photo.png");QVERIFY(write(path,bytes));
        for(const auto& arguments:{QStringList{path},QStringList{"--tier","fit","--edge","1024",path}}) {
            const auto reply=decodeWith(arguments);
            QCOMPARE(reply.probe.value("pictures").toInt(),pictures);
            QVERIFY2(!reply.pixels.isNull(),qPrintable(reply.last.value("error").toString())); // looking for them does no harm
        }
    }

    void aScaledDecodeStaysInPlace_data() {
        QTest::addColumn<int>("edge");QTest::addColumn<QSize>("size");QTest::addColumn<int>("turned");
        for(const int edge:{1024,2048})for(const QSize size:{QSize(4000,3000),QSize(6000,4000),QSize(3997,2999)})
            QTest::addRow("%d by %d to %d",size.width(),size.height(),edge)<<edge<<size<<0;
        for(int turned=1;turned<8;++turned)QTest::addRow("3997 by 2999 to 2048, orientation %d",turned)<<2048<<QSize(3997,2999)<<turned;
        // One side needs a correction and the other none, so that taking one for the other shows.
        for(int turned=4;turned<8;++turned)QTest::addRow("4000 by 2999 to 2048, orientation %d",turned)<<2048<<QSize(4000,2999)<<turned;
    }
    void aScaledDecodeStaysInPlace() {
        QFETCH(int,edge);QFETCH(QSize,size);QFETCH(int,turned);
        QTemporaryDir dir;const auto path=dir.filePath("photo.jpg");
        const auto turn=QImageIOHandler::Transformations(turned);
        QVERIFY(saveTurned(path,picture::photo(size).convertToFormat(QImage::Format_RGB32),turn));
        const auto full=decodeWith({path}),fit=decodeWith({"--tier","fit","--edge",QString::number(edge),path});
        QVERIFY(!full.pixels.isNull()&&!fit.pixels.isNull());
        QTransform upright;                                              // where the reader puts a stored point, 0 to 1 both ways
        if(turn.testFlag(QImageIOHandler::TransformationMirror))upright*=QTransform(-1,0,0,1,1,0);
        if(turn.testFlag(QImageIOHandler::TransformationFlip))upright*=QTransform(1,0,0,-1,0,1);
        if(turn.testFlag(QImageIOHandler::TransformationRotate90))upright*=QTransform(0,1,-1,0,1,0);
        // At the same size, so that both have the same pixel grid.
        const auto reference=full.pixels.scaled(fit.pixels.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
        const auto apart=picture::offsets(fit.pixels,reference,upright*QTransform::fromScale(fit.pixels.width(),fit.pixels.height()));
        const auto text=QString("position %1 px (%2 borders), flat colour %3 (%4 areas)").arg(apart.position).arg(apart.borders).arg(apart.colour).arg(apart.areas);
        qInfo("%s",qPrintable(text));
        QCOMPARE(apart.areas,6);QCOMPARE(apart.borders,7);
        QVERIFY2(apart.position<0.25,qPrintable(text));QVERIFY2(apart.colour<=1.0,qPrintable(text));
    }

    void onlyTheContractsArgumentsAreARequest_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("no path")<<QStringList{};
        QTest::newRow("two paths")<<QStringList{"PHOTO","PHOTO"};
        QTest::newRow("edge not a bucket")<<QStringList{"--tier","fit","--edge","1000","PHOTO"};
        QTest::newRow("edge too large")<<QStringList{"--tier","fit","--edge","16384","PHOTO"};
        QTest::newRow("edge too small")<<QStringList{"--tier","fit","--edge","256","PHOTO"};
        QTest::newRow("no edge")<<QStringList{"--tier","fit","PHOTO"};
        QTest::newRow("full by name")<<QStringList{"--tier","full","PHOTO"};
        QTest::newRow("preview of a JPEG")<<QStringList{"--tier","preview","PHOTO"};
        QTest::newRow("fit of a RAW file")<<QStringList{"--tier","fit","--edge","1024","RAW"};
    }
    void onlyTheContractsArgumentsAreARequest() {
        QFETCH(QStringList,arguments);
        QTemporaryDir dir;const auto path=dir.filePath("photo.jpg"),raw=dir.filePath("photo.dng");
        QVERIFY(photo({640,480}).save(path,"JPEG"));QVERIFY(write(raw,rawFileWith(photo({640,480}))));
        arguments.replaceInStrings("PHOTO",path);arguments.replaceInStrings("RAW",raw);
        const auto reply=decodeWith(arguments);
        QCOMPARE(reply.last.value("phase").toString(),QString("error"));
        QCOMPARE(reply.last.value("protocol").toInt(),glancelot::detail::kDecodeProtocolVersion);
    }

    void aRawFileIsItsPreview() {
        QTemporaryDir dir;const auto raw=dir.filePath("photo.dng");
        QVERIFY(write(raw,rawFileWith(photo({640,480}))));
        const auto reply=decodeWith({"--tier","preview",raw});
        QCOMPARE(reply.last.value("tier").toString(),QString("preview"));QCOMPARE(reply.last.value("final").toBool(),true);
        QCOMPARE(reply.last.value("sourceWidth").toInt(-1),640);QCOMPARE(reply.last.value("sourceHeight").toInt(-1),480);
        QCOMPARE(reply.pixels.size(),QSize(640,480));
        QCOMPARE(reply.last.value("color").toString(),QString("RAW embedded preview sRGB"));
    }
    void aRawPreviewScales() {
        QTemporaryDir dir;const auto raw=dir.filePath("photo.dng");
        QVERIFY(write(raw,rawFileWith(photo({4000,3000}))));
        const auto whole=decodeWith({"--tier","preview",raw});
        const auto scaled=decodeWith({"--tier","preview","--edge","1024",raw});
        QCOMPARE(scaled.last.value("tier").toString(),QString("preview"));QCOMPARE(scaled.last.value("final").toBool(true),false);
        QCOMPARE(scaled.pixels.size(),QSize(1024,768));QCOMPARE(scaled.last.value("sourceWidth").toInt(),4000);
        QCOMPARE(whole.pixels.size(),QSize(4000,3000));QCOMPARE(whole.last.value("final").toBool(),true);
        const double mean=meanDifference(scaled.pixels,whole.pixels.scaled(1024,768,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888));
        QVERIFY2(mean<=2.0,qPrintable(QString::number(mean)));
        // Raised, it is the whole preview, and never anything called full.
        QCOMPARE(decodeWith({"--tier","preview","--edge","1024",raw},"preview").pixels,whole.pixels);
        QCOMPARE(decodeWith({"--tier","preview","--edge","1024",raw},"full").last.value("error").toString(),QString("Invalid tier in the admission request."));
    }

    void theAdmissionMayOnlyRaiseAFit() {
        QTemporaryDir dir;const auto path=dir.filePath("photo.jpg");
        QVERIFY(photo({2048,1536}).save(path,"JPEG"));
        const auto raised=decodeWith({"--tier","fit","--edge","512",path},"full");
        QCOMPARE(raised.last.value("phase").toString(),QString("decoded"));
        QCOMPARE(raised.last.value("tier").toString(),QString("full"));QCOMPARE(raised.last.value("final").toBool(),true);
        QCOMPARE(raised.pixels,decodeWith({path}).pixels);
        for(const char* tier:{"fit","preview","tile","FULL","huge"})
            QCOMPARE(decodeWith({"--tier","fit","--edge","512",path},tier).last.value("error").toString(),QString("Invalid tier in the admission request."));
        for(const char* tier:{"full","fit"})
            QCOMPARE(decodeWith({path},tier).last.value("error").toString(),QString("Invalid tier in the admission request."));
    }

    // ---- the client ----

    // The decoder dies while its large picture is copied on another thread: the picture comes first, then the exit.
    void aDecoderThatDiesDuringTheCopyDeliversFirst() {
        for(int round=0;round<5;++round) {
            QTemporaryDir control;const auto script=control.filePath("worker.json");
            QVERIFY(write(script,QJsonDocument(QJsonObject{{"width",8000},{"height",6000},{"color","red"}}).toJson(QJsonDocument::Compact)));
            QObject owner;DecodeClient client(&owner,[]{return quint64(1);});
            DecodeClient::Request request{control.filePath("a.jpg"),1,JobPriority::Foreground};request.program=fixtureProgram();request.leadingArguments={"--fixture-config",script};
            QStringList order;int messages=0;QColor shown;
            DecodeClient::Handlers handlers;
            handlers.outputReady=[&]{if(++messages==2)if(const auto process=client.runningProcess())process->kill();}; // it says that it is done
            handlers.decoded=[&](DecodeClient::Result result){order<<"decoded";shown=result.pixels.pixelColor(7999,5999);client.acknowledge();};
            handlers.failed=[&](DecodeFailure,const QString&){order<<"failed";};
            handlers.processError=[&](QProcess::ProcessError){order<<"error";};
            handlers.exited=[&](int,QProcess::ExitStatus){order<<"exited";};
            client.start(request,std::move(handlers));
            QTRY_VERIFY_WITH_TIMEOUT(order.contains("exited"),kDeadline);
            QVERIFY2(order.contains("decoded")&&order.indexOf("decoded")<order.indexOf("exited")&&order.last()=="exited",qPrintable(order.join(' ')));
            QCOMPARE(shown,QColor(Qt::red));QVERIFY(!client.active());
            QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(),0,kDeadline);
        }
    }

    // Large pixels are copied on another thread. A session that is replaced meanwhile must not deliver them.
    void aReplacedSessionNeverDeliversItsCopy() {
        QTemporaryDir control;const auto script=control.filePath("worker.json");
        QVERIFY(write(script,QJsonDocument(Bench::large({{"color","red"},{"files",QJsonObject{{"b.jpg",QJsonObject{{"color","blue"},{"width",64},{"height",48}}}}}})).toJson(QJsonDocument::Compact)));
        QObject owner;
        DecodeClient client(&owner,[]{return quint64(1);});
        const auto request=[&](const char* name){DecodeClient::Request value{control.filePath(name),1,JobPriority::Foreground};value.program=fixtureProgram();value.leadingArguments={"--fixture-config",script};return value;};
        int first=0,messages=0;QColor shown;bool gone=false;
        DecodeClient::Handlers next;
        next.decoded=[&](DecodeClient::Result result){shown=result.pixels.pixelColor(0,0);client.acknowledge();};
        next.exited=[&](int,QProcess::ExitStatus){gone=true;};
        DecodeClient::Handlers handlers;
        handlers.decoded=[&](DecodeClient::Result){++first;};
        handlers.exited=[&](int,QProcess::ExitStatus){++first;};
        handlers.outputReady=[&]{if(++messages==2)QTimer::singleShot(0,&owner,[&]{client.start(request("b.jpg"),next);});}; // while it copies
        client.start(request("a.jpg"),std::move(handlers));
        QTRY_VERIFY_WITH_TIMEOUT(gone,kDeadline);
        QCOMPARE(shown,QColor(Qt::blue));QCOMPARE(first,0);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(),0,kDeadline);
    }
    void theClientNeverGivesAWorkerASecondPhoto() {
        QTemporaryDir dir;QStringList paths;
        for(int i=0;i<4;++i){paths<<dir.filePath(QString("%1.png").arg(i));QImage image(300+i,200,QImage::Format_RGB32);image.fill(QColor(50*i,100,200));QVERIFY(image.save(paths.last()));}
        QSet<qint64> processes;
        {
            QObject owner;
            DecodeClient client(&owner,[]{return quint64(1);});
            for(int i=0;i<paths.size();++i) {
                std::optional<DecodeClient::Result> result;bool gone=false;
                DecodeClient::Handlers handlers;
                handlers.started=[&](QProcess* process){processes.insert(process->processId());};
                handlers.fits=[](const DecodeClient::Need&,quint64){return true;};
                handlers.decoded=[&](DecodeClient::Result value){result=std::move(value);client.acknowledge();};
                handlers.exited=[&](int,QProcess::ExitStatus){gone=true;};
                client.start({paths[i],1,JobPriority::Foreground},std::move(handlers));
                QTRY_VERIFY_WITH_TIMEOUT(result&&gone,kDeadline);
                QCOMPARE(result->pixels.width(),300+i);QCOMPARE(result->pixels.pixelColor(9,9),QColor(50*i,100,200));
                QCOMPARE(processes.size(),i+1);
            }
        }
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(),0,kDeadline);
    }

    void theClientChecksWhatTheWorkerSays_data() {
        QTest::addColumn<QJsonObject>("config");QTest::addColumn<bool>("raise");QTest::addColumn<int>("failure"); // -1: none
        const auto large=[](QJsonObject more){return Bench::large(more);};
        const int tier=int(DecodeFailure::InvalidTier);
        QTest::newRow("a Fit")<<large({})<<false<<-1;
        QTest::newRow("raised to Full")<<large({})<<true<<-1;
        QTest::newRow("another tier")<<large({{"echoTier","full"}})<<false<<tier;
        QTest::newRow("raised, but still Fit")<<large({{"tiers",QJsonObject{{"full",QJsonObject{{"echoTier","fit"}}}}}})<<true<<tier;
        QTest::newRow("larger than the bucket")<<large({{"resultWidth",2048},{"resultHeight",1536}})<<false<<tier;
        QTest::newRow("another photo after the probe")<<large({{"decodedSourceWidth",5000}})<<false<<tier;
        QTest::newRow("another \"final\" than its tier")<<large({{"decodedFinal",true}})<<false<<tier;
        QTest::newRow("a Fit on its side")<<large({{"decodedSwapped",true}})<<false<<int(DecodeFailure::InvalidGeometry);
        QTest::newRow("a Full on its side")<<large({{"decodedSwapped",true}})<<true<<int(DecodeFailure::InvalidGeometry);
        QTest::newRow("a photo out of bounds")<<large({{"width",40000}})<<false<<tier;
        QTest::newRow("a codec that keeps the file")<<large({{"held",100000000}})<<false<<-1;
        QTest::newRow("the same, raised")<<large({{"held",100000000}})<<true<<-1;
        QTest::newRow("a codec that keeps more than all reads share")<<large({{"held",300000000}})<<false<<-1;
        QTest::newRow("more than that, raised")<<large({{"held",300000000}})<<true<<-1;
        QTest::newRow("a codec that keeps too much")<<large({{"held",glancelot::detail::kMaxHeldBytes+1}})<<false<<int(DecodeFailure::InvalidAllocation);
        QTest::newRow("a codec that keeps less than nothing")<<large({{"held",-1}})<<false<<int(DecodeFailure::InvalidAllocation);
        QTest::newRow("raised over the limit")<<large({{"width",16384},{"height",16384}})<<true<<int(DecodeFailure::InvalidAllocation);
    }
    void theClientChecksWhatTheWorkerSays() {
        QFETCH(QJsonObject,config);QFETCH(bool,raise);QFETCH(int,failure);
        const auto session=run(config,DecodeTier::Fit,1024,raise);
        QCOMPARE(session.failure?int(*session.failure):-1,failure);
        if(QList<QByteArray>{"another tier","larger than the bucket"}.contains(QTest::currentDataTag()))QVERIFY(session.asked.isEmpty()); // before any memory is asked for
        if(failure>=0)return;
        QCOMPARE(session.result->tier,raise?DecodeTier::Full:DecodeTier::Fit);
        QCOMPARE(session.result->sourceSize,QSize(4096,3072));
        QCOMPARE(session.result->pixels.size(),raise?QSize(4096,3072):QSize(1024,768));
        // Memory is asked for once, for what will really be decoded.
        QCOMPARE(session.asked,QList<qint64>{raise?qint64(4096)*3072*4:qint64(1024)*768*4});
        const qint64 held=config.value("held").toInteger();
        QCOMPARE(session.held,QList<qint64>{held});QCOMPARE(session.result->held,held);
        QCOMPARE(session.leased,std::min(session.asked.first()+held,qint64(240*kMiB))); // 16 of the 256 MiB stay for small jobs
        QCOMPARE(session.admitted,session.leased);
    }

    // 16 of the 256 MiB stay for small jobs, whatever the size of the photo.
    void theLargestPhotoLeavesRoomForSmallJobs() {
        const auto session=run(Bench::large({{"width",8192},{"height",8192}}),DecodeTier::Fit,1024,true);
        QVERIFY(!session.failure);
        QCOMPARE(session.asked,QList<qint64>{256*kMiB});
        QCOMPARE(session.leased,qint64(240*kMiB));QCOMPARE(session.admitted,session.leased);
    }
    // The codec keeps more of each of them than all reads share. Together they would need twice that.
    void twoPhotosThatKeepALotAreNotDecodedTogether() {
        QTemporaryDir control;const auto script=control.filePath("worker.json");
        QVERIFY(write(script,QJsonDocument(QJsonObject{{"width",1024},{"height",768},{"held",300000000},{"holdMarker",control.filePath("never")}}).toJson(QJsonDocument::Compact)));
        auto& scheduler=IoScheduler::instance();
        const auto little=glancelot::allocateIoJobId();QVERIFY(scheduler.tryAdmit(little,JobPriority::Thumbnail,256*256*4,script));
        const auto restore=qScopeGuard([&]{scheduler.release(little);});
        QObject owner;
        struct One { std::unique_ptr<DecodeClient> client; std::optional<DecodeFailure> failure; } first,second;
        const auto start=[&](One& one) {
            one.client=std::make_unique<DecodeClient>(&owner,[]{return quint64(1);});
            DecodeClient::Request request{control.filePath("photo.jpg"),1,JobPriority::Foreground};
            request.program=fixtureProgram();request.leadingArguments={"--fixture-config",script};
            DecodeClient::Handlers handlers;
            handlers.fits=[](const DecodeClient::Need&,quint64){return true;};
            handlers.failed=[&one](DecodeFailure failure,const QString&){one.failure=failure;one.client->cancel();};
            handlers.decoded=[](DecodeClient::Result){};
            one.client->start(request,std::move(handlers));
        };
        start(first);
        QTRY_VERIFY_WITH_TIMEOUT(first.failure||first.client->admitted()>0,kDeadline);
        QVERIFY(!first.failure); // it has room beside the small job
        start(second);
        QTRY_VERIFY_WITH_TIMEOUT(second.failure||second.client->admitted()>0,kDeadline);
        QCOMPARE(second.failure?int(*second.failure):-1,int(DecodeFailure::Admission));
        first.client->cancel();
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),1,kDeadline);
    }

    void theLadderPaysOnlyForLargePhotosThatScale() {
        QVERIFY(DecodeLadder::pays({{3750,2500},{6000,4000},true}));
        QVERIFY(!DecodeLadder::pays({{3750,2500},{6000,4000},false}));  // PNG: the whole photo is decoded either way
        QVERIFY(!DecodeLadder::pays({{3500,2625},{4000,3000},true}));
        QVERIFY(!DecodeLadder::pays({{800,600},{800,600},true}));
        QCOMPARE(DecodeLadder::bucketFor(100),512);QCOMPARE(DecodeLadder::bucketFor(1024),1024);
        QCOMPARE(DecodeLadder::bucketFor(1025),2048);QCOMPARE(DecodeLadder::bucketFor(3840),4096);QCOMPARE(DecodeLadder::bucketFor(20000),8192);
    }

    // ---- the viewer ----

    void ladderOffIsOneFullDecode() {
        QVERIFY(DecodeLadder{}.enabled&&DecodeLadder{}.beside&&DecodeLadder{}.settleMs>0);
        Bench bench(false);QVERIFY(bench.start(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,QStringList{"full"});QCOMPARE(bench.workers.size(),1);QVERIFY(bench.viewer->imageFinal());
        QCOMPARE(bench.viewer->image().size(),QSize(4096,3072));QCOMPARE(bench.viewer->imageWidth(),4096);
    }

    void aResultThatComesTwiceIsDropped() {
        Bench bench(false);QVERIFY(bench.start(Bench::large({{"color","red"},{"repeatColor","blue"}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline); // it ends after the second was answered
        QCOMPARE(bench.applied,QStringList{"full"});QCOMPARE(centre(*bench.viewer),QColor(Qt::red));QCOMPARE(bench.workers.size(),1);
    }

    void aRawFileIsAFinalPreview() {
        Bench bench;QVERIFY(bench.start({}));
        QVERIFY(write(bench.path("raw.dng"),"generated"));
        bench.viewer->open(bench.path("raw.dng"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,QStringList{"preview"});QCOMPARE(bench.workers.size(),1);QVERIFY(bench.viewer->imageFinal());
    }
    void aLargeRawPreviewComesInTwoSteps() {
        Bench bench;QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"fit",QJsonObject{{"color","red"}}},{"preview",QJsonObject{{"color","blue"}}}}}})));
        QVERIFY(write(bench.path("raw.dng"),"generated"));
        bench.viewer->open(bench.path("raw.dng"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"preview","preview"}));QCOMPARE(bench.finals,(QList<bool>{false,true}));
        QCOMPARE(bench.viewer->image().size(),QSize(4096,3072));QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));
        QCOMPARE(bench.viewer->decodedCacheCount(),1);
        // Coming back shows the whole preview at once.
        bench.applied.clear();
        bench.viewer->open(bench.path("a.jpg"));QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        bench.applied.clear();bench.finals.clear();
        bench.viewer->open(bench.path("raw.dng"));QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("preview"));QVERIFY(bench.viewer->imageFinal());
    }

    void fitFirstThenFull() {
        Bench bench;
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"fit",QJsonObject{{"color","red"}}},{"full",QJsonObject{{"color","blue"},{"holdMarker",bench.control.filePath("go")}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QVERIFY(!bench.viewer->imageReady());QCOMPARE(bench.viewer->imageTier(),QString());
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady(),kDeadline);
        // The first tier is a photo to look at and to work with, though not the last.
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));QVERIFY(!bench.viewer->imageFinal());QVERIFY(!bench.viewer->loading());
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->navigating(),kDeadline); // without waiting for the full tier, which is held
        QCOMPARE(bench.viewer->image().size(),QSize(1024,768));QCOMPARE(centre(*bench.viewer),QColor(Qt::red));
        QCOMPARE(QSize(bench.viewer->imageWidth(),bench.viewer->imageHeight()),QSize(4096,3072)); // the photo's size, not the buffer's
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),2,kDeadline);
        QVERIFY(!bench.viewer->imageFinal());
        const auto fit=bench.viewer->photo();
        QVERIFY(write(bench.control.filePath("go"),"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal(),kDeadline);
        QVERIFY(bench.viewer->photo().refines(fit));                       // so a canvas at rest keeps the pixels it has
        QCOMPARE(bench.viewer->imageTier(),QString("full"));QCOMPARE(bench.viewer->image().size(),QSize(4096,3072));
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));QCOMPARE(bench.viewer->imageWidth(),4096);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.finals,(QList<bool>{false,true}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.idle(),kDeadline);
        QCOMPARE(bench.overlaps,0);QCOMPARE(bench.workers.size(),2);
        QCOMPARE(bench.viewer->decodedCacheCount(),1); // the full tier took the place of the Fit
    }

    // ---- the whole photo beside its Fit ----

    void fullRunsBesideTheFit_data() {
        QTest::addColumn<QString>("held");QTest::newRow("Fit is ready first")<<"full";QTest::newRow("Full is ready first")<<"fit";
    }
    void fullRunsBesideTheFit() {
        QFETCH(QString,held);
        Bench bench;DecodeLadder::instance().beside=true;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"fit",QJsonObject{{"color","red"}}},{"full",QJsonObject{{"color","blue"}}},{held,QJsonObject{{"color",held=="fit"?"red":"blue"},{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),2,kDeadline);
        QCOMPARE(bench.overlaps,1);                                          // the second started while the first was still there
        if(held=="fit") {
            QTRY_VERIFY_WITH_TIMEOUT(!bench.workers.last()||bench.workers.last()->state()==QProcess::NotRunning,kDeadline);
            QVERIFY(bench.applied.isEmpty());                                // it waits for its turn
        }
        else QTRY_COMPARE_WITH_TIMEOUT(bench.applied,QStringList{"fit"},kDeadline);
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.workers.size(),2);
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));QCOMPARE(bench.viewer->decodedCacheCount(),1);
    }
    void besideAFailedTier_data() {
        QTest::addColumn<QString>("broken");QTest::addColumn<QStringList>("applied");QTest::addColumn<int>("workers");
        QTest::newRow("Fit fails: Full is already on its way")<<"fit"<<QStringList{"full"}<<2;
        QTest::newRow("Full fails: tried once more on its own")<<"full"<<QStringList{"fit","fit"}<<3;
    }
    void besideAFailedTier() {
        QFETCH(QString,broken);QFETCH(QStringList,applied);QFETCH(int,workers);
        Bench bench;DecodeLadder::instance().beside=true;
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{broken,QJsonObject{{"dieAt","attached"}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,applied);QCOMPARE(bench.workers.size(),workers);
    }
    void besideOnlyWithMemoryForBoth() {
        const quint64 whole=quint64(4096)*3072*4,fit=quint64(1024)*768*4;
        Bench bench;DecodeLadder::instance().beside=true;DecodeLadder::instance().memoryLimit=(whole+fit)*4-1;
        const auto go=bench.control.filePath("go"),admitted=bench.control.filePath("admitted");
        QVERIFY(QDir().mkpath(admitted));                                   // a file for every decode that got its memory
        QVERIFY(bench.start(Bench::large({{"markerDir",admitted},{"tiers",QJsonObject{{"fit",QJsonObject{{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==2&&(!bench.workers[1]||bench.workers[1]->state()==QProcess::NotRunning),kDeadline);
        QCOMPARE(QDir(admitted).entryList(QDir::Files).size(),1);           // asked beside the held Fit, and was refused
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));                 // the full detail came after the Fit instead
    }
    // PR 55 lets the photo on screen use memory that Windows would have to free. The decode beside its Fit must not.
    void besideOnlyInSpareMemory_data() {
        QTest::addColumn<bool>("busy");QTest::newRow("ample memory")<<false;QTest::newRow("little free memory")<<true;
    }
    void besideOnlyInSpareMemory() {
        QFETCH(bool,busy);
        Bench bench;DecodeLadder::instance().beside=true;const MemoryScope memory(busy?kBusyPc:kAmplePc);
        const auto go=bench.control.filePath("go"),admitted=bench.control.filePath("admitted");
        QVERIFY(QDir().mkpath(admitted));                                   // a file for every decode that got its memory
        QVERIFY(bench.start(Bench::large({{"markerDir",admitted},{"tiers",QJsonObject{{"fit",QJsonObject{{"holdMarker",go}}}}}})));
        const auto decodes=[&]{return QDir(admitted).entryList(QDir::Files).size();};
        bench.viewer->open(bench.path("a.jpg"));
        if(busy)QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==2&&(!bench.workers[1]||bench.workers[1]->state()==QProcess::NotRunning),kDeadline);
        else QTRY_COMPARE_WITH_TIMEOUT(decodes(),2,kDeadline);
        QCOMPARE(decodes(),busy?1:2);
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);             // on a busy PC too, by the larger allowance
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(decodes(),2);
        QVERIFY2(!bench.viewer->status().contains("memory"),qPrintable(bench.viewer->status()));
    }

    // The first step shows, full detail is refused, and it comes with the allowance of an opened photo once that is enough.
    void aBusyPcShowsTheFirstStepAndThenFullDetail_data() {
        QTest::addColumn<bool>("beside");QTest::newRow("in turn")<<false;QTest::newRow("side by side")<<true;
    }
    void aBusyPcShowsTheFirstStepAndThenFullDetail() {
        QFETCH(bool,beside);
        Bench bench;DecodeLadder::instance().beside=beside;DecodeLadder::instance().memoryRetryMs=50;const MemoryScope memory(kFullPc);
        QStringList told;
        QVERIFY(bench.start(Bench::large()));
        QObject::connect(bench.viewer.get(),&ViewerController::viewCommand,bench.viewer.get(),[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));QCOMPARE(bench.viewer->image().size(),QSize(1024,768));
        QCOMPARE(bench.viewer->status(),QString("Scaled preview: there isn't enough free memory for full detail."));
        ImageCanvas canvas;canvas.setSize({800,600});canvas.setPhoto(bench.viewer->photo());canvas.zoomTo(1);
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->status(),kNoRoomForFull,kDeadline);
        DecodeClient::testMemory=kBusyPc;                                    // still too little for the strict number
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
        QVERIFY2(!bench.viewer->status().contains("memory"),qPrintable(bench.viewer->status()));
        QCOMPARE(told,QStringList());                                       // a scaled photo is never a failed open
    }

    // Its file changes while the photo on screen is scaled for lack of memory.
    void aScaledPhotoWhoseFileChanges_data() {
        QTest::addColumn<bool>("readable");QTest::newRow("a new version")<<true;QTest::newRow("a version that can't be read")<<false;
    }
    void aScaledPhotoWhoseFileChanges() {
        QFETCH(bool,readable);
        Bench bench;DecodeLadder::instance().memoryRetryMs=50;const MemoryScope memory(kFullPc);
        bool looked=false;bench.hooks.pending=[&](const fs_watch::Observation&){looked=true;};
        QVERIFY(bench.start(Bench::large({{"color","red"}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&looked,kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        QVERIFY(bench.script(readable?Bench::large({{"color","blue"},{"sourceToken",token('b')}}):Bench::large({{"dieAt","attached"}})));
        QVERIFY(write(bench.path("a.jpg"),"another version"));
        if(readable)QTRY_VERIFY_WITH_TIMEOUT(centre(*bench.viewer)==QColor(Qt::blue)&&bench.done("a.jpg"),kDeadline);
        else {
            QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->status().startsWith("This photo changed on disk"),qPrintable(bench.viewer->status()),kDeadline);
            QCOMPARE(centre(*bench.viewer),QColor(Qt::red));QVERIFY(!bench.viewer->imageReady()); // the old picture stays
        }
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        DecodeClient::testMemory=kAmplePc;
        if(!readable) { // full detail of the old version can't come any more; the next version starts over
            QVERIFY(bench.script(Bench::large({{"color","blue"},{"sourceToken",token('c')}})));
            QVERIFY(write(bench.path("a.jpg"),"a third version, which can be read"));
        }
        QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->imageTier()=="full"&&bench.done("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));QCOMPARE(bench.viewer->image().size(),QSize(4096,3072));
        QVERIFY2(!bench.viewer->status().contains("memory")&&!bench.viewer->status().contains("changed on disk"),qPrintable(bench.viewer->status()));
    }

    // Not even the first step has room: the error shows, and the photo then opens by itself, in both steps.
    void aPhotoWithoutRoomForItsFirstStepOpensLater() {
        Bench bench;const MemoryScope memory({16*kGiB,8*kMiB,8*kMiB});
        QWindow window;window.resize(200,100);window.show();                 // off screen; nothing is read for a window that nobody sees
        QVERIFY(bench.start(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->loading()&&bench.idle(),kDeadline);
        QVERIFY(!bench.viewer->imageReady());QVERIFY(bench.viewer->image().isNull());QCOMPARE(bench.applied,QStringList());
        QVERIFY2(bench.viewer->status().contains("it will open by itself"),qPrintable(bench.viewer->status()));
        DecodeClient::testMemory=kBusyPc;
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));
        QVERIFY2(!bench.viewer->status().contains("memory"),qPrintable(bench.viewer->status()));
    }

    void besideAStepAwayLeavesNothing() {
        Bench bench;DecodeLadder::instance().beside=true;
        const auto held=QJsonObject{{"holdMarker",bench.control.filePath("never")}};
        QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",held}}},{"color","blue"}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==2&&bench.viewer->fileCount()==3,kDeadline);
        const auto left=bench.workers;
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="b.jpg"&&bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QVERIFY(left[0].isNull()&&left[1].isNull());
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(IoScheduler::instance().admittedBytes(),0);
    }

    // The whole photo is ready and waits for its first step when the user goes on: it must never show under the next name, nor
    // keep the next photo from being decoded side by side.
    void besideAStepAwayForgetsAFinishedFull_data() {
        QTest::addColumn<bool>("slow");QTest::newRow("the next photo comes at once")<<false;QTest::newRow("its first step takes long")<<true;
    }
    void besideAStepAwayForgetsAFinishedFull() {
        QFETCH(bool,slow);
        Bench bench;DecodeLadder::instance().beside=true;const auto never=bench.control.filePath("never"),go=bench.control.filePath("go");
        if(!slow)QVERIFY(write(go,"1"));
        const auto held=[](const QString& marker){return QJsonObject{{"fit",QJsonObject{{"holdMarker",marker}}}};};
        QVERIFY(bench.start(Bench::large({{"color","blue"},{"files",QJsonObject{{"a.jpg",QJsonObject{{"color","red"},{"tiers",held(never)}}},{"b.jpg",QJsonObject{{"tiers",held(go)}}}}}})));
        bool wrong=false;
        connect(bench.viewer.get(),&ViewerController::imageChanged,bench.viewer.get(),[&]{if(bench.viewer->fileName()=="b.jpg"&&bench.viewer->imageReady()&&centre(*bench.viewer)!=QColor(Qt::blue))wrong=true;});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==2&&bench.viewer->fileCount()==3&&(!bench.workers[1]||bench.workers[1]->state()==QProcess::NotRunning),kDeadline);
        QVERIFY(bench.applied.isEmpty());
        bench.viewer->next();
        if(slow)QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),4,kDeadline); // the Full of b.jpg beside its Fit, which is held
        if(slow)QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        QVERIFY2(!wrong&&centre(*bench.viewer)==QColor(Qt::blue),"another file's pixels under this name");
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.workers.size(),4);
    }

    // Two readers slow a hard disk down. By default the disk is found out from the path.
    void aHardDiskHasOneReader_data() {
        QTest::addColumn<bool>("automatic");QTest::newRow("setting: hard disk")<<false;QTest::newRow("setting: automatic, detected")<<true;
    }
    void aHardDiskHasOneReader() {
        QFETCH(bool,automatic);
        auto& scheduler=IoScheduler::instance();const auto before=scheduler.profile();
        const auto restore=qScopeGuard([&]{scheduler.clearPathOverrides();scheduler.setProfile(before);});
        Bench bench;DecodeLadder::instance().beside=true;
        QVERIFY(bench.start(Bench::large({{"decodeDelayMs",300}})));
        scheduler.setProfile(automatic?glancelot::StorageProfile::Auto:glancelot::StorageProfile::Rotational);
        if(automatic)scheduler.setPathOverride(bench.media.path(),glancelot::StorageDeviceType::Rotational);
        QCOMPARE(int(scheduler.effectiveStorageType(bench.path("a.jpg"))),int(glancelot::StorageDeviceType::Rotational));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.overlaps,0);
    }

    // Nothing proves that both steps show the same contents, so a canvas must not go on drawing the first one.
    void anUnprovenFullIsAnotherPicture() {
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"sourceToken",""},{"tiers",QJsonObject{{"fit",QJsonObject{{"color","red"}}},{"full",QJsonObject{{"color","blue"},{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg"),kDeadline);
        const auto fit=bench.viewer->photo();QVERIFY(fit.isScaled());QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QVERIFY(!bench.viewer->photo().refines(fit));QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));
    }

    void theProbeSaysTheFormatAndTheOrientation() {
        using Handler=QImageIOHandler;
        static constexpr Handler::Transformation turns[]{Handler::TransformationNone,Handler::TransformationMirror,Handler::TransformationRotate180,Handler::TransformationFlip,
            Handler::TransformationFlipAndRotate90,Handler::TransformationRotate90,Handler::TransformationMirrorAndRotate90,Handler::TransformationRotate270};
        QTemporaryDir dir;const auto path=dir.filePath("photo.jpg");const QSize stored(1600,1200);
        for(int orientation=1;orientation<=9;++orientation) { // the last one is a PNG
            const bool png=orientation==9;const int wanted=png?6:orientation;
            QVERIFY(png?saveTurnedPng(path,photo(stored)):saveTurned(path,photo(stored),turns[orientation-1]));
            for(const auto& arguments:{QStringList{path},QStringList{"--tier","fit","--edge","1024",path}}) {
                const auto reply=decodeWith(arguments);
                for(const auto& message:{reply.probe,reply.last}) {
                    const auto facts=glancelot::detail::PictureFacts::from(message);
                    QCOMPARE(facts.format,QString(png?"PNG":"JPEG"));QCOMPARE(facts.orientation,wanted);
                    QCOMPARE(facts.size,wanted>4?stored.transposed():stored);
                }
            }
        }
    }
    // The information panel shows what the decoder said, also for a photo from the cache. No process is started for it.
    void theInformationPanelNeedsNoDecoder() {
        Bench bench;
        QVERIFY(bench.start({{"width",640},{"height",480},{"files",QJsonObject{{"a.jpg",QJsonObject{{"format","JPEG"},{"orientation",6}}},{"b.jpg",QJsonObject{{"format","PNG"}}}}}}));
        for(int visit=0;visit<Bench::kVisits;++visit) {
            const bool first=visit%2==0;
            bench.startVisit(visit);
            const auto& record=bench.viewer->metadataModel()->record();
            QTRY_VERIFY_WITH_TIMEOUT(bench.arrived(visit)&&record.valid&&record.fileName==Bench::visited(visit),kDeadline);
            QCOMPARE(bench.wrongSource(visit),QString());
            QCOMPARE(record.fileFormat,QString(first?"JPEG":"PNG"));QCOMPARE(record.orientationCode,first?6:1);
            QCOMPARE(QSize(record.displayWidth,record.displayHeight),QSize(640,480));
            QCOMPARE(QSize(record.storedWidth,record.storedHeight),first?QSize(480,640):QSize(640,480));
        }
    }

    // 80 megapixels: the scaled one is all there is, and the status says so. No decoder is started for the whole.
    void aPhotoTooLargeForFullDetailStaysScaled_data() {
        QTest::addColumn<bool>("beside");QTest::newRow("one after the other")<<false;QTest::newRow("side by side")<<true;
    }
    void aPhotoTooLargeForFullDetailStaysScaled() {
        QFETCH(bool,beside);
        const QString reason="the photo is too large to be shown in full detail.";
        Bench bench;DecodeLadder::instance().beside=beside;
        QVERIFY(bench.start({{"scales",true},{"files",QJsonObject{{"a.jpg",QJsonObject{{"width",10000},{"height",8000}}}}}}));
        for(int visit=0;visit<Bench::kVisits;++visit) {
            bench.startVisit(visit);
            QTRY_VERIFY_WITH_TIMEOUT(bench.arrived(visit),kDeadline);
            QCOMPARE(bench.wrongSource(visit),QString());
            QCOMPARE(bench.viewer->imageTier(),QString(visit%2?"full":"fit"));
            if(visit%2)continue; // b.jpg is a small one
            QCOMPARE(QSize(bench.viewer->imageWidth(),bench.viewer->imageHeight()),QSize(10000,8000));
            QCOMPARE(bench.viewer->image().size(),QSize(1024,819));
            QCOMPARE(bench.viewer->status(),"Scaled preview: "+reason);
            QVERIFY(!bench.viewer->copyImageBitmap());
            QCOMPARE(bench.viewer->status(),"Nothing was copied: "+reason);
        }
        for(const auto& arguments:bench.arguments)if(arguments.last().endsWith("a.jpg"))QVERIFY2(arguments.contains("fit"),qPrintable(arguments.join(' ')));
    }
    // Its decoder dies: the reason is that one, and not the size.
    void aPhotoTooLargeForFullDetailThatFails() {
        Bench bench;
        QVERIFY(bench.start({{"scales",true},{"width",10000},{"height",8000},{"dieAt","attached"}}));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->loading()&&!bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QVERIFY2(bench.viewer->status().contains("the decoder stopped"),qPrintable(bench.viewer->status()));
        QCOMPARE(bench.arguments.size(),1);
    }

    void onlySeveralPicturesOpenAnAnimation_data() {
        QTest::addColumn<int>("pictures");QTest::newRow("one")<<1;QTest::newRow("two or more")<<2;
    }
    void onlySeveralPicturesOpenAnAnimation() {
        QFETCH(int,pictures);
        const auto opened=[]{return int(glancelot::detail::AnimationTestHooks::opened);};
        Bench bench;
        QVERIFY(bench.start({{"pictures",pictures},{"width",64},{"height",48}}));
        int before=opened();
        for(int visit=0;visit<Bench::kVisits;++visit) {
            bench.startVisit(visit);
            QTRY_VERIFY_WITH_TIMEOUT(bench.arrived(visit),kDeadline);
            QCOMPARE(bench.wrongSource(visit),QString());
            before+=pictures>1;
            QCOMPARE(opened(),before);
        }
    }

    // The pictures of the animation can't be had. The photo stays, and the status of this photo alone says why, also when it
    // comes from the cache.
    void picturesThatCantBeReadAreSaid_data() {
        QTest::addColumn<bool>("noRoom");QTest::addColumn<QString>("said");
        QTest::newRow("no decoder")<<false<<QString("The other pictures in this file can't be shown, because the decoder stopped.");
        QTest::newRow("no memory")<<true<<QString("There isn't enough free memory for the other pictures in this file.");
    }
    void picturesThatCantBeReadAreSaid() {
        QFETCH(bool,noRoom);QFETCH(QString,said);
        using Hooks=glancelot::detail::AnimationTestHooks;
        const auto restore=qScopeGuard([]{Hooks::program.clear();Hooks::noRoom=false;});
        Bench bench;
        QVERIFY(bench.start({{"width",64},{"height",48},{"files",QJsonObject{{"a.jpg",QJsonObject{{"pictures",2}}}}}}));
        QVERIFY(write(bench.path("a.jpg"),QByteArray("GIF89a\1\0\1\0\x80\0\0\0\0\0\xFF\xFF\xFF",19)+QByteArray(",\0\0\0\0\1\0\1\0\0\2\2\x44\1\0",15).repeated(2)+';'));
        Hooks::noRoom=noRoom;
        Hooks::program=noRoom?QStringLiteral(GLANCELOT_DECODER_PATH):bench.control.filePath("missing");
        for(int visit=0;visit<Bench::kVisits;++visit) {
            bench.startVisit(visit);
            QTRY_VERIFY_WITH_TIMEOUT(bench.arrived(visit),kDeadline);
            QCOMPARE(bench.wrongSource(visit),QString());
            if(visit%2==0)QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->status().startsWith(said),qPrintable(bench.viewer->status()),kDeadline);
            else QVERIFY2(!bench.viewer->status().contains("other pictures"),qPrintable(bench.viewer->status()));
            QVERIFY(!bench.viewer->image().isNull());
        }
    }

    void aPhotoTooSmallToPayIsDecodedOnce() {
        Bench bench;QVERIFY(bench.start({{"width",1200},{"height",900},{"scales",true}}));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,QStringList{"full"});QCOMPARE(bench.workers.size(),1);QCOMPARE(bench.viewer->image().size(),QSize(1200,900));
    }

    void aStepWaitsForTheDecoderBeforeIt_data() {
        QTest::addColumn<int>("width");QTest::addColumn<int>("height");QTest::addColumn<bool>("first");QTest::addColumn<bool>("hangs");
        QTest::newRow("the first step")<<8192<<8192<<true<<false;
        QTest::newRow("the first step, and it hangs")<<8192<<8192<<true<<true;
        QTest::newRow("full detail")<<8000<<6000<<false<<false;
        QTest::newRow("full detail, and it hangs")<<8000<<6000<<false<<true;
    }
    // The user steps away while a.jpg gets its full detail. The process that was stopped seems alive until the test says so, so
    // its memory isn't back yet. Beside 8192x8192 there is no room for the first step of b.jpg, which is large here. Beside 8000x6000
    // there is room for its small first step only.
    void aStepWaitsForTheDecoderBeforeIt() {
        QFETCH(int,width);QFETCH(int,height);QFETCH(bool,first);QFETCH(bool,hangs);
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        if(first)DecodeLadder::instance().viewEdge=4096;
        const QJsonObject held{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("go")}}}}}};
        QVERIFY(bench.start(Bench::large({{"width",width},{"height",height},{"color","blue"},{"files",QJsonObject{{"a.jpg",held}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.shows("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),2,kDeadline);
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->fileCount(),3,kDeadline);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().admittedBytes(),std::min(qint64(width)*height*4,qint64(240*kMiB)),kDeadline); // its full detail
        const QPointer<QProcess> before=bench.workers.last();before->blockSignals(true);
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        QSignalSpy refused(&IoScheduler::instance(),&IoScheduler::admissionThrottled);
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(refused.count()>0,kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(!bench.decodeRunning(),kDeadline);
        QVERIFY(before);
        const auto started=bench.workers.size();
        QCOMPARE(bench.viewer->fileName(),QString("b.jpg"));QCOMPARE(told,QStringList());
        QCOMPARE(bench.viewer->imageReady(),!first);QCOMPARE(bench.viewer->loading(),first);
        const auto status=bench.viewer->status();
        if(hangs) {
            if(first)QTRY_COMPARE_WITH_TIMEOUT(told,QStringList{"open-failed"},kDeadline); // told after a while
            else {
                QTest::qWait(6000); // sleep-ok: longer than the wait of the first step, and nothing may be said
                QCOMPARE(told,QStringList());QCOMPARE(bench.viewer->status(),status);
                QVERIFY(bench.shows("b.jpg")&&!bench.viewer->imageFinal());
            }
        }
        QCOMPARE(bench.workers.size(),started); // no decoder is started in vain while it waits
        end();
        // By itself. A photo that failed is only tried again in a window that is shown (failed_open_ui_tests), so not here.
        if(first&&hangs)bench.viewer->open(bench.path("b.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("b.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->photo().pixels.size(),QSize(width,height));
        QCOMPARE(told.size(),first&&hangs?1:0);
    }
    // The same for a full decode that ran beside the first step of the photo that was left.
    void aStepWaitsForTheFullBesideIt() {
        Bench bench;DecodeLadder::instance().beside=true;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        const QJsonObject fit{{"holdMarker",bench.control.filePath("fit")}},full{{"holdMarker",bench.control.filePath("never")}};
        const QJsonObject large{{"width",8192},{"height",8192},{"scales",false}};
        QVERIFY(bench.start(Bench::large({{"width",8000},{"height",6000},{"files",QJsonObject{{"a.jpg",QJsonObject{{"tiers",QJsonObject{{"fit",fit},{"full",full}}}}},{"b.jpg",large}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==2&&bench.viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()>qint64(8000)*6000*4,kDeadline);
        QCOMPARE(bench.overlaps,1); // side by side
        const QPointer<QProcess> before=bench.workers.last();QVERIFY(before&&!before->arguments().contains("--tier"));
        QVERIFY(write(bench.control.filePath("fit"),"go"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&IoScheduler::instance().admittedBytes()==qint64(8000)*6000*4,kDeadline);
        before->blockSignals(true);
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(limit->isActive()||!told.isEmpty(),kDeadline);
        QCOMPARE(told,QStringList());QVERIFY(before);QVERIFY(bench.viewer->loading());
        end();
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("b.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(told,QStringList());QCOMPARE(bench.viewer->photo().pixels.size(),QSize(8192,8192));
    }
    void aPhotoThatKeepsALotOpensBesideASmallJob_data() {
        QTest::addColumn<QString>("step");
        QTest::newRow("the first step")<<"fit";QTest::newRow("full detail")<<"full";
    }
    // A thumbnail is made all the time. What the codec keeps of this photo is more than all reads share, and there is memory for it.
    void aPhotoThatKeepsALotOpensBesideASmallJob() {
        QFETCH(QString,step);
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{step,QJsonObject{{"held",300000000}}}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id+": "+bench.viewer->status();});
        auto& scheduler=IoScheduler::instance();const auto little=glancelot::allocateIoJobId();
        QVERIFY(scheduler.tryAdmit(little,JobPriority::Thumbnail,256*256*4,bench.path("b.jpg")));
        const auto restore=qScopeGuard([&]{scheduler.release(little);});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT((bench.shows("a.jpg")&&bench.viewer->imageFinal())||!told.isEmpty(),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(told,QStringList());
        QCOMPARE(bench.viewer->photo().pixels.size(),QSize(4096,3072));QCOMPARE(bench.workers.size(),2);
    }
    // Another decode is in the way of full detail. Small jobs end meanwhile, which makes no room for it.
    void fullDetailStartsNoDecoderUntilThereIsRoom() {
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"held",300000000}}}}}})));
        auto& scheduler=IoScheduler::instance();const auto other=glancelot::allocateIoJobId();
        QVERIFY(scheduler.tryAdmit(other,JobPriority::Foreground,20*kMiB,bench.path("b.jpg")));
        const auto stays=glancelot::allocateIoJobId();
        QVERIFY(scheduler.tryAdmit(stays,JobPriority::Foreground,256*256*4,bench.path("b.jpg"))); // full detail has room beside it
        const auto restore=qScopeGuard([&]{scheduler.release(other);scheduler.release(stays);});
        QSignalSpy refused(&scheduler,&IoScheduler::admissionThrottled),room(&scheduler,&IoScheduler::admissionAvailable);
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.shows("a.jpg")&&refused.count()>0&&bench.workers.size()==2&&!bench.decodeRunning()&&scheduler.activeForegroundJobs()==3,qPrintable(bench.viewer->status()),kDeadline);
        for(int i=0;i<3;++i) {
            const auto little=glancelot::allocateIoJobId();const auto ended=room.count();
            QVERIFY(scheduler.tryAdmit(little,JobPriority::Thumbnail,256*256*4,bench.path("b.jpg")));
            scheduler.release(little);
            QTRY_VERIFY_WITH_TIMEOUT(room.count()>ended,kDeadline);
        }
        QVERIFY(!QTest::qWaitFor([&]{return bench.workers.size()>2;},500)); // sleep-ok: nothing may start
        QCOMPARE(scheduler.activeForegroundJobs(),3); // the two here, and the place of the photo, so that no large thumbnail starts
        scheduler.release(other);
        QTRY_VERIFY2_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->imageFinal(),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.workers.size(),3);
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeForegroundJobs(),1,kDeadline); // and the place is given back
    }
    void aPhotoWaitsForALargeJob_data() {
        QTest::addColumn<bool>("ends");QTest::addColumn<bool>("left");
        QTest::newRow("it ends")<<true<<false;QTest::newRow("it doesn't")<<false<<false;QTest::newRow("another photo")<<false<<true;
    }
    // Only a large job can be in its way, and that ends soon: nothing is said at first. Meanwhile it has its place, so that no
    // large thumbnail or photo that is read ahead takes the room.
    void aPhotoWaitsForALargeJob() {
        QFETCH(bool,ends);QFETCH(bool,left);
        Bench bench;DecodeLadder::instance().viewEdge=4096;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        QVERIFY(bench.start(Bench::large({{"width",8000},{"height",6000},{"files",QJsonObject{{"c.jpg",QJsonObject{{"width",800},{"height",600}}}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        auto& scheduler=IoScheduler::instance();const auto job=glancelot::allocateIoJobId();
        QVERIFY(scheduler.tryAdmit(job,JobPriority::Thumbnail,240*kMiB,bench.path("b.jpg")));
        const auto restore=qScopeGuard([&]{scheduler.release(job);});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(limit->isActive()||!told.isEmpty(),kDeadline);
        QCOMPARE(told,QStringList());QVERIFY(bench.viewer->loading());
        QTRY_VERIFY_WITH_TIMEOUT(!bench.decodeRunning(),kDeadline);
        QVERIFY(!QTest::qWaitFor([&]{return scheduler.activeForegroundJobs()==0;},300)); // sleep-ok: it stays
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.admittedBytes(),qint64(240*kMiB),kDeadline); // and takes nothing
        if(left) { // the place goes with the photo
            bench.viewer->open(bench.path("c.jpg"));QVERIFY(!limit->isActive());
            QTRY_VERIFY2_WITH_TIMEOUT(bench.shows("c.jpg")&&bench.viewer->imageFinal()&&!bench.decodeRunning(),qPrintable(bench.viewer->status()),kDeadline);
            QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(),1,kDeadline);
            QCOMPARE(told,QStringList());return;
        }
        if(!ends)QTRY_COMPARE_WITH_TIMEOUT(told,QStringList{"open-failed"},kDeadline); // told after a while
        scheduler.release(job);
        if(!ends)bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(told.size(),ends?0:1);QVERIFY(!limit->isActive());
    }
    void aNeighbourThatCantBeReadAheadIsAskedOnce_data() {
        const QJsonObject photo{{"width",4000},{"height",3000}};
        QTest::addColumn<QJsonObject>("neighbour");QTest::addColumn<QString>("lack"); // empty: the photo itself is the reason
        QTest::newRow("too large beside the photo on screen")<<QJsonObject{{"width",8192},{"height",8192}}<<"";
        QTest::newRow("it can't be decoded")<<QJsonObject{{"error","Image exceeds the 256 MiB decoded-image limit."}}<<"";
        QTest::newRow("too little free memory")<<photo<<"memory";
        QTest::newRow("the ledger has no room")<<photo<<"ledger";
        QTest::newRow("the container has no room")<<photo<<"container";
    }
    // Until it has changed, or there is memory for it, no process starts for it again.
    void aNeighbourThatCantBeReadAheadIsAskedOnce() {
        QFETCH(QJsonObject,neighbour);QFETCH(QString,lack);
        namespace res=glancelot::resource;
        const auto room=[]{res::containerBytes=res::kUnknown;res::ResourceLedger::instance().setLimitSources({});};
        const auto restore=qScopeGuard(room);
        std::atomic_int looked{};QPointer<QProcess> last; // the viewer ends before these
        Bench bench;DecodeClient::testMemory=lack=="memory"?kBusyPc:kAmplePc;
        QVERIFY(QDir(bench.media.path()).mkdir("next"));
        const auto file=bench.path("next/z.jpg");QVERIFY(write(file,"generated z"));
        bench.hooks.workerStarted=[&,note=bench.hooks.workerStarted](QProcess* process,const QString& purpose,const QString& name) {
            note(process,purpose,name);if(purpose=="prefetch")last=process;
        };
        bench.hooks.discover=[&looked,file](int,std::stop_token){++looked;return std::optional<std::filesystem::path>(file.toStdU16String());};
        QVERIFY(bench.start({{"width",800},{"height",600},{"files",QJsonObject{{"z.jpg",neighbour}}}}));
        bench.viewer->setBoundaryMode("continue");
        const qint64 held=res::ResourceLedger::instance().snapshot().aggregate;
        // Half of the limit stays free for an opened photo, so lookahead has 20 MiB.
        if(lack=="ledger"){res::LimitSources little;little.userCapBytes=2*held+40*qint64(kMiB);little.safetyReserveBytes=0;res::ResourceLedger::instance().setLimitSources(little);}
        if(lack=="container")res::containerBytes=held+100*qint64(kMiB);
        const auto asked=[&]{return bench.purposes.count("prefetch");};
        const auto answered=[&]{return !last||last->state()==QProcess::NotRunning;};
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->fileCount()==3&&!bench.viewer->navigating()&&asked()==1&&answered(),kDeadline);
        const int before=looked;
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg")&&looked>before,kDeadline);
        QVERIFY(!QTest::qWaitFor([&]{return asked()>1;},500)); // sleep-ok: nothing may start
        if(!lack.isEmpty()){DecodeClient::testMemory=kAmplePc;room();}
        else QVERIFY(write(file,"generated z, saved again")&&bench.script({{"width",800},{"height",600}}));
        bench.viewer->next();
        QTRY_COMPARE_WITH_TIMEOUT(asked(),2,kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(answered()&&bench.idle(),kDeadline);
        bench.viewer->previous();
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        QCOMPARE(asked(),2); // it is there now
    }
    void theFullNeverGoesBeforeItsFirstStep_data() {
        QTest::addColumn<bool>("pinned");
        QTest::newRow("refused beside a stopped decoder")<<false;QTest::newRow("refused beside a pinned photo")<<true;
    }
    // The first step is refused after it has announced its size, and starts again when there is room. By then the full decode of
    // the first try may be due. If that got the memory, the step would be refused for good. The second step answers late, so that
    // the order doesn't depend on the PC.
    void theFullNeverGoesBeforeItsFirstStep() {
        QFETCH(bool,pinned);
        Bench bench;auto& ladder=DecodeLadder::instance();ladder.beside=true;ladder.viewEdge=3840;ladder.memoryRetryMs=50;ladder.memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        const qint64 whole=qint64(9504)*6336*4;                              // no room for this and its first step
        qsizetype count=-1;QPointer<QProcess> slow;
        bench.hooks.workerStarted=[&,note=bench.hooks.workerStarted](QProcess* process,const QString& purpose,const QString& file) {
            note(process,purpose,file);
            if(count>=0&&purpose=="decode"&&bench.workers.size()==count+2&&!slow){slow=process;process->blockSignals(true);}
        };
        const QJsonObject held{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}};
        QJsonObject files{{"a.jpg",held}};if(pinned)files["b.jpg"]=QJsonObject{{"width",800},{"height",600},{"scales",false}};
        QVERIFY(bench.start(Bench::large({{"width",9504},{"height",6336},{"files",files}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id+": "+bench.viewer->status();});
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        auto* early=bench.viewer->findChild<QTimer*>("earlyFull");QVERIFY(early);
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()==whole,kDeadline);
        const QPointer<QProcess> before=bench.workers.last();
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        ImageCanvas canvas;canvas.setSize({600,400});
        if(pinned) {
            QVERIFY(bench.viewer->pinReference());bench.viewer->next();
            QTRY_VERIFY_WITH_TIMEOUT(bench.shows("b.jpg")&&bench.viewer->imageFinal()&&bench.heldRunning()&&IoScheduler::instance().admittedBytes()==whole,kDeadline);
            canvas.setPhoto(bench.reference());canvas.actualSize();         // so that a step doesn't stop it
        } else before->blockSignals(true);
        ladder.settleMs=600000;                                             // the first try leaves its timer running
        count=bench.workers.size();
        bench.viewer->next();
        if(!pinned) {
            QTRY_VERIFY_WITH_TIMEOUT(limit->isActive(),kDeadline);QVERIFY(before);
            end();
        }
        QTRY_VERIFY_WITH_TIMEOUT(slow,kDeadline);
        if(early->isActive()) {                                             // now it is due
            early->setInterval(0);
            QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==count+3&&IoScheduler::instance().admittedBytes()>=whole,kDeadline);
        }
        ladder.settleMs=0;
        slow->blockSignals(false);QMetaObject::invokeMethod(slow,"readyReadStandardOutput");
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()||!told.isEmpty(),kDeadline);
        QCOMPARE(told,QStringList());
        QTRY_VERIFY2_WITH_TIMEOUT(bench.shows(pinned?"c.jpg":"b.jpg")&&bench.viewer->imageFinal(),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(told,QStringList());QCOMPARE(bench.viewer->photo().pixels.size(),QSize(9504,6336));
    }
    // The first step fails, so the whole photo is decoded in its place, and that has to wait: only that, not the step that failed.
    void aFullInsteadOfAFailedStepWaits() {
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        const auto tier=[](const char* name,const QJsonObject& settings){return QJsonObject{{"tiers",QJsonObject{{name,settings}}}};};
        QVERIFY(bench.start(Bench::large({{"width",8000},{"height",6000},{"files",QJsonObject{
            {"a.jpg",tier("full",{{"holdMarker",bench.control.filePath("never")}})},{"b.jpg",tier("fit",{{"dieAt","attached"}})}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()==qint64(8000)*6000*4,kDeadline);
        const QPointer<QProcess> before=bench.workers.last();before->blockSignals(true);
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        const auto count=bench.workers.size();
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(limit->isActive(),kDeadline);
        QCOMPARE(bench.workers.size(),count+2);QVERIFY(before);
        end();
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("b.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.workers.size(),count+3);QVERIFY(!bench.arguments.last().contains("--tier"));
    }
    // The photo on screen waits for a stopped decoder: first its full detail, then the quiet check that the watcher's late first
    // look asks for. A pinned photo, and other jobs that end, start nothing in between.
    void nothingStartsBesideAPhotoThatWaits() {
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        auto& scheduler=IoScheduler::instance();const qint64 whole=qint64(8000)*6000*4;
        QVERIFY(QDir(bench.media.path()).mkdir("other"));
        const auto folder=bench.path("other"),photo=folder+"/x.jpg";QVERIFY(write(photo,"generated x"));
        const auto gate=std::make_shared<Gate>();holdFirstScan(bench.hooks,gate,folder);
        const auto release=qScopeGuard([&]{gate->release=true;});
        const QJsonObject held{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}};
        QVERIFY(bench.start(Bench::large({{"width",8000},{"height",6000},{"files",QJsonObject{{"a.jpg",held}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        const auto turns=[&]{ // everything that is due has run
            for(int i=0;i<5;++i){bool reached=false;QTimer::singleShot(0,this,[&]{reached=true;});QTRY_VERIFY_WITH_TIMEOUT(reached,kDeadline);}
        };
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->fileCount()==3&&scheduler.admittedBytes()==whole,kDeadline);
        QVERIFY(bench.viewer->pinReference());
        const QPointer<QProcess> before=bench.workers.last();before->blockSignals(true);
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        const auto count=bench.workers.size();QSignalSpy refused(&scheduler,&IoScheduler::admissionThrottled);

        bench.viewer->open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("x.jpg")&&refused.count()==1&&!bench.decodeRunning(),kDeadline);
        QCOMPARE(bench.workers.size(),count+2);QVERIFY(!limit->isActive());
        emit bench.viewer->displayManager()->referenceChanged();            // the turn of the pinned photo may have come
        turns();
        QCOMPARE(bench.held.size(),0);

        QVERIFY(bench.script(Bench::large({{"width",8000},{"height",6000},{"color","lime"},{"files",QJsonObject{{"x.jpg",QJsonObject{{"scales",false}}}}}})));
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered,kDeadline);gate->release=true;
        QTRY_VERIFY_WITH_TIMEOUT(limit->isActive()&&!bench.decodeRunning(),kDeadline);
        QVERIFY(bench.shows("x.jpg")&&!bench.viewer->loading());
        const auto waiting=bench.workers.size();
        QSignalSpy room(&scheduler,&IoScheduler::admissionAvailable);
        const auto other=glancelot::allocateIoJobId();QVERIFY(scheduler.tryAdmit(other,JobPriority::Thumbnail,1<<20,photo));scheduler.release(other);
        QTRY_VERIFY_WITH_TIMEOUT(room.count()>0,kDeadline);
        turns();
        QVERIFY(limit->isActive());QCOMPARE(bench.workers.size(),waiting);
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());canvas.actualSize(); // the user zooms the pinned photo
        turns();
        QVERIFY(limit->isActive());QCOMPARE(bench.held.size(),0);

        QVERIFY(before);end();
        QTRY_VERIFY2_WITH_TIMEOUT(bench.shows("x.jpg")&&bench.viewer->imageFinal(),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.workers.size(),waiting+1);QCOMPARE(bench.viewer->photo().pixels.size(),QSize(8000,6000));
        QCOMPARE(centre(*bench.viewer),QColor(Qt::green));QCOMPARE(told,QStringList());
    }
    // The watcher's first look comes while the photo waits, and it is read again, by now a small one that has room. The decoder
    // it waited for ends after that. The old wait must be over, or it would start a second decoder over the running one.
    void aLateLookEndsTheWait() {
        Bench bench;DecodeLadder::instance().memoryLimit=40*quint64(DecodeClient::kMaxPixelBytes);
        QVERIFY(QDir(bench.media.path()).mkdir("other"));
        const auto folder=bench.path("other"),photo=folder+"/x.jpg";QVERIFY(write(photo,"generated x"));
        const auto gate=std::make_shared<Gate>();holdFirstScan(bench.hooks,gate,folder);
        const auto release=qScopeGuard([&]{gate->release=true;});
        const QJsonObject held{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}};
        QVERIFY(bench.start(Bench::large({{"width",8000},{"height",6000},{"files",QJsonObject{{"a.jpg",held},{"x.jpg",QJsonObject{{"width",8192},{"height",8192},{"scales",false}}}}}})));
        QStringList told;
        connect(bench.viewer.get(),&ViewerController::viewCommand,this,[&](const QString& id){if(id.endsWith("-failed"))told<<id;});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()>=qint64(8000)*6000*4,kDeadline);
        const QPointer<QProcess> before=bench.workers.last();before->blockSignals(true);
        const auto end=[&]{if(before&&before->signalsBlocked()){before->blockSignals(false);emit before->finished(9,QProcess::CrashExit);}};
        const auto restore=qScopeGuard(end);
        auto* limit=bench.viewer->findChild<QTimer*>("endingWait");QVERIFY(limit);
        bench.viewer->open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(limit->isActive()&&!bench.decodeRunning(),kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered,kDeadline);
        QVERIFY(bench.script(Bench::large({{"files",QJsonObject{{"x.jpg",QJsonObject{{"width",800},{"height",600},{"holdMarker",bench.control.filePath("go")}}}}}})));
        const auto started=bench.workers.size();
        gate->release=true;
        QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==started+1&&IoScheduler::instance().admittedBytes()==qint64(8000)*6000*4+800*600*4,kDeadline);
        QVERIFY(!limit->isActive());QVERIFY(before);
        end();
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().admittedBytes(),qint64(800)*600*4,kDeadline);
        QVERIFY(write(bench.control.filePath("go"),"go"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("x.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.workers.size(),started+1);QCOMPARE(told,QStringList());
        QCOMPARE(bench.viewer->photo().pixels.size(),QSize(800,600));
    }
    void aStepAwayStopsTheTierInHand_data() {
        QTest::addColumn<bool>("duringFull");QTest::newRow("during Fit")<<false;QTest::newRow("during Full")<<true;
    }
    void aStepAwayStopsTheTierInHand() {
        QFETCH(bool,duringFull);
        Bench bench;const auto held=QJsonObject{{"holdMarker",bench.control.filePath("never")},{"color","red"}};
        const auto tiers=duringFull?QJsonObject{{"full",held}}:QJsonObject{{"fit",held}};
        QVERIFY(bench.start(Bench::large({{"color","green"},{"files",QJsonObject{{"a.jpg",QJsonObject{{"tiers",tiers}}},{"b.jpg",QJsonObject{{"color","blue"}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),duringFull?2:1,kDeadline);
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->fileCount(),3,kDeadline);
        // Its probe was admitted, so it holds a lease for its pixels.
        QTRY_VERIFY_WITH_TIMEOUT(IoScheduler::instance().admittedBytes()>0,kDeadline);
        const QPointer<QProcess> left=bench.workers.last();
        const auto before=bench.applied;
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="b.jpg"&&bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(left.isNull()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,before+QStringList({"fit","full"}));
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));
        QCOMPARE(IoScheduler::instance().admittedBytes(),0);
    }

    // Other work never keeps the photo on screen from its full detail.
    void backgroundJobsDoNotHoldBackFull_data() {
        QTest::addColumn<int>("profile");QTest::addColumn<int>("jobs");
        QTest::newRow("SSD, two jobs")<<int(glancelot::StorageProfile::Ssd)<<2;
        QTest::newRow("hard disk, one job")<<int(glancelot::StorageProfile::Rotational)<<1;
    }
    void backgroundJobsDoNotHoldBackFull() {
        QFETCH(int,profile);QFETCH(int,jobs);
        auto& scheduler=IoScheduler::instance();
        const auto before=scheduler.profile();
        QList<quint64> running;
        const auto restore=qScopeGuard([&]{for(const auto id:running)scheduler.release(id);scheduler.setProfile(before);});
        Bench bench;QVERIFY(bench.start(Bench::large()));
        scheduler.setProfile(glancelot::StorageProfile(profile)); // after the viewer applied its own setting
        for(int i=0;i<jobs;++i) {
            running<<glancelot::allocateIoJobId();
            QVERIFY(scheduler.tryAdmit(running.last(),JobPriority::Thumbnail,1024,bench.path("a.jpg")));
        }
        QVERIFY(!scheduler.tryAdmit(glancelot::allocateIoJobId(),JobPriority::Thumbnail,0,bench.path("a.jpg"))); // no room for more
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));
    }

    // No Full in this test ever ends by itself, so a Fit that waited for the one left behind would never show.
    // Whoever steps faster than the settling time gets Fits only, side by side or not. The one they stay on gets it all.
    void quickStepsStartNoFull_data() {
        QTest::addColumn<bool>("beside");QTest::newRow("one after the other")<<false;QTest::newRow("side by side")<<true;
    }
    void quickStepsStartNoFull() {
        QFETCH(bool,beside);
        Bench bench;DecodeLadder::instance().beside=beside;DecodeLadder::instance().settleMs=600000; // no step here is slower
        const auto log=bench.control.filePath("log");
        const auto fulls=[&]{QFile file(log);return file.open(QIODevice::ReadOnly)?int(file.readAll().count(" full ")):0;};
        QVERIFY(bench.start(Bench::large({{"logFile",log}})));
        for(int i=0;i<=30;++i)QVERIFY(write(bench.path(QString("p%1.jpg").arg(i,2,10,QLatin1Char('0'))),"generated"));
        bench.viewer->open(bench.path("p00.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileCount()==34&&bench.viewer->imageReady(),kDeadline);
        for(int i=1;i<=30;++i) {
            if(i==30)DecodeLadder::instance().settleMs=200;
            bench.viewer->next();
            const auto name=QString("p%1.jpg").arg(i,2,10,QLatin1Char('0'));
            QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->fileName()==name&&bench.viewer->imageReady(),qPrintable(name+": "+bench.viewer->status()),kDeadline);
            if(i<30)QCOMPARE(bench.viewer->imageTier(),QString("fit"));
            if(i==29)QCOMPARE(fulls(),0);
        }
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));QCOMPARE(fulls(),1);
    }
    void fullWaitsForTheSettlingTime() {
        Bench bench;DecodeLadder::instance().beside=true;DecodeLadder::instance().settleMs=1500;
        QElapsedTimer clock;QList<qint64> starts;
        const auto note=bench.hooks.workerStarted;
        bench.hooks.workerStarted=[&,note](QProcess* process,const QString& purpose,const QString& file){if(purpose=="decode")starts<<clock.elapsed();note(process,purpose,file);};
        QVERIFY(bench.start(Bench::large()));
        clock.start();bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(starts.size(),2);QVERIFY2(starts.last()>=1500,qPrintable(QString::number(starts.last())));
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));
    }

    void thirtyQuickStepsNeverWaitForAFull_data() {
        QTest::addColumn<bool>("beside");QTest::newRow("one after the other")<<false;QTest::newRow("side by side")<<true;
    }
    void thirtyQuickStepsNeverWaitForAFull() {
        QFETCH(bool,beside);
        Bench bench;DecodeLadder::instance().beside=beside;
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}})));
        for(int i=0;i<=30;++i)QVERIFY(write(bench.path(QString("p%1.jpg").arg(i,2,10,QLatin1Char('0'))),"generated"));
        bench.viewer->open(bench.path("p00.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileCount()==34&&bench.viewer->imageReady(),kDeadline);
        for(int i=1;i<=30;++i) {
            QTRY_VERIFY_WITH_TIMEOUT(bench.workers.last()&&IoScheduler::instance().admittedBytes()>=qint64(4096)*3072*4,kDeadline); // a Full is in hand
            const QPointer<QProcess> full=bench.workers.last();
            bench.viewer->next();
            const auto name=QString("p%1.jpg").arg(i,2,10,QLatin1Char('0'));
            QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->fileName()==name&&bench.viewer->imageReady(),qPrintable(name+": "+bench.viewer->status()),kDeadline);
            QCOMPARE(bench.viewer->imageTier(),QString("fit"));
            QTRY_VERIFY_WITH_TIMEOUT(full.isNull(),kDeadline);
        }
        QVERIFY(!bench.applied.contains("full"));
        bench.viewer.reset();
        QTRY_VERIFY_WITH_TIMEOUT(bench.idle(),kDeadline);
    }

    // The largest photo there may be, under the largest limit there is: 4 buffers of the new photo and the one on screen.
    void twoLargestPhotosGetFullDetail() {
        DecodeLadder::instance().memoryLimit=5*quint64(DecodeClient::kMaxPixelBytes);
        Bench bench;
        DecodeLadder::instance().viewEdge=3840;
        QVERIFY(bench.start({{"width",8192},{"height",8192},{"scales",true}}));
        const auto whole=[&](const char* name){return bench.viewer->fileName()==name&&bench.viewer->imageReady()&&bench.viewer->imageFinal()&&!bench.viewer->navigating()&&bench.idle();};
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(whole("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));
        bench.applied.clear();
        QVERIFY(write(bench.path("a.jpg"),"saved again, longer"));bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.applied.contains("full")&&whole("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        bench.viewer->next();
        QTRY_VERIFY2_WITH_TIMEOUT(whole("b.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));QCOMPARE(bench.viewer->image().size(),QSize(8192,8192));
        bench.viewer->previous();
        QTRY_VERIFY2_WITH_TIMEOUT(whole("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));
    }

    void fullDetailRefusedForMemoryIsSaidAndTriedAgain() {
        const quint64 whole=quint64(4096)*3072*4,fit=quint64(1024)*768*4;
        Bench bench;
        auto& ladder=DecodeLadder::instance();
        ladder.memoryLimit=whole*4+fit-1;ladder.memoryRetryMs=600000; // no second try by itself in the first half
        QVERIFY(bench.start(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        QCOMPARE(bench.viewer->status(),QString("Scaled preview: there isn't enough free memory for full detail."));
        ImageCanvas canvas;canvas.setSize({800,600});
        canvas.setPhoto(bench.viewer->photo());
        QCoreApplication::processEvents();
        QVERIFY(bench.viewer->status().startsWith("Scaled preview"));     // the view has all the pixels it needs
        const auto workers=bench.workers.size();
        canvas.zoomTo(1);
        QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->status()==kNoRoomForFull,qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.workers.size(),workers);                            // there is no more memory yet: nothing was started
        ladder.memoryLimit=whole*4+fit;
        canvas.zoomTo(1.5);
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
        QVERIFY2(!bench.viewer->status().contains("free memory"),qPrintable(bench.viewer->status()));
    }

    void copyWaitsForFullDetail() {
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"color","blue"},{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady(),kDeadline);
        QVERIFY(bench.viewer->copyImageBitmap());
        QVERIFY(bench.viewer->status().startsWith("Copying as soon as"));QCOMPARE(clipboard->text(),QString("before"));
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(clipboard->image().size(),QSize(4096,3072));
        QVERIFY2(bench.viewer->status().startsWith("Copied"),qPrintable(bench.viewer->status()));
    }
    void aCopyThatNeverGetsFullDetailLeavesTheClipboard_data() {
        QTest::addColumn<bool>("step");QTest::newRow("another photo")<<true;QTest::newRow("full detail fails")<<false;
    }
    void aCopyThatNeverGetsFullDetailLeavesTheClipboard() {
        QFETCH(bool,step);
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go},{"decodedSourceWidth",5000}}}}}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->fileCount()==3,kDeadline);
        // The full decode is held once it has its memory, and is refused only after that: until then a copy waits.
        QTRY_VERIFY_WITH_TIMEOUT(IoScheduler::instance().admittedBytes()>1024*768*4,kDeadline);
        QVERIFY(bench.viewer->copyImageBitmap());
        if(step)bench.viewer->next();else QVERIFY(write(go,"1"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->status().startsWith("Nothing was copied"),qPrintable(bench.viewer->status()),kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(clipboard->text(),QString("before"));QVERIFY(clipboard->image().isNull());
        if(step)return;
        QVERIFY(!bench.viewer->copyImageBitmap());                          // asked again, it still copies no scaled picture
        QCOMPARE(clipboard->text(),QString("before"));QVERIFY(bench.viewer->status().startsWith("Nothing was copied"));
    }

    // There is memory again, but no decoder starts: the attempt is over before the copy goes on.
    void aCopyWithoutADecoderLeavesTheClipboard() {
        const quint64 whole=quint64(4096)*3072*4,fit=quint64(1024)*768*4;
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;auto& ladder=DecodeLadder::instance();ladder.memoryLimit=whole*4;ladder.memoryRetryMs=600000;
        const auto own=bench.control.filePath("own.exe");QVERIFY(QFile::copy(fixtureProgram(),own));bench.hooks.decoderProgram=own;
        QVERIFY(bench.start(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->imageTier()=="fit",kDeadline);
        ladder.memoryLimit=whole*4+fit;
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(own)||QFile::remove(own),kDeadline);
        bench.viewer->copyImageBitmap();
        QTRY_VERIFY2_WITH_TIMEOUT(bench.viewer->status().startsWith("Nothing was copied"),qPrintable(bench.viewer->status()),kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal(),kDeadline);
        QVERIFY(clipboard->image().isNull());QCOMPARE(clipboard->text(),QString("before"));
    }

    // The photo is loaded again while a copy waits, for example because its file changed. The user never left it.
    // A copy waits, and the photo is loaded again but can't be read. The copy is over, and nothing is copied once it can.
    void aCopyEndsWithAFailedReload_data() {
        QTest::addColumn<QJsonObject>("broken");QTest::addColumn<bool>("watched");
        const QJsonObject dies{{"dieAt","attached"}},refused{{"echoTier","nonsense"}};
        QTest::newRow("no picture")<<dies<<false;QTest::newRow("answer refused")<<refused<<false;QTest::newRow("changed on disk")<<dies<<true;
    }
    void aCopyEndsWithAFailedReload() {
        QFETCH(QJsonObject,broken);QFETCH(bool,watched);
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;bool looked=false;bench.hooks.pending=[&](const fs_watch::Observation&){looked=true;};
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}})));
        QStringList told;QObject::connect(bench.viewer.get(),&ViewerController::stateChanged,bench.viewer.get(),[&]{told<<bench.viewer->status();});
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&looked,kDeadline);
        QVERIFY(bench.viewer->copyImageBitmap());
        QVERIFY(bench.script(Bench::large(broken)));
        if(watched)QVERIFY(write(bench.path("a.jpg"),"another version"));else bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->loading()&&!bench.viewer->imageReady(),kDeadline);
        QTRY_VERIFY2_WITH_TIMEOUT(told.contains("Nothing was copied: the photo could not be read in full detail."),qPrintable(told.join(" | ")),kDeadline);
        QVERIFY(bench.script(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QVERIFY2(!bench.viewer->status().startsWith("Nothing was copied"),qPrintable(bench.viewer->status())); // said once
        QVERIFY(clipboard->image().isNull());QCOMPARE(clipboard->text(),QString("before"));
    }

    // The only photo of a folder, in a loop: "next" loads it again, from the cache. The user never left it.
    void aCopyWaitsForThePhotoFromTheCache() {
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}})));
        QVERIFY(QFile::remove(bench.path("b.jpg"))&&QFile::remove(bench.path("c.jpg")));bench.viewer->setBoundaryMode("loop");
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.viewer->fileCount()==1&&!bench.viewer->navigating(),kDeadline);
        QVERIFY(bench.viewer->copyImageBitmap());
        const int before=bench.revisions;bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.revisions>before&&bench.shows("a.jpg"),kDeadline);
        QVERIFY2(!bench.viewer->status().startsWith("Nothing was copied"),qPrintable(bench.viewer->status()));
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&!clipboard->image().isNull(),kDeadline);
        QCOMPARE(clipboard->image().size(),QSize(4096,3072));
    }

    void aCopyWaitsForThePhotoThatIsLoadedAgain() {
        auto* clipboard=QGuiApplication::clipboard();clipboard->setText("before");
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start(Bench::large({{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg"),kDeadline);
        QVERIFY(bench.viewer->copyImageBitmap());
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg"),kDeadline);
        QVERIFY2(!bench.viewer->status().startsWith("Nothing was copied"),qPrintable(bench.viewer->status()));
        QCOMPARE(clipboard->text(),QString("before"));
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(clipboard->image().size(),QSize(4096,3072));QVERIFY(bench.viewer->status().startsWith("Copied"));
    }

    // A PC with 8 GB. The largest photos that the decoder takes are shown at the size of the window, also after one another.
    void theLargestPhotosOpenOnASmallPc_data() {
        QTest::addColumn<int>("width");QTest::addColumn<int>("height");QTest::addColumn<qint64>("held");
        QTest::newRow("268 megapixels")<<16384<<16384<<qint64(0);
        QTest::newRow("134 megapixels, progressive")<<16384<<8192<<qint64(16384)*8192*8;
    }
    void theLargestPhotosOpenOnASmallPc() {
        QFETCH(int,width);QFETCH(int,height);QFETCH(qint64,held);
        Bench bench;DecodeLadder::instance().viewEdge=8192; // several screens wide
        const MemoryScope scope({8*kGiB,1*kGiB,6*kGiB});
        QVERIFY(bench.start({{"width",width},{"height",height},{"scales",true},{"held",held}}));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->fileCount()==3&&!bench.viewer->navigating(),qPrintable(bench.viewer->status()),kDeadline);
        bench.viewer->next();
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("b.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        QCOMPARE(bench.viewer->image().size(),QSize(8192,height/2));
        QVERIFY2(bench.viewer->status().contains("too large"),qPrintable(bench.viewer->status()));
    }
    // What the codec keeps counts for full detail, too. While there isn't enough memory, no decoder is started to hear it again.
    void whatTheCodecKeepsCountsForFullDetail() {
        const quint64 whole=quint64(4096)*3072*4,fit=quint64(1024)*768*4;
        constexpr qint64 held=200000000;
        Bench bench;
        auto& ladder=DecodeLadder::instance();ladder.memoryLimit=whole*4+fit+held-1;ladder.memoryRetryMs=50;
        QVERIFY(bench.start(Bench::large({{"held",held}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        QCOMPARE(bench.viewer->status(),QString("Scaled preview: there isn't enough free memory for full detail."));
        const auto started=bench.workers.size();
        QVERIFY(!QTest::qWaitFor([&]{return bench.workers.size()>started;},400)); // sleep-ok: nothing may start
        ladder.memoryLimit=whole*4+fit+held;
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
    }

    // Too small for two steps, but there is memory for the scaled one only: that is better than no photo.
    void aSmallAllowanceStillShowsAPhoto() {
        const quint64 whole=quint64(1200)*900*4,fit=quint64(1024)*768*4;
        Bench bench;
        auto& ladder=DecodeLadder::instance();ladder.memoryLimit=whole*4-1;ladder.memoryRetryMs=50;
        QVERIFY(bench.start({{"width",1200},{"height",900},{"scales",true}}));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        QCOMPARE(bench.viewer->status(),QString("Scaled preview: there isn't enough free memory for full detail."));
        ladder.memoryLimit=whole*4+fit;
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
        QCOMPARE(bench.viewer->image().size(),QSize(1200,900));
    }

    void fullDetailComesByItselfOnceThereIsMemory() {
        const quint64 whole=quint64(4096)*3072*4,fit=quint64(1024)*768*4;
        Bench bench;
        auto& ladder=DecodeLadder::instance();ladder.memoryLimit=whole*4;ladder.memoryRetryMs=50;
        QVERIFY(bench.start(Bench::large()));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        ladder.memoryLimit=whole*4+fit;
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
        QVERIFY2(!bench.viewer->status().startsWith("Scaled"),qPrintable(bench.viewer->status()));
    }

    // E1B: a container may leave a photo at a smaller step, but refuses none that opens without it.
    void aContainerLeavesAPhotoAtASmallerStep_data() {
        QTest::addColumn<QJsonObject>("photo");QTest::addColumn<QString>("tier");
        QTest::newRow("much larger than the window")<<Bench::large()<<"fit";
        QTest::newRow("a little larger")<<Bench::large({{"width",1300},{"height",975}})<<"fit";
        QTest::newRow("its format has no smaller step")<<Bench::large({{"scales",false}})<<"full";
    }
    void aContainerLeavesAPhotoAtASmallerStep() {
        QFETCH(QJsonObject,photo);QFETCH(QString,tier);
        Bench bench;const MemoryScope memory(kAmplePc);DecodeLadder::instance().memoryRetryMs=50;
        const auto restore=qScopeGuard([]{glancelot::resource::containerBytes=glancelot::resource::kUnknown;});
        QVERIFY(bench.start(photo));
        bench.viewer->open(bench.path("c.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("c.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QVERIFY(bench.viewer->decodedCacheCount()>=1);
        glancelot::resource::containerBytes=1024*1024;
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("a.jpg"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),tier);
        QVERIFY(bench.viewer->decodedCacheCount()<=1); // nothing is kept of the photo before it
        QCOMPARE(bench.viewer->status().startsWith("Scaled preview"),tier=="fit");
        glancelot::resource::containerBytes=glancelot::resource::kUnknown;
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->imageTier(),QString("full"),kDeadline);
    }

    void aFailedFullKeepsTheFit_data() {
        QTest::addColumn<QJsonObject>("full");
        QTest::newRow("killed")<<QJsonObject{{"dieAt","attached"}};
        QTest::newRow("wrong tier")<<QJsonObject{{"echoTier","fit"}};
        QTest::newRow("another size under the same token")<<QJsonObject{{"width",4000}};
        QTest::newRow("no source token")<<QJsonObject{{"omitSourceToken",true}};
    }
    void aFailedFullKeepsTheFit() {
        QFETCH(QJsonObject,full);
        Bench bench;QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",full}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));QCOMPARE(bench.viewer->image().size(),QSize(1024,768));
        QVERIFY(!bench.viewer->loading());
        QVERIFY2(bench.viewer->status().startsWith("Scaled preview: "),qPrintable(bench.viewer->status()));
        QTRY_VERIFY_WITH_TIMEOUT(bench.idle(),kDeadline);
        QCOMPARE(bench.workers.size(),2);
    }

    void aFailedFitGoesOnToFull_data() {
        QTest::addColumn<QJsonObject>("fit");
        QTest::newRow("killed")<<QJsonObject{{"dieAt","attached"}};
        QTest::newRow("wrong tier")<<QJsonObject{{"echoTier","full"}};
        QTest::newRow("larger than the bucket")<<QJsonObject{{"resultWidth",2048},{"resultHeight",1536}};
    }
    void aFailedFitGoesOnToFull() {
        QFETCH(QJsonObject,fit);
        Bench bench;QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"fit",fit}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,QStringList{"full"});QVERIFY(bench.viewer->imageFinal());QCOMPARE(bench.workers.size(),2);QCOMPARE(bench.overlaps,0);
    }

    void bothTiersFailing() {
        Bench bench;QVERIFY(bench.start(Bench::large({{"dieAt","attached"}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->loading()&&bench.idle(),kDeadline);
        QVERIFY(!bench.viewer->imageReady());QVERIFY(bench.viewer->imageFinal());QCOMPARE(bench.workers.size(),2);
    }

    void anUnprovenFullRefinesAndIsNotCached() {
        Bench bench;QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"sourceToken",""},{"color","blue"}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));
        QCOMPARE(bench.viewer->decodedCacheCount(),0);
    }

    void aNewerRevisionInFullReplacesTheFit() {
        // Fit under one token, Full under the next, with another size: a fresher revision and not an invalid answer.
        Bench bench;QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"sourceToken",token('b')},{"width",3000},{"height",2000}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));QCOMPARE(bench.viewer->imageWidth(),3000);QCOMPARE(bench.viewer->decodedCacheCount(),1);
    }

    void aRevisitShowsTheCachedFitAndThenFull() {
        Bench bench;const auto go=bench.control.filePath("never");
        QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),2,kDeadline); // a's Full is held, so only its Fit is cached
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->fileCount(),3,kDeadline);
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="b.jpg"&&bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        bench.applied.clear();bench.finals.clear();const auto decodes=bench.workers.size();
        QVERIFY(write(go,"1"));
        bench.viewer->previous();
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="a.jpg"&&bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.finals,(QList<bool>{false,true}));
        QCOMPARE(bench.revisions,1);QCOMPARE(bench.workers.size(),decodes+1); // the Fit came from the cache
        QVERIFY(bench.viewer->isLastDecodeCacheHit());
        // And b, cached in full, needs no decode at all.
        bench.applied.clear();
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="b.jpg"&&bench.viewer->imageReady(),kDeadline);
        QCOMPARE(bench.applied,QStringList{"full"});QVERIFY(bench.viewer->imageFinal());QCOMPARE(bench.workers.size(),decodes+1);
    }

    void colourFactsFollowTheAppliedTier() {
        Bench bench;QVERIFY(bench.start(Bench::large({{"files",QJsonObject{
            {"a.jpg",QJsonObject{{"tagged",true},{"description","tagged photo"}}},
            {"b.jpg",QJsonObject{{"description","untagged photo"}}},
            {"c.jpg",QJsonObject{{"tagged",true},{"description","never applied"},{"holdMarker",bench.control.filePath("never")}}}}}})));
        QVERIFY(bench.viewer->imageColour().isEmpty());
        const auto show=[&](const char* name){bench.viewer->open(bench.path(name));return QTest::qWaitFor([&]{return bench.viewer->imageReady()&&bench.viewer->imageFinal();},kDeadline);};
        QVERIFY(show("a.jpg"));
        QCOMPARE(bench.viewer->imageColour(),(QVariantMap{{"tagged",true},{"description","tagged photo"}}));
        QVERIFY(show("b.jpg"));
        QCOMPARE(bench.viewer->imageColour(),(QVariantMap{{"tagged",false},{"description","untagged photo"}}));
        const auto decodes=bench.workers.size();
        bench.viewer->open(bench.path("c.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),decodes+1,kDeadline);
        QVERIFY(show("b.jpg")); // c's result was fenced off
        QCOMPARE(bench.viewer->imageColour().value("description").toString(),QString("untagged photo"));
    }

    // EN-11: the first scan of the folder comes after the decode, and does not prove the pixels on screen (the scripted
    // tokens match no file). One refresh follows, which never shows less than there was.
    void aLateBaselineRefreshesWithoutGoingDown_data() {
        QTest::addColumn<bool>("fullShown");QTest::addColumn<bool>("beside");
        QTest::newRow("Full on screen")<<true<<false;QTest::newRow("Fit on screen")<<false<<false;
        QTest::newRow("Fit on screen, side by side")<<false<<true;
    }
    void aLateBaselineRefreshesWithoutGoingDown() {
        QFETCH(bool,fullShown);QFETCH(bool,beside);
        Bench bench;DecodeLadder::instance().beside=beside;const auto go=bench.control.filePath("go");
        auto scan=std::make_shared<Gate>();
        holdFirstScan(bench.hooks,scan,bench.media.path());
        const auto unblock=qScopeGuard([scan]{scan->release.store(true);});
        bool baseline=false;bench.hooks.pending=[&](const fs_watch::Observation& value){baseline=baseline||value.baseline;};
        auto config=Bench::large({{"color","red"}});
        if(!fullShown)config["tiers"]=QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}};
        QVERIFY(bench.start(config));
        bench.viewer->open(bench.path("a.jpg"));
        const int decodes=2;
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.workers.size()==decodes&&bench.viewer->imageFinal()==fullShown,kDeadline);
        if(!fullShown)QTRY_VERIFY_WITH_TIMEOUT(IoScheduler::instance().admittedBytes()>1024*768*4,kDeadline); // the held Full has read its script
        QVERIFY(!baseline);
        QVERIFY(bench.script(Bench::large({{"color","blue"}})));
        QGuiApplication::clipboard()->setText("before");
        if(!fullShown)QVERIFY(bench.viewer->copyImageBitmap());            // waits, also for the refresh
        bench.applied.clear();
        scan->release.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(baseline,kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(centre(*bench.viewer)==QColor(Qt::blue)&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,fullShown?QStringList{"full"}:(QStringList{"fit","full"}));
        if(!fullShown)QCOMPARE(QGuiApplication::clipboard()->image().pixelColor(2048,1536),QColor(Qt::blue));
        QCOMPARE(bench.workers.size(),decodes+(fullShown?1:2)); // one refresh
        QVERIFY(bench.overlaps<=(beside?2:0)); // side by side, each Full meets its own Fit and nothing else
    }

    // That refresh took the place of the full detail. When it fails, the photo stays, and its full detail comes after all.
    void aRefreshThatFailsLeavesFullToCome_data() {
        QTest::addColumn<bool>("memory");QTest::newRow("no memory")<<true;QTest::newRow("the decoder dies")<<false;
    }
    void aRefreshThatFailsLeavesFullToCome() {
        QFETCH(bool,memory);
        Bench bench;const auto go=bench.control.filePath("go");auto scan=std::make_shared<Gate>();
        holdFirstScan(bench.hooks,scan,bench.media.path());
        const auto unblock=qScopeGuard([scan]{scan->release.store(true);});
        DecodeLadder::instance().memoryRetryMs=600000;
        const MemoryScope figures(memory?kAmplePc:kFullPc);                  // or full detail was refused, and nothing is on its way
        QVERIFY(bench.start(Bench::large({{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        if(memory)QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.workers.size()==2&&IoScheduler::instance().admittedBytes()>1024*768*4,kDeadline);
        else QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));QCOMPARE(bench.workers.size(),2);
        QGuiApplication::clipboard()->setText("before");
        if(memory)QVERIFY(bench.viewer->copyImageBitmap());
        const auto good=Bench::large({{"color","blue"}});
        const auto begun=bench.control.filePath("begun");QVERIFY(QDir().mkpath(begun));
        if(memory) {
            QVERIFY(bench.script(good));
            DecodeClient::testMemory=DecodeClient::MemoryFigures{16*kGiB,8*kMiB,8*kMiB};
            bench.starting=[&](const QString&){if(bench.workers.size()==3)DecodeClient::testMemory=kAmplePc;}; // the one after the refresh
        } else QVERIFY(bench.script(Bench::large({{"tiers",QJsonObject{{"fit",QJsonObject{{"dieAt","attached"}}},
            {"full",QJsonObject{{"markerDir",begun},{"holdMarker",bench.control.filePath("never")}}}}}})));
        if(!memory)DecodeClient::testMemory=kAmplePc;
        bench.applied.clear();scan->release.store(true);
        if(!memory) { // the refresh's Fit dies, and then the full decode that takes its place
            QTRY_VERIFY_WITH_TIMEOUT(bench.workers.size()==4&&QDir(begun).entryList(QDir::Files).size()==1,kDeadline);
            QVERIFY(bench.script(good));bench.workers[3]->kill();
        }
        QTRY_VERIFY2_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->imageTier()=="full",qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));QCOMPARE(bench.applied,QStringList{"full"});
        if(memory)QCOMPARE(QGuiApplication::clipboard()->image().size(),QSize(4096,3072)); // and the copy that waited for it
    }

    // A decoder that has delivered the full photo but lives on: the refresh starts when it is gone, and never beside it.
    void aRefreshWaitsForADecoderThatHasDelivered() {
        Bench bench;auto scan=std::make_shared<Gate>();
        holdFirstScan(bench.hooks,scan,bench.media.path());
        const auto unblock=qScopeGuard([scan]{scan->release.store(true);});
        bool baseline=false;bench.hooks.pending=[&](const fs_watch::Observation& value){baseline=baseline||value.baseline;};
        QVERIFY(bench.start(Bench::large({{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"repeatColor","red"},{"neverEnds",true}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal(),kDeadline);
        QVERIFY(!baseline);QCOMPARE(bench.workers.size(),2);
        const QPointer<QProcess> old=bench.workers.last();
        QVERIFY(old&&old->state()==QProcess::Running);
        QVERIFY(bench.script(Bench::large({{"color","blue"}})));
        scan->release.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(centre(*bench.viewer)==QColor(Qt::blue)&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.workers.size(),3);QCOMPARE(bench.overlaps,0);
    }

    void aLateBaselineThatProvesTheFitLeavesFullRunning() {
        Bench bench;const auto go=bench.control.filePath("go");
        auto scan=std::make_shared<Gate>();
        holdFirstScan(bench.hooks,scan,bench.media.path());
        const auto unblock=qScopeGuard([scan]{scan->release.store(true);});
        bool baseline=false;bench.hooks.pending=[&](const fs_watch::Observation& value){baseline=baseline||value.baseline;};
        QVERIFY(bench.start({}));
        const auto real=fs_watch::sourceToken(fs_watch::probe(fs_watch::native(bench.path("a.jpg"))));
        if(real.isEmpty())QSKIP("This file system gives files no identity, so nothing can be proven.");
        QVERIFY(bench.script(Bench::large({{"sourceToken",real},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(bench.workers.size(),2,kDeadline);
        const QPointer<QProcess> full=bench.workers.last();
        scan->release.store(true);
        QTRY_VERIFY_WITH_TIMEOUT(baseline,kDeadline);
        QCOMPARE(bench.workers.size(),2);QVERIFY(full&&full->state()==QProcess::Running);
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.workers.size(),2);
    }

    // ---- a photo that was pinned while it was still scaled ----

    void aPinnedPhotoGetsItsFullDetail() {
        Bench bench;QVERIFY(bench.pinFitAndLeave());
        // Its own window: the view that the user has set there must not move.
        ImageCanvas canvas;canvas.setSize({600,400});
        const auto before=bench.reference();
        QVERIFY(before.isScaled());QCOMPARE(int(before.tier),int(DecodeTier::Fit));
        canvas.setPhoto(before);canvas.rotateClockwise();canvas.zoomAt(1.7,120,90);canvas.panBy(23,-11);
        const auto view=canvas.viewState();const auto seen=canvas.visibleImageRect();
        connect(bench.viewer.get(),&ViewerController::referenceChanged,&canvas,[&]{canvas.setPhoto(bench.reference());});
        QTRY_VERIFY_WITH_TIMEOUT(bench.referenceIsWhole()&&bench.done("b.jpg"),kDeadline);
        const auto after=bench.reference();
        QCOMPARE(after.pixels.pixelColor(2000,1500),QColor(Qt::red));QCOMPARE(int(after.tier),int(DecodeTier::Full));
        QVERIFY(after.samePhoto(before)&&after.refines(before)); // so the canvas at rest keeps the pixels it has
        QCOMPARE(canvas.photo().cacheKey(),after.cacheKey());
        QCOMPARE(canvas.viewState(),view);QCOMPARE(canvas.visibleImageRect(),seen);
        QCOMPARE(bench.held.size(),1);
        QCOMPARE(centre(*bench.viewer),QColor(Qt::blue)); // the photo on screen has nothing to do with it
    }

    void thePinOfTheOutputGetsItsFullDetail() {
        Bench bench;QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"color","red"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("go")}}}}}}}}}})));
        auto& manager=*bench.viewer->displayManager();
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.workers.size()==2&&bench.viewer->fileCount()==3,kDeadline);
        manager.pinCurrentImage();manager.setPresentationMode("mirror"); // still kept, but the output shows something else
        QCOMPARE(manager.scaledHeld().size(),1);
        QVERIFY(write(bench.control.filePath("go"),"1"));
        bench.viewer->next();
        QSignalSpy paths(&manager,&DisplayManager::pinnedPathChanged);
        QTRY_VERIFY_WITH_TIMEOUT(manager.scaledHeld().isEmpty()&&bench.done("b.jpg"),kDeadline);
        QCOMPARE(manager.pinnedPath(),bench.path("a.jpg"));QCOMPARE(manager.presentationModeString(),QString("mirror"));QCOMPARE(paths.count(),0);
    }

    // Pinned at the first step, then its own full detail comes: they share the pixels, so both fit where two would not.
    void aPinSurvivesItsOwnFullDetail_data() {
        QTest::addColumn<QSize>("size");QTest::addColumn<int>("edge");
        QTest::newRow("61 MP, view 1900")<<QSize(9504,6336)<<1900;QTest::newRow("61 MP, view 3840")<<QSize(9504,6336)<<3840;
    }
    void aPinSurvivesItsOwnFullDetail() {
        QFETCH(QSize,size);QFETCH(int,edge);
        Bench bench;DecodeLadder::instance().viewEdge=edge;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start({{"width",size.width()},{"height",size.height()},{"scales",true},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}}));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.workers.size()==2,kDeadline);
        QVERIFY(bench.viewer->pinReference());QVERIFY(bench.reference().isScaled());
        QSignalSpy shed(bench.viewer->displayManager(),&DisplayManager::referenceShed);
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));
        QCOMPARE(shed.count(),0);QCOMPARE(bench.reference().pixels.size(),size);
    }

    // A pinned photo that the user zooms is decoded beside the photo on screen, but only with memory for both.
    void aPinnedPhotoCountsTheOtherDecoders() {
        const quint64 whole=quint64(4096)*3072*4;
        Bench bench;const auto wait=bench.control.filePath("wait");
        QVERIFY(bench.pinFitAndLeave({},{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",wait}}}}}}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("b.jpg")&&bench.decodeRunning()&&IoScheduler::instance().admittedBytes()>=qint64(whole),kDeadline);
        QVERIFY(bench.held.isEmpty());
        DecodeLadder::instance().memoryLimit=whole*6;                       // enough for either of them, not for both
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());canvas.actualSize();
        QTRY_VERIFY_WITH_TIMEOUT(!bench.held.isEmpty()&&!bench.heldRunning(),kDeadline);
        QVERIFY(bench.reference().isScaled());QVERIFY(bench.decodeRunning());
        QVERIFY(write(wait,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg")&&bench.viewer->imageTier()=="full"&&bench.referenceIsWhole(),kDeadline);
    }

    // Somebody who compares many photos with a pinned one steps all the time.
    void thePinnedPhotoGetsThereBetweenSteps() {
        Bench bench;const auto wait=bench.control.filePath("wait");
        QVERIFY(bench.pinFitAndLeave({{"holdMarker",wait}}));
        for(int i=0;i<2;++i) { // every step goes first
            QTRY_VERIFY_WITH_TIMEOUT(bench.held.size()==i+1&&bench.heldRunning(),kDeadline);
            const auto name=i?"b.jpg":"c.jpg";
            const auto stopped=bench.held.last();
            if(i)bench.viewer->previous();else bench.viewer->next();
            QTRY_VERIFY_WITH_TIMEOUT(bench.shows(name)&&bench.viewer->imageFinal(),kDeadline);
            QTRY_VERIFY_WITH_TIMEOUT(!stopped,kDeadline);
        }
        QTRY_VERIFY_WITH_TIMEOUT(bench.held.size()==3&&bench.heldRunning(),kDeadline);
        bench.viewer->next(); // stopped twice: this one runs on, and the step does not wait for it
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("c.jpg")&&bench.viewer->imageFinal(),kDeadline);
        QCOMPARE(bench.held.size(),3);QVERIFY(bench.heldRunning());QVERIFY(!bench.referenceIsWhole());
        QVERIFY(write(wait,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.referenceIsWhole(),kDeadline);
        QCOMPARE(bench.held.size(),3);
    }

    void aReleasedPhotoIsNotDecodedToTheEnd() {
        Bench bench;QVERIFY(bench.pinFitAndLeave({{"holdMarker",bench.control.filePath("never")}}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.heldRunning()&&bench.viewer->imageFinal(),kDeadline);
        bench.viewer->clearReference();
        QTRY_VERIFY_WITH_TIMEOUT(!bench.heldRunning()&&bench.done("b.jpg"),10000); // well before the decoder's own deadline of 15 s
        QCOMPARE(bench.held.size(),1);
    }

    void thePinnedPhotoGoesBeforeTheNeighbours() {
        Bench bench;
        QVERIFY(write(bench.control.filePath("near.jpg"),"generated"));
        const std::filesystem::path neighbour(bench.control.filePath("near.jpg").toStdWString());
        bench.hooks.discover=[neighbour](int,std::stop_token)->std::optional<std::filesystem::path>{return neighbour;};
        QVERIFY(bench.pinFitAndLeave());
        bench.viewer->setBoundaryMode("continue");
        QTRY_VERIFY_WITH_TIMEOUT(bench.purposes.contains("prefetch"),kDeadline);
        QVERIFY2(bench.purposes.indexOf("held")>=0&&bench.purposes.indexOf("held")<bench.purposes.indexOf("prefetch"),qPrintable(bench.purposes.join(' ')));
        QVERIFY(bench.referenceIsWhole());
    }

    void zoomingThePinnedPhotoPutsItFirst() {
        Bench bench;const auto wait=bench.control.filePath("wait"),never=bench.control.filePath("never");
        QVERIFY(bench.pinFitAndLeave({{"holdMarker",wait}},{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",never}}}}}}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("b.jpg"),kDeadline);
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());
        QVERIFY(bench.held.isEmpty()); // b.jpg still waits for its own full detail, which never comes here
        canvas.actualSize();
        QTRY_VERIFY_WITH_TIMEOUT(bench.heldRunning(),kDeadline);
        QVERIFY(!bench.viewer->imageFinal());
        bench.viewer->next(); // and no step stops it
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("c.jpg"),kDeadline);
        QCOMPARE(bench.held.size(),1);QVERIFY(bench.heldRunning());
        QVERIFY(write(wait,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.referenceIsWhole(),kDeadline);
        QVERIFY(!bench.viewer->imageFinal());
    }

    void aPinnedPhotoWhoseFileChangedStaysAsItWas_data() {
        QTest::addColumn<QJsonObject>("fit");QTest::addColumn<QJsonObject>("now");QTest::addColumn<bool>("same");
        const QJsonObject unproven{{"sourceToken",""},{"fileStamp","9:1"}};
        QTest::newRow("proven, changed")<<QJsonObject{}<<QJsonObject{{"sourceToken",token('b')},{"color","green"}}<<false;
        QTest::newRow("another size")<<QJsonObject{}<<QJsonObject{{"width",4000}}<<false;
        QTest::newRow("unproven, changed")<<unproven<<QJsonObject{{"sourceToken",""},{"fileStamp","9:2"},{"color","green"}}<<false;
        QTest::newRow("unproven, the same size and time")<<unproven<<unproven<<true;
        QTest::newRow("gone")<<QJsonObject{}<<QJsonObject{{"dieAt","attached"}}<<false;
    }
    void aPinnedPhotoWhoseFileChangedStaysAsItWas() {
        QFETCH(QJsonObject,fit);QFETCH(QJsonObject,now);QFETCH(bool,same);
        Bench bench;
        QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"color","red"},{"tiers",QJsonObject{{"fit",fit},{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("a.jpg")&&bench.workers.size()==2&&bench.viewer->fileCount()==3&&IoScheduler::instance().admittedBytes()>1024*768*4,kDeadline);
        QVERIFY(bench.viewer->pinReference());const auto before=bench.reference();
        QVERIFY(bench.script(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"color","red"},{"tiers",QJsonObject{{"full",now}}}}}}}})));
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.held.size()==1&&!bench.heldRunning()&&bench.done("b.jpg"),kDeadline);
        QCOMPARE(bench.referenceIsWhole(),same);
        QCOMPARE(bench.reference().pixels.pixelColor(500,300),QColor(Qt::red));
        if(same)return;
        QCOMPARE(bench.reference().cacheKey(),before.cacheKey());
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("c.jpg"),kDeadline);
        QCOMPARE(bench.held.size(),1); // it is not tried again and again
    }

    void aPinnedPhotoWaitsForMemory_data() {
        QTest::addColumn<bool>("budget");QTest::newRow("free memory")<<false;QTest::newRow("image budget")<<true;
    }
    void aPinnedPhotoWaitsForMemory() {
        QFETCH(bool,budget);
        const qint64 whole=qint64(4096)*3072*4,limit=DisplayManager::imageBudgetBytes();
        const auto restore=qScopeGuard([limit]{DisplayManager::setImageBudgetBytes(limit);});
        Bench bench;auto& ladder=DecodeLadder::instance();ladder.memoryRetryMs=50;const auto plenty=ladder.memoryLimit;
        // The other photos are small, so that they are complete with the memory there is.
        QVERIFY(bench.pinFitAndLeave({},{{"width",800},{"height",600}}));
        if(budget)DisplayManager::setImageBudgetBytes(whole);else ladder.memoryLimit=quint64(whole)*4;
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());
        const auto status=bench.viewer->status();
        canvas.actualSize();
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->status(),kNoRoomForFull,kDeadline);
        // The attempt that the zoom asked for runs first, and is refused. Only a new try can bring the photo after that.
        bool attempted=false;QTimer::singleShot(0,bench.viewer.get(),[&]{attempted=true;});
        QTRY_VERIFY_WITH_TIMEOUT(attempted,kDeadline);
        QVERIFY(bench.held.isEmpty());QVERIFY(bench.reference().isScaled());
        if(budget)DisplayManager::setImageBudgetBytes(limit);else ladder.memoryLimit=plenty;
        QTRY_VERIFY_WITH_TIMEOUT(bench.referenceIsWhole(),kDeadline); // by itself
        QCOMPARE(bench.viewer->status(),status);
    }

    // The output keeps one photo of 45 MP; the reference is the next one, opened at its first step. Both in full don't fit.
    void aReferenceKeepsItsFirstStepBesideTheOutput_data() {
        QTest::addColumn<bool>("pinned");QTest::newRow("output pinned")<<true;QTest::newRow("output held")<<false;
    }
    void aReferenceKeepsItsFirstStepBesideTheOutput() {
        QFETCH(bool,pinned);
        Bench bench;const auto go=bench.control.filePath("go");
        QVERIFY(bench.start({{"width",8192},{"height",5464},{"scales",true},{"files",QJsonObject{{"b.jpg",QJsonObject{{"color","blue"},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}}}}}}));
        auto& manager=*bench.viewer->displayManager();
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->fileCount()==3,kDeadline);
        QVERIFY(manager.openPresentation());
        if(pinned)manager.pinCurrentImage();else manager.setRoutingPolicy({{"followSelection",false}});
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("b.jpg"),kDeadline);
        QVERIFY(bench.viewer->pinReference());QVERIFY(bench.reference().isScaled());
        QSignalSpy shed(&manager,&DisplayManager::referenceShed);
        QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));
        QCOMPARE(shed.count(),0);QVERIFY(bench.reference().isScaled());
        QVERIFY(manager.retainedImageBytes()<=DisplayManager::imageBudgetBytes());
        QVERIFY2(bench.viewer->status().startsWith("The reference shows a smaller version"),qPrintable(bench.viewer->status()));
        if(pinned)manager.unpin();else manager.setRoutingPolicy({{"followSelection",true}});
        QTRY_VERIFY_WITH_TIMEOUT(!bench.reference().isNull()&&!bench.reference().isScaled(),kDeadline); // by itself, now that there is room
        QTRY_VERIFY2_WITH_TIMEOUT(!bench.viewer->status().startsWith("The reference shows"),qPrintable(bench.viewer->status()),kDeadline);
        QCOMPARE(shed.count(),0);
    }

    // The same, and then there is room, or the output takes the photo of the reference, whose whole pixels are there.
    void aReferenceGetsFullDetailWhenThereIsRoom_data() {
        QTest::addColumn<QString>("how");
        for(const char* how:{"unpin","pin the photo on screen","mirror","compare","step on","step on and pin the next"})QTest::newRow(how)<<how;
    }
    void aReferenceGetsFullDetailWhenThereIsRoom() {
        QFETCH(QString,how);
        Bench bench;const auto go=bench.control.filePath("go");DecodeLadder::instance().memoryRetryMs=100;
        QVERIFY(bench.start({{"width",8192},{"height",5464},{"scales",true},{"files",QJsonObject{{"c.jpg",QJsonObject{{"width",800},{"height",600},{"sourceToken",token('c')}}},
            {"b.jpg",QJsonObject{{"color","blue"},{"sourceToken",token('b')},{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",go}}}}}}}}}}));
        auto& manager=*bench.viewer->displayManager();
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&bench.viewer->fileCount()==3,kDeadline);
        QVERIFY(manager.openPresentation());manager.pinCurrentImage();
        bench.viewer->next();QTRY_VERIFY_WITH_TIMEOUT(bench.shows("b.jpg"),kDeadline);
        QVERIFY(bench.viewer->pinReference());QVERIFY(write(go,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        QVERIFY(bench.reference().isScaled());QCOMPARE(bench.viewer->imageTier(),QString("full"));
        if(how=="unpin")manager.unpin();
        else if(how=="pin the photo on screen")bench.viewer->pinPresentationImage();
        else if(how=="mirror")manager.setPresentationMode("mirror");
        else if(how=="compare")manager.compareWithPinnedOrPrevious();
        else {
            bench.viewer->next();QTRY_VERIFY_WITH_TIMEOUT(bench.done("c.jpg"),kDeadline);
            if(how=="step on")manager.unpin();else bench.viewer->pinPresentationImage();
        }
        QTRY_VERIFY2_WITH_TIMEOUT(!bench.reference().isNull()&&!bench.reference().isScaled(),"the reference stays soft although there is room",kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(!bench.viewer->status().startsWith("The reference shows"),kDeadline);
        QVERIFY(manager.retainedImageBytes()<=DisplayManager::imageBudgetBytes());
    }

    // The next photo can't be opened. The pinned one before it still gets its full detail.
    void aPinnedPhotoBesideOneThatFails() {
        Bench bench;QVERIFY(bench.pinFitAndLeave({},{{"dieAt","attached"}}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->fileName()=="b.jpg"&&!bench.viewer->loading()&&!bench.viewer->imageReady(),kDeadline);
        QTRY_VERIFY2_WITH_TIMEOUT(bench.referenceIsWhole(),"the pinned photo stays soft",kDeadline);
    }

    // A pinned photo is not on screen, so it waits for memory that is free, also when that is gone by the time it is asked for.
    void aPinnedPhotoTakesOnlySpareMemory_data() {
        QTest::addColumn<bool>("late");QTest::newRow("before it starts")<<false;QTest::newRow("after it started")<<true;
    }
    void aPinnedPhotoTakesOnlySpareMemory() {
        QFETCH(bool,late);
        Bench bench;DecodeLadder::instance().memoryRetryMs=50;const MemoryScope memory(late?kAmplePc:kBusyPc);
        if(late)bench.starting=[](const QString& purpose){if(purpose=="held")DecodeClient::testMemory=kBusyPc;};
        QVERIFY(bench.pinFitAndLeave());
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);QCOMPARE(bench.viewer->imageTier(),QString("full")); // enough for this one
        if(late)QTRY_VERIFY_WITH_TIMEOUT(bench.purposes.contains("held")&&!bench.heldRunning(),kDeadline);
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());canvas.actualSize();
        QTRY_COMPARE_WITH_TIMEOUT(bench.viewer->status(),kNoRoomForFull,kDeadline);
        QCOMPARE(bench.purposes.count("held"),late?1:0);QVERIFY(bench.reference().isScaled());
        bench.starting={};DecodeClient::testMemory=kAmplePc;
        QTRY_VERIFY_WITH_TIMEOUT(bench.referenceIsWhole(),kDeadline);        // by itself, and the message goes
        QVERIFY2(!bench.viewer->status().contains("memory"),qPrintable(bench.viewer->status()));
    }

    // The photo on screen takes the memory back from a pinned one that runs on beside it.
    void thePhotoOnScreenTakesTheMemory() {
        Bench bench;const auto wait=bench.control.filePath("wait");
        QVERIFY(bench.pinFitAndLeave({{"holdMarker",wait}}));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg")||bench.heldRunning(),kDeadline);
        ImageCanvas canvas;canvas.setSize({600,400});canvas.setPhoto(bench.reference());canvas.actualSize();
        QTRY_VERIFY_WITH_TIMEOUT(bench.heldRunning()&&IoScheduler::instance().admittedBytes()>=qint64(4096)*3072*4,kDeadline);
        const auto first=bench.held.last();
        DecodeLadder::instance().memoryLimit=quint64(4096)*3072*4*5; // for one whole photo beside the one on screen
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.shows("c.jpg"),kDeadline);
        QTRY_VERIFY_WITH_TIMEOUT(!first,kDeadline);
        QVERIFY(write(wait,"1"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageFinal()&&bench.referenceIsWhole(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("full"));
    }

    void heldPhotosTakeOnlyTheirOwnPixels() {
        const auto make=[](quint64 identity,DecodeTier tier,const char* contents) {
            QImage pixels(tier==DecodeTier::Full?QSize(80,60):QSize(8,6),QImage::Format_RGBA8888);pixels.fill(Qt::red);
            glancelot::PhotoImage photo(pixels,{80,60},identity,identity,tier);photo.sourceToken=contents;return photo;
        };
        const qint64 whole=80*60*4,part=8*6*4,limit=DisplayManager::imageBudgetBytes();
        const auto restore=qScopeGuard([limit]{DisplayManager::setImageBudgetBytes(limit);});
        DisplayManager manager;
        QVERIFY(manager.setReferenceImage("a",make(1,DecodeTier::Fit,"a"),1));
        manager.pinPhoto("b",make(2,DecodeTier::Fit,"b"),2);
        manager.updatePhoto("c",make(3,DecodeTier::Full,"c"),3);
        QCOMPARE(manager.scaledHeld().size(),2);
        QVERIFY(!manager.refineHeld(make(4,DecodeTier::Full,"d"))); // nobody's
        QVERIFY(!manager.refineHeld(make(4,DecodeTier::Fit,"a")));  // no more than there is
        DisplayManager::setImageBudgetBytes(2*whole+part-1);
        QVERIFY(!manager.scaledHeld().first().fits);QVERIFY(!manager.refineHeld(make(4,DecodeTier::Full,"a")));
        DisplayManager::setImageBudgetBytes(2*whole+part);
        QVERIFY(manager.scaledHeld().first().fits);QVERIFY(manager.refineHeld(make(4,DecodeTier::Full,"a")));
        QCOMPARE(manager.referencePhoto().pixels.width(),80);QCOMPARE(manager.referencePhoto().identity,quint64(1)); // the canvas keeps its view
        QCOMPARE(manager.scaledHeld().size(),1);QCOMPARE(manager.scaledHeld().first().path,QString("b"));
        QVERIFY(manager.retainedImageBytes()<=DisplayManager::imageBudgetBytes());
        // Coming back to a photo serves its pin without another decode.
        DisplayManager::setImageBudgetBytes(limit);
        manager.updatePhoto("b",make(5,DecodeTier::Full,"b"),5);
        QVERIFY(manager.scaledHeld().isEmpty());
    }

    // ---- the rest of the contract's list, with the ladder on ----

    void aFitThatComesTwiceAndNeverEnds() {
        Bench bench;bench.hooks.foregroundDeadlineMs=3000;
        QVERIFY(bench.start(Bench::large({{"color","red"},{"tiers",QJsonObject{{"fit",QJsonObject{{"repeatColor","blue"},{"neverEnds",true}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.viewer->imageFinal()&&bench.idle(),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.workers.size(),2);
    }

    // The file changes under the photo on screen: a new Fit shows although the Full of the old contents was there, and however
    // often it is written, one observation starts at most one refresh.
    void aRewrittenFileStartsOverOncePerObservation() {
        Bench bench;int observations=0;
        bench.hooks.pending=[&](const fs_watch::Observation&){++observations;};
        QVERIFY(bench.start(Bench::large({{"color","red"}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg")&&observations>0,kDeadline);
        const auto fits=[&]{int count=0;for(const auto& arguments:bench.arguments)if(arguments.contains("fit"))++count;return count;};
        const int before=fits(),seen=observations;
        bench.applied.clear();
        QVERIFY(bench.script(Bench::large({{"color","blue"},{"sourceToken",token('b')}})));
        for(int i=0;i<20;++i)QVERIFY(write(bench.path("a.jpg"),QByteArray("rewritten ")+QByteArray(i+1,'x')));
        QTRY_VERIFY_WITH_TIMEOUT(centre(*bench.viewer)==QColor(Qt::blue)&&bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.applied.first(),QString("fit"));QCOMPARE(bench.applied.last(),QString("full"));
        QVERIFY2(fits()-before>=1&&fits()-before<=observations-seen,qPrintable(QString("%1 refreshes, %2 observations").arg(fits()-before).arg(observations-seen)));
    }

    // Main.qml's slideshowStep() calls next() as soon as these three hold. It does not wait for full detail.
    void aSlideshowStepDuringRefinement() {
        Bench bench;
        QVERIFY(bench.start(Bench::large({{"files",QJsonObject{{"a.jpg",QJsonObject{{"tiers",QJsonObject{{"full",QJsonObject{{"holdMarker",bench.control.filePath("never")}}}}}}},{"b.jpg",QJsonObject{{"color","blue"}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&!bench.viewer->loading()&&!bench.viewer->navigating()&&bench.workers.size()==2&&bench.viewer->fileCount()==3,kDeadline);
        QVERIFY(!bench.viewer->imageFinal());
        const auto full=bench.workers.last();
        bench.viewer->next();
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("b.jpg"),kDeadline);
        QVERIFY(!full);QCOMPARE(centre(*bench.viewer),QColor(Qt::blue));
    }

    // The shared decode memory is really taken here: the Fit has room, the whole photo has none until the other job ends.
    void fullWaitsForTheMemoryOfOtherJobs() {
        auto& scheduler=IoScheduler::instance();
        Bench bench;QVERIFY(bench.start(Bench::large()));
        const auto id=glancelot::allocateIoJobId();
        const auto release=qScopeGuard([&]{scheduler.release(id);});
        QVERIFY(scheduler.tryAdmit(id,JobPriority::Foreground,scheduler.memoryLimit()-qint64(4096)*3072*4+1,bench.path("c.jpg")));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.viewer->imageReady()&&bench.workers.size()==2&&!bench.decodeRunning(),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));QVERIFY(!bench.viewer->imageFinal());
        scheduler.release(id);
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.applied,(QStringList{"fit","full"}));QCOMPARE(bench.workers.size(),3);
    }

    // Opening the output asks for the picture again. A scaled one keeps its tier and the size of its photo.
    void aFitPublishedAgainIsStillAFit() {
        Bench bench;
        QVERIFY(bench.start(Bench::large({{"tiers",QJsonObject{{"full",QJsonObject{{"dieAt","attached"}}}}}})));
        bench.viewer->open(bench.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(bench.done("a.jpg"),kDeadline);
        QCOMPARE(bench.viewer->imageTier(),QString("fit"));
        auto& manager=*bench.viewer->displayManager();
        QSignalSpy routed(&manager,&DisplayManager::imageRouted);
        emit manager.currentImageRequested();
        QCOMPARE(routed.count(),1);
        manager.pinCurrentImage();
        QCOMPARE(manager.scaledHeld().size(),1);const auto photo=manager.scaledHeld().first().photo;
        QCOMPARE(int(photo.tier),int(DecodeTier::Fit));QCOMPARE(photo.size(),QSize(4096,3072));QCOMPARE(photo.pixels.size(),QSize(1024,768));
    }

    // ---- the second display ----

    void theOutputNeverGoesDownATier() {
        DisplayManager manager;QSignalSpy routed(&manager,&DisplayManager::imageRouted);
        QImage scaled(8,6,QImage::Format_RGBA8888),whole(80,60,QImage::Format_RGBA8888);scaled.fill(Qt::red);whole.fill(Qt::blue);
        manager.updateImage("a",scaled,5,DecodeTier::Fit,{80,60});QCOMPARE(routed.count(),1);
        manager.updateImage("a",whole,5,DecodeTier::Full,{80,60});QCOMPARE(routed.count(),2);
        manager.updateImage("a",scaled,5,DecodeTier::Fit,{80,60});QCOMPARE(routed.count(),2);  // late
        manager.updateImage("a",whole,5,DecodeTier::Full,{80,60});QCOMPARE(routed.count(),3); // published again
        manager.updateImage("b",scaled,6,DecodeTier::Fit,{80,60});QCOMPARE(routed.count(),4);  // a new photo starts over
        manager.updateImage("a",whole,5,DecodeTier::Full,{80,60});QCOMPARE(routed.count(),4);
        manager.updateImage({},{},6);QCOMPARE(routed.count(),5);                               // cleared, then tried again
        manager.updateImage("b",scaled,6,DecodeTier::Fit,{80,60});QCOMPARE(routed.count(),6);
    }
};

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QGuiApplication app(argc,argv);
    DecodeTierTests tests;
    return QTest::qExec(&tests,argc,argv);
}
#include "decode_tier_tests.moc"
