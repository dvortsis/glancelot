#include "operation_journal_internal.hpp"
#include "copy_safety.hpp"
#include "name_guard.hpp"
#include "../core/link_policy.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace glancelot::journal::detail {
namespace {
constexpr quint32 kNoSlot = 0xffffffffu;
std::mutex seamMutex;
Hook& seam() { static Hook& value = *new Hook; return value; }  // never destroyed: a sweep may still read records while the program ends

// Enumerators are stored as numbers: the header is frozen, and 1.1 reads what 1.0 writes.
template <class E> bool readEnum(const QJsonObject& record, const char* key, E last, E* out) {
    const qint64 value = record.value(QLatin1String(key)).toInteger(-1);
    if (value < 0 || value > qint64(last)) return false;
    *out = E(value);
    return true;
}
void put(QJsonObject& record, const char* key, const QString& value) { if (!value.isEmpty()) record.insert(QLatin1String(key), value); }
QString text(const QJsonObject& record, const char* key) { return record.value(QLatin1String(key)).toString(); }
// 64-bit identities don't fit a JSON number.
QJsonObject identityJson(const FileIdentity& identity) { return {{"vol", hex(identity.volume)}, {"file", hex(identity.file)}}; }
FileIdentity readIdentity(const QJsonObject& o) { return {text(o, "vol").toULongLong(nullptr, 16), text(o, "file").toULongLong(nullptr, 16)}; }
QJsonObject snapshotJson(const TargetSnapshot& s) {
    QJsonObject o = identityJson(s.identity);
    o["path"] = s.path; o["kind"] = int(s.kind); o["bytes"] = s.bytes; o["modified"] = s.modified;
    if (s.link) o["link"] = true;
    return o;
}
bool readSnapshot(const QJsonObject& o, TargetSnapshot* s) {
    s->path = text(o, "path"); s->link = o.value("link").toBool(); s->identity = readIdentity(o);
    s->bytes = o.value("bytes").toInteger(); s->modified = o.value("modified").toInteger();
    return !s->path.isEmpty() && readEnum(o, "kind", TargetKind::Folder, &s->kind);
}
bool readIndex(const QJsonObject& record, quint32* index) {
    const qint64 value = record.value("i").toInteger(-1);
    if (value < 0 || value >= qint64(kMaxItemsPerOperation)) return false;
    *index = quint32(value);
    return true;
}
}

void setHookForTesting(Hook value) { if (!value) copy_safety::forgetUnsavedFoldersForTesting(); const std::lock_guard lock(seamMutex); seam() = std::move(value); }
bool hook(Point point, const QString& path) {
    Hook current;
    { const std::lock_guard lock(seamMutex); current = seam(); }
    return current && current(point, path);
}
Limits& limits() { static Limits value; return value; }
QString hex(quint64 value) { return QString::number(value, 16).rightJustified(16, QLatin1Char('0')); }
bool terminal(State state) { return state == State::Completed || state == State::Cancelled || state == State::Failed; }

// The crc is over the raw bytes of the line without it, so reading never depends on how a JSON library orders or escapes.
QByteArray sealLine(const QJsonObject& record) {
    QByteArray line = QJsonDocument(record).toJson(QJsonDocument::Compact);
    const QByteArray crc = QCryptographicHash::hash(line, QCryptographicHash::Sha256).toHex().first(16);
    line.chop(1);
    return line + ",\"crc\":\"" + crc + "\"}\n";
}
bool openLine(QByteArrayView line, QJsonObject* record) {
    constexpr qsizetype tail = 8 + 16 + 2;      // ,"crc":"<16 hex>"}
    if (line.size() <= tail || line.last(tail).first(8) != QByteArrayView(",\"crc\":\"") || line.last(2) != QByteArrayView("\"}")) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(line.chopped(tail));
    hash.addData(QByteArrayView("}"));
    if (hash.result().toHex().first(16) != line.last(18).first(16)) return false;
    const auto document = QJsonDocument::fromJson(line.toByteArray());
    if (!document.isObject()) return false;
    *record = document.object();
    return true;
}

