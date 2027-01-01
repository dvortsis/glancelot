#include "compare_controller.hpp"
#include "compare_messages.hpp"
#include "decode_ladder.hpp"
#include "fs_revision.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/raw_preview.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QUrl>
#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace glancelot {
using detail::DecodeClient;
using detail::DecodeFailure;
using detail::DecodeLadder;
namespace {
constexpr int kRoomWaitMs = 15000;       // other reads end, or are stopped, long before that
constexpr int kDetailWaitMs = 2000;      // doubles up to a minute
constexpr int kEndingMs = 5000;          // a worker that hasn't ended by then hangs, and the other panes don't wait for it
constexpr int kUnknownPaneEdge = 1024;
qint64 bytesOf(const QSize& size) { return qint64(size.width()) * size.height() * 4; }
bool sameFile(const QString& a, const QString& b) { return fs_watch::key(a) == fs_watch::key(b); }
// Where `value` is after `from` was renamed or moved to `to`; empty if that doesn't concern it.
QString remapped(const QString& value, const QString& from, const QString& to) {
    const auto clean = QDir::cleanPath(QDir::fromNativeSeparators(value)), old = QDir::cleanPath(QDir::fromNativeSeparators(from));
    if (value.isEmpty() || from.isEmpty() || to.isEmpty()) return {};
    if (sameFile(clean, old)) return to;
    const auto end = old.endsWith('/') ? old.size() - 1 : old.size();
    if (clean.size() <= end + 1 || clean.at(end) != QLatin1Char('/') || !sameFile(clean.left(end), old.left(end))) return {};
    return QDir::cleanPath(to + '/' + clean.mid(end + 1));
}
// The worker's fixed English for what the person reads. What the worker can't tell apart is said as one sentence.
QString reason(DecodeFailure failure, const QString& detail) {
    const auto has = [&](const char* part) { return detail.contains(QLatin1String(part)); };
    if (failure == DecodeFailure::ProtocolMismatch)
        return QCoreApplication::translate("Compare", "The part of Glancelot that reads photos is from another version. Install Glancelot again.");
    if (failure == DecodeFailure::WorkerError) {
        if (has("Cannot read this file")) return compare_messages::gone();
        if (has("changed while decoding"))
            return QCoreApplication::translate("Compare", "This photo changed while it was opening. Try again when the other program has finished saving.");
        if (has("RAW preview"))
            return QCoreApplication::translate("Compare", "This RAW file has no preview that Glancelot can show, or it is damaged.");
        if (has("alpha supports") || has("decode failed"))
            return QCoreApplication::translate("Compare", "This photo is damaged, or it isn't a photo that Glancelot can read.");
    }
    return QCoreApplication::translate("Compare", "Something went wrong while opening this photo. Try again, or choose another photo.");
}
// Whether the reads that run leave room for a photo that books so much (IoScheduler::tryAdmit).
bool hasRoom(qint64 booked) {
    const auto& scheduler = IoScheduler::instance();
    const qint64 others = scheduler.admittedBytes(), limit = scheduler.memoryLimit();
    return limit <= 0 || others <= 0 || others + booked <= limit;
}
bool tooLargeForDecoder(DecodeFailure failure, const QString& detail) {
    return failure == DecodeFailure::WorkerError
        && (detail.contains(QLatin1String("256 MiB")) || detail.contains(QLatin1String("32768 pixels")));
}
}

