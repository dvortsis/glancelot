#pragma once
// MKPATH-RACE: makes a folder and what is missing above it. On Windows, QDir::mkpath() fails when another window makes the same folder at
// the same moment, and a window that starts beside another one then has no settings. Here a folder that exists in the end counts.
#include <QDir>
#include <QFileInfo>
#include <QString>

namespace glancelot {
inline bool makeFolder(const QString& place) {
    if (QFileInfo(place).isDir() || QDir().mkdir(place)) return true;
    const QString above = QFileInfo(place).path();
    return (above != place && makeFolder(above) && QDir().mkdir(place)) || QFileInfo(place).isDir();
}
} // namespace glancelot
