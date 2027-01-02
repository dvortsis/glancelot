#pragma once
// EN-11: read-only opens of original media by in-process readers (metadata,
// animation frames), with the decoder worker's share mode.
#include "../core/system_path.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace glancelot::detail {
// QFile opens without FILE_SHARE_DELETE on Windows, so while the viewer reads an
// image nobody can delete it or rename it away (Explorer, save-via-backup
// editors). Delete sharing allows both. It does not allow a replace onto the held
// name (MoveFileEx REPLACE_EXISTING / QSaveFile commit): Windows refuses that while
// any handle is open, so readers still keep their handles short. If the native
// open fails (for example a path only QFile's long-path handling reaches), fall
// back to QFile so no file that was readable before becomes unreadable, except where
// QFile would open another file (a name that ends in a dot).
inline bool openSharedRead(QFile& file, const QString& path, QIODevice::OpenMode mode = QIODevice::ReadOnly) {
#ifdef Q_OS_WIN
    const std::filesystem::path native = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle = CreateFileW(systemPath(native).c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        const int descriptor = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_RDONLY | _O_BINARY);
        if (descriptor == -1) { CloseHandle(handle); return false; }
        if (file.open(descriptor, mode, QFileDevice::AutoCloseHandle)) return true;
        _close(descriptor);
        return false;
    }
    if (ambiguousName(native)) return false;
#endif
    file.setFileName(path);
    return file.open(mode);
}
// What tells whether a photo is there and has changed since. Follows links, as opening does.
struct FileStamp {
    bool file{}; // there, and not a folder
    qint64 size{};
    QDateTime modified;
    bool operator==(const FileStamp&) const = default;
};
inline FileStamp fileStamp(const QString& path) {
#ifdef Q_OS_WIN
    if (hasAmbiguousPart(path.toStdWString())) { // QFileInfo would answer for the neighbour
        QFile file;
        if (!openSharedRead(file, path)) return {};
        return {true, file.size(), file.fileTime(QFileDevice::FileModificationTime)};
    }
#endif
    const QFileInfo info(path);
    return {info.isFile(), info.size(), info.lastModified()};
}
}