QJsonObject headerJson(const OperationHeader& h) {
    QJsonObject o{{"kind", int(h.kind)}, {"items", qint64(h.itemCount)}, {"pathBytes", hex(h.totalPathBytes)}};
    put(o, "origin", h.origin); put(o, "scope", h.scope); put(o, "destination", h.destination);
    if (h.permanentReplaceConsented) o["permanentReplaceConsented"] = true;
    if (h.undoOf) o["undoOf"] = hex(h.undoOf->value);
    return o;
}
QByteArray headerLine(quint64 id, const OperationHeader& header, qint64 now) {
    QJsonObject o = headerJson(header);
    o["v"] = kSchemaVersion; o["type"] = "header"; o["id"] = hex(id); o["t"] = now;
    return sealLine(o);
}
QByteArray intentLine(const ItemIntent& intent, const Where& where) {
    QJsonObject o{{"type", "intent"}, {"i", qint64(intent.index)}, {"kind", int(intent.kind)}, {"source", snapshotJson(intent.source)}};
    put(o, "target", intent.target); put(o, "partial", intent.partialPath); put(o, "backup", intent.backupPath);
    put(o, "replaced", intent.replacedPath); put(o, "preimage", intent.preimagePath); put(o, "requestedBy", intent.requestedBy);
    if (intent.overwritten) o["overwritten"] = snapshotJson(*intent.overwritten);
    if (where.volume) o["folderVol"] = hex(where.volume);
    put(o, "mount", where.mount);
    if (where.sourceMount != where.mount) o["sourceMount"] = where.sourceMount;
    return sealLine(o);
}
QByteArray preimageLine(quint32 index, const QByteArray& sha256, qint64 bytes, const QByteArray& result) {
    return sealLine({{"type", "preimage"}, {"i", qint64(index)}, {"sha256", QString::fromLatin1(sha256)}, {"bytes", bytes}, {"result", QString::fromLatin1(result)}});
}
QByteArray outcomeLine(const ItemOutcome& outcome, std::optional<BackupState> held, qint64 now, bool final) {
    QJsonObject o{{"type", "outcome"}, {"i", qint64(outcome.index)}, {"outcome", int(outcome.outcome)}, {"undo", qint64(outcome.undo)},
                  {"result", identityJson(outcome.resultIdentity)}, {"t", now}};
    put(o, "trashToken", outcome.trashToken); put(o, "overwrittenTrashToken", outcome.overwrittenTrashToken); put(o, "message", outcome.message);
    if (held) o["held"] = int(*held);
    if (final) o["final"] = true;
    return sealLine(o);
}
QByteArray stateLine(std::optional<State> state, bool reconciled, qint64 now, const std::optional<QString>& waiting) {
    QJsonObject o{{"type", "state"}, {"t", now}};
    if (state) o["state"] = int(*state);
    if (reconciled) o["reconciled"] = true;
    if (waiting) o["waiting"] = *waiting;
    return sealLine(o);
}
QByteArray reserveLine(qint64 bytes, qint64 now) { return sealLine({{"type", "state"}, {"t", now}, {"reserve", bytes}}); }
bool readHeader(const QJsonObject& o, OperationHeader* h) {
    const qint64 items = o.value("items").toInteger(-1);
    if (items < 0 || items > qint64(kMaxItemsPerOperation) || !readEnum(o, "kind", Kind::BatchRename, &h->kind)) return false;
    h->itemCount = quint32(items);
    h->totalPathBytes = text(o, "pathBytes").toULongLong(nullptr, 16);
    h->origin = text(o, "origin"); h->scope = text(o, "scope"); h->destination = text(o, "destination");
    h->permanentReplaceConsented = o.value("permanentReplaceConsented").toBool();
    if (o.contains("undoOf")) h->undoOf = OperationId{text(o, "undoOf").toULongLong(nullptr, 16)};
    return true;
}
bool readIntent(const QJsonObject& o, ItemIntent* intent, Where* where) {
    if (!readIndex(o, &intent->index) || !readEnum(o, "kind", Kind::BatchRename, &intent->kind)
        || !readSnapshot(o.value("source").toObject(), &intent->source)) return false;
    intent->target = text(o, "target"); intent->partialPath = text(o, "partial"); intent->backupPath = text(o, "backup");
    intent->replacedPath = text(o, "replaced"); intent->preimagePath = text(o, "preimage"); intent->requestedBy = text(o, "requestedBy");
    if (o.contains("overwritten") && !readSnapshot(o.value("overwritten").toObject(), &intent->overwritten.emplace())) return false;
    if (where) {
        *where = {text(o, "folderVol").toULongLong(nullptr, 16), text(o, "mount"), {}};
        where->sourceMount = o.contains("sourceMount") ? text(o, "sourceMount") : where->mount;
    }
    return true;
}
namespace {
// Whether the system takes both for one name.
bool sameName(QStringView a, QStringView b) {
#ifdef Q_OS_WIN
    return CompareStringOrdinal(reinterpret_cast<LPCWCH>(a.utf16()), int(a.size()), reinterpret_cast<LPCWCH>(b.utf16()), int(b.size()), TRUE) == CSTR_EQUAL;
#else
    return a == b;
#endif
}
// The names that copy_safety::backupPathFor and a case-only rename give an original.
bool isBackupName(const QString& name) {
    static const QRegularExpression& ours = *new QRegularExpression(QStringLiteral("^(\\.~gb[0-9a-f]{8}\\.tmp|\\.tmp_rename_[0-9a-f]+)$"));  // never destroyed, as seam()
    return ours.match(name).hasMatch();
}
// "<stem> (replaced)<ext>", with a number when that is taken.
bool isReplacedName(const QString& name, const QString& original) {
    const qsizetype dot = original.lastIndexOf(QLatin1Char('.'));
    const QString stem = dot > 0 ? original.first(dot) : original, ending = dot > 0 ? original.sliced(dot) : QString();
    const QString start = stem + QStringLiteral(" (replaced)");
    if (name.size() < start.size() + ending.size() || !name.startsWith(start) || !name.endsWith(ending)) return false;
    static const QRegularExpression& number = *new QRegularExpression(QStringLiteral("^( \\([0-9]+\\))?$"));
    return number.match(name.sliced(start.size(), name.size() - start.size() - ending.size())).hasMatch();
}
}
bool inside(const QString& folder, const QString& path) {
    const qsizetype length = folder.endsWith(QLatin1Char('/')) ? folder.size() - 1 : folder.size();    // a root ends in one
    return path.size() > length + 1 && path.at(length) == QLatin1Char('/') && sameName(QStringView(path).first(length), QStringView(folder).first(length));
}
const char* intentProblem(const ItemIntent& intent, const OperationHeader& header, const QString& record) {
    const auto folderOf = [](const QString& path) { return QDir::cleanPath(QFileInfo(path).path()); };
    const auto nameOf = [](const QString& path) { return QFileInfo(path).fileName(); };
    const auto absolute = [](const QString& path) { return path.isEmpty() || QDir::isAbsolutePath(path); };
    const auto clean = [](const QString& path) { return path.isEmpty() || path == QDir::cleanPath(path); };
    if (intent.source.path.isEmpty() || !absolute(intent.source.path) || !absolute(intent.target) || !absolute(intent.partialPath)
        || !absolute(intent.backupPath) || !absolute(intent.replacedPath)) return "every path must be absolute";
    // Even a recorded operation can reach a neighbour through such a path, and so could its undo.
    // A copy only reads its source, and so does everything that may follow a crash.
    if (intent.kind != Kind::Copy && name_guard::ambiguous({intent.source.path})) return "a name in the path ends in a dot or a space";
    if (name_guard::ambiguous({intent.target, intent.partialPath, intent.backupPath, intent.replacedPath})) return "a name in the path ends in a dot or a space";
    // Without detours: what is compared here by name is then what the system opens.
    if (!clean(intent.target) || !clean(intent.partialPath) || !clean(intent.backupPath) || !clean(intent.replacedPath)) return "every path must be in its shortest form";
    const QString target = intent.target.isEmpty() ? intent.source.path : intent.target;
    if (intent.kind != Kind::Trash && intent.kind != Kind::CreateFolder && intent.target.isEmpty()) return "the target is missing";
    const bool transfer = intent.kind == Kind::Copy || intent.kind == Kind::Move || intent.kind == Kind::CreateFolder;
    if (transfer && !header.destination.isEmpty() && (!clean(header.destination) || !QDir::isAbsolutePath(header.destination) || !inside(header.destination, target)))
        return "the target must be in the operation's destination";
    if (!intent.partialPath.isEmpty() && (!copy_safety::isTemporaryName(nameOf(intent.partialPath)) || !sameName(folderOf(intent.partialPath), folderOf(target))
                                          || sameName(intent.partialPath, target) || sameName(intent.partialPath, intent.source.path)))
        return "the partial must have a temporary name of its own beside the target";
    if (intent.overwritten && (!clean(intent.overwritten->path) || !sameName(intent.overwritten->path, intent.target))) return "only the item at the target can be replaced";
    const QString original = intent.overwritten ? intent.overwritten->path : intent.source.path;
    for (const QString& held : {intent.backupPath, intent.replacedPath})
        if (!held.isEmpty() && (!clean(original) || !sameName(folderOf(held), folderOf(original)) || sameName(held, original) || sameName(held, intent.target)))
            return "an original must be held beside its own name";
    if ((!intent.backupPath.isEmpty() && !isBackupName(nameOf(intent.backupPath)))
        || (!intent.replacedPath.isEmpty() && !isReplacedName(nameOf(intent.replacedPath), nameOf(original)))) return "an original must be held under a name that only Glancelot gives";
    if (inPlace(intent.kind)) {
        if (intent.source.path != intent.target) return "an in-place write has one path";
        const bool exists = intent.source.identity.file != 0 || intent.source.bytes != 0 || intent.source.modified != 0;
        // By name: the settings folder may have been moved since.
        const QString name = QStringLiteral("pre-%1-%2.bin").arg(nameOf(record).sliced(3).chopped(4)).arg(intent.index);
        if (exists ? nameOf(intent.preimagePath) != name : !intent.preimagePath.isEmpty()) return "the preimage path doesn't fit the source";
        if (intent.partialPath.isEmpty()) return "an in-place write needs a temporary copy to check its result against";
        if (exists && intent.backupPath.isEmpty()) return "an in-place write needs a name to hold what it replaces";
    } else if (!intent.preimagePath.isEmpty()) {
        return "only in-place writes have a preimage";
    }
    return nullptr;
}
bool readOutcome(const QJsonObject& o, ItemOutcome* outcome, std::optional<BackupState>* held) {
    if (!readIndex(o, &outcome->index) || !readEnum(o, "outcome", Outcome::OriginalDisplaced, &outcome->outcome)) return false;
    outcome->undo = std::uint32_t(o.value("undo").toInteger());
    outcome->resultIdentity = readIdentity(o.value("result").toObject());
    outcome->trashToken = text(o, "trashToken"); outcome->overwrittenTrashToken = text(o, "overwrittenTrashToken");
    outcome->message = text(o, "message");
    held->reset();
    return !o.contains("held") || readEnum(o, "held", BackupState::TrashFailed, &held->emplace());
}

