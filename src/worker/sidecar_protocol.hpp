#pragma once
// C1B: what the viewer and the decoder's sidecar mode must agree on. Both sides and their tests include this file. The viewer
// starts `glancelot-decoder --sidecar-server`, sends one request at a time and waits for its answer. The worker reads folders and
// parses XMP. It never opens a photo or a sidecar and writes no file: the viewer reads the bytes and writes the ones it gets back.
//
// A message is one line of JSON, at most kMaxLineBytes with its '\n', and then exactly `bytes` raw bytes if it has that member, at most
// kMaxBodyBytes. Every message carries "protocol" and "id"; an answer has the id of its request. Both sides check every length and
// number before they use it. A worker that can't read a request ends; a viewer that gets anything unexpected ends the worker.
//
//   resolve  {folder, photos:[name], again, halves, pass} -> {photos:[{missing} | {none} | {existing:[name], create:name, ambiguous, half}],
//             caseSensitive}
//            `again`: the folder's last listing still counts, if this process has it: made for the same operation, or a moment ago for
//            another read, whose answer the viewer then checks, or for an earlier portion of the same pass. A write always starts with a
//            new listing
//            `pass`: a read of a whole folder. What the listing says of a file holds, and nobody looks at the file itself. `none`, only
//            then: there is no sidecar
//            `half`: {name, existing:[name]}, the other photo that the shared IMG.xmp belongs to, or will once it is there, and the
//            sidecars that it has now. Only with `halves`, which a write asks for, and if there is one
//   read     {bytes} + document               -> {refusal, marks, hasStars, starsUnknown, hasFlag, hasLabel, ratingInDoubt, labelInDoubt}
//            has...: the sidecar says something about it. ...InDoubt: it says two things about it that can't both be true. Stars and
//            flag go together there, because a rejection is a rating. `starsUnknown`: as in xmp::ReadResult
//   rewrite  {bytes, stars, flag, label, photoStars, starsUnknown} + document
//                                             -> {refusal, changed, hadStars, hadUnknown, bytes, and the rest as for `read`} + the new
//                                                document if it changed
//            `photoStars`: stars that nobody asked for. They go along with a flag if the edit has no stars and the sidecar doesn't say
//            any. `starsUnknown`: nobody could tell them, as in xmp::Edit, under the same condition. `hadStars`: it did before the
//            edit, also 0 behind a rejection. `hadUnknown`: it was rejected, with `starsUnknown`; for a
//            rejection, whether it was rejected at all. marks, has... and ...InDoubt say what holds after it
//   any      -> {error} when the request can't be answered: "protocol", "request", "folder" or "folder-too-large"
#include "../app/xmp_engine.hpp" // types only: the viewer doesn't link the engine
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <optional>

namespace glancelot::detail::sidecar_protocol {
inline constexpr int kVersion = 5;                              // raise it with every change to a message
inline constexpr char kArgument[] = "--sidecar-server";
inline constexpr int kMaxPhotos = 128;                          // in one resolve
inline constexpr int kMaxSidecars = 8;                          // of one photo; more only by odd spellings of one name
inline constexpr qsizetype kMaxNameLength = 512;
inline constexpr qsizetype kMaxFolderLength = 32767;
inline constexpr qsizetype kMaxLineBytes = 8 * 1024 * 1024;
static_assert(kMaxPhotos * 2 * (kMaxSidecars + 1) * kMaxNameLength * 6 + 6 * kMaxFolderLength < kMaxLineBytes); // 6: a character escaped as \uXXXX
inline constexpr qsizetype kMaxBodyBytes = xmp::kMaxBytes;

inline QByteArray toLine(QJsonObject message, qint64 id) {
    message["protocol"] = kVersion;
    message["id"] = id;
    return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
}
// A whole number from `low` to `high`; empty for anything else, a missing member included.
inline std::optional<qint64> whole(const QJsonValue& value, qint64 low, qint64 high) {
    const qint64 number = value.toInteger(low - 1);
    return number >= low && number <= high ? std::optional(number) : std::nullopt;
}
// A text of at most `longest` characters.
inline std::optional<QString> text(const QJsonValue& value, qsizetype longest) {
    if (!value.isString()) return std::nullopt;
    QString read = value.toString();
    return read.size() <= longest ? std::optional(std::move(read)) : std::nullopt;
}
// How many raw bytes follow a message; empty when it says something that can't be.
inline std::optional<qint64> bodyBytes(const QJsonObject& message) {
    const QJsonValue value = message.value("bytes");
    return value.isUndefined() ? std::optional<qint64>(0) : whole(value, 0, kMaxBodyBytes);
}

inline QJsonObject fromMarks(const xmp::Marks& marks) {
    // The text can be as long as a value in the file may be. Labels people use are short, and a longer one is only shown.
    return {{"stars", marks.stars}, {"flag", int(marks.flag)}, {"starsBefore", marks.starsBeforeReject}, {"label", int(marks.label)},
            {"labelText", marks.labelText.left(xmp::kMaxLabelLength)}};
}
inline std::optional<xmp::Marks> toMarks(const QJsonValue& value) {
    const QJsonObject o = value.toObject();
    const auto stars = whole(o.value("stars"), 0, 5), flag = whole(o.value("flag"), 0, int(xmp::Flag::Reject)),
               before = whole(o.value("starsBefore"), 0, 5), label = whole(o.value("label"), 0, int(xmp::Label::Custom));
    const auto words = text(o.value("labelText"), xmp::kMaxLabelLength);
    if (!stars || !flag || !before || !label || !words) return std::nullopt;
    xmp::Marks marks;
    marks.stars = int(*stars);
    marks.flag = xmp::Flag(*flag);
    marks.starsBeforeReject = int(*before);
    marks.label = xmp::Label(*label);
    marks.labelText = *words;
    return marks;
}

// What a sidecar says, without its refusal.
inline QJsonObject fromRead(const xmp::ReadResult& read, bool ratingInDoubt, bool labelInDoubt) {
    return {{"marks", fromMarks(read.marks)}, {"hasStars", read.hasStars}, {"starsUnknown", read.starsUnknown}, {"hasFlag", read.hasFlag},
            {"hasLabel", read.hasLabel}, {"ratingInDoubt", ratingInDoubt}, {"labelInDoubt", labelInDoubt}};
}

inline void putEdit(QJsonObject& request, const xmp::Edit& edit) {
    if (edit.stars) request["stars"] = *edit.stars;
    if (edit.flag) request["flag"] = int(*edit.flag);
    if (edit.label) request["label"] = *edit.label;
}
inline std::optional<xmp::Edit> toEdit(const QJsonObject& request) {
    xmp::Edit edit;
    if (const QJsonValue value = request.value("stars"); !value.isUndefined()) {
        const auto stars = whole(value, 0, 5);
        if (!stars) return std::nullopt;
        edit.stars = int(*stars);
    }
    if (const QJsonValue value = request.value("flag"); !value.isUndefined()) {
        const auto flag = whole(value, 0, int(xmp::Flag::Reject));
        if (!flag) return std::nullopt;
        edit.flag = xmp::Flag(*flag);
    }
    if (const QJsonValue value = request.value("label"); !value.isUndefined()) {
        edit.label = text(value, xmp::kMaxLabelLength);
        if (!edit.label) return std::nullopt;
    }
    return edit;
}
}
