// F4: libFuzzer target for settings.json and for a file that somebody imports. Built only with -DGLANCELOT_FUZZ=ON and clang, never part
// of ctest. Run, for example, with TMPDIR on a memory disk:
//   TMPDIR=/dev/shm settings_fuzz -max_len=65536 -max_total_time=60 corpus/ tests/fuzz/corpus/settings
// The settings come first and the other file after a zero byte; without one, both are the same. It works in a folder of its own, and
// stops not only on a crash but also when a promise of include/glancelot/settings_file.hpp is broken.
#include "glancelot/settings_file.hpp"
#include "settings_policy.hpp"
#include "settings_raw.hpp"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cstdlib>

using namespace glancelot;

static void require(bool kept) { if (!kept) std::abort(); }

static void write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()); // without room on the disk nothing below means anything
}
static QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
static QJsonObject objectIn(const QByteArray& bytes) { return QJsonDocument::fromJson(bytes).object(); }

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static const QTemporaryDir root;
    static const QString folder = root.filePath("config");
    require(root.isValid());
    qputenv("GLANCELOT_CONFIG_DIR", QFile::encodeName(folder));
    const QString file = settingsFilePath(), other = root.filePath("import.json");
    require(file == folder + "/settings.json"); // the folder below is emptied
    const QByteArray input(reinterpret_cast<const char*>(data), qsizetype(size));
    const auto zero = input.indexOf('\0');
    const QByteArray settings = zero < 0 ? input : input.left(zero), imported = zero < 0 ? input : input.mid(zero + 1);
    const auto restart = [&] {
        for (const auto& name : QDir(folder).entryList(QDir::Files)) require(QFile::remove(folder + '/' + name));
        write(file, settings);
    };
    QDir().mkpath(folder);

    restart();
    QJsonObject before;
    const auto read = readSettings(before);
    require(read.ok() || before.isEmpty());
    const auto updated = updateSettings([](QJsonObject& all) { all["fuzz"] = true; });
    require(updated.code == read.code || (read.ok() && updated.code == SettingsStatus::WriteFailed)); // too large, once it is written out
    if (!updated.ok()) require(contents(file) == settings); // what can't be read isn't written
    else {
        QJsonObject after;
        require(readSettings(after).ok() && contents(file + ".bak") == settings);
        before["fuzz"] = true;
        // Text that isn't valid Unicode doesn't come back as it was; everything else does, also what the app doesn't know.
        if (objectIn(QJsonDocument(before).toJson()) == before) require(after == before);
    }

    restart();
    write(other, imported);
    QString error;
    if (importSettings(other, &error)) {
        QJsonObject after;
        require(readSettings(after).ok() && after.value("schema").toInt() == 1);
    } else require(!error.isEmpty() && contents(file) == settings);

    // The recovery's own reader, and what it restores.
    const auto now = recovery::raw::classify(settings), then = recovery::raw::classify(imported);
    if (now.kind == recovery::ParseKind::Supported && then.kind == recovery::ParseKind::Supported) {
        using namespace recovery::policy;
        for (const Selection& selection : {Selection{}, Selection{recovery::GlobalSection::All, recovery::SlotSection::Position, 1},
                                           Selection{recovery::GlobalSection::All, recovery::SlotSection::Layout, 1}}) {
            const auto merged = merge(objectIn(settings), objectIn(imported), selection);
            if (!merged.replacement) continue;
            const auto again = merge(*merged.replacement, objectIn(imported), selection);
            require(!again.replacement || *again.replacement == *merged.replacement);
        }
    }
    return 0;
}
