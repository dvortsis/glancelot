#include "decode_client.hpp"
#include "decode_ladder.hpp"
#include "decoder_ahead.hpp"
#include "fs_source_token.hpp"
#include "opened_online.hpp"
#include "../worker/decode_protocol.hpp"
#include <QColorSpace>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace glancelot::detail {
namespace {
bool echoes(const QJsonObject& message,DecodeTier tier) {
    return message.value("tier").toString()==QLatin1String(decodeTierName(tier).data());
}
// The whole photo's size, or nothing if it is out of bounds.
std::optional<QSize> sourceSize(const QJsonObject& message) {
    const qint64 width=message.value("sourceWidth").toInteger(-1),height=message.value("sourceHeight").toInteger(-1);
    if(width<=0||height<=0||width>DecodeClient::kMaxEdge||height>DecodeClient::kMaxEdge)return std::nullopt;
    return QSize(int(width),int(height));
}
}

DecodeClient::DecodeClient(QObject* owner,std::function<quint64()> generation,std::function<void()> ioChanged)
    : owner(owner),currentGeneration(std::move(generation)),ioChanged(std::move(ioChanged)) {
    copyThread.setMaxThreadCount(1);
    deadline.setSingleShot(true);deadline.setInterval(kDefaultDeadlineMs);
    QObject::connect(&deadline,&QTimer::timeout,owner,[this]{
        const auto keep=handlers;
        if(keep->timedOut)keep->timedOut();
    });
}

QString DecodeClient::defaultProgram() {
    QString program=QCoreApplication::applicationDirPath()+"/glancelot-decoder";
#ifdef Q_OS_WIN
    program+=".exe";
#endif
    return program;
}

QStringList DecodeClient::workerArguments(const Request& request) {
    if(request.revisionOnly)return request.leadingArguments+QStringList{"--source-revision",request.file};
    QStringList first=request.leadingArguments;
    if(const auto opened=OpenedOnline::version(request.file);!opened.isEmpty())first<<"--opened"<<opened;
    if(request.edge>0)return first+QStringList{"--tier",QLatin1String(decodeTierName(request.tier).data()),"--edge",QString::number(request.edge),request.file};
    if(request.tier==DecodeTier::Preview)return first+QStringList{"--tier","preview",request.file};
    return first+QStringList{request.file};
}

std::optional<QString> DecodeClient::responseSourceToken(const QJsonObject& message) {
    const auto value=message.value("sourceToken");
    if(!value.isString())return std::nullopt;
    const auto token=value.toString();
    if(!token.isEmpty()&&!fs_watch::validSourceToken(token))return std::nullopt;
    return token;
}

void DecodeClient::start(Request next,Handlers nextHandlers) {
    // Retires what is still running, with its lease and buffers, and forgets output left over from a session that ended.
    cancel(process?ioChanged:std::function<void()>{});
    request=std::move(next);
    handlers=std::make_shared<const Handlers>(std::move(nextHandlers));
    waited=Waited::None;
    launch(true);
}

// The one that waited can have ended unnoticed, and nobody has heard of this photo's file then. So its request goes to a fresh
// decoder, once, before anything is said about the photo.
bool DecodeClient::replaceWaiting(const QProcess* candidate) {
    if(!owns(candidate)||waited!=Waited::Silent)return false;
    cancel(ioChanged);
    waited=Waited::Replaced;
    launch(false);
    return true;
}