CompareController::CompareController(Viewer viewer, QObject* parent)
    : QObject(parent), m_viewer(std::move(viewer)),
      m_surface([this](quint64 generation, const QImage& image) {
          auto photo = photoOf(generation);
          return photo.cacheKey() == image.cacheKey() ? photo : PhotoImage(image);
      }),
      m_client(this, [this] { return m_running; }, [this] { if (m_viewer.cacheChanged) m_viewer.cacheChanged(); }) {
    if (m_viewer.deadlineMs > 0) m_client.setDeadline(m_viewer.deadlineMs);
    m_roomTimer.setSingleShot(true);
    m_roomTimer.setInterval(kRoomWaitMs);
    connect(&m_roomTimer, &QTimer::timeout, this, [this] {
        m_waiting = false;
        const auto blocked = std::exchange(m_blocked, 0);
        if (pending(blocked) && m_running != blocked) refuse(blocked, PaneState::Refused, compare_messages::memory(paneCount()));
        schedulePump();
    });
    m_detailTimer.setSingleShot(true);
    connect(&m_detailTimer, &QTimer::timeout, this, &CompareController::schedulePump);
    connect(&IoScheduler::instance(), &IoScheduler::admissionAvailable, this, [this] {
        if (m_waiting && hasRoom(m_booked)) { m_waiting = false; schedulePump(); }
    });
}
CompareController::~CompareController() {
    m_client.cancel();
    if (!m_session) return;
    m_session->disconnect(this);
    m_session->setSurface(nullptr);
    m_session.reset();
    resource::ResourceLedger::instance().unregisterOwner(m_owner);   // and its reclaimer
}
void CompareController::createSession() {
    auto& ledger = resource::ResourceLedger::instance();
    m_owner = ledger.registerOwner(QStringLiteral("compare:%1").arg(m_viewer.slot ? m_viewer.slot() : 0));
    ledger.addReclaimer(resource::ResourceLedger::ReclaimTier::Hidden, m_owner, [this](qint64) { return m_surface.releaseHiddenTextures(); });
    m_session = std::make_unique<CompareSession>(m_viewer.generation, m_owner);
    connect(m_session.get(), &CompareSession::changed, this, &CompareController::changed);
    connect(m_session.get(), &CompareSession::decodeRequested, this, [this](int pane, const QString& path, quint64 generation, bool) {
        Job job;
        job.pane = pane;
        job.path = m_names.value(pane, path);
        m_jobs.insert(generation, job);
        m_newest = generation;
        schedulePump();
    });
    connect(m_session.get(), &CompareSession::cancelRequested, this, [this](int, quint64 generation) {
        m_jobs.remove(generation);
        if (m_blocked == generation) { m_blocked = 0; m_waiting = false; m_roomTimer.stop(); }
        if (m_running == generation) stop();
        schedulePump();
    });
    m_session->setSurface(&m_surface);
}

// ---- what the person does ----
bool CompareController::start(const QStringList& paths) {
    QStringList files;
    for (const auto& path : paths)
        if (!path.isEmpty() && std::none_of(files.begin(), files.end(), [&](const QString& known) { return sameFile(known, path); })) files << path;
    if (files.size() < 2 || files.size() > kMaxComparePanes) return false;
    const auto open = m_viewer.path();
    for (int i = 0; i < files.size(); ++i) {
        if (open.isEmpty() || !sameFile(files[i], open)) continue;
        files.removeAt(i);
        files.prepend(open);   // in the viewer's spelling, so that both name the same contents
        break;
    }
    if (!m_session) createSession();
    m_photo = open;
    m_folder = m_viewer.folder();
    m_photoGone = false;
    return m_session->begin(files.size() == 2 ? 2 : 4, files);
}
void CompareController::end() {
    if (!isOpen()) return;
    m_session->end();
    m_jobs.clear();
    m_detailTimer.stop();
    m_waiting = m_yielded = false;
    emit ended();
}
void CompareController::remove(int pane) {
    if (!isOpen()) return;
    m_session->removeCandidate(pane);
    if (photoCount() == 0) end();
}
void CompareController::retry(int pane) {
    if (!isOpen()) return;
    const auto rows = candidates();
    const auto path = rows.value(pane).toMap().value("path").toString();
    if (!path.isEmpty()) m_session->setCandidate(pane, path);
}
void CompareController::swap(int a, int b) {
    if (!isOpen()) return;
    const auto rows = candidates();
    const auto name = [&rows](int pane) { return rows.value(pane).toMap().value("path").toString(); };
    m_names = {{a, name(b)}, {b, name(a)}};   // the session asks again for a photo on its way, by the name it was given
    m_session->swap(a, b);
    m_names.clear();
}
bool CompareController::step(int direction) {
    if (!isOpen() || direction == 0 || !m_viewer.neighbour) return false;
    const auto rows = candidates();
    const auto from = rows.value(activePane()).toMap().value("path").toString();
    const auto next = m_viewer.neighbour(from, direction > 0 ? 1 : -1, [&rows](const QString& path) {
        return std::none_of(rows.begin(), rows.end(), [&](const QVariant& row) {
            const auto shown = row.toMap().value("path").toString();
            return !shown.isEmpty() && sameFile(shown, path);
        });
    });
    return !next.isEmpty() && m_session->replaceActive(next);
}
bool CompareController::place(const QString& file) {
    const QUrl url(file);
    const auto open = m_viewer.path();
    if (!isOpen() || open.isEmpty() || !sameFile(url.isLocalFile() ? url.toLocalFile() : file, open)) return false;
    const auto rows = candidates();
    for (int pane = 0; pane < rows.size(); ++pane) {
        const auto shown = rows[pane].toMap().value("path").toString();
        if (shown.isEmpty() || !sameFile(shown, open)) continue;
        setActivePane(pane);
        return true;
    }
    return m_session->replaceActive(open);
}

