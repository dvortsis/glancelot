#pragma once
// B8A: a place of the test's own for the entry in the file manager. On Windows a key under HKEY_CURRENT_USER\Software that the test
// makes and removes, elsewhere a temporary folder. Tests never touch the real entry, and never ask the system to read its list again.
#include "shell_associations.hpp"
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QRandomGenerator>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <iterator>
#endif

class AssociationScratch {
public:
    AssociationScratch(const AssociationScratch&) = delete;
    AssociationScratch& operator=(const AssociationScratch&) = delete;
#ifdef Q_OS_WIN
    AssociationScratch() : root(QStringLiteral("Software\\GlancelotTest-%1-%2").arg(QCoreApplication::applicationPid()).arg(QRandomGenerator::system()->generate(), 8, 16, QLatin1Char('0'))) {
        HKEY key = nullptr;
        DWORD how = 0;
        status = RegCreateKeyExW(HKEY_CURRENT_USER, (root + "\\Software\\Classes").toStdWString().c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, nullptr, &key, &how);
        if (key) RegCloseKey(key);
        made = status == ERROR_SUCCESS && how == REG_CREATED_NEW_KEY;
    }
    ~AssociationScratch() {
        if (made && root.startsWith("Software\\GlancelotTest-") && root.count('\\') == 1) RegDeleteTreeW(HKEY_CURRENT_USER, root.toStdWString().c_str());
    }
    bool valid() const { return made; }
    QString problem() const { return QStringLiteral("the registry answers %1").arg(status); }
    glancelot::shell_associations::Place place() const { return {root + "\\Software", false}; }
    bool put(const QString& key, const QString& name, const QString& data) const { // as another program would
        HKEY at = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, (place().base + '\\' + key).toStdWString().c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &at, nullptr) != ERROR_SUCCESS) return false;
        const std::wstring text = data.toStdWString();
        const LSTATUS written = RegSetValueExW(at, name.toStdWString().c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()), DWORD((text.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(at);
        return written == ERROR_SUCCESS;
    }
    QMap<QString, QString> contents() const { // every key (ends with a backslash) and every value
        QMap<QString, QString> found;
        collect(place().base, {}, found);
        return found;
    }
private:
    static void collect(const QString& key, const QString& shown, QMap<QString, QString>& found) {
        HKEY at = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key.toStdWString().c_str(), 0, KEY_READ, &at) != ERROR_SUCCESS) return;
        for (DWORD i = 0;; ++i) {
            wchar_t name[256], data[2048];
            DWORD size = DWORD(std::size(name)), bytes = sizeof(data);
            if (RegEnumValueW(at, i, name, &size, nullptr, nullptr, reinterpret_cast<BYTE*>(data), &bytes) != ERROR_SUCCESS) break;
            found.insert(shown + '|' + QString::fromWCharArray(name, qsizetype(size)), QString::fromWCharArray(data, qsizetype(bytes / sizeof(wchar_t))).remove(QChar(0)));
        }
        for (DWORD i = 0;; ++i) {
            wchar_t name[256];
            DWORD size = DWORD(std::size(name));
            if (RegEnumKeyExW(at, i, name, &size, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            const QString child = QString::fromWCharArray(name, qsizetype(size));
            found.insert(shown + child + '\\', {});
            collect(key + '\\' + child, shown + child + '\\', found);
        }
        RegCloseKey(at);
    }
    QString root;
    LSTATUS status = ERROR_SUCCESS;
    bool made = false;
#else
    AssociationScratch() = default;
    bool valid() const { return dir.isValid(); }
    QString problem() const { return dir.errorString(); }
    glancelot::shell_associations::Place place() const { return {dir.path(), false}; }
    QMap<QString, QString> contents() const {
        QMap<QString, QString> found;
        QDirIterator it(dir.path(), QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            QFile file(path);
            found.insert(path.mid(dir.path().size()), it.fileInfo().isDir() ? QString() : file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QStringLiteral("unreadable"));
        }
        return found;
    }
private:
    QTemporaryDir dir;
#endif
};
