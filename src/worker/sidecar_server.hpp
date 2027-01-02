#pragma once
// C1B: the decoder's sidecar mode (sidecar_protocol.hpp has the messages). Included by main.cpp, and by tests. Untrusted XMP is parsed here and
// nowhere in the viewer. This side reads folders, never a file, and writes nothing.
#include "sidecar_protocol.hpp"
#include "../app/asset_group_internal.hpp"
#include "../core/system_path.hpp"
#include <QHash>
#include <QJsonArray>
#include <QStringList>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace glancelot::sidecar_server {
namespace fs = std::filesystem;
namespace protocol = glancelot::detail::sidecar_protocol;
inline constexpr std::size_t kMaxListed = 1000000; // names in one folder
// Tests only, which run this side themselves: hears of each listing ("list") and each document that is read ("read"), before it happens.
inline void (*noteForTesting)(const char* what) = nullptr;

// The names in one folder, found by their stems.
struct Listing {
    struct Entry { fs::path name; QString text, folded; bool plain{}; }; // `plain`: an ordinary file for sure, as the listing itself says
    QString folder;
    bool caseSensitive{};
    std::vector<Entry> entries;
    QHash<QString, std::vector<std::size_t>> byStem;
};
inline QString stemOf(const QString& name) { return assets::detail::splitAssetName(name, assets::SidecarStyle::None).stem; }

// Null, or why the folder can't be listed.
inline const char* list(const QString& folder, const QString& sample, bool kinds, Listing& listing) { // `kinds`: also what is `plain`
    listing = {};
    if (noteForTesting) noteForTesting("list");
    const fs::path path = assets::detail::nativePath(folder);
    std::error_code error;
    fs::directory_iterator it(glancelot::detail::systemPath(path), error);
    if (error) return "folder";
    for (const fs::directory_iterator end; it != end;) {
        if (listing.entries.size() >= kMaxListed) return "folder-too-large";
        Listing::Entry entry;
        entry.name = it->path().filename();
        entry.text = assets::detail::displayPath(entry.name);
        entry.folded = entry.text.toCaseFolded();
        if (std::error_code unsure; kinds) {        // comes with the name, except for a link and on a few drives
            const bool link = it->is_symlink(unsure);
            entry.plain = !unsure && !link && it->is_regular_file(unsure) && !unsure;
        }
        listing.byStem[stemOf(entry.folded)].push_back(listing.entries.size());
        listing.entries.push_back(std::move(entry));
        it.increment(error);
        if (error) return "folder";
    }
    listing.folder = folder;
    listing.caseSensitive = assets::detail::activeLookupBackend().caseSensitive(path, assets::detail::nativePath(sample));
    return nullptr;
}

// The role by the name alone. A grouping leaves out a photo without companions, so it gets one here that nothing on the disk has.
inline assets::Role roleOf(const fs::path& photo, bool caseSensitive) {
    fs::path own = photo;
    own += ".xmp";
    const auto pair = assets::groupListing(photo.parent_path(), std::vector<assets::ListingInput>{{photo, true}, {own, true}}, caseSensitive, 0);
    for (const assets::Group& group : pair.groups)
        for (const assets::Member& member : group.members)
            if (member.role != assets::Role::Sidecar) return member.role;
    return assets::Role::Other;
}

