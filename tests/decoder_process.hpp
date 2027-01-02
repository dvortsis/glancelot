#pragma once
// For tests that ask the real decoder process (GLANCELOT_DECODER_PATH) for one photo or one thumbnail.
#include "transfer_segment.hpp"
#include <QElapsedTimer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QUuid>
#include <QtEndian>

namespace decoder_process {
constexpr int kDeadline = 20000;

struct Answer {
    QImage image;
    QString error;
    QJsonObject message; // the last one: "decoded", "thumb" or "error"
    bool ended = false;  // the process ended by itself, as it does for such an answer
};

inline QJsonObject nextMessage(QProcess& decoder) {
    QElapsedTimer timer;
    timer.start();
    while (!decoder.canReadLine() && timer.elapsed() < kDeadline)
        if (!decoder.waitForReadyRead(kDeadline)) break;
    return QJsonDocument::fromJson(decoder.readLine()).object();
}

// A photo in full: its size first, then the pixels through shared memory.
inline Answer photo(const QString& path, const QStringList& before = {}) {
    Answer answer;
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), before + QStringList{path});
    answer.message = nextMessage(decoder);
    if (answer.message.value("phase").toString() == "probe") {
        glancelot::detail::TransferSegment memory(QStringLiteral("glancelot-decoder-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (memory.create(answer.message.value("bytes").toInteger())) {
            decoder.write(QJsonDocument(QJsonObject{{"key", memory.key()}}).toJson(QJsonDocument::Compact) + '\n');
            answer.message = nextMessage(decoder);
            if (answer.message.value("phase").toString() == "decoded")
                answer.image = QImage(static_cast<const uchar*>(memory.constData()), answer.message.value("width").toInt(), answer.message.value("height").toInt(),
                                      QImage::Format_RGBA8888).copy();
        }
    }
    answer.error = answer.message.value("error").toString();
    decoder.write("\n");
    decoder.closeWriteChannel();
    answer.ended = decoder.waitForFinished(kDeadline) && decoder.exitStatus() == QProcess::NormalExit && decoder.exitCode() == (answer.image.isNull() ? 1 : 0);
    return answer;
}

inline Answer thumbnail(const QString& path, int edge = 256) {
    Answer answer;
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    decoder.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", path}, {"edge", edge}}).toJson(QJsonDocument::Compact) + '\n');
    decoder.closeWriteChannel();
    answer.ended = decoder.waitForFinished(kDeadline) && decoder.exitStatus() == QProcess::NormalExit && decoder.exitCode() == 0;
    answer.message = QJsonDocument::fromJson(decoder.readLine()).object();
    const QByteArray pixels = decoder.readAll();
    answer.error = answer.message.value("error").toString();
    if (answer.message.value("phase").toString() == "thumb" && pixels.size() == answer.message.value("bytes").toInteger())
        answer.image = QImage(reinterpret_cast<const uchar*>(pixels.constData()), answer.message.value("width").toInt(), answer.message.value("height").toInt(),
                              QImage::Format_RGBA8888).copy();
    return answer;
}

// A RAW file with nothing but its preview, a JPEG photo.
inline QByteArray rawFile(QByteArray jpeg) {
    const auto number = [](quint32 value, int bytes) {
        QByteArray out(4, '\0');
        qToLittleEndian(value, out.data());
        return out.first(bytes);
    };
    if (jpeg.size() < 1024) jpeg.append(QByteArray(1024 - jpeg.size(), '\0')); // smaller ones aren't taken for a preview
    return "II" + number(42, 2) + number(8, 4) + number(2, 2)
        + number(0x201, 2) + number(4, 2) + number(1, 4) + number(38, 4)
        + number(0x202, 2) + number(4, 2) + number(1, 4) + number(quint32(jpeg.size()), 4) + number(0, 4) + jpeg;
}
} // namespace decoder_process
