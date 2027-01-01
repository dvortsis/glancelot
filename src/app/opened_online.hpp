#pragma once
// CLOUD-FILES: files that keep their mark "only online" after a download, as some sync programs and archives leave it. What a person
// has opened counts as being here until Glancelot ends, as long as it is the same version of the file (fs_watch::contentVersion).
// A file without the mark isn't in here, and one that loses it is taken out again (readMetadata), so that it is only online when its
// content leaves later. For every thread.
#include <QDir>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QString>

namespace glancelot::detail {
class OpenedOnline {
public:
    static void add(const QString& file,const QString& version) {
        const QMutexLocker lock(&guard);
        if(files.size()>=kMost)files.clear(); // they are only asked for again
        files.insert(key(file),version);
    }
    // The version that was opened, or nothing. It doesn't look at the file.
    static QString version(const QString& file) {
        const QMutexLocker lock(&guard);
        return files.isEmpty()?QString():files.value(key(file));
    }
    static void forget(const QString& file) {
        const QMutexLocker lock(&guard);
        if(!files.isEmpty())files.remove(key(file));
    }
    static bool has(const QString& file,const QString& now) { return !now.isEmpty()&&version(file)==now; }
private:
    static QString key(const QString& file) {
        const auto clean=QDir::cleanPath(QDir::fromNativeSeparators(file));
#ifdef Q_OS_WIN
        return clean.toCaseFolded();
#else
        return clean;
#endif
    }
    static constexpr qsizetype kMost=4096;
    static inline QMutex guard;
    static inline QHash<QString,QString> files;
};
}
