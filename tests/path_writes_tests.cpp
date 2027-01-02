// LONG-PATHS: no command may write, rename or remove through a path with a name that ends in a dot or a space, because Windows can
// reach another item with it. This test reads the sources and lists every place that does one of these things. Such a place either
// asks in the same function (name_guard, or detail::ambiguousName in the core), or stands below with the reason why it needn't.
//
// It failed for a new line? Ask name_guard before the call. Only if the path can't come from a person's choice, or was asked about
// before it got here, add the line below with that reason. A changed count means: look at the lines again, then correct it.
#include <QtTest>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>

namespace {
struct Reasoned {
    const char* file;
    const char* part;  // of the line; empty for every such line of the file
    int count;
    const char* reason;
};
constexpr auto kOwnFolder = "a fixed name in the app's own settings or diagnostics folder";
constexpr auto kAskedByTransfer = "processItem refuses such a target, and such an original of a move, before it gets here";
constexpr auto kOwnTemporary = "TemporaryCopy's own file, beside a target that processItem asked about";
constexpr auto kRecorded = "the path comes from a record. recordIntents takes such a path only as the source of a copy, which recovery only reads";
constexpr auto kRecordedFirst = "photoPath asks about the photo, and recordIntents refuses such a target and temporary copy before it gets here";
constexpr auto kJournalFolder = "a fixed name in the journal's own folder";
const Reasoned kReasoned[] = {
    {"app/main.cpp", "", 4, "report and screenshot options; startup_intent.cpp refuses such an output path"},
    {"app/startup_environment.cpp", "", 1, "a new folder of its own in the system's temporary folder"},
    {"src/app/copy_move_service.cpp", "SetFileAttributesW(from.c_str(),", 2, "replaceWithoutMerge, called by replaceFileAtomically, which asks"},
    {"src/app/copy_move_service.cpp", "MoveFileExW(to.c_str(), holdAs.c_str(),", 1, "replaceWithoutMerge sets the target aside; replaceFileAtomically asked about both names"},
    {"src/app/copy_move_service.cpp", "MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH | (held", 1, "replaceWithoutMerge gives the replacement its name; replaceFileAtomically asked about both"},
    {"src/app/copy_move_service.cpp", "MoveFileExW(holdAs.c_str(), to.c_str(),", 1, "replaceWithoutMerge puts the target back; replaceFileAtomically asked about both names"},
    {"src/app/copy_move_service.cpp", "const HANDLE made = CreateFileW(", 1, kOwnTemporary},
    {"src/app/copy_move_service.cpp", "if (file_.open(fd,", 1, "wraps the handle of the temporary it has just made"},
    {"src/app/copy_move_service.cpp", "QFile::remove(path);", 1, "removes the temporary it has just made, when it can't be used"},
    {"src/app/copy_move_service.cpp", "if (!file_.open(QIODevice::WriteOnly | QIODevice::NewOnly))", 1, "not on Windows"},
    {"src/app/copy_move_service.cpp", "released_ = SetFileInformationByHandle(handle(),", 1, "through the handle that made the temporary"},
    {"src/app/copy_move_service.cpp", "DeleteFileW(winPath(path_)", 1, kOwnTemporary},
    {"src/app/copy_move_service.cpp", "released_ = QFile::remove(path_);", 1, "not on Windows"},
    {"src/app/copy_move_service.cpp", "CreateFileW(winPath(source).c_str(), DELETE", 1, kAskedByTransfer},
    {"src/app/copy_move_service.cpp", "SetFileInformationByHandle(handle,", 2, "through the handle that was checked"},
    {"src/app/copy_move_service.cpp", "if (QFile::remove(source))", 1, kAskedByTransfer},
    {"src/app/copy_move_service.cpp", "remove ? DELETE : GENERIC_READ", 1, "whyNot opens and closes it to learn the error; nothing changes"},
    {"src/app/copy_move_service.cpp", "file = CreateFileW(winPath(path).c_str(), GENERIC_WRITE,", 1, "syncName flushes the file that giveName has just named, after asking"},
    {"src/app/copy_move_service.cpp", "SetFileInformationByHandle(file, FileRenameInfo,", 1, kAskedByTransfer},
    {"src/app/copy_move_service.cpp", "::rename(QFile::encodeName(target).constData(), QFile::encodeName(backup)", 1, "not on Windows"},
    {"src/app/copy_move_service.cpp", "const HANDLE file = CreateFileW(winPath(path).c_str(), DELETE |", 1, "removeLeftover, whose caller removeStaleTemporaries asks about the folder"},
    {"src/app/copy_move_service.cpp", "SetFileInformationByHandle(file, FileDispositionInfo,", 1, "through the handle that was checked"},
    {"src/app/copy_move_service.cpp", "::unlink(name.constData()) == 0", 1, "not on Windows"},
    {"src/app/culling_controller.cpp", "store->save(", 1, "kept_marks::Store writes only its own files in the settings folder"},
    {"src/app/diagnostics.cpp", "", 17, kOwnFolder},
    {"src/app/file_lock.hpp", "", 2, "a lock file beside the settings, a window's state or a journal record"},
    {"src/app/file_operation_service.cpp", "DeleteItem(item.p, sink)", 1, "isTarget has just compared the item with what was checked"},
    {"src/app/file_operation_service.cpp", "if (file.moveToTrash())", 1, "not on Windows"},
    {"src/app/file_operation_service.cpp", "real_.moveToTrash(target)", 4, "FilesThenSidecars hands on what executeDeletion gives it, which asks about each path right before"},
    {"src/app/kept_marks.cpp", "", 5, kOwnFolder},
    {"src/app/make_folder.hpp", "QDir().mkdir(place)", 2, "makes a folder that is missing and changes nothing; its callers name one of the app's own, or the folder that a transfer asked about"},
    {"src/app/mutation_journal.cpp", "CreateFileW(glancelot::detail::systemPath(", 1, "heldOpen opens and closes it to learn whether another program has it; nothing changes"},
    {"src/app/mutation_service.cpp", "::open(target.constData(), O_CREAT", 1, "not on Windows"},
    {"src/app/mutation_service.cpp", "::rename(source.constData(), target.constData())", 1, "not on Windows"},
    {"src/app/mutation_service.cpp", "::unlink(target.constData())", 1, "not on Windows"},
    {"src/app/mutation_service.cpp", "QFile::remove(step.partial)", 1, "a copy it has made itself, under a name of its own; renameRefusal has asked about the folder"},
    {"src/app/operation_journal.cpp", "", 11, kJournalFolder},
    {"src/app/operation_journal_format.cpp", "", 2, kJournalFolder},
    {"src/app/operation_journal_reconcile.cpp", "DeleteFileW(name.c_str())", 2, kRecorded},
    {"src/app/operation_journal_reconcile.cpp", "SetFileAttributesW(name.c_str(),", 2, kRecorded},
    {"src/app/operation_journal_reconcile.cpp", "::unlink(nativePath(path)", 2, "not on Windows"},
    {"src/app/operation_journal_reconcile.cpp", "::renameat2(", 1, "not on Windows"},
    {"src/app/operation_journal_reconcile.cpp", "CreateFileW(nativePath(path).c_str(),", 3, kRecorded},
    {"src/app/operation_journal_reconcile.cpp", "CreateFileW(name.c_str(), DELETE,", 1, kRecorded},
    {"src/app/operation_journal_reconcile.cpp", "CreateHardLinkW(", 1, "its callers ask about both names; it replaces nothing"},
    {"src/app/operation_journal_reconcile.cpp", "SetFileInformationByHandle(handle, FileDispositionInfoEx,", 1, "through the handle that was just opened"},
    {"src/app/operation_journal_reconcile.cpp", "SetFileInformationByHandle(handle, FileDispositionInfo,", 1, "through the handle whose content was compared"},
    {"src/app/pane_layout.cpp", "QFile::remove(aside.file)", 1, kOwnFolder},
    {"src/app/perf_replay.hpp", "", 2, "the report of a measuring run, which startup_intent.cpp asked about"},
    {"src/app/restart_report.cpp", "", 2, kJournalFolder},
    {"src/app/settings_file.cpp", "", 7, kOwnFolder},
    {"src/app/settings_recovery.cpp", "QDir().mkpath(directory)", 1, kOwnFolder},
    {"src/app/settings_restore.cpp", "", 1, kOwnFolder},
    {"src/app/sidecar_service.cpp", "partial.open(QIODevice::WriteOnly", 1, kRecordedFirst},
    {"src/app/sidecar_service.cpp", "QFile::remove(intent.partialPath);", 1, kRecordedFirst},
    {"src/app/viewer_controller.cpp", "file.open(QIODevice::Append)", 1, "a trace file that a developer names in the environment"},
    {"src/app/instance_router_line.cpp", "", 11, "a name it has made itself, in its own folder among the settings or in the user's runtime folder"},
    {"src/app/shell_associations.cpp", "", 6, "not on Windows; the app's own two files in the user's data folder"},
    {"src/app/window_slot.cpp", "", 4, kOwnFolder},
    {"src/render/graphics_losses.hpp", "", 2, kOwnFolder},
    {"src/render/graphics_watch.hpp", "QFile::remove(lossesFile());", 1, "a test forgets the losses; only in the folder that the test names for settings"},
};

// One line that opens for writing, makes, renames, changes or removes something by its path.
const QRegularExpression& writes() {
    static const QRegularExpression pattern(QStringLiteral(
        R"(\bQSaveFile \w+[({]|\b(QImageWriter|QTemporaryFile|QTemporaryDir|QLockFile|QSettings)\b)"
        R"(|\b(QIODevice|QIODeviceBase|QFile|QFileDevice)::(WriteOnly|ReadWrite|Append|Truncate)\b)"
        R"(|\bQFile::(remove|rename|copy|link|moveToTrash|setPermissions)\()"
        R"(|(\.|->)(mkpath|mkdir|rmdir|rmpath|removeRecursively|moveToTrash|setFileTime|setPermissions|rename|(Delete|Move|Copy|Rename|New)Items?)\(|(?<!\bd)(\.|->)save\()" // d->save() keeps settings
        R"(|(\.|->)remove\(\)|\bQDir\([^)]*\)\.remove\()"
        R"(|\b(fs|filesystem)::(remove|remove_all|rename|copy|copy_file|copy_symlink|create_\w+|resize_file|permissions)\()"
        R"(|\b(ofstream|fstream|fopen|_wfopen|freopen)\b)"
        R"(|\b(MoveFile|ReplaceFile|CopyFile|DeleteFile|CreateDirectory|RemoveDirectory|CreateHardLink|CreateSymbolicLink|SetFileAttributes)\w*\()"
        R"(|\bSetFile(InformationByHandle|Time)\(|\bSHFileOperation)"
        R"(|(?<!\w)::rename\(|renameat2\(|\bSYS_renameat2,|\bunlink(at)?\(|\b_w?(remove|unlink|rename|rmdir|mkdir)\(|(?<![\w.>])(rmdir|mkdir)\(|\bO_CREAT\b)"
        R"(|\bCreateFile[W2]\(.*(\bGENERIC_WRITE\b|\bGENERIC_ALL\b|\bDELETE\b|\bFILE_(APPEND|WRITE)_\w+))"));
    return pattern;
}
struct Place { int line; QString text; bool asks; };
QString code(const QString& line) { // without its comment
    const int comment = int(line.indexOf(QLatin1String("//")));
    return (comment < 0 || (comment > 0 && line[comment - 1] == ':') ? line : line.left(comment)).trimmed();
}
QList<Place> placesIn(const QString& source) {
    static const QRegularExpression asks(QStringLiteral(R"(\bname_guard::(ambiguous|refusal)\(|\bambiguousName\()"));
    static const QRegularExpression type(QStringLiteral(R"(^(struct|class) )"));
    QList<Place> found;
    const QStringList lines = source.split('\n');
    // Such a line is a function of its own, so its question speaks for nothing below it.
    static const QRegularExpression step(QStringLiteral(R"(^(if|else|for|while|switch|return)\b|^\})"));
    bool asked = false, inType = false;
    int askedAt = 0; // the indent of the question
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = code(lines[i]);
        // In this code base a function ends with a brace further out than its lines, or is one line. In a class one question can't
        // speak for all its functions, so every place there needs a reason.
        const bool top = !lines[i].isEmpty() && !lines[i][0].isSpace();
        if (top && type.match(line).hasMatch() && !line.endsWith(';')) inType = true;
        int indent = 0;
        while (indent < lines[i].size() && lines[i][indent].isSpace()) ++indent;
        const bool asksHere = asks.match(line).hasMatch(), before = asked;
        if (asksHere) { askedAt = asked ? std::min(askedAt, indent) : indent; asked = true; }
        QString call = line;
        if (line.contains(QLatin1String("CreateFile")))
            for (int next = i + 1; !call.contains(';') && next < lines.size() && next < i + 5; ++next) call += code(lines[next]);
        if (!line.startsWith(QLatin1String("#include")) && writes().match(call).hasMatch()) found.append({i + 1, call, asked && !inType});
        if (asksHere && line.endsWith('}') && !step.match(line).hasMatch()) asked = before;
        // An indented function ends too: what closes further out than the question ends its block, and the question with it.
        if (line.startsWith('}') && indent < askedAt) asked = false;
        if (top && line.endsWith('}')) asked = inType = false;
        if (top && line.startsWith('}')) asked = inType = false;
    }
    return found;
}
}

