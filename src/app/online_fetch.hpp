#pragma once
// CLOUD-FILES: has the content of one photo that is only online downloaded, by a worker process that reads the file (--fetch in
// src/worker/main.cpp). Opening or reading such a file can block for as long as the sync program likes. In a process of its own that
// blocks nobody, and it can be ended at any time: closing the app never waits for it.
#include "decode_client.hpp"
#include "opened_online.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <functional>
#include <memory>
#include <utility>

namespace glancelot::detail {
class OnlineFetch {
public:
    // All on the owner's thread. `fetched` or `failed` comes once and last; neither comes after cancel().
    struct Handlers {
        std::function<void(qint64 bytes,qint64 total)> progress;
        std::function<void()> fetched;
        std::function<void(const QString& reason)> failed; // what the worker says, "version" or "missing" (the worker), or "other"
    };
    explicit OnlineFetch(QObject* context):owner(context) {}
    ~OnlineFetch() { cancel(); }
    OnlineFetch(const OnlineFetch&)=delete;
    OnlineFetch& operator=(const OnlineFetch&)=delete;
    bool active() const { return process!=nullptr; }
    QProcess* runningProcess() const { return process; }
    // After a step or a move of the cursor a photo is downloaded when the person has stayed on it this long. Longer than the pause
    // before a held key repeats, which is about half a second.
    static inline int restMs{600};
    void start(const QString& file,const QString& program,const QStringList& leadingArguments,Handlers next) {
        cancel();
        path=file;
        handlers=std::make_shared<const Handlers>(std::move(next));
        process=new QProcess(owner);
        auto* mine=process;
        mine->setStandardErrorFile(QProcess::nullDevice());
        QObject::connect(mine,&QProcess::readyReadStandardOutput,owner,[this,mine]{read(mine);});
        QObject::connect(mine,&QProcess::errorOccurred,owner,[this,mine](QProcess::ProcessError error){
            if(mine==process&&error==QProcess::FailedToStart)over(QStringLiteral("missing"));
        });
        QObject::connect(mine,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),owner,[this,mine](int,QProcess::ExitStatus){
            read(mine);
            if(mine==process)over(QStringLiteral("other")); // it ended without an answer
        });
        mine->start(program.isEmpty()?DecodeClient::defaultProgram():program,leadingArguments+QStringList{"--fetch",file});
    }
    void cancel() {
        handlers.reset();output.clear();
        if(process)retireIoProcess(std::exchange(process,nullptr),{},owner);
    }
private:
    void over(const QString& reason) { // empty: it is here
        const auto keep=handlers;
        cancel();
        if(reason.isEmpty())keep->fetched(); else keep->failed(reason);
    }
    void read(QProcess* mine) {
        if(mine!=process)return;
        output+=mine->readAllStandardOutput();
        while(mine==process) {
            const auto end=output.indexOf('\n');
            if(end<0) { if(output.size()>kMaxControlBytes)over(QStringLiteral("other")); return; }
            const auto message=QJsonDocument::fromJson(output.left(end)).object();
            output.remove(0,end+1);
            const auto phase=message.value("phase").toString();
            if(message.value("protocol").toInt()!=kDecodeProtocolVersion)over(QStringLiteral("version"));
            else if(phase==QLatin1String("fetching")) { const auto keep=handlers; keep->progress(message.value("bytes").toInteger(),message.value("total").toInteger()); }
            else if(phase==QLatin1String("fetched")) {
                if(const auto kept=message.value("kept").toString();!kept.isEmpty())OpenedOnline::add(path,kept); // it still has its mark
                over({});
            }
            else { const auto reason=message.value("reason").toString(); over(reason.isEmpty()?QStringLiteral("other"):reason); }
        }
    }
    QObject* owner;
    QProcess* process{};
    std::shared_ptr<const Handlers> handlers;
    QByteArray output;
    QString path;
};

// What happened and what helps, for the reasons of OnlineFetch.
inline QString fetchReasonText(const QString& reason) {
    if(reason==QLatin1String("program"))
        return QCoreApplication::translate("Status","This photo is only online, and the program that syncs its folder isn't running. Start that program, such as OneDrive, then press F5 to try again.");
    if(reason==QLatin1String("account"))
        return QCoreApplication::translate("Status","This photo is only online, and the program that syncs its folder isn't signed in. Sign in there, then press F5 to try again.");
    if(reason==QLatin1String("connection"))
        return QCoreApplication::translate("Status","This photo is only online, and there is no connection. Check your internet connection, then press F5 to try again.");
    if(reason==QLatin1String("time"))
        return QCoreApplication::translate("Status","This photo is only online, and the download took too long. Check your internet connection, then press F5 to try again.");
    if(reason==QLatin1String("refused"))
        return QCoreApplication::translate("Status","This photo is only online, and the download wasn't allowed. Check the program that syncs its folder and “Automatic file downloads” in Windows Settings, then press F5 to try again.");
    if(reason==QLatin1String("space"))
        return QCoreApplication::translate("Status","This photo is only online, and there isn't enough free space on this drive for it. Free up some space, then press F5 to try again.");
    if(reason==QLatin1String("version"))
        return QCoreApplication::translate("Status","The part of Glancelot that reads photos is from another version. Install Glancelot again.");
    if(reason==QLatin1String("missing"))
        return QCoreApplication::translate("Status","A part of Glancelot is missing (glancelot-decoder), so photos can't be opened. Install Glancelot again.");
    return QCoreApplication::translate("Status","This photo is only online and couldn't be downloaded. Check your internet connection and the program that syncs its folder, then press F5 to try again.");
}
}
