#pragma once
// CLOUD-FILES tests: a worker that treats the photos a test names as "only online", on both systems. It is the test program itself,
// started with --cloud-worker and a control folder; everything else it hands to the real glancelot-decoder. A test's main() begins
// with CLOUD_WORKER(argc, argv).
//   <photo>.online  the content of this photo is only online; a finished download takes the file away
//   mode            what a download does: nothing or no file: it finishes. "hold": it waits. Anything else: it fails for this reason
//   keeps           a file of this name: a photo keeps its mark when it has been downloaded, as with some sync programs
//   refused         a line for each photo that the worker wouldn't read
#include "fs_monitor.hpp"
#include "../src/worker/decode_protocol.hpp"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <vector>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace cloud_test {
inline QByteArray contentsOf(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); }
inline bool put(const QString& path, const QByteArray& bytes) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }
inline QString realDecoder() {
    QString program = QCoreApplication::applicationDirPath() + "/glancelot-decoder";
#ifdef Q_OS_WIN
    program += ".exe";
#endif
    return program;
}
inline int answer(QJsonObject message, int code) {
    message["protocol"] = glancelot::detail::kDecodeProtocolVersion;
    const auto line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(line.constData(), 1, std::size_t(line.size()), stdout); std::fflush(stdout);
    return code;
}
inline QString versionOf(const QString& path) { return fs_watch::contentVersion(fs_watch::probe(fs_watch::native(path))); }
// `arguments`: the control folder, and then what the viewer asks its worker for.
inline int worker(const QStringList& arguments) {
    const QDir control(arguments.value(0));
    const QStringList asked = arguments.mid(1);
    if (asked.isEmpty() || !control.exists()) return 2;
    const QString name = QFileInfo(asked.last()).fileName(), mark = control.filePath(name + ".online");
    if (asked.first() == "--fetch") {
        answer({{"phase", "fetching"}, {"bytes", 3.2e6}, {"total", 8.1e6}}, 0);
        const QDeadlineTimer limit(60000); // a test that broke off leaves no process behind
        for (;;) {
            const auto mode = contentsOf(control.filePath("mode")).trimmed();
            if (mode == "hold" && !limit.hasExpired()) { QThread::msleep(5); continue; } // sleep-ok: a child process that a test holds
            if (!mode.isEmpty()) return answer({{"phase", "error"}, {"error", "test"}, {"reason", QString::fromLatin1(mode)}}, 1);
            break;
        }
        if (QFile::exists(control.filePath("keeps"))) return answer({{"phase", "fetched"}, {"kept", versionOf(asked.last())}}, 0);
        QFile::remove(mark);
        return answer({{"phase", "fetched"}}, 0);
    }
    const bool opened = asked.first() == "--opened" && asked.value(1) == versionOf(asked.last());
    if (asked.first() != "--source-revision" && !opened && QFile::exists(mark)) {
        QFile refused(control.filePath("refused"));
        if (refused.open(QIODevice::Append)) { refused.write(name.toUtf8() + '\n'); refused.close(); }
        return answer({{"phase", "error"}, {"error", glancelot::detail::kOnlineOnly}}, 1);
    }
#ifdef Q_OS_WIN
    QProcess real;
    real.setProcessChannelMode(QProcess::ForwardedChannels); real.setInputChannelMode(QProcess::ForwardedInputChannel);
    real.start(realDecoder(), asked);
    return real.waitForFinished(60000) ? real.exitCode() : 2;
#else
    std::vector<QByteArray> texts{QFile::encodeName(realDecoder())};
    for (const auto& text : asked) texts.push_back(QFile::encodeName(text));
    std::vector<char*> raw;
    for (auto& text : texts) raw.push_back(text.data());
    raw.push_back(nullptr);
    execv(raw[0], raw.data());
    return 2;
#endif
}
#define CLOUD_WORKER(argc, argv) do { if ((argc) > 2 && qstrcmp((argv)[1], "--cloud-worker") == 0) { \
    QCoreApplication app(argc, argv); return cloud_test::worker(app.arguments().mid(2)); } } while (false)

// Photos p1.png, p2.png ... and the hooks of a viewer that reads them with the worker above.
struct Place {
    QTemporaryDir config, media, control;
    fs_watch::ControllerTestHooks hooks;
    struct Start { QString purpose, file; QPointer<QProcess> process; };
    QList<Start> starts;
    explicit Place(int photos) {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        for (int i = 1; i <= photos; ++i) {
            QImage image(QSize(64 + i, 48), QImage::Format_RGB32); image.fill(QColor::fromHsv(i * 40 % 360, 200, 200));
            if (!image.save(path(i))) qFatal("could not write a test photo");
        }
        hooks.baselineDeadlineMs = 60000; // decode after the folder's first look
        hooks.decoderProgram = QCoreApplication::applicationFilePath();
        hooks.decoderArguments = {"--cloud-worker", control.path()};
        hooks.workerStarted = [this](QProcess* process, const QString& purpose, const QString& file) { starts << Start{purpose, QFileInfo(file).fileName(), process}; };
    }
    QString name(int photo) const { return QString("p%1.png").arg(photo); }
    QString path(int photo) const { return media.filePath(name(photo)); }
    void away(int photo) const { if (!put(control.filePath(name(photo) + ".online"), "1")) qFatal("could not mark a test photo"); }
    void mode(const QByteArray& text) const { if (!put(control.filePath("mode"), text)) qFatal("could not tell the worker"); }
    QStringList of(const QString& purpose) const { QStringList files; for (const auto& start : starts) if (start.purpose == purpose) files << start.file; return files; }
    QStringList fetches() const { return of("fetch"); }
    // The worker has refused this photo, and the viewer has heard it: it ends such a worker when it has its answer.
    bool refused(int photo) const {
        if (!contentsOf(control.filePath("refused")).split('\n').contains(name(photo).toUtf8())) return false;
        for (const auto& start : starts) if (start.purpose == "decode" && start.process && start.process->state() != QProcess::NotRunning) return false;
        return true;
    }
    int refusals(int photo) const { return int(contentsOf(control.filePath("refused")).split('\n').count(name(photo).toUtf8())); }
    bool fetching() const { for (const auto& start : starts) if (start.purpose == "fetch" && start.process && start.process->state() != QProcess::NotRunning) return true; return false; }
};
struct HookScope {
    explicit HookScope(const fs_watch::ControllerTestHooks& hooks) { fs_watch::controllerTestHooks = &hooks; }
    ~HookScope() { fs_watch::controllerTestHooks = nullptr; }
};
}