inline QJsonObject resolve(const Listing& listing, const QString& photo, bool withHalf, bool pass = false) {
    const fs::path folder = assets::detail::nativePath(listing.folder), path = folder / assets::detail::nativePath(photo);
    const QString name = photo.toCaseFolded(), stem = stemOf(name);
    // What can matter: the files that share the photo's stem, a sidecar with the photo's whole name, and a file whose name is the stem,
    // which owns the sidecar that would otherwise look like this photo's.
    std::vector<std::size_t> related = listing.byStem.value(stem);
    for (const std::size_t i : listing.byStem.value(name)) related.push_back(i);
    for (const std::size_t i : listing.byStem.value(stemOf(stem))) if (listing.entries[i].folded == stem) related.push_back(i);
    std::sort(related.begin(), related.end());
    related.erase(std::unique(related.begin(), related.end()), related.end());

    const auto onDisk = [&](const QString& wanted) -> const Listing::Entry* {
        const QString folded = wanted.toCaseFolded();
        for (const std::size_t i : related) {
            const Listing::Entry& entry = listing.entries[i];
            if (listing.caseSensitive ? entry.text == wanted : entry.folded == folded) return &entry;
        }
        return nullptr;
    };
    std::error_code unread;
    const Listing::Entry* self = onDisk(photo);
    if (!self || (!(pass && self->plain) && !fs::is_regular_file(fs::status(glancelot::detail::systemPath(path), unread)))) return {{"missing", true}}; // a folder, too
    // So it is with most photos.
    if (pass && std::none_of(related.begin(), related.end(), [&listing](std::size_t i) { return assets::detail::namedAsSidecar(listing.entries[i].name); })) return {{"none", true}};
    std::vector<assets::ListingInput> files;
    files.reserve(related.size());
    for (const std::size_t i : related) {
        const fs::path file = folder / listing.entries[i].name;
        if (pass && listing.entries[i].plain) { files.push_back({file, true}); continue; }
        std::error_code error;
        const auto status = fs::symlink_status(glancelot::detail::systemPath(file), error);
        files.push_back({file, !error && fs::is_regular_file(status)});
    }
    assets::Member member;
    member.path = path;
    member.role = roleOf(path, listing.caseSensitive);
    const auto grouping = assets::groupListing(folder, files, listing.caseSensitive, 0);
    const auto choice = xmp::sidecarsOf(member, grouping, false);
    // `incomplete` says that the grouping can't know, for example about a GIF or a full group. The listing does.
    QStringList existing;
    for (const fs::path& sidecar : choice.existing) existing << assets::detail::displayPath(sidecar.filename());
    if (const auto* own = onDisk(photo + QStringLiteral(".xmp")); own && !existing.contains(own->text)) existing.prepend(own->text);
    QString create;
    if (existing.isEmpty()) {
        create = assets::detail::displayPath(choice.create.filename());
        if (const auto* taken = onDisk(create)) { existing << taken->text; create.clear(); }
    }
    if (existing.size() > protocol::kMaxSidecars) return {{"error", "too-many-sidecars"}};
    QJsonObject found{{"existing", QJsonArray::fromStringList(existing)}, {"create", create}, {"ambiguous", choice.ambiguous}};
    const auto shared = [&stem](const QString& sidecar) { return stemOf(sidecar.toCaseFolded()) == stem; };
    if (!withHalf || !(shared(create) || std::any_of(existing.begin(), existing.end(), shared))) return found;
    // The photo has IMG.xmp, or will have it, so its group is a clear one: at most one RAW file and one picture.
    for (const assets::Group& group : grouping.groups) {
        QString half;
        bool here = false;
        for (const assets::Member& one : group.members) {
            if (one.role != assets::Role::Raw && one.role != assets::Role::Rendered) continue;
            const QString text = assets::detail::displayPath(one.path.filename());
            if (listing.caseSensitive ? text == photo : text.toCaseFolded() == name) here = true;
            else half = text;
        }
        if (!here || half.isEmpty()) continue;
        if (const QJsonObject other = resolve(listing, half, false); other.contains("existing")) found["half"] = QJsonObject{{"name", half}, {"existing", other.value("existing")}};
    }
    return found;
}

inline QJsonObject resolveAll(const QJsonObject& request, Listing& listing) {
    const auto folder = protocol::text(request.value("folder"), protocol::kMaxFolderLength);
    const QJsonArray names = request.value("photos").toArray();
    if (!folder || folder->isEmpty() || names.isEmpty() || names.size() > protocol::kMaxPhotos) return {{"error", "request"}};
    QStringList photos;
    for (const QJsonValue& value : names) {
        const auto name = protocol::text(value, protocol::kMaxNameLength);
        if (!name || name->isEmpty()) return {{"error", "request"}};
        photos << *name;
    }
    const bool halves = request.value("halves").toBool(), pass = request.value("pass").toBool() && !halves; // never for a write
    if (!request.value("again").toBool() || listing.folder != *folder) {
        if (const char* why = list(*folder, photos.first(), pass, listing)) { listing = {}; return {{"error", why}}; }
    }
    QJsonArray found;
    for (const QString& photo : photos) found.append(resolve(listing, photo, halves, pass));
    return {{"photos", found}, {"caseSensitive", listing.caseSensitive}};
}