int CompareController::photoCount() const {
    int count = 0;
    if (m_session) for (const auto& row : m_session->candidates()) count += row.toMap().value("state").toString() != QLatin1String("empty");
    return count;
}
QVariantList CompareController::candidates() const {
    if (!m_session) return {};
    auto rows = m_session->candidates();
    for (auto job = m_jobs.cbegin(); job != m_jobs.cend(); ++job) {
        const int pane = paneOf(job.key());
        if (pane < 0 || pane >= rows.size()) continue;
        auto row = rows[pane].toMap();
        row["path"] = job->path;   // as it is called now
        row["name"] = QFileInfo(job->path).fileName();
        row["scaled"] = job->shown && job->photo.isScaled();
        row["opens"] = !job->hopeless;
        rows[pane] = row;
    }
    return rows;
}
QString CompareController::activePath() const {
    const auto row = candidates().value(activePane()).toMap();
    return row.value("state").toString() == QLatin1String("ready") ? row.value("path").toString() : QString{};
}

// ---- what happens to the viewer ----
void CompareController::viewerChanged() {
    if (!isOpen()) return;
    const auto path = m_viewer.path(), folder = m_viewer.folder();
    if (!sameFile(folder, m_folder)) { end(); return; }
    if (!sameFile(path, m_photo)) {
        if (!m_photoGone) { end(); return; }
        m_photo = path;
        m_photoGone = path.isEmpty();
    }
    schedulePump();   // its photo may have arrived
}
void CompareController::renamed(const QString& from, const QString& to) {
    if (!isOpen()) return;
    for (auto* known : {&m_photo, &m_folder}) if (const auto now = remapped(*known, from, to); !now.isEmpty()) *known = now;
    bool any = false;
    for (auto& job : m_jobs) {
        const auto now = remapped(job.path, from, to);
        if (now.isEmpty()) continue;
        // The name of the contents ends with the path, and they are the same under the new one.
        if (auto& contents = job.photo.sourceToken; contents.endsWith(job.path)) contents.replace(contents.size() - job.path.size(), job.path.size(), now);
        job.path = now;
        any = true;
    }
    if (any) emit changed();
}
void CompareController::removed(const std::function<bool(const QString&)>& gone, bool asked) {
    if (!isOpen()) return;
    if (gone(m_photo)) m_photoGone = true;   // the viewer goes on to another one
    const auto rows = candidates();
    for (int pane = 0; pane < rows.size() && isOpen(); ++pane) {
        if (!gone(rows[pane].toMap().value("path").toString())) continue;
        if (asked) m_session->removeCandidate(pane); else lose(pane);
    }
    if (photoCount() == 0) end();
}
void CompareController::folderChanged(const QString& folder, const fs_watch::Snapshot& before, const fs_watch::Snapshot& after) {
    if (!isOpen() || !before.complete || !after.complete) return;   // what wasn't listed isn't gone
    const auto rows = candidates();
    const auto open = m_viewer.path();
    std::optional<QHash<QString, QString>> moved;
    for (int pane = 0; pane < rows.size() && isOpen(); ++pane) {
        const auto row = rows[pane].toMap();
        const auto path = row.value("path").toString(), name = fs_watch::key(path), state = row.value("state").toString();
        if (path.isEmpty() || sameFile(path, open) || !sameFile(QFileInfo(path).path(), folder)) continue;
        const bool was = before.entries.contains(name), is = after.entries.contains(name);
        if (is && !was && state != QLatin1String("ready") && state != QLatin1String("loading")) retry(pane);   // it is back
        if (is || !was) continue;
        if (!moved) moved = fs_watch::renames(before, after);
        if (const auto now = moved->value(name); !now.isEmpty()) renamed(path, now); else lose(pane);
    }
}
void CompareController::lose(int pane) {
    const auto path = candidates().value(pane).toMap().value("path").toString();
    if (path.isEmpty() || !m_session->setCandidate(pane, path)) return;
    refuse(m_newest, PaneState::Failed, compare_messages::gone());   // known already, so no worker is asked
}
void CompareController::giveWay() {
    if (!m_client.active() || m_delivered) return;
    m_yielded = true;
    stop();
}

