#include "decode_client.hpp"
#include "fs_source_token.hpp"
#include <QColorSpace>
#include <QCoreApplication>
#include <QJsonDocument>
#include <algorithm>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot::detail {

DecodeClient::DecodeClient(QObject* owner,std::function<quint64()> generation,std::function<void()> ioChanged)
    : owner(owner),currentGeneration(std::move(generation)),ioChanged(std::move(ioChanged)) {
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
    return request.leadingArguments+(request.revisionOnly?QStringList{"--source-revision",request.file}:QStringList{request.file});
}

quint64 DecodeClient::memoryAllowance(JobPriority priority,const std::optional<MemoryFigures>& memory) {
    const bool opened=priority==JobPriority::Foreground;
    const quint64 cap=opened?kOpenAllowance:kPrefetchAllowance;
    if(!memory)return cap;
    quint64 room=memory->available*4/10;
    // Windows frees physical memory for a program that needs it (standby pages, other programs' idle ones), so little free
    // memory at this moment must not refuse the photo the user opened. What can still be committed is the real limit.
    if(opened)room=std::max(room,std::min(memory->total/4,memory->committable/2));
    return std::min(cap,room);
}

quint64 DecodeClient::memoryAllowance(JobPriority priority) {
    std::optional<MemoryFigures> memory;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status{};status.dwLength=sizeof(status);
    if(GlobalMemoryStatusEx(&status))memory=MemoryFigures{status.ullTotalPhys,status.ullAvailPhys,status.ullAvailPageFile};
#endif
#ifdef GLANCELOT_FS_WATCH_TESTING
    if(testMemory)memory=testMemory;
#endif
    return memoryAllowance(priority,memory);
}

std::optional<QString> DecodeClient::responseSourceToken(const QJsonObject& message) {
    const auto value=message.value("sourceToken");
    if(!value.isString())return std::nullopt;
    const auto token=value.toString();
    if(!token.isEmpty()&&!fs_watch::validSourceToken(token))return std::nullopt;
    return token;
}

void DecodeClient::start(Request next,Handlers nextHandlers) {
    request=std::move(next);
    handlers=std::make_shared<const Handlers>(std::move(nextHandlers));
    process=new QProcess(owner);
    process->setStandardErrorFile(QProcess::nullDevice()); // bound memory even if a codec floods diagnostics
    auto* candidate=process;
    if(request.admitBeforeStart) {
        auto admission=admitIoJob(request.priority,0,request.file);
        if(!current(candidate))return;
        if(!admission){fail(DecodeFailure::Admission);return;}
        lease=std::move(admission);
        if(ioChanged)ioChanged();
    }
    QObject::connect(candidate,&QProcess::started,owner,[this,candidate]{
        if(!current(candidate))return;
        const auto keep=handlers;
        if(keep->started)keep->started(candidate);
    });
    QObject::connect(candidate,&QProcess::readyReadStandardOutput,owner,[this,candidate]{readOutput(candidate);});
    QObject::connect(candidate,&QProcess::errorOccurred,owner,[this,candidate](QProcess::ProcessError error){
        if(!current(candidate))return;
        const auto keep=handlers;
        if(keep->processError)keep->processError(error);
    });
    QObject::connect(candidate,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),owner,[this,candidate](int code,QProcess::ExitStatus exit){
        if(!current(candidate))return;
        lease.reset();
        process=nullptr;transfer.reset();candidate->deleteLater();
        const auto keep=handlers;
        if(keep->exited)keep->exited(code,exit);
    });
    deadline.start();
    candidate->start(request.program.isEmpty()?defaultProgram():request.program,workerArguments(request));
}

void DecodeClient::cancel(std::function<void()> released) {
    deadline.stop();
    if(process) {
        retireIoProcess(std::exchange(process,nullptr),std::move(lease),owner,std::move(released),
            std::shared_ptr<TransferSegment>(std::move(transfer)));
    }
    else lease.reset();
    transfer.reset();admittedBytes=0;output.clear();
}

void DecodeClient::acknowledge() {
    if(process)process->write("ok\n");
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
        QJsonParseError parse;
        const auto message=QJsonDocument::fromJson(line,&parse).object();
        if(parse.error!=QJsonParseError::NoError){fail(DecodeFailure::InvalidResponse);return;}
        const auto phase=message.value("phase").toString();
        if(phase=="error"){fail(DecodeFailure::WorkerError,message.value("error").toString());return;}
        if(request.revisionOnly) {
            const auto source=responseSourceToken(message);
            if(phase!="revision"||!source){fail(DecodeFailure::InvalidRevision);return;}
            keep->revision(*source);
            return;
        }
        if(phase=="probe") {
            if(!probe(candidate,message))return;
        } else if(phase=="decoded") {
            const auto source=responseSourceToken(message);
            if(!source){fail(DecodeFailure::InvalidSourceToken);return;}
            const int width=message.value("width").toInt(),height=message.value("height").toInt(),stride=message.value("stride").toInt();
            if(!transfer||width<=0||height<=0||width>kMaxEdge||height>kMaxEdge||stride!=width*4||
               qint64(stride)*height!=admittedBytes||admittedBytes>transfer->size()) {
                fail(DecodeFailure::InvalidGeometry);return;
            }
            // The worker finished writing before it sent this message, so there is nothing to lock (see transfer_segment.hpp).
            const QImage view(static_cast<const uchar*>(transfer->constData()),width,height,stride,QImage::Format_RGBA8888);
            QImage owned=view.copy();
            if(!owned.isNull())owned.setColorSpace(QColorSpace::SRgb);
            keep->decoded(Result{std::move(owned),*source,message});
            return;
        } else {fail(DecodeFailure::UnknownResponse);return;}
    }
}

bool DecodeClient::probe(QProcess* candidate,const QJsonObject& message) {
    const qint64 width=message.value("width").toInteger(),height=message.value("height").toInteger();
    const qint64 bytes=message.value("bytes").toInteger();
    if(transfer||width<=0||height<=0||width>kMaxEdge||height>kMaxEdge||bytes!=width*height*4||bytes>kMaxPixelBytes) {
        fail(DecodeFailure::InvalidAllocation);return false;
    }
    const auto keep=handlers;
    if(keep->fits&&!keep->fits(bytes,memoryAllowance(request.priority))){fail(DecodeFailure::Headroom);return false;}
    auto admission=admitIoJob(request.priority,bytes,request.file);
    if(!current(candidate))return false;
    if(!admission){fail(DecodeFailure::Admission);return false;}
    lease=std::move(admission);
    if(ioChanged)ioChanged();
    transfer=std::make_unique<TransferSegment>(newTransferKey());
    if(!transfer->create(bytes)){fail(DecodeFailure::TransferBuffer,transfer->errorString());return false;}
    admittedBytes=bytes;
    candidate->write(QJsonDocument(QJsonObject{{"key",transfer->key()}}).toJson(QJsonDocument::Compact)+'\n');
    return true;
}

}