void DecodeClient::launch(bool takeWaiting) {
    const bool scaled=request.edge>0&&!request.revisionOnly;
    auto* ready=takeWaiting&&request.ahead&&scaled&&request.program.isEmpty()&&request.leadingArguments.isEmpty()?request.ahead->take(request.file,owner):nullptr;
    process=ready?ready:new QProcess(owner);
    if(ready)waited=Waited::Silent;
    if(!ready)process->setStandardErrorFile(QProcess::nullDevice()); // bound memory even if a codec floods diagnostics
    auto* candidate=process;
    if(request.admitBeforeStart) {
        auto admission=admitIoJob(request.priority,0,request.file);
        if(!current(candidate))return;
        if(!admission){fail(DecodeFailure::Admission);return;}
        lease=std::move(admission);
        if(ioChanged)ioChanged();
        if(!owns(candidate))return;
    }
    QObject::connect(candidate,&QProcess::started,owner,[this,candidate]{
        if(!current(candidate))return;
        const auto keep=handlers;
        if(keep->started)keep->started(candidate);
    });
    QObject::connect(candidate,&QProcess::readyReadStandardOutput,owner,[this,candidate]{readOutput(candidate);});
    QObject::connect(candidate,&QProcess::errorOccurred,owner,[this,candidate](QProcess::ProcessError error){
        if(!current(candidate)||replaceWaiting(candidate))return;
        const auto keep=handlers;
        if(keep->processError)keep->processError(error);
    });
    QObject::connect(candidate,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),owner,[this,candidate](int code,QProcess::ExitStatus exit){
        if(!current(candidate)||replaceWaiting(candidate))return;
        deadline.stop(); // nothing is left to time out, whether or not the caller is waiting for this session
        const auto finish=[this,candidate,code,exit] {
            lease.reset();
            process=nullptr;transfer.reset();admittedBytes=admittedHeld=admittedShare=0;candidate->deleteLater();
            const auto keep=handlers;
            if(keep->exited)keep->exited(code,exit);
        };
        if(copying)ended=finish; // it had already finished its picture, which comes first
        else finish();
    });
    deadline.start();
    if(ready) {
        candidate->write(DecoderAhead::requestLine(workerArguments(request)));
        QMetaObject::invokeMethod(owner,[this,candidate,mine=session] { // as from a process that starts now
            if(mine!=session||!current(candidate))return;
            const auto keep=handlers;
            if(keep->started)keep->started(candidate);
        },Qt::QueuedConnection);
        return;
    }
    candidate->start(request.program.isEmpty()?defaultProgram():request.program,workerArguments(request));
}

void DecodeClient::cancel(std::function<void()> released) {
    deadline.stop();
    ++session;copying=false;ended={};
    if(process) {
        retireIoProcess(std::exchange(process,nullptr),std::move(lease),owner,std::move(released),
            std::move(transfer));
    }
    else lease.reset();
    transfer.reset();admittedBytes=admittedHeld=admittedShare=0;output.clear();
}

void DecodeClient::acknowledge() {
    if(process&&process->state()==QProcess::Running)process->write("ok\n");
}

void DecodeClient::fail(DecodeFailure failure,const QString& detail) {
    const auto keep=handlers;
    if(keep->failed)keep->failed(failure,detail);
}

void DecodeClient::readOutput(QProcess* candidate) {
    const auto keep=handlers;
    if(keep->outputReady)keep->outputReady();
    if(!current(candidate))return;
    output+=candidate->readAllStandardOutput();
    if(output.size()>kMaxControlBytes){fail(DecodeFailure::ControlLimit);return;}
    while(output.contains('\n')) {
        const auto newline=output.indexOf('\n');
        const auto line=output.left(newline);output.remove(0,newline+1);
        // Counted only now: if the fresh one had ended without an answer too, it would have been the file's fault.
        if(waited==Waited::Replaced)request.ahead->failed();
        waited=waited==Waited::Silent||waited==Waited::Answered?Waited::Answered:Waited::None;
        QJsonParseError parse;
        const auto document=QJsonDocument::fromJson(line,&parse);
        const auto message=document.object();
        if(parse.error!=QJsonParseError::NoError||!document.isObject()){fail(DecodeFailure::InvalidResponse);return;}
        // Before anything else, an error included: a worker of another version refuses arguments it doesn't know.
        if(message.value("protocol").toInt()!=kDecodeProtocolVersion){fail(DecodeFailure::ProtocolMismatch);return;}
        const auto phase=message.value("phase").toString();
        if(phase=="error"){fail(DecodeFailure::WorkerError,message.value("error").toString());return;}
        if(request.revisionOnly) {
            const auto source=responseSourceToken(message);
            if(phase!="revision"||!source){fail(DecodeFailure::InvalidRevision);return;}
            keep->revision(*source);
            return;
        }
        if(copying){fail(DecodeFailure::UnknownResponse);return;} // it has nothing more to say
        if(phase=="probe") {
            if(!probe(candidate,message))return;
        } else if(phase=="decoded") {
            const auto source=responseSourceToken(message);
            if(!source){fail(DecodeFailure::InvalidSourceToken);return;}
            const int width=message.value("width").toInt(),height=message.value("height").toInt(),stride=message.value("stride").toInt();
            const auto whole=sourceSize(message);
            if(transfer&&(!echoes(message,admittedTier)||!whole||*whole!=admittedSource||message.value("final").toBool(admittedEdge>0)!=(admittedEdge==0)||
               (admittedEdge>0&&std::max(width,height)>admittedEdge))) {
                fail(DecodeFailure::InvalidTier);return;
            }
            if(!transfer||width<=0||height<=0||width>kMaxEdge||height>kMaxEdge||stride!=width*4||
               qint64(stride)*height!=admittedBytes||admittedBytes>transfer->size()||
               QSize(width,height)!=admittedSize) {
                fail(DecodeFailure::InvalidGeometry);return;
            }
            // The worker finished writing before it sent this message, so there is nothing to lock (see transfer_segment.hpp).
            Result result{{},*source,message,admittedTier,admittedEdge,admittedSource,pictures,admittedHeld};
            const auto copy=[segment=transfer,width,height,stride] {
                return QImage(static_cast<const uchar*>(segment->constData()),width,height,stride,QImage::Format_RGBA8888).copy();
            };
            if(admittedBytes<=kCopyInPlaceBytes) {
                result.pixels=copy();
                deliver(std::move(result));
                return;
            }
            copying=true;
            QtConcurrent::run(&copyThread,copy).then(owner,[this,candidate,mine=session,segment=transfer,result=std::move(result)](QImage pixels) mutable {
                if(mine!=session)return;
                copying=false;
                if(!current(candidate))return;
                result.pixels=std::move(pixels);
                deliver(std::move(result));
                if(mine==session&&ended)std::exchange(ended,{})();
            });
            return;
        } else {fail(DecodeFailure::UnknownResponse);return;}
    }
}

