#include "shell_associations.hpp"
#include "../core/photo_extensions.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <iterator>
#else
#include <QMimeDatabase>
#include <QMimeType>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#endif

namespace glancelot::shell_associations {
QStringList types() {
    QStringList found;
    for (const auto& type : detail::photoExtensions()) found << QString::fromLatin1(type.extension.data(), qsizetype(type.extension.size()));
    return found;
}

#ifdef Q_OS_WIN
namespace {
const QString kName = QStringLiteral("Glancelot");
const QString kCapabilities = QStringLiteral("Glancelot\\Capabilities");

struct Row { // one value of the entry
    QString key, name, data; // the key is below Place::base
    bool text{};             // only words for the person: in another language the entry is still the same
};
QString classOf(const QString& type) { return kName + type; } // "Glancelot.jpg"
QString command(const QString& program) { return QStringLiteral("\"%1\" \"%2\"").arg(program, QStringLiteral("%1")); }
QString commandKey(const QString& type) { return "Classes\\" + classOf(type) + "\\shell\\open\\command"; }
QString folderKey() { return "Classes\\Directory\\shell\\" + kName; }

QList<Row> rows(const QString& program) {
    const QString icon = QStringLiteral("\"%1\",0").arg(program);
    QList<Row> all;
    for (const auto& known : detail::photoExtensions()) {
        const QString type = QString::fromLatin1(known.extension.data(), qsizetype(known.extension.size()));
        const QString format = QString::fromLatin1(known.name.data(), qsizetype(known.name.size()));
        const QString own = "Classes\\" + classOf(type);
        all << Row{own, {}, format.isEmpty() ? QCoreApplication::translate("Associations", "Camera RAW photo")
                                             : QCoreApplication::translate("Associations", "%1 photo").arg(format), true}
            << Row{own + "\\DefaultIcon", {}, icon}
            << Row{commandKey(type), {}, command(program)}
            << Row{own + "\\shell\\open", QStringLiteral("MultiSelectModel"), QStringLiteral("Player")} // up to 100 files, not 15: they go to one window
            << Row{"Classes\\" + type + "\\OpenWithProgids", classOf(type), {}}
            << Row{kCapabilities + "\\FileAssociations", type, classOf(type)};
    }
    all << Row{folderKey(), {}, QCoreApplication::translate("Associations", "Open in Glancelot"), true}
        << Row{folderKey(), QStringLiteral("Icon"), icon}
        << Row{folderKey() + "\\command", {}, command(program)}
        << Row{kCapabilities, QStringLiteral("ApplicationName"), kName}
        << Row{kCapabilities, QStringLiteral("ApplicationDescription"), QCoreApplication::translate("Associations", "Photo viewer"), true}
        << Row{kCapabilities, QStringLiteral("ApplicationIcon"), icon}
        << Row{QStringLiteral("RegisteredApplications"), kName, "Software\\" + kCapabilities}; // last: now Windows sees all of it
    return all;
}

class Key { // closes itself
public:
    Key(const Place& place, const QString& key, REGSAM access) {
        if (RegOpenKeyExW(HKEY_CURRENT_USER, (place.base + '\\' + key).toStdWString().c_str(), 0, access, &m_key) != ERROR_SUCCESS) m_key = nullptr;
    }
    ~Key() { if (m_key) RegCloseKey(m_key); }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    explicit operator bool() const { return m_key != nullptr; }
    HKEY get() const { return m_key; }
private:
    HKEY m_key = nullptr;
};
// Null when it isn't there; anything but text reads as empty.
QString read(const Place& place, const QString& key, const QString& name) {
    const Key at(place, key, KEY_QUERY_VALUE);
    if (!at) return {};
    const std::wstring value = name.toStdWString();
    DWORD size = 0;
    if (RegQueryValueExW(at.get(), value.c_str(), nullptr, nullptr, nullptr, &size) != ERROR_SUCCESS) return {};
    std::wstring text(size / sizeof(wchar_t) + 1, L'\0');
    size = DWORD(text.size() * sizeof(wchar_t));
    if (RegGetValueW(at.get(), nullptr, value.c_str(), RRF_RT_REG_SZ, nullptr, text.data(), &size) != ERROR_SUCCESS) return QStringLiteral("");
    const QString data = QString::fromWCharArray(text.c_str());
    return data.isNull() ? QStringLiteral("") : data;
}
bool write(const Place& place, const Row& row) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, (place.base + '\\' + row.key).toStdWString().c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
    const std::wstring name = row.name.toStdWString(), data = row.data.toStdWString();
    const LSTATUS status = RegSetValueExW(key, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()), DWORD((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}
bool gone(LSTATUS status) { return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND; }
bool dropTree(const Place& place, const QString& key) { // `key` is one of the names above, and never empty
    return gone(RegDeleteTreeW(HKEY_CURRENT_USER, (place.base + '\\' + key).toStdWString().c_str()));
}
bool dropValue(const Place& place, const QString& key, const QString& name) {
    const Key at(place, key, KEY_SET_VALUE);
    return !at ? read(place, key, name).isNull() : gone(RegDeleteValueW(at.get(), name.toStdWString().c_str()));
}
void dropEmpty(const Place& place, const QString& key) { // only a key that holds nothing at all
    {
        const Key at(place, key, KEY_QUERY_VALUE);
        DWORD keys = 0, values = 0;
        if (!at || RegQueryInfoKeyW(at.get(), nullptr, nullptr, nullptr, &keys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS || keys || values) return;
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, (place.base + '\\' + key).toStdWString().c_str()); // refuses one with keys in it
}
QStringList enteredTypes(const Place& place) { // also those of another version
    QStringList found = types();
    const Key at(place, kCapabilities + "\\FileAssociations", KEY_QUERY_VALUE);
    for (DWORD i = 0; at; ++i) {
        wchar_t name[256]; // a type is a few characters; a longer name isn't ours
        DWORD size = DWORD(std::size(name));
        const LSTATUS status = RegEnumValueW(at.get(), i, name, &size, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_MORE_DATA) continue;
        if (status != ERROR_SUCCESS) break;
        const QString type = QString::fromWCharArray(name, qsizetype(size));
        if (type.size() > 1 && type.startsWith('.') && !type.contains('\\') && !found.contains(type)) found << type;
    }
    return found;
}
bool clear(const Place& place) {
    bool ok = true;
    if (read(place, QStringLiteral("RegisteredApplications"), kName).startsWith("Software\\" + kName + '\\')) // first: now Windows sees none of it
        ok = dropValue(place, QStringLiteral("RegisteredApplications"), kName);
    dropEmpty(place, QStringLiteral("RegisteredApplications"));
    for (const QString& type : enteredTypes(place)) {
        const QString others = "Classes\\" + type;
        ok = dropValue(place, others + "\\OpenWithProgids", classOf(type)) && ok;
        dropEmpty(place, others + "\\OpenWithProgids");
        dropEmpty(place, others);
        ok = dropTree(place, "Classes\\" + classOf(type)) && ok;
    }
    ok = dropTree(place, folderKey()) && ok;
    dropEmpty(place, QStringLiteral("Classes\\Directory\\shell"));
    dropEmpty(place, QStringLiteral("Classes\\Directory"));
    ok = dropTree(place, kCapabilities) && ok;
    dropEmpty(place, kName);
    return ok;
}
}

Place ownPlace() { return {QStringLiteral("Software"), [] { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); }}; }
QString ownProgram() { return QDir::toNativeSeparators(QCoreApplication::applicationFilePath()); }

State state(const Place& place, const QString& program) {
    bool some = false, all = true;
    for (const Row& row : rows(program)) {
        const QString data = read(place, row.key, row.name);
        if (!data.isNull()) some = true;
        if (data.isNull() || (!row.text && data.compare(row.data, Qt::CaseInsensitive) != 0)) all = false;
    }
    if (!some) return State::Off;
    if (all) return State::On;
    const QString other = read(place, commandKey(types().first()), {}).section('"', 1, 1);
    return !other.isEmpty() && other.compare(program, Qt::CaseInsensitive) != 0 && QFileInfo::exists(other) ? State::OtherCopy : State::Outdated;
}

bool add(const Place& place, const QString& program) {
    bool ok = clear(place); // types that an older version had entered
    for (const Row& row : rows(program)) ok = ok && write(place, row);
    if (!ok) clear(place);
    if (place.tell) place.tell();
    return ok;
}

bool remove(const Place& place) {
    const bool ok = clear(place);
    if (place.tell) place.tell();
    return ok;
}

#else
namespace {
const QString kId = QStringLiteral("io.github.dvortsis.glancelot");
constexpr int kToolMs = 10000;

QString entryPath(const Place& place) { return place.base + "/applications/" + kId + ".desktop"; }
QString iconPath(const Place& place) { return place.base + "/icons/hicolor/256x256/apps/" + kId + ".png"; }
QString typesLine() { return "X-Glancelot-Types=" + types().join(';') + ";\n"; }
// The Desktop Entry Specification escapes twice: first for the quotes, then as in every value.
QString execLine(const QString& program) {
    QString quoted;
    for (const QChar c : program) {
        if (c == '\\') quoted += QStringLiteral("\\\\\\\\");
        else if (c == '"' || c == '`' || c == '$') quoted += QStringLiteral("\\\\") + c;
        else if (c == '%') quoted += QStringLiteral("%%");
        else quoted += c;
    }
    return "Exec=\"" + quoted + "\" %F\n";
}
QString tryLine(const QString& program) { return "TryExec=" + QString(program).replace('\\', QLatin1String("\\\\")) + '\n'; }
QStringList mimeTypes() { // as this system calls them; a type that it doesn't know can't be offered to anyone
    const QMimeDatabase known;
    QStringList found;
    for (const QString& type : types()) {
        const QString name = known.mimeTypeForFile("photo" + type, QMimeDatabase::MatchExtension).name();
        if (name.startsWith(QLatin1String("image/")) && !found.contains(name)) found << name;
    }
    return found;
}
QString entry(const Place& place) {
    QFile file(entryPath(place));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(64 * 1024)) : QString();
}
bool isOurs(const QString& entry) { return entry.contains(QLatin1String("\nX-Glancelot-Types=")); }
bool isForeign(const Place& place, const QString& entry) { // also one that is empty or can't be read, or a link to nowhere
    const QFileInfo file(entryPath(place));
    return !isOurs(entry) && (file.exists() || file.isSymLink());
}
bool save(const QString& path, const QByteArray& bytes) {
    if (!QDir().mkpath(QFileInfo(path).path())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
bool drop(const QString& path) { return !QFileInfo(path).isSymLink() && !QFileInfo::exists(path) ? true : QFile::remove(path); }
void dropEmpty(const Place& place, QString folder) { // and the empty ones above it, up to the data folder
    while (folder.startsWith(place.base + '/') && QDir().rmdir(folder)) folder = QFileInfo(folder).path();
}
void renewCache(const QString& base) { // some desktops read only the cache that this tool makes
    const QString folder = base + "/applications", cache = folder + "/mimeinfo.cache";
    const QString tool = QFileInfo::exists(folder) ? QStandardPaths::findExecutable(QStringLiteral("update-desktop-database")) : QString();
    if (tool.isEmpty()) return;
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove(QStringLiteral("LD_LIBRARY_PATH")); // the package's own libraries are for the app
    process.setProcessEnvironment(environment);
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(tool, {folder});
    if (!process.waitForFinished(kToolMs)) { process.kill(); process.waitForFinished(kToolMs); }
    QFile left(cache);
    if (left.open(QIODevice::ReadOnly) && left.read(64).trimmed() == "[MIME Cache]") QFile::remove(cache); // it lists nothing
}
}

Place ownPlace() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return {base, [base] { renewCache(base); }};
}
QString ownProgram() {
    const QString script = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../Glancelot.sh"); // tools/platform/stage_linux.py
    return QFileInfo(script).isExecutable() ? script : QCoreApplication::applicationFilePath();
}

State state(const Place& place, const QString& program) {
    const QString now = entry(place);
    if (isForeign(place, now)) return State::Foreign;
    if (now.isEmpty()) return State::Off;
    if (now.contains('\n' + execLine(program)) && now.contains('\n' + typesLine())) return State::On;
    const QString other = now.section(QStringLiteral("\nTryExec="), 1, 1).section('\n', 0, 0).replace(QLatin1String("\\\\"), QLatin1String("\\"));
    return !other.isEmpty() && other != program && QFileInfo::exists(other) ? State::OtherCopy : State::Outdated;
}

bool add(const Place& place, const QString& program) {
    if (isForeign(place, entry(place))) return false; // somebody's own file
    if (place.base.isEmpty() || program.contains('\n') || program.contains('\r')) return false;
    QFile icon(QStringLiteral(":/brand/icons/app/dark/glancelot-256.png"));
    const QString text = "[Desktop Entry]\nType=Application\nName=Glancelot\nComment=Photo viewer\n" + tryLine(program) + execLine(program)
        + "Icon=" + kId + "\nTerminal=false\nCategories=Graphics;Viewer;Photography;\nMimeType=" + mimeTypes().join(';') + ";\n" + typesLine();
    const bool ok = icon.open(QIODevice::ReadOnly) && save(iconPath(place), icon.readAll()) && save(entryPath(place), text.toUtf8());
    if (!ok) { remove(place); return false; }
    if (place.tell) place.tell();
    return true;
}

bool remove(const Place& place) {
    if (place.base.isEmpty()) return false;
    if (isForeign(place, entry(place))) return true; // somebody's own file, and so the icon that it may use
    const bool ok = drop(entryPath(place)) && drop(iconPath(place));
    if (place.tell) place.tell();
    dropEmpty(place, QFileInfo(iconPath(place)).path());
    dropEmpty(place, QFileInfo(entryPath(place)).path());
    return ok;
}
#endif

bool apply(const QString& step, const Place& place, const QString& program) {
    if (step == QLatin1String("add")) return add(place, program);
    if (step == QLatin1String("update")) return state(place, program) != State::Outdated || add(place, program);
    if (step == QLatin1String("remove")) return state(place, program) == State::OtherCopy || remove(place);
    return false;
}
}