quint32 Scan::unresolved() const {
    return quint32(std::count_if(items.begin(), items.end(), [](const ItemState& item) { return item.outcome == Outcome::Unknown; }));
}

namespace {
bool apply(Scan& scan, std::vector<quint32>& slotOf, const QJsonObject& record, qint64 at, const QString& path) {
    const QString type = text(record, "type");
    if (type == QLatin1String("state")) {
        if (record.contains("state") && !readEnum(record, "state", State::Failed, &scan.state)) return false;
        scan.reconciled |= record.value("reconciled").toBool();
        if (record.contains("waiting")) scan.waiting = text(record, "waiting");
        scan.reserve = std::max(scan.reserve, record.value("reserve").toInteger());
    } else {
        quint32 index{};
        if (!readIndex(record, &index) || index >= scan.header.itemCount) return false;
        quint32& slot = slotOf[index];
        if (type == QLatin1String("intent")) {
            ItemIntent intent;
            if (slot != kNoSlot || !readIntent(record, &intent) || intentProblem(intent, scan.header, path)) return false;
            slot = quint32(scan.items.size());
            ItemState item;
            item.index = index; item.intentAt = at;
            scan.items.push_back(item);
        } else if (slot == kNoSlot) {
            return false;
        } else if (type == QLatin1String("preimage")) {
            scan.items[slot].preimageAt = at;
        } else if (type == QLatin1String("outcome")) {
            ItemState& item = scan.items[slot];
            ItemOutcome outcome;
            if (!readOutcome(record, &outcome, &item.held)) return false;
            item.outcomeAt = at; item.outcome = outcome.outcome; item.undo = outcome.undo; item.final = record.value("final").toBool();
        } else {
            return false;
        }
    }
    scan.updatedMs = std::max(scan.updatedMs, record.value("t").toInteger());
    return true;
}
}

