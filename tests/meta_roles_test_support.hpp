#pragma once
// Shared by meta_roles_tests and meta_roles_ui_tests: photos with chosen metadata, built byte by byte, and a gate for header reads.
#include "metadata_keys.hpp"
#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QList>
#include <QPair>
#include <QScopeGuard>
#include <QSize>
#include <QString>
#include <QStringList>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>

namespace {
struct Exif {
    QByteArray date, subsecond, offset; // empty: no such entry
    int orientation{}, rating{-100};    // 0 and -100: no such entry
    QSize size;                         // PixelXDimension and PixelYDimension, if valid
    bool little{true};
    enum Fault { None, ExifIsMain, MainOutside, DateOutside } fault{None};
};
struct Writer {
    bool little{true};
    QByteArray out;
    void number(quint32 value, int bytes) { for (int i = 0; i < bytes; ++i) out.append(char(value >> 8 * (little ? i : bytes - 1 - i))); }
};
// A TIFF block with a main directory and, if anything needs it, an Exif directory.
QByteArray tiffBlock(const Exif& exif, QSize image = {}) {
    struct Entry { quint16 tag; quint16 type; quint32 count; quint32 value; QByteArray data; };
    QList<Entry> main, sub;
    const auto text = [](quint16 tag, const QByteArray& value) { return Entry{tag, 2, quint32(value.size() + 1), 0, value + '\0'}; };
    if (image.isValid()) main << Entry{0x0100, 4, 1, quint32(image.width()), {}} << Entry{0x0101, 4, 1, quint32(image.height()), {}};
    if (exif.orientation) main << Entry{0x0112, 3, 1, quint32(exif.orientation), {}};
    if (exif.rating != -100) main << Entry{0x4746, 3, 1, quint32(quint16(exif.rating)), {}};
    if (!exif.date.isEmpty()) sub << text(0x9003, exif.date);
    if (!exif.offset.isEmpty()) sub << text(0x9011, exif.offset);
    if (!exif.subsecond.isEmpty()) sub << text(0x9291, exif.subsecond);
    if (exif.size.isValid()) sub << Entry{0xA002, 4, 1, quint32(exif.size.width()), {}} << Entry{0xA003, 4, 1, quint32(exif.size.height()), {}};
    const quint32 mainAt = 8, exifAt = mainAt + 2 + quint32(main.size() + 1) * 12 + 4;
    main << Entry{0x8769, 4, 1, exif.fault == Exif::ExifIsMain ? mainAt : sub.isEmpty() ? 0 : exifAt, {}};
    quint32 dataAt = exifAt + 2 + quint32(sub.size()) * 12 + 4;
    Writer w{exif.little, exif.little ? QByteArray("II") : QByteArray("MM")};
    w.number(42, 2); w.number(exif.fault == Exif::MainOutside ? 0x00FFFFFF : mainAt, 4);
    QByteArray data;
    for (const auto& directory : {main, sub}) {
        w.number(quint32(directory.size()), 2);
        for (const auto& entry : directory) {
            w.number(entry.tag, 2); w.number(entry.type, 2); w.number(entry.count, 4);
            if (entry.data.size() > 4) { w.number(exif.fault == Exif::DateOutside && entry.tag == 0x9003 ? 0x00FFFFFF : dataAt + quint32(data.size()), 4); data += entry.data; }
            else if (!entry.data.isEmpty()) w.out += entry.data.leftJustified(4, '\0');
            else if (entry.type == 3) { w.number(entry.value, 2); w.number(0, 2); }
            else w.number(entry.value, 4);
        }
        w.number(0, 4);
    }
    return w.out + data;
}
QByteArray segment(uchar marker, const QByteArray& payload) {
    Writer w{false, {}};
    w.out.append(char(0xFF)); w.out.append(char(marker)); w.number(quint32(payload.size() + 2), 2);
    return w.out + payload;
}
QByteArray exifSegment(const Exif& exif) { return segment(0xE1, QByteArray("Exif\0\0", 6) + tiffBlock(exif)); }
QByteArray xmpSegment(const QByteArray& packet) { return segment(0xE1, QByteArray("http://ns.adobe.com/xap/1.0/\0", 29) + packet); }
// Header segments only. The keys need no more, and no test here decodes one.
QByteArray jpeg(QSize size, const QByteArray& metadata = {}) {
    Writer frame{false, QByteArray(1, 8)};
    frame.number(quint32(size.height()), 2); frame.number(quint32(size.width()), 2);
    return QByteArray("\xFF\xD8", 2) + metadata + segment(0xC0, frame.out + QByteArray("\3\1\x11\0\2\x11\0\3\x11\0", 10)) + QByteArray("\xFF\xD9", 2);
}
bool writeFile(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
// Counts the header reads and, while closed, holds each one.
class ReadGate {
public:
    explicit ReadGate(bool open = true, int folderFiles = glancelot::kFolderKeyFiles, int folderMs = glancelot::kFolderKeyMs, int overdueMs = 600000, std::function<QString(const QString&)> drive = {}) {
        state_->open = open;
        seam_ = {[state = state_](const QString& path) {
            std::unique_lock lock(state->mutex);
            state->paths << path;
            if (state->onRead) state->onRead(path);
            const auto folder = path.section('/', 0, -2);
            state->changed.wait(lock, [&] { return state->open || state->allowed > 0 || state->allowedIn.value(folder) > 0; });
            if (state->open) return;
            if (state->allowedIn.value(folder) > 0) --state->allowedIn[folder]; else --state->allowed;
        }, folderFiles, folderMs, overdueMs, 150, std::move(drive)};
        glancelot::detail::setMetaReadSeam(seam_);
    }
    void change(const std::function<void(glancelot::detail::MetaReadSeam&)>& limits) { limits(seam_); glancelot::detail::setMetaReadSeam(seam_); }
    ~ReadGate() { open(); glancelot::detail::setMetaReadSeam({}); }
    void open() { set([&] { state_->open = true; }); }
    void close() { set([&] { state_->open = false; state_->allowed = 0; }); }
    void allow(const QString& folder) { set([&] { ++state_->allowedIn[folder]; }); } // one read there
    void allow(int reads) { set([&] { state_->allowed += reads; }); }
    void onRead(std::function<void(const QString&)> action) { set([&] { state_->onRead = std::move(action); }); }
    void forget() { set([&] { state_->paths.clear(); }); }
    int pathsUnlocked() const { return int(state_->paths.size()); } // inside onRead only
    int reads() const { const std::scoped_lock lock(state_->mutex); return int(state_->paths.size()); }
    QStringList paths() const { const std::scoped_lock lock(state_->mutex); return state_->paths; }
private:
    struct State {
        std::mutex mutex; std::condition_variable changed;
        bool open{true}; int allowed{}; QHash<QString, int> allowedIn; QStringList paths; std::function<void(const QString&)> onRead;
    };
    template <class Change> void set(Change change) { { const std::scoped_lock lock(state_->mutex); change(); } state_->changed.notify_all(); }
    glancelot::detail::MetaReadSeam seam_;
    std::shared_ptr<State> state_ = std::make_shared<State>();
};
}
