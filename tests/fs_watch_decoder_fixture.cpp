// Test-only decoder peer. Generated pixels and bounded control data; no media IO. With "sourceToken":"file" it names the file's own
// revision, and with "color":"file" the picture has the colour whose name is all that the file contains; an empty file is damaged.
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSharedMemory>
#include <QThread>
#include <QImage>
#include <QSize>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../src/app/fs_source_token.hpp"
#include "../src/app/transfer_segment.hpp"
#include "../src/worker/decode_protocol.hpp"

static bool send(QJsonObject object) {
    object["protocol"]=glancelot::detail::kDecodeProtocolVersion;
    const auto bytes=QJsonDocument(object).toJson(QJsonDocument::Compact)+'\n';
    return std::fwrite(bytes.constData(),1,size_t(bytes.size()),stdout)==size_t(bytes.size())&&std::fflush(stdout)==0;
}
static QJsonObject receive() {
    char buffer[8194]{};
    if(!std::fgets(buffer,sizeof(buffer),stdin))return {};
    const QByteArray bytes(buffer);
    if(!bytes.endsWith('\n'))return {};
    return QJsonDocument::fromJson(bytes).object();
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()<4||args[1]!="--fixture-config"||!QFileInfo(args[2]).isAbsolute())return 2;
    QFile control(args[2]);
    if(!control.open(QIODevice::ReadOnly)||control.size()>8192)return 2;
    const auto controls=control.read(8193);if(controls.size()>8192)return 2;
    QJsonParseError error;const auto document=QJsonDocument::fromJson(controls,&error);
    if(error.error!=QJsonParseError::NoError||!document.isObject())return 2;
    const bool revision=args[3]=="--source-revision";
    // --tier fit --edge N, or --tier preview with or without --edge N, as the real worker takes them.
    const QString asked=args[3]=="--tier"?args.value(4):QStringLiteral("full");
    const int edge=asked!="full"&&args.value(5)=="--edge"?args.value(6).toInt():0;
    if(args.size()!=(revision?5:edge>0?8:asked=="preview"?6:4)||(asked=="fit"&&edge<=0))return 2;
    const auto file=args.last();if(!QFileInfo(file).isAbsolute())return 2;
    auto config=document.object();
    const auto overrides=config.value("files").toObject().value(QFileInfo(file).fileName()).toObject();
    for(auto it=overrides.begin();it!=overrides.end();++it)config[it.key()]=it.value();
    if(config.value("sourceToken").toString()==QLatin1String("file"))config["sourceToken"]=fs_watch::probeSourceToken(file);
    if(config.value("color").toString()==QLatin1String("file")) {
        QFile named(file);if(!named.open(QIODevice::ReadOnly))return send({{"phase","error"},{"error","Cannot read this file"}})?1:3;
        const auto colour=QString::fromUtf8(named.read(32)).trimmed();
        if(colour.isEmpty())config["error"]="Image decode failed";else config["color"]=colour;
    }
    const auto token=[&]{return config.value("sourceToken").isUndefined()?QJsonValue("r1:"+QString(64,'a')):config.value("sourceToken");};
    auto pause=[&](const char* key){QThread::msleep(unsigned(qBound(0,config.value(key).toInt(),60000)));};
    if(revision) {
        pause("revisionDelayMs");QJsonObject reply{{"phase","revision"}};
        if(!config.value("omitRevisionToken").toBool())reply["sourceToken"]=config.contains("revisionToken")?config.value("revisionToken"):token();
        return send(reply)?0:3;
    }
    // "tiers":{"fit":{...},"full":{...}} changes any setting for one tier; "fit" is a scaled preview too. "width" and "height" are the whole photo's.
    const auto forTier=[&](const QString& tier){
        const auto own=config.value("tiers").toObject().value(tier).toObject();
        for(auto it=own.begin();it!=own.end();++it)config[it.key()]=it.value();
    };
    forTier(edge>0?QStringLiteral("fit"):asked);
    QString tier=asked;bool scaled=edge>0;
    const auto whole=[&]{return QSize(config.value("width").toInt(32),config.value("height").toInt(24));};
    QSize size=whole();
    if(scaled&&(size.width()>edge||size.height()>edge))size.scale(edge,edge,Qt::KeepAspectRatio);
    if(config.contains("resultWidth"))size=QSize(config.value("resultWidth").toInt(),config.value("resultHeight").toInt());
    const auto describe=[&](QJsonObject message) {
        message["width"]=size.width();message["height"]=size.height();
        message["tier"]=config.value("echoTier").toString(tier);
        message["sourceWidth"]=whole().width();message["sourceHeight"]=whole().height();
        message["format"]=config.value("format").toString();message["orientation"]=config.value("orientation").toInt(1);
        message["final"]=!scaled;message["scales"]=config.value("scales").toBool();
        return message;
    };
    if(config.contains("logFile")) { // one line per decode process, to check order and overlap
        QFile log(config.value("logFile").toString());
        if(!log.open(QIODevice::Append))return 3;
        log.write(QByteArray::number(QCoreApplication::applicationPid())+" "+asked.toUtf8()+" "+QFileInfo(file).fileName().toUtf8()+"\n");
    }
    if(config.contains("error"))return send({{"phase","error"},{"error",config.value("error")}})?1:3;
    if(!send(describe({{"phase","probe"},{"bytes",size.width()*size.height()*4},{"pictures",config.value("pictures").toInt(1)},{"held",config.value("held").toInteger()}})))return 3;
    const auto admission=receive();
    const auto key=admission.value("key").toString();if(key.isEmpty())return 3;
    if(admission.contains("tier")) {
        const QString wanted=asked=="preview"?asked:QStringLiteral("full");
        if(!scaled||admission.value("tier").toString()!=wanted)return 4;
        tier=wanted;scaled=false;forTier(tier);size=whole();
    }
    const int width=size.width(),height=size.height();
    // STACK-CONFIRM R4-B1: "dieAt" ends this process abruptly, as a kill or a crash would, at one point of the transfer. It first
    // takes the lock the old QSharedMemory transport shared with the viewer and never gives it back, so a viewer that goes back
    // to that transport freezes in this fixture's tests. A viewer on TransferSegment never looks at that lock. "holdLock" takes
    // the same lock and carries on, for a process the viewer kills itself. "markerDir" records the key, so a test can check the
    // memory is really gone, and that this point was reached.
    QSharedMemory legacy(key);
    const auto holdLegacyLock=[&]{legacy.attach();legacy.lock();};
    const auto dieAt=[&](const char* point){if(config.value("dieAt").toString()==QLatin1String(point)){holdLegacyLock();std::_Exit(9);}};
    glancelot::detail::TransferSegment memory(key);if(!memory.attach())return 3;
    if(config.contains("markerDir")) {
        QFile marker(config.value("markerDir").toString()+"/"+key);
        if(!marker.open(QIODevice::WriteOnly)||marker.write(file.toUtf8())<=0)return 3;
    }
    dieAt("attached");
    if(config.value("holdLock").toBool())holdLegacyLock();
    pause("decodeDelayMs");
    // Waits until the test creates this file, or until the viewer kills the process.
    if(config.contains("holdMarker"))while(!QFile::exists(config.value("holdMarker").toString()))QThread::msleep(5); // sleep-ok: polls for the file, and the test kills this process
    QImage image(width,height,QImage::Format_RGBA8888);
    image.fill(QColor(config.value("color").toString("red")));
    if(memory.size()<image.sizeInBytes())return 3;
    // Parent owns admission and reads only after this completion frame.
    std::memcpy(memory.data(),image.constBits(),size_t(image.sizeInBytes()));
    if(config.contains("decodedSourceWidth")){config["width"]=config.value("decodedSourceWidth");}
    QJsonObject reply=describe({{"phase","decoded"},{"stride",width*4},{"color",config.value("description").toString("sRGB fixture")},{"tagged",config.value("tagged").toBool()}});
    if(!config.value("omitSourceToken").toBool())reply["sourceToken"]=token();
    const QFileInfo now(file);
    reply["fileStamp"]=config.value("fileStamp").toString(QStringLiteral("%1:%2").arg(now.size()).arg(now.lastModified().toMSecsSinceEpoch()));
    if(config.value("decodedSwapped").toBool()){reply["width"]=height;reply["height"]=width;reply["stride"]=height*4;} // as many bytes, on its side
    if(config.contains("decodedFinal"))reply["final"]=config.value("decodedFinal");
    if(!send(reply))return 3;
    char ack[16]{};bool acknowledged=std::fgets(ack,sizeof(ack),stdin);
    if(config.contains("repeatColor")) { // the same tier once more, in another colour, after the first was taken
        image.fill(QColor(config.value("repeatColor").toString()));std::memcpy(memory.data(),image.constBits(),size_t(image.sizeInBytes()));
        if(!send(reply))return 3;
        acknowledged=std::fgets(ack,sizeof(ack),stdin);
        while(config.value("neverEnds").toBool()&&std::fgets(ack,sizeof(ack),stdin)){}
    }
    dieAt("acknowledged");
    return acknowledged?0:3;
}