// ---- pictures ----
int CompareController::paneOf(quint64 generation) const {
    const int shown = m_surface.paneOf(generation);
    return shown >= 0 ? shown : m_jobs.value(generation).pane;
}
bool CompareController::pending(quint64 generation) const {
    const auto job = m_jobs.constFind(generation);
    return job != m_jobs.cend() && !job->over && (!job->shown || job->wantsDetail);
}
bool CompareController::wholeFits(const QSize& source) const { return !source.isEmpty() && bytesOf(source) <= m_surface.share(); }
int CompareController::maxEdge() const {
    int edge = detail::kFitBucketMaxEdge;
    while (edge > detail::kFitBucketMinEdge && qint64(edge) * edge * 4 > m_surface.share()) edge /= 2;
    return edge;
}
bool CompareController::canRefine(const Job& job) const {
    return job.photo.isScaled() && !job.noDetail
        && (wholeFits(job.photo.size()) || std::max(job.photo.pixels.width(), job.photo.pixels.height()) < maxEdge());
}
PhotoImage CompareController::photoOf(quint64 generation) const {
    const auto job = m_jobs.constFind(generation);
    if (job == m_jobs.cend()) return {};
    auto photo = job->photo;
    if (canRefine(*job)) photo.moreDetail = [self = QPointer<CompareController>(const_cast<CompareController*>(this)), generation] {
        // Queued: a canvas asks while it changes its view.
        if (self) QMetaObject::invokeMethod(self.data(), [self, generation] { if (self) self->wantDetail(generation); }, Qt::QueuedConnection);
    };
    return photo;
}
void CompareController::wantDetail(quint64 generation) {
    const auto job = m_jobs.find(generation);
    if (job == m_jobs.end() || !job->shown || job->wantsDetail || !canRefine(*job)) return;
    job->wantsDetail = true;
    job->probed = false;
    schedulePump();
}
void CompareController::schedulePump() {
    if (std::exchange(m_pumpQueued, true)) return;
    QMetaObject::invokeMethod(this, [this] { m_pumpQueued = false; pump(); }, Qt::QueuedConnection);
}
void CompareController::pump() {
    if (m_client.active() || m_stopping > 0 || m_waiting) return;
    if (m_yielded) {
        if (m_viewer.decoding()) { m_waiting = true; m_booked = 0; return; }   // the next read that ends looks again
        m_yielded = false;
    }
    // First a picture for every pane, then more detail; the active pane goes first each time.
    std::vector<quint64> order;
    for (auto job = m_jobs.cbegin(); job != m_jobs.cend(); ++job) if (pending(job.key())) order.push_back(job.key());
    const auto rank = [this](quint64 generation) {
        const int pane = paneOf(generation);
        return (m_jobs.value(generation).shown ? 100 : 0) + (pane == activePane() ? 0 : 1 + pane);
    };
    std::sort(order.begin(), order.end(), [&](quint64 a, quint64 b) { return rank(a) < rank(b); });
    for (const auto generation : order) {
        if (!pending(generation)) continue;
        if (const auto pause = m_jobs[generation].detailPause.remainingTime(); pause > 0) {
            if (!m_detailTimer.isActive() || m_detailTimer.remainingTime() > pause) m_detailTimer.start(int(pause));
            continue;
        }
        if (takeFromViewer(generation)) continue;
        const auto& job = m_jobs[generation];
        if (!job.shown && m_viewer.loading() && sameFile(job.path, m_viewer.path())) continue;   // both can show what is on its way
        decode(generation);
        if (m_client.active() || m_stopping > 0 || m_waiting) return;
    }
    if (std::exchange(m_worked, false)) m_viewer.working(false);
}
// The photo that is open needs no second decode, and its pixels count once in the ledger.
bool CompareController::takeFromViewer(quint64 generation) {
    auto& job = m_jobs[generation];
    if (m_viewer.loading() || !sameFile(job.path, m_viewer.path())) return false;
    const auto photo = m_viewer.photo();
    if (photo.isNull() || photo.sizeInBytes() > m_surface.share()) return false;
    if (job.shown && (photo.sourceToken.isEmpty() || photo.sourceToken != job.photo.sourceToken || photo.pixels.width() <= job.photo.pixels.width())) return false;
    job.path = m_viewer.path();   // one spelling, or the same contents would have two names
    give(generation, photo.pixels, photo.size(), photo.tier, photo.sourceToken);
    return true;
}
void CompareController::give(quint64 generation, const QImage& pixels, const QSize& source, DecodeTier tier, const QString& contents) {
    auto job = m_jobs.find(generation);
    if (job == m_jobs.end()) return;
    const auto before = job->photo;
    // Equal revisions are the same picture with more pixels. Without a proven name for its contents nobody knows that.
    if (!before.isNull() && (contents.isEmpty() || contents != before.sourceToken)) ++job->revision;
    job->photo = PhotoImage(pixels, source, generation, job->revision, tier);
    job->photo.sourceToken = contents;
    const bool had = std::exchange(job->shown, true);
    job->wantsDetail = false;
    if (m_blocked == generation) { m_blocked = 0; m_roomTimer.stop(); }
    const int pane = paneOf(generation);
    m_session->deliver(pane, generation, pixels, QLatin1String(decodeTierName(tier).data()));
    job = m_jobs.find(generation);
    if (job == m_jobs.end()) return;
    if (m_surface.photo(pane).cacheKey() == pixels.cacheKey()) { job->detailWaitMs = 0; return; }
    // The ledger had no room. What was there before may still be.
    job->photo = before;
    if (had && !m_surface.photo(pane).isNull()) {
        const int now = tierRank(before.tier), next = tierRank(tier);
        if (next > now || (next == now && pixels.width() > before.pixels.width())) laterDetail(*job); else job->noDetail = true;
        return;
    }
    job->shown = false;
    job->over = true;
}
void CompareController::refuse(quint64 generation, PaneState state, const QString& message) {
    const auto job = m_jobs.find(generation);
    if (job == m_jobs.end()) return;
    job->over = true;
    m_session->fail(paneOf(generation), generation, state, message);
}
void CompareController::laterDetail(Job& job) {
    job.wantsDetail = true;
    job.probed = false;   // what was decoded may be in the cache by then
    job.detailWaitMs = std::clamp(job.detailWaitMs * 2, kDetailWaitMs, 60000);
    job.detailPause.setRemainingTime(job.detailWaitMs);
}
void CompareController::stop() {
    m_running = 0;
    if (!m_client.active()) { m_client.cancel(); schedulePump(); return; }
    ++m_stopping;
    // The next one starts when the process is gone: never two at a time. Only one that hangs, on a drive that doesn't answer, is
    // left behind. What it takes stays booked.
    const auto over = [this, counted = std::make_shared<bool>(true)] {
        if (std::exchange(*counted, false)) { --m_stopping; schedulePump(); }
    };
    m_client.cancel(over);
    QTimer::singleShot(kEndingMs, this, over);
}
void CompareController::failed(quint64 generation, DecodeFailure failure, const QString& detail) {
    const auto job = m_jobs.find(generation);
    if (m_delivered || job == m_jobs.end() || !pending(generation)) { stop(); return; }   // it has done its work
    const bool memory = failure == DecodeFailure::Headroom || failure == DecodeFailure::Admission || failure == DecodeFailure::TransferBuffer;
    if (job->shown) {   // the picture stays; only its detail has to wait, or can't be had
        if (memory && !m_tooLarge) {
            laterDetail(*job);
        } else {
            job->wantsDetail = false;
            job->noDetail = true;
        }
    } else if (failure == DecodeFailure::Admission) {
        // Other reads have the memory that all of them share. They end soon, and say so, or one has just ended.
        m_waiting = !hasRoom(m_booked);
        if (m_blocked != generation) { m_blocked = generation; m_roomTimer.start(); }
    } else if (m_tooLarge) {
        refuse(generation, PaneState::TooLarge, compare_messages::tooLarge(paneCount()));
    } else if (tooLargeForDecoder(failure, detail)) {   // on its own it wouldn't open either
        job->hopeless = true;
        refuse(generation, PaneState::TooLarge, QCoreApplication::translate("Compare", "Glancelot can't open this photo. It has more than 67 megapixels, or a side longer than 32,768 pixels."));
    } else if (memory) {
        refuse(generation, PaneState::Refused, compare_messages::memory(paneCount()));
    } else if (!job->whole && wholeFits(m_source)) {
        job->whole = true;   // its codec can't scale it; the whole photo has room too
    } else {
        refuse(generation, PaneState::Failed, reason(failure, detail));
    }
    stop();
}
void CompareController::decode(quint64 generation) {
    const auto& job = m_jobs[generation];
    const auto& ladder = DecodeLadder::instance();
    const QString file = job.path;
    const bool raw = RawPreviewExtractor::isRawExtension(file);
    const bool whole = job.whole || !ladder.enabled || (job.shown && wholeFits(job.photo.size()));
    detail::DecodeCacheKey key{fs_watch::key(file), raw ? DecodeTier::Preview : whole ? DecodeTier::Full : DecodeTier::Fit};
    if (!whole) key.sizeBucket = job.shown ? maxEdge() : std::min(DecodeLadder::bucketFor(m_paneEdge > 0 ? m_paneEdge : kUnknownPaneEdge), maxEdge());

    const bool revisionOnly = !job.probed && m_viewer.cache->contains(key);
    DecodeClient::Request request{file, generation, JobPriority::Foreground, revisionOnly, true};
    request.tier = key.tier;
    request.edge = key.sizeBucket;
    request.program = m_viewer.program;
    request.leadingArguments = m_viewer.arguments;
    m_tooLarge = false;
    m_source = {};
    m_booked = 0;
    m_delivered = false;
    m_running = generation;
    m_worked = true;
    m_viewer.working(true);

    DecodeClient::Handlers handlers;
    if (m_viewer.started) handlers.started = [this, file, revisionOnly](QProcess* process) {
        m_viewer.started(process, revisionOnly ? QStringLiteral("compare-revision") : QStringLiteral("compare"), file);
    };
    handlers.raiseToFull = [this](const DecodeClient::Probe& photo) {
        m_source = photo.sourceSize;
        return !DecodeLadder::pays(photo) && wholeFits(photo.sourceSize);   // decoded once instead of twice
    };
    handlers.fits = [this](const DecodeClient::Need& need, quint64 allowance) {
        if (need.bytes > m_surface.share()) { m_tooLarge = true; return false; }
        m_booked = detail::bookedBytes(need.bytes, need.held);
        // The photo that is open goes first: what its decodes take isn't there for a pane. The cached photos give way.
        allowance = DecodeLadder::instance().allowance(allowance);
        const quint64 needed = need.total() + (m_viewer.decodeBytes ? m_viewer.decodeBytes() : 0);
        if (needed > allowance) return false;
        if (needed + quint64(m_viewer.cache->bytes()) > allowance) { m_viewer.cache->clear(); m_viewer.cacheChanged(); }
        return true;
    };
    handlers.failed = [this, generation](DecodeFailure failure, const QString& detail) { failed(generation, failure, detail); };
    handlers.timedOut = [this, generation] {
        if (m_delivered || !pending(generation) || m_jobs.value(generation).shown) { failed(generation, DecodeFailure::UnknownResponse, {}); return; }
        refuse(generation, PaneState::Failed, QCoreApplication::translate("Compare", "Opening this photo took too long. Its drive may be slow or disconnected."));
        stop();
    };
    handlers.processError = [this, generation](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;   // exited follows
        if (pending(generation)) refuse(generation, PaneState::Failed, QCoreApplication::translate("Compare", "A part of Glancelot is missing (glancelot-decoder), so photos can't be opened. Install Glancelot again."));
        stop();
    };
    handlers.exited = [this, generation](int, QProcess::ExitStatus) { failed(generation, DecodeFailure::UnknownResponse, {}); };
    handlers.revision = [this, generation, key, file](const QString& sourceToken) {
        detail::DecodeCacheKey hit;
        detail::DecodeFacts about;
        const QImage cached = m_viewer.cache->reuse(key, sourceToken, &hit, &about);
        stop();
        const auto job = m_jobs.find(generation);
        if (job == m_jobs.end()) return;
        job->probed = true;
        if (cached.isNull()) { if (m_viewer.cache->removeSource(key.source)) m_viewer.cacheChanged(); return; }
        // A cached photo can be larger than a pane may hold. Then it is decoded for the pane.
        const auto contents = m_viewer.cachedContents(file, sourceToken);
        if (cached.sizeInBytes() > m_surface.share() || (job->shown && contents != job->photo.sourceToken)) return;
        give(generation, cached, about.sourceSize, hit.tier, contents);
    };
    handlers.decoded = [this, generation, source = key.source](DecodeClient::Result result) {
        if (result.pixels.isNull()) { failed(generation, DecodeFailure::TransferBuffer, {}); return; }
        const auto job = m_jobs.constFind(generation);
        if (job == m_jobs.cend()) { stop(); return; }
        const auto contents = m_viewer.contents(job->path, result);
        const detail::DecodeCacheKey decoded{source, result.tier, result.edge};
        if (m_viewer.cache->reuse(decoded, result.sourceToken).isNull()) {   // never a smaller picture for a larger one
            m_viewer.cache->insert(decoded, result.pixels, result.sourceToken, m_viewer.facts(result));
            m_viewer.cacheChanged();
        }
        if (job->shown && (contents != job->photo.sourceToken || result.sourceSize != job->photo.size())) {
            m_session->setCandidate(paneOf(generation), job->path);   // the file has changed since: begin again with the new one
            return;
        }
        m_client.acknowledge();
        m_delivered = true;   // whoever asks for more detail from here on waits until this worker has gone
        give(generation, result.pixels, result.sourceSize, result.tier, contents);
    };
    m_client.start(std::move(request), std::move(handlers));
}
}