// Reads what was in the file when it was opened. A process that is appending right now can show a half-written last line; it is
// ignored here and only cut off by whoever holds the operation's lock.
Scan scanFile(const QString& path, const Scan* known) {
    Scan scan;
    QFile file(path);
    hook(Point::Scan, path);
    if (!file.exists()) return scan;
    scan.health = Health::Unreadable;
    if (!file.open(QIODevice::ReadOnly)) return scan;
    scan.health = Health::Corrupt;      // until a header says otherwise
    scan.fileBytes = file.size();
    if (scan.fileBytes > 2 * limits().operationBytes) return scan;
    std::vector<quint32> slotOf;
    bool first = true;
    if (known && known->health == Health::Good && known->goodBytes > 0 && known->goodBytes <= scan.fileBytes && file.seek(known->goodBytes)) {
        const qint64 size = scan.fileBytes;
        scan = *known;
        scan.fileBytes = size;
        slotOf.assign(scan.header.itemCount, kNoSlot);
        for (std::size_t i = 0; i < scan.items.size(); ++i) slotOf[scan.items[i].index] = quint32(i);
        first = false;
    } else {
        known = nullptr;
    }
    while (scan.goodBytes < scan.fileBytes) {
        const qint64 at = scan.goodBytes;
        QByteArray line = file.readLine(kMaxLineBytes + 1);
        const bool last = at + line.size() >= scan.fileBytes;
        const bool whole = line.endsWith('\n');
        if (line.isEmpty()) { scan.health = Health::Unreadable; break; }
        if (whole) line.chop(1);
        QJsonObject record;
        bool good = whole && openLine(line, &record);
        // Torn means that the end is missing, so the write was never confirmed and nothing was changed under it. A last line that is
        // there to its end and doesn't match its checksum is damage, and may name a file.
        const bool torn = last && !whole && !openLine(QByteArrayView(line).chopped(1), &record);
        if (first) {
            // The version comes before the checksum: a later version may check its lines differently.
            const qint64 version = (good ? record : QJsonDocument::fromJson(line).object()).value("v").toInteger();
            if (version > kSchemaVersion) scan.health = Health::Future;
            else if (torn) { scan.health = Health::Empty; break; }
            else if (good && version == kSchemaVersion && text(record, "type") == QLatin1String("header")) scan.health = Health::Good;
            else break;
            good = good && readHeader(record, &scan.header);
            if (!good) { if (scan.health == Health::Good) scan.health = Health::Corrupt; break; }
            scan.createdMs = scan.updatedMs = record.value("t").toInteger();
            slotOf.assign(scan.header.itemCount, kNoSlot);
            first = false;
        } else if (!good) {
            if (!torn && scan.health == Health::Good) scan.health = Health::Corrupt;
            break;
        } else if (!apply(scan, slotOf, record, at, path)) {
            if (scan.health == Health::Good) scan.health = Health::Corrupt;
            break;
        }
        scan.goodBytes = at + line.size() + 1;
        ++scan.revision;
    }
    if (known && (scan.health != Health::Good || scan.goodBytes != scan.fileBytes)) return scanFile(path);     // damage is never concluded from a shortcut
    if (scan.fileBytes == 0) scan.health = Health::Empty;
    std::sort(scan.items.begin(), scan.items.end(), [](const ItemState& a, const ItemState& b) { return a.index < b.index; });
    return scan;
}
bool readRecordAt(QFile& file, qint64 offset, QJsonObject* record) {
    if (offset < 0 || !file.seek(offset)) return false;
    QByteArray line = file.readLine(kMaxLineBytes + 1);
    if (!line.endsWith('\n')) return false;
    line.chop(1);
    return openLine(line, record);
}