void DecodeClient::deliver(Result result) {
    if(!result.pixels.isNull())result.pixels.setColorSpace(QColorSpace::SRgb);
    const auto keep=handlers;
    auto* ahead=request.ahead;
    if(waited==Waited::Answered)ahead->served();
    keep->decoded(std::move(result));
    if(ahead)ahead->prepareSoon();
}

bool DecodeClient::probe(QProcess* candidate,const QJsonObject& message) {
    const qint64 width=message.value("width").toInteger(),height=message.value("height").toInteger();
    qint64 bytes=message.value("bytes").toInteger();
    const qint64 held=message.value("held").toInteger();
    if(transfer||width<=0||height<=0||width>kMaxEdge||height>kMaxEdge||bytes!=width*height*4||bytes>kMaxPixelBytes||held<0||held>kMaxHeldBytes) {
        fail(DecodeFailure::InvalidAllocation);return false;
    }
    const auto whole=sourceSize(message);
    if(!echoes(message,request.tier)||!whole||(request.edge>0&&std::max(width,height)>request.edge)) {
        fail(DecodeFailure::InvalidTier);return false;
    }
    const auto keep=handlers;
    auto tier=request.tier;int edge=request.edge;
    bool raised=false;
    if(edge>0&&keep->raiseToFull) {
        const bool raise=keep->raiseToFull(Probe{QSize(int(width),int(height)),*whole,message.value("scales").toBool(),held});
        if(!owns(candidate))return false; // the handler ended this session
        raised=raise;
    }
    if(raised) {
        bytes=qint64(whole->width())*whole->height()*4;
        if(bytes>kMaxPixelBytes){fail(DecodeFailure::InvalidAllocation);return false;}
        if(tier==DecodeTier::Fit)tier=DecodeTier::Full;
        edge=0;
    }
    const bool fits=!keep->fits||keep->fits(Need{bytes,held},memoryAllowance(request.priority,held));
    if(!owns(candidate))return false; // so is a refusal: it belongs to the session that asked
    if(!fits){fail(DecodeFailure::Headroom);return false;}
    const qint64 share=bookedBytes(bytes,held);
    auto admission=admitIoJob(request.priority,share,request.file);
    if(!current(candidate))return false;
    if(!admission){fail(DecodeFailure::Admission);return false;}
    lease=std::move(admission);admittedBytes=bytes;admittedHeld=held;admittedShare=share;
    if(ioChanged)ioChanged();
    if(!owns(candidate))return false;
    transfer=std::make_unique<TransferSegment>(newTransferKey());
    if(!transfer->create(bytes)){fail(DecodeFailure::TransferBuffer,transfer->errorString());return false;}
    admittedTier=tier;admittedEdge=edge;admittedSource=*whole;
    pictures=std::clamp(message.value("pictures").toInt(),0,2);
    admittedSize=raised?*whole:QSize(int(width),int(height));
    QJsonObject reply{{"key",transfer->key()}};
    if(edge!=request.edge)reply["tier"]=QLatin1String(decodeTierName(tier).data());
    candidate->write(QJsonDocument(reply).toJson(QJsonDocument::Compact)+'\n');
    return true;
}

}