class PathWritesTests final : public QObject {
    Q_OBJECT
private slots:
    void sees_data() {
        QTest::addColumn<QString>("line");
        for (const char* line : {"QSaveFile file(path);", "file.open(QIODevice::WriteOnly)", "file.open(QIODevice::ReadWrite)", "QFile::remove(path);",
                                 "QFile::rename(a, b);", "QFile::copy(a, b);", "file.remove();", "QDir().mkpath(path);", "dir.removeRecursively();",
                                 "std::filesystem::remove_all(path);", "fs::rename(a, b);", "fs::copy_file(a, b);", "std::ofstream out(path);",
                                 "MoveFileExW(a, b, 0);", "DeleteFileW(a);", "image.save(path);", "const HANDLE h = CreateFileW(p, GENERIC_WRITE, 0);",
                                 "const HANDLE h = CreateFileW(p,\n    GENERIC_READ | DELETE, 0);", "operation->DeleteItem(item, sink);",
                                 "QImageWriter writer(path);", "operation->MoveItem(item, folder, name, sink);", "operation->CopyItem(item, folder, name, sink);",
                                 "operation->RenameItem(item, name, sink);", "_wremove(a);", "_wrename(a, b);"})
            QTest::newRow(line) << QString(line);
    }
    void sees() {
        QFETCH(QString, line);
        const auto alone = placesIn("void f() {\n    " + line + "\n}\n");
        QCOMPARE(alone.size(), 1);
        QVERIFY(!alone[0].asks);
        const auto guarded = placesIn("void f() {\n    if (name_guard::ambiguous({path})) return;\n    " + line + "\n}\n");
        QCOMPARE(guarded.size(), 1);
        QVERIFY(guarded[0].asks);
        // The question of another function, or one that comes later, doesn't count.
        QVERIFY(!placesIn("void g() {\n    name_guard::ambiguous({path});\n}\nvoid f() {\n    " + line + "\n}\n")[0].asks);
        QVERIFY(!placesIn("bool g() { return name_guard::ambiguous({path}); }\nvoid f() {\n    " + line + "\n}\n")[0].asks);
        QVERIFY(!placesIn("void f() {\n    " + line + "\n    name_guard::ambiguous({path});\n}\n")[0].asks);
        // The same for functions that are indented.
        QVERIFY(!placesIn("namespace n {\n    void g() {\n        name_guard::ambiguous({path});\n    }\n    void f() {\n        " + line + "\n    }\n}\n")[0].asks);
        QVERIFY(!placesIn("namespace n {\n    bool g() { return name_guard::ambiguous({path}); }\n    void f() {\n        " + line + "\n    }\n}\n")[0].asks);
        QVERIFY(placesIn("namespace n {\n    void f() {\n        if (name_guard::ambiguous({path})) { return; }\n        " + line + "\n    }\n}\n")[0].asks);
        QVERIFY(!placesIn("struct S {\n    void g() { name_guard::ambiguous({path}); }\n    void f() {\n    " + line + "\n    }\n};\n")[0].asks);
    }
    void ignores() {
        QVERIFY(placesIn("#include <QSaveFile>\n// QFile::remove(path)\nhash.remove(key);\nfile.open(QIODevice::ReadOnly);\n"
                         "HRESULT PreMoveItem(DWORD flags) override { return S_OK; }\n"
                         "CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, 0);\nint n = std::rename;\n").isEmpty());
    }
    void everyPlaceAsksOrHasAReason() {
        const QString root = QStringLiteral(GLANCELOT_TEST_SOURCE_DIR);
        QStringList problems;
        QList<int> used(int(std::size(kReasoned)), 0);
        int files = 0, places = 0;
        for (const char* folder : {"/src", "/app"}) {
            QDirIterator it(root + folder, {"*.cpp", "*.hpp", "*.h", "*.c"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                QFile file(it.next());
                QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
                ++files;
                const QString name = file.fileName().mid(root.size() + 1);
                for (const Place& place : placesIn(QString::fromUtf8(file.readAll()).remove('\r'))) {
                    ++places;
                    if (place.asks) continue;
                    bool known = false;
                    for (int i = 0; i < used.size() && !known; ++i)
                        if (name == QLatin1String(kReasoned[i].file) && place.text.contains(QLatin1String(kReasoned[i].part))) { ++used[i]; known = true; }
                    if (!known) problems << QStringLiteral("%1:%2 doesn't ask name_guard and has no reason here: %3").arg(name).arg(place.line).arg(place.text);
                }
            }
        }
        for (int i = 0; i < used.size(); ++i)
            if (used[i] != kReasoned[i].count)
                problems << QStringLiteral("%1 \"%2\": %3 lines, but the list says %4").arg(kReasoned[i].file, kReasoned[i].part).arg(used[i]).arg(kReasoned[i].count);
        QVERIFY(files > 50 && places > 50); // it did read the sources
        for (const QString& problem : problems) qWarning().noquote() << problem; // each on its own, as QtTest cuts long messages
        QVERIFY(problems.isEmpty());
    }
};

QTEST_GUILESS_MAIN(PathWritesTests)
#include "path_writes_tests.moc"