bool syncFile(QFile& file) {
    if (hook(Point::Sync, file.fileName()) || !file.flush()) return false;
#ifdef Q_OS_WIN
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
    return handle != INVALID_HANDLE_VALUE && FlushFileBuffers(handle);
#else
    return ::fsync(file.handle()) == 0;
#endif
}
Synced syncFolder(const QString& folder, bool* reported) {
    if (hook(Point::SyncFolder, folder)) { if (reported) *reported = true; return Synced::No; }
#ifdef Q_OS_WIN
    return Synced::Yes;
#else
    const int fd = ::open(QFile::encodeName(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return errno == EACCES ? Synced::CannotTell : Synced::No;     // it may be written to, but not listed
    int result;
    do result = ::fsync(fd); while (result != 0 && errno == EINTR);
    const int code = errno;
    ::close(fd);
    if (result == 0) return Synced::Yes;
    if (code == EINVAL || code == ENOSYS || code == EOPNOTSUPP) return Synced::CannotTell;
    if (reported) *reported = true;
    return Synced::No;
#endif
}

bool Log::create(const QString& path) {
    file_.setFileName(path);
    broken_ = !file_.open(QIODevice::ReadWrite | QIODevice::NewOnly | QIODevice::Unbuffered, QFile::ReadOwner | QFile::WriteOwner);
    return !broken_;
}
bool Log::openFile() { return file_.open(QIODevice::ReadWrite | QIODevice::ExistingOnly | QIODevice::Unbuffered); }
bool Log::open(const QString& path, qint64 goodBytes) {
    file_.setFileName(path);
    broken_ = !openFile()
        || (file_.size() > goodBytes && !(file_.resize(goodBytes) && syncFile(file_)));
    size_ = goodBytes;
    return !broken_;
}
Status Log::append(const QByteArray& lines, bool sync) {
    if (broken_) return {Code::Unwritable, QStringLiteral("the operation's record can't be written any more")};
    if (!file_.isOpen()) {
        if (!openFile()) return {Code::Unwritable, QStringLiteral("the operation's record can't be opened now")};     // the next try may work
        if (file_.size() != size_) { broken_ = true; return {Code::Unwritable, QStringLiteral("the operation's record has changed")}; }
    }
    const bool fail = hook(Point::Append, file_.fileName());
    const qint64 wanted = fail ? lines.size() / 2 : lines.size();
    if (!file_.seek(size_) || file_.write(lines.constData(), wanted) != wanted || fail) {
        const QString reason = file_.errorString();
        broken_ = !file_.resize(size_);
        return {Code::Unwritable, reason};
    }
    if (sync && !syncFile(file_)) {
        // The bytes may or may not be on the device, and a later sync could wrongly report success.
        broken_ = true;
        return {Code::Unwritable, QStringLiteral("the operation's record can't be synced to the disk")};
    }
    size_ += lines.size();
    return {Code::Ok, {}};
}

std::optional<QByteArray> hashFile(const QString& path, std::stop_token cancel) {
    if (glancelot::detail::isOnlineOnly(QFileInfo(path).filesystemFilePath())) return std::nullopt; // a check downloads nothing
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    for (;;) {
        if (cancel.stop_requested()) return std::nullopt;
        const qint64 read = file.read(chunk.data(), chunk.size());
        if (read < 0) return std::nullopt;
        if (read == 0) return hash.result().toHex();
        hash.addData(QByteArrayView(chunk.constData(), read));
    }
}
}