// What a document says. The engine knows whether it contradicts itself, but not about which mark. An edit of the label alone and one of
// the rating alone show it: what still contradicts itself after one of them is about the other. An edit that is refused shows nothing.
inline QJsonObject saidBy(const QByteArray& document, const xmp::ReadResult& read) {
    if (!read.conflicting) return protocol::fromRead(read, false, false);
    const auto stays = [&document](const xmp::Edit& edit) {
        const xmp::RewriteResult tried = xmp::rewrite(document, edit);
        return tried.refusal == xmp::Refusal::None ? std::optional(xmp::read(tried.bytes).conflicting) : std::nullopt;
    };
    xmp::Edit label, rating;
    label.label = QString();
    rating.stars = read.marks.stars;
    rating.flag = xmp::Flag::None;
    const auto withoutLabel = stays(label), withoutRating = stays(rating);
    const bool ratingInDoubt = withoutLabel.value_or(true);
    const bool labelInDoubt = withoutRating.value_or(withoutLabel != std::optional(true)); // no, if it is known to be about the rating
    const bool neither = !ratingInDoubt && !labelInDoubt; // then it can't tell
    return protocol::fromRead(read, ratingInDoubt || neither, labelInDoubt || neither);
}

inline bool readLine(QByteArray& line) {
    line.clear();
    for (int c = 0; (c = std::getc(stdin)) != EOF;) {
        line += char(c);
        if (c == '\n') return true;
        if (line.size() >= protocol::kMaxLineBytes) return false;
    }
    return false;
}
inline bool answer(const QJsonObject& message, qint64 id, const QByteArray& body = {}) {
    const QByteArray line = protocol::toLine(message, id);
    return std::fwrite(line.constData(), 1, std::size_t(line.size()), stdout) == std::size_t(line.size())
        && std::fwrite(body.constData(), 1, std::size_t(body.size()), stdout) == std::size_t(body.size()) && std::fflush(stdout) == 0;
}

// Ends with the viewer, which closes the pipe, and at the first request that makes no sense: what follows it can't be trusted.
inline int run() {
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    Listing listing;
    for (QByteArray line; readLine(line);) {
        const QJsonObject request = QJsonDocument::fromJson(line).object();
        const auto id = protocol::whole(request.value("id"), 1, qint64(1) << 52);
        if (!id) return 2;
        if (request.value("protocol").toInt() != protocol::kVersion) { answer({{"error", "protocol"}}, *id); return 2; }
        const auto bytes = protocol::bodyBytes(request);
        if (!bytes) { answer({{"error", "request"}}, *id); return 2; }
        QByteArray document(qsizetype(*bytes), Qt::Uninitialized);
        if (*bytes > 0 && std::fread(document.data(), 1, std::size_t(*bytes), stdin) != std::size_t(*bytes)) return 2;

        const QString op = request.value("op").toString();
        if (op == QLatin1String("resolve")) {
            if (!answer(resolveAll(request, listing), *id)) return 1;
        } else if (op == QLatin1String("read")) {
            if (noteForTesting) noteForTesting("read");
            const xmp::ReadResult read = xmp::read(document);
            QJsonObject said = saidBy(document, read);
            said["refusal"] = xmp::refusalName(read.refusal);
            if (!answer(said, *id)) return 1;
        } else if (op == QLatin1String("rewrite")) {
            auto edit = protocol::toEdit(request);
            if (!edit) { answer({{"error", "request"}}, *id); return 2; }
            const xmp::ReadResult before = xmp::read(document);
            const bool hadStars = before.hasStars && !before.starsUnknown;
            // Otherwise the end of a rejection would write 0 stars, which hides the ones inside the photo, or a rejection there would stay.
            const auto photoStars = protocol::whole(request.value("photoStars"), 0, 5);
            if (photoStars && edit->flag && !edit->stars && !hadStars) edit->stars = int(*photoStars);
            edit->starsUnknown = request.value("starsUnknown").toBool();
            const xmp::RewriteResult result = xmp::rewrite(document, *edit);
            const QByteArray body = result.refusal == xmp::Refusal::None && result.changed ? result.bytes : QByteArray();
            if (body.size() > protocol::kMaxBodyBytes) return 2;
            QJsonObject said;
            if (result.refusal == xmp::Refusal::None) {
                const QByteArray& now = body.isEmpty() ? document : body;
                said = saidBy(now, xmp::read(now));
            }
            said["refusal"] = xmp::refusalName(result.refusal);
            said["changed"] = result.changed;
            said["hadStars"] = hadStars;
            said["hadUnknown"] = before.starsUnknown || (edit->flag == xmp::Flag::Reject && before.marks.flag == xmp::Flag::Reject);
            said["bytes"] = qint64(body.size());
            if (!answer(said, *id, body)) return 1;
        } else {
            answer({{"error", "request"}}, *id);
            return 2;
        }
    }
    return 0;
}
}
