#pragma once
// What the decoder process says about a photo's file beside its pixels, for the information panel.
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <algorithm>

namespace glancelot::detail {

struct PictureFacts {
    QString format;      // such as "JPEG"; empty if it isn't known
    QSize size;          // of the whole photo, as displayed
    int orientation = 1; // as in EXIF
    bool incomplete = false; // the file ends before the picture does, or lacks a part of it; the rest is shown

    // From a "probe" or "decoded" message.
    static PictureFacts from(const QJsonObject& message) {
        return {message.value("format").toString().left(8), {message.value("sourceWidth").toInt(-1), message.value("sourceHeight").toInt(-1)},
                std::clamp(message.value("orientation").toInt(1), 1, 8), message.value("incomplete").toBool()};
    }
};

} // namespace glancelot::detail
