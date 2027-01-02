#include "glancelot/perf_trace.hpp"
#include <QCoreApplication>
#include "../core/perf_context.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/filter_state.hpp"
#include "glancelot/seen_files.hpp"
#include "glancelot/io_scheduler.hpp"
#include "../core/hidden_items.hpp"
#include "directory_scan.hpp"
#include "locale_format.hpp"
#include "metadata_keys.hpp"
#include "thumbnail_id.hpp"
#include <QDateTime>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <optional>
#include <type_traits>
#include <utility>

namespace {
using directory_scan::keyFor;
using directory_scan::Listing;
using directory_scan::Row;
constexpr int kMaxConcurrentListings = 2;
constexpr std::size_t kMaxEntries = 100000;
// Above this many separate insertion/removal runs a refresh resets instead of merging in place (bounded GUI work).
constexpr int kMaxMergeRuns = 32;
// Arrival publication: one delta per tick, so a large folder arriving costs the GUI thread a bounded share of each frame.
constexpr int kDrainIntervalMs = 16;
constexpr qint64 kDrainBudgetMs = 6;
// While rows are provisional the index stores positions inside the folder or file segment: inserting a folder shifts
// every file's row, and this keeps that insert from rewriting the index. See Private::rowOfKey.
constexpr int kMetaTickMs = 16, kMetaTickBudgetMs = 4, kMetaRowsPerSignal = 64;
constexpr int kFolderSegment = 1 << 30;
constexpr int kOnlineOnlyRole = Qt::UserRole + 100; // "onlineOnly", CLOUD-FILES: a photo whose content isn't on this computer

glancelot::SortSpec sortSpec(const QString& key, bool descending) {
    glancelot::SortSpec spec;
    spec.key = key == "modified" ? glancelot::SortKey::Modified : key == "size" ? glancelot::SortKey::Size
             : key == "shuffle" ? glancelot::SortKey::Shuffle : key == "captured" ? glancelot::SortKey::Captured
             : key == "dimensions" ? glancelot::SortKey::Dimensions : glancelot::SortKey::Name;
    spec.descending = descending;
    return spec;
}

}

// What the model shares with its two metadata workers. They outlive it if a read hangs.
struct MetaWork {
    std::mutex mutex;
    std::vector<QString> done;                               // path keys that have been dealt with
    std::optional<std::vector<glancelot::MetaFile>> window;  // the newest window; one worker takes it when it is free
    std::stop_source windowStop;
    bool windowRunning{};
};
enum class PassState { None, Waiting, Running, Complete, Partial };

struct DirectoryEntryModel::Private {
    DirectoryEntryModel* q;
#ifdef GLANCELOT_FS_WATCH_TESTING
    std::function<void(const fs_watch::ModelPublicationStats&)> publicationTiming=fs_watch::modelPublicationTiming;
    fs_watch::ModelPublicationStats publicationStats;
    struct { qint64 ms{}; } definitiveStats; // the rows' share of a publication split around the identity probes
#endif
    QString directory, directoryKey, currentImage, currentKey;
    std::vector<Row> rows;
    QHash<QString, int> index;
    Listing rawListing;
    glancelot::FilterSpec filter;
    int kindWanted{-1}; // -1: every kind; otherwise a glancelot::EntryKind value (F042 type chip)
    std::shared_ptr<const QSet<QString>> photoPass; // C2B
    bool filtering() const { return filter.isActive() || kindWanted >= 0 || photoPass; }
    QSet<QString> selected;
    QSet<QString> previousSelection;
    QString previousAnchor,previousCursor;
    fs_watch::Snapshot identities;
    // What a row stands for: the file that its picture of this epoch was read from, else what the listing on screen had for it. Both by key.
    std::shared_ptr<const directory_scan::RowFacts> facts;
    QHash<QString, glancelot::SeenFile> pictures; // pictureRead()
    bool newFacts{};
    // A tick stands for what the row stood for. Only ticks whose row stands for something else by now are in here, until tileShown().
    QHash<QString, glancelot::SeenFile> ticked, previousTicked;
    int tickChanges{};
    std::shared_ptr<const directory_scan::RowFacts> tickedIn; // while no listing is on screen: the one that the ticks belong to
    QString anchorKey, cursorKey;
    glancelot::SortSpec sort;
    bool includeHidden{}, active{}, loading{}, accessible{true}, truncated{}, wanted{};
    bool sortPending{}, sortPartial{};
    std::unique_ptr<glancelot::SortKeyLease> sortKeys; // while the folder shows in an order that needs them
    quint64 epoch{1}, generation{};
    int inFlight{};
    std::stop_source stop;
    // First listing of a folder: the worker's queue of provisional rows, drained on a timer under the GUI budget.
    std::shared_ptr<directory_scan::Arrivals> arrivals;
    QTimer drainTimer;
    std::optional<Listing> finished;   // the finished scan, waiting for the batches queued before it
    bool arriving{};                   // a first listing whose definitive order is not published yet
    bool provisional{};                // rows are in arrival order, and `index` holds segment positions
    bool hiddenOnly{};
    bool finishedHiddenOnly{};         // what `finished` says about it
    bool rowsWithHidden{};             // which kind of listing the rows came from
    bool refreshAfterArrival{};        // a change arrived mid-listing: finish it, then refresh, rather than start over
    int provisionalFolders{};
    directory_scan::Tuning tuning;
    directory_scan::Enumerator enumerator;
    std::function<void(std::stop_token)> beforeProbes;
#ifdef GLANCELOT_PERF_ENUM_TESTING
    std::function<void()> beforeDryCheck;
#endif
    // Heap-allocated so a listing wedged in the OS (dead network share) can be abandoned at teardown.
    QThreadPool* pool = new QThreadPool;

    // META-ROLES. The values stay in MetadataKeyCache, by path key and revision, where data() finds them without I/O: a row
    // that moves keeps its own, and a row that changed has none. The model knows what is on its way.
    std::shared_ptr<MetaWork> meta = std::make_shared<MetaWork>();
    QThreadPool* metaPool = new QThreadPool; // abandoned like the other
    QTimer metaTimer;
    QSet<QString> metaPending;               // the window's rows that are not known yet
    std::vector<QString> metaDone; std::size_t metaNext{};
    std::optional<std::pair<int, int>> metaWindow;
    PassState passState{PassState::None};
    std::stop_source passStop;
    std::shared_ptr<std::atomic<PassState>> passResult;
    std::vector<glancelot::MetaFile> passFiles; std::size_t passNext{}; bool passListing{}; // what the pass reads, gathered over several ticks

    explicit Private(DirectoryEntryModel* owner) : q(owner) {
        pool->setMaxThreadCount(kMaxConcurrentListings);
        glancelot::IoScheduler::instance(); // made here, so that it belongs to the GUI thread and not to a listing's
#ifdef GLANCELOT_PERF_ENUM_TESTING
        tuning = directory_scan::testSeam.tuning; enumerator = directory_scan::testSeam.enumerator; beforeProbes = directory_scan::testSeam.beforeProbes;
        beforeDryCheck = directory_scan::testSeam.beforeDryCheck;
#endif
        // The window and the key pass, and room for reads that hang: two at most for each dead drive. Otherwise they run in turn.
        metaPool->setMaxThreadCount(8);
        metaTimer.setInterval(kMetaTickMs);
        QObject::connect(&metaTimer, &QTimer::timeout, q, [this] { publishMetadata(); });
        drainTimer.setInterval(kDrainIntervalMs);
        QObject::connect(&drainTimer, &QTimer::timeout, q, [this] { drain(); });
        // Connected before anything outside the model, so the totals are forgotten before any reader hears of a change.
        const auto forget = [this] { selectionTotals.reset(); };
        QObject::connect(q, &DirectoryEntryModel::selectionChanged, q, forget);
        QObject::connect(q, &DirectoryEntryModel::countChanged, q, forget);
        QObject::connect(q, &DirectoryEntryModel::directoryChanged, q, forget);
        QObject::connect(q, &QAbstractItemModel::rowsInserted, q, forget);
        QObject::connect(q, &QAbstractItemModel::rowsRemoved, q, forget);
        QObject::connect(q, &QAbstractItemModel::modelReset, q, forget);
        QObject::connect(q, &QAbstractItemModel::layoutChanged, q, forget);
        QObject::connect(q, &QAbstractItemModel::dataChanged, q, forget);
    }
    // Every selectionChanged makes QML read the count, the bytes and the summary several times. Walking 100,000 rows
    // for each read cost about 50 ms per signal with one row selected, so the totals come from the selected keys,
    // once, and are kept until the rows or the selection change.
    struct SelectionTotals { int count{}; qint64 bytes{}; };
    mutable std::optional<SelectionTotals> selectionTotals;
    // Inside a merge or a tick's inserts the index lags the rows, so a lookup by key is not yet true there. A reader
    // woken by a signal from inside one walks the rows instead, and nothing is kept.
    int changingRows{};
    struct ChangingRows {
        int& depth;
        explicit ChangingRows(int& value) : depth(value) { ++depth; }
        ~ChangingRows() { --depth; }
    };
    SelectionTotals walkRows() const {
        SelectionTotals result;
        if (!accessible || selected.isEmpty()) return result;
        for (const auto& row : rows) {
            if (!selected.contains(row.key)) continue;
            ++result.count;
            if (row.size > 0) result.bytes += row.size;
        }
        return result;
    }
    SelectionTotals totals() const {
        if (selectionTotals) return *selectionTotals;
        if (changingRows) return walkRows();
        SelectionTotals result;
        if (accessible) {
            for (const auto& key : selected) {
                const int row = rowOfKey(key);
                if (row < 0 || row >= int(rows.size()) || rows[std::size_t(row)].key != key) continue;
                ++result.count;
                if (rows[std::size_t(row)].size > 0) result.bytes += rows[std::size_t(row)].size;
            }
        }
        selectionTotals = result;
        return result;
    }
    ~Private() {
        stop.request_stop();
        if (pool->waitForDone(1000)) delete pool;
        // else: abandon the pool; its job owns only by-value captures.
        dropMetadata();
        if (metaPool->waitForDone(1000)) delete metaPool;
    }
    int rowOfKey(const QString& key) const {
        const int value = key.isEmpty() ? -1 : index.value(key, -1);
        if (value < 0 || !provisional) return value;
        return value & kFolderSegment ? value & ~kFolderSegment : provisionalFolders + value;
    }
    bool passesFilter(const Row& row) const {
        return (!filter.isActive() || filter.matches(row.name)) && (kindWanted < 0 || int(row.kind) == kindWanted)
            && (!photoPass || (row.kind == glancelot::EntryKind::Image && photoPass->contains(row.key)));
    }
    void setLoading(bool value) { if (loading != value) { loading = value; emit q->loadingChanged(); } }
    void holdSortKeys() {
        const bool wants = active && !directory.isEmpty() && glancelot::detail::needsSortKeys(sort.key);
        if (wants ? sortKeys && sortKeys->folder() == directoryKey : !sortKeys) return;
        const auto before = std::move(sortKeys); // until the next one is held
        if (wants) sortKeys = std::make_unique<glancelot::SortKeyLease>(directory, [this] { refresh(); });
    }
    void setSortState(bool pending, bool partial) {
        if (sortPending == pending && sortPartial == partial) return;
        sortPending = pending; sortPartial = partial;
        emit q->sortStateChanged();
    }
    void setArriving(bool value) { if (arriving != value) { arriving = value; emit q->arrivingChanged(); } }
    // The rows stay provisional, and rowOfKey reads `index` by segment, until the row signals that replace them: a
    // reader woken by an about-to signal (the view saving what it shows) still finds the rows it is about to lose.
    void endProvisional() { provisional = false; provisionalFolders = 0; }
    void applyFilter(bool definitive = false) {
        q->beginResetModel();
        if (definitive) endProvisional();
        rows.clear();
        index.clear();
        if (provisional) {
            // rawListing is in arrival order here and has no index yet.
            provisionalFolders = 0;
            std::vector<Row> files;
            for (const auto& row : rawListing.rows) {
                if (!passesFilter(row)) continue;
                if (row.kind == glancelot::EntryKind::Folder) { index.insert(row.key, kFolderSegment | provisionalFolders++); rows.push_back(row); }
                else { index.insert(row.key, int(files.size())); files.push_back(row); }
            }
            rows.insert(rows.end(), std::make_move_iterator(files.begin()), std::make_move_iterator(files.end()));
        } else if (!filtering()) {
            rows = rawListing.rows;
            index = rawListing.index;
        } else {
            rows.reserve(rawListing.rows.size());
            index.reserve(rawListing.index.size());
            for (const auto& row : rawListing.rows) {
                if (passesFilter(row)) {
                    index.insert(row.key, int(rows.size()));
                    rows.push_back(row);
                }
            }
        }
        q->endResetModel();
        emit q->countChanged();
        emit q->filterChanged();
        emit q->selectionChanged();
        if (!definitive) requestWindow(); // other photos may be on screen now, though the view hasn't moved
    }
    // C2B: the rows that the filters leave now, in place where that is cheap, as a refresh does it.
    void project(bool filterNews) {
        Listing next;
        next.sortPartial = sortPartial;
        for (const auto& row : rawListing.rows) {
            if (!passesFilter(row)) continue;
            next.index.insert(row.key, int(next.rows.size()));
            next.rows.push_back(row);
        }
        const bool same = std::equal(rows.cbegin(), rows.cend(), next.rows.cbegin(), next.rows.cend(), [](const Row& a, const Row& b) { return a.key == b.key; });
        if (same && !filterNews) return;
        if (!same) merge(std::move(next));
        if (!same) emit q->countChanged();
        if (filterNews) emit q->filterChanged();
        emit q->selectionChanged();
        if (!same) requestWindow();
    }
    static bool hasMetadata(const Row& row) { return row.kind == glancelot::EntryKind::Image && row.size >= 0; }
    static std::optional<glancelot::MetaKeys> metadataOf(const Row& row) {
        return hasMetadata(row) ? glancelot::knownMetaKeys(row.key, std::uintmax_t(row.size), row.stamp, row.remote) : std::nullopt;
    }
    QString metaState(const Row& row) const {
        if (!hasMetadata(row)) return QStringLiteral("unavailable");
        const auto keys = metadataOf(row);
        if (!keys && row.remote) return QStringLiteral("unavailable"); // reading it could start a download
        if (!keys || !glancelot::hasRating(*keys)) return metaPending.contains(row.key) ? QStringLiteral("pending") : QStringLiteral("unrequested");
        return keys->state == glancelot::MetaState::Ready ? QStringLiteral("ready")
             : keys->state == glancelot::MetaState::Failed ? QStringLiteral("failed") : QStringLiteral("unavailable");
    }
    void metadataChanged(std::vector<int> changed) {
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        for (std::size_t from = 0; from < changed.size();) {
            std::size_t to = from + 1;
            while (to < changed.size() && to - from < std::size_t(kMetaRowsPerSignal) && changed[to] == changed[to - 1] + 1) ++to;
            emit q->dataChanged(q->index(changed[from]), q->index(changed[to - 1]),
                {CaptureTimeRole, PixelWidthRole, PixelHeightRole, RatingRole, MetaStateRole, OwnRatingRole, kOnlineOnlyRole});
            from = to;
        }
    }
    void requestWindow() {
        if (!active || !metaWindow) return;
        auto [first, last] = *metaWindow;
        first = std::max(first, 0); last = std::min(last, int(rows.size()) - 1); // before the middle is taken, which could overflow
        if (last - first >= kMaxMetadataWindow) { first += (last - first + 1 - kMaxMetadataWindow) / 2; last = first + kMaxMetadataWindow - 1; }
        const auto before = std::exchange(metaPending, {});
        std::vector<glancelot::MetaFile> files;
        std::vector<int> changed;
        for (int i = first; i <= last; ++i) {
            const Row& row = rows[std::size_t(i)];
            if (!hasMetadata(row)) continue;
            const auto keys = metadataOf(row);
            if (keys && glancelot::hasRating(*keys)) { if (before.contains(row.key)) changed.push_back(i); continue; }
            if (!keys && row.remote) { if (before.contains(row.key)) changed.push_back(i); continue; }
            files.push_back({row.path, row.key, std::uintmax_t(row.size), row.stamp});
            metaPending.insert(row.key);
            if (!before.contains(row.key)) changed.push_back(i);
        }
        for (const auto& key : before) if (const int row = metaPending.contains(key) ? -1 : rowOfKey(key); row >= 0) changed.push_back(row);
        startWindow(std::move(files));
        metadataChanged(std::move(changed));
    }
    void startWindow(std::vector<glancelot::MetaFile> files) {
        const std::scoped_lock lock(meta->mutex);
        meta->windowStop.request_stop(); meta->windowStop = {};
        meta->window.reset();
        if (files.empty()) return;
        meta->window = std::move(files);
        if (!metaTimer.isActive()) metaTimer.start();
        if (std::exchange(meta->windowRunning, true)) return; // it takes the newest window next
        metaPool->start([work = meta] {
            for (;;) {
                std::vector<glancelot::MetaFile> window; std::stop_token stop;
                {
                    const std::scoped_lock lock(work->mutex);
                    if (!work->window) { work->windowRunning = false; return; }
                    window = std::move(*work->window); work->window.reset(); stop = work->windowStop.get_token();
                }
                glancelot::loadMetaKeys(window, glancelot::MetaPass::Window, stop, [&](const QString& key) { const std::scoped_lock lock(work->mutex); work->done.push_back(key); });
            }
        });
    }
    void setPassState(PassState state) {
        const auto pending = [](PassState value) { return value == PassState::Waiting || value == PassState::Running; };
        const auto before = std::exchange(passState, state);
        if (pending(before) != pending(state) || (before == PassState::Partial) != (state == PassState::Partial)) emit q->sortStateChanged();
    }
    void startPass() {
        passStop = {}; passResult = std::make_shared<std::atomic<PassState>>(PassState::Running);
        passFiles.clear(); passNext = 0; passListing = true;
        if (!metaTimer.isActive()) metaTimer.start();
        setPassState(PassState::Running);
    }
    // Every photo of the folder, also those that a filter hides. A listing that replaces the rows ends the pass first.
    void listPass(const QElapsedTimer& budget) {
        const auto& all = rawListing.rows;
        if (passNext == 0) passFiles.reserve(all.size());
        while (passNext < all.size()) {
            if (budget.elapsed() >= kMetaTickBudgetMs) return;
            for (const auto end = std::min(passNext + 256, all.size()); passNext < end; ++passNext) {
                const Row& row = all[passNext];
                if (hasMetadata(row) && (!row.remote || metadataOf(row))) passFiles.push_back({row.path, row.key, std::uintmax_t(row.size), row.stamp});
            }
        }
        passListing = false;
        metaPool->start([work = meta, files = std::exchange(passFiles, {}), stop = passStop.get_token(), result = passResult] {
            const bool complete = glancelot::loadMetaKeys(files, glancelot::MetaPass::Folder, stop, [&](const QString& key) { const std::scoped_lock lock(work->mutex); work->done.push_back(key); });
            *result = complete ? PassState::Complete : PassState::Partial;
        });
    }
    void stopPass() { passStop.request_stop(); passResult.reset(); passListing = false; passFiles = {}; }
    // The rows are gone: nothing on its way is wanted.
    void dropMetadata() {
        stopPass();
        metaTimer.stop(); metaWindow.reset(); metaPending.clear(); metaDone.clear(); metaNext = 0;
        { const std::scoped_lock lock(meta->mutex); meta->windowStop.request_stop(); meta->window.reset(); }
        meta = std::make_shared<MetaWork>(); // a read that hangs in the old folder doesn't keep the next one waiting
    }
    // The rows were replaced by a new listing of the same folder, so the window's rows may be other photos now.
    void renewMetadata() {
        const bool wantPass = passState == PassState::Waiting;
        if (!wantPass) { stopPass(); setPassState(PassState::None); }
        requestWindow();
        if (wantPass) startPass();
    }
    void publishMetadata() {
        QElapsedTimer budget; budget.start();
        if (passListing) listPass(budget);
        const auto result = passResult ? passResult->load() : PassState::None; // before the rows, so that none follow its end
        bool running = false;
        if (metaNext == metaDone.size()) {
            metaDone.clear(); metaNext = 0;
            const std::scoped_lock lock(meta->mutex);
            metaDone.swap(meta->done); running = meta->windowRunning;
        } else running = true;
        while (metaNext < metaDone.size()) {
            if (budget.elapsed() >= kMetaTickBudgetMs) return;
            std::vector<int> changed;
            for (int i = 0; i < kMetaRowsPerSignal && metaNext < metaDone.size(); ++i, ++metaNext) {
                metaPending.remove(metaDone[metaNext]);
                if (const int row = rowOfKey(metaDone[metaNext]); row >= 0) changed.push_back(row);
            }
            metadataChanged(std::move(changed));
        }
        if (running || result == PassState::Running) return;
        if (!metaDone.empty()) return; // once more, for what came in meanwhile
        metaTimer.stop();
        if (passResult && passState == PassState::Running) setPassState(result);
    }
    // Newest request wins: stale work is cancelled; at most kMaxConcurrentListings run and one request waits.
    void request() {
        if (!active || directory.isEmpty()) return;
        abandonScan();
        stop = std::stop_source{};
        wanted = true;
        // Provisional rows belong to the abandoned scan, in an order nothing will finish.
        if (provisional) release();
        // A folder with rows on screen keeps them until its new listing is finished; only a first listing arrives.
        if (rows.empty() && rawListing.rows.empty()) {
            arrivals = std::make_shared<directory_scan::Arrivals>(std::size_t(std::max(1, tuning.queuedRows)));
            drainTimer.start();
            setArriving(true);
        }
        setLoading(true);
        setSortState(glancelot::detail::needsSortKeys(sort.key), sortPartial);
        pump();
    }
    void abandonScan() {
        stop.request_stop(); ++generation; wanted = false;
        arrivals.reset(); finished.reset(); refreshAfterArrival = false;
        drainTimer.stop();
        setArriving(false); setHiddenOnly(false);
    }
    void setHiddenOnly(bool value) { if (std::exchange(hiddenOnly, value) != value) emit q->hiddenOnlyChanged(); }
    void refresh() {
        if (arrivals) refreshAfterArrival = true; else request();
    }
    void pump() {
        if (!wanted || inFlight >= kMaxConcurrentListings) return;
        wanted = false;
        ++inFlight;
        const quint64 token = generation;
        struct Look { std::filesystem::path folder; bool onlyHidden{}; };
        const auto look = std::make_shared<Look>(); // the worker's until it has finished
        auto* watcher = new QFutureWatcher<Listing>(q);
        QObject::connect(watcher, &QFutureWatcher<Listing>::finished, q, [this, watcher, token, look] {
            // Single consumer, reached only after finished: move the rows out
            // instead of deep-copying a 100k-row vector on the GUI thread and
            // leaving a second copy for deferred watcher destruction.
            static_assert(std::is_nothrow_move_constructible_v<Listing>);
            auto listing = watcher->future().takeResult(); watcher->deleteLater(); --inFlight;
            if (token != generation || !active || listing.cancelled) {
                glancelot::perf::ScopedSpan publication(glancelot::perf::Stage::Publish, token);
                publication.setFlags(token != generation || !active ? glancelot::perf::Stale : glancelot::perf::Cancelled);
            } else { finished = std::move(listing); finishedHiddenOnly = look->onlyHidden; drain(); }
            pump();
        });
        // Every listing leaves out the file that an export is writing, and the files with ratings and edits are hidden items. What is left out
        // here doesn't count towards the limit, so that isn't the source's to keep.
        directory_scan::Enumerator source = [from = enumerator, look](const std::filesystem::path& folder, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            std::size_t taken = 0;
            bool more = false;
            const directory_scan::Sink others = [&](glancelot::DirectoryEntry&& entry) {
                if (entry.kind != glancelot::EntryKind::Folder) {
                    const auto name = glancelot::detail::nameOf(entry.path);
                    if (glancelot::detail::isExportInProgress(name)) return true;
                    if (glancelot::detail::isSidecarName(name)) {
                        if (!hidden) return true;
                        entry.hidden = true;
                    }
                }
                if (taken >= limit) { more = true; return false; }
                ++taken;
                return sink(std::move(entry));
            };
            look->folder = folder; // the real one, where the way to it has a link
            constexpr auto kAll = std::size_t(-1);
            auto outcome = from ? from(folder, hidden, cancel, kAll, others) : directory_scan::enumerate(folder, hidden, cancel, kAll, others);
            if (more) { outcome.truncated = true; outcome.cancelled = cancel.stop_requested(); }
            return outcome;
        };
        directory_scan::Request scan{directory, sort, includeHidden, kMaxEntries, identities, tuning, std::move(source), beforeProbes, facts ? facts : tickedIn};
        watcher->setFuture(QtConcurrent::run(pool, [scan = std::move(scan), queue = arrivals, cancel = stop.get_token(), token, look] {
            glancelot::perf::detail::GenerationContext context(token);
            auto listing = directory_scan::scan(scan, queue, cancel);
            // Only a folder that seems empty is looked at once more, as far as its first hidden item.
            if (!scan.includeHidden && listing.accessible && !listing.cancelled && listing.rowCount == 0)
                scan.enumerator(std::filesystem::path(look->folder), true, cancel, scan.limit, [&](glancelot::DirectoryEntry&& entry) { look->onlyHidden = entry.hidden; return false; });
            return listing;
        }));
    }
    // Queued rows first, under the budget; the finished scan publishes once nothing queued before it is left.
    void drain() {
        if (arrivals && !publishBatches()) return;
        if (finished) publishFinished();
    }
    // One tick's delta: at most one insert for folders and one for files. Returns true when the queue ran dry.
    bool publishBatches() {
        if (arrivals->held()) return false;
        auto batch = arrivals->take();
        if (!batch) return true;
        QElapsedTimer budget; budget.start();
        std::optional<Listing> definitive;
        bool dry = false;
        { glancelot::perf::ScopedSpan publication(glancelot::perf::Stage::Publish, generation);
        std::vector<Row> folders, files;
        const int cursorBefore = rowOfKey(cursorKey);
        bool selectedArrived = false; // a kept selection's row came in: the count, bytes and summary grew
        const auto admit = [&](std::vector<Row>& from, std::vector<Row>& to, bool folder) {
            for (auto& row : from) {
                rawListing.rows.push_back(row);
                if (!passesFilter(row)) continue;
                if (!selected.isEmpty() && selected.contains(row.key)) selectedArrived = true;
                index.insert(row.key, folder ? kFolderSegment | (provisionalFolders + int(to.size())) : int(rows.size()) - provisionalFolders + int(to.size()));
                to.push_back(std::move(row));
            }
        };
        do {
            if (batch->definitive) { definitive = std::move(batch->definitive); batch.reset(); break; }
            provisional = true;
            admit(batch->folders, folders, true);
            admit(batch->files, files, false);
            batch.reset();
        } while (budget.elapsed() < kDrainBudgetMs && (batch = arrivals->take()));
#ifdef GLANCELOT_PERF_ENUM_TESTING
        if (definitive && beforeDryCheck) beforeDryCheck();
#endif
        // The definitive batch is the end of the queue, and it stops the timer: whatever the clock says now, nothing
        // would call again for a finished scan.
        dry = definitive.has_value() || (!batch && budget.elapsed() < kDrainBudgetMs);
        publication.setBytes(folders.size() + files.size());
        { const ChangingRows changing(changingRows);
        if (!folders.empty()) {
            q->beginInsertRows({}, provisionalFolders, provisionalFolders + int(folders.size()) - 1);
            rows.insert(rows.begin() + provisionalFolders, std::make_move_iterator(folders.begin()), std::make_move_iterator(folders.end()));
            provisionalFolders += int(folders.size());
            q->endInsertRows();
        }
        if (!files.empty()) {
            q->beginInsertRows({}, int(rows.size()), int(rows.size() + files.size()) - 1);
            rows.insert(rows.end(), std::make_move_iterator(files.begin()), std::make_move_iterator(files.end()));
            q->endInsertRows();
        }
        }
        // Every selectionChanged re-reads the selection, so this says only what changed: the cursor's row moved below
        // inserted folders or has just arrived, or a selected row arrived. Only a kept selection's keys can arrive
        // selected (select-all during arrival covers the rows already here), so that costs at most one signal per tick.
        if (selectedArrived || rowOfKey(cursorKey) != cursorBefore) emit q->selectionChanged();
        if (!folders.empty() || !files.empty()) emit q->countChanged();
        if (provisional && !accessible) { accessible = true; emit q->directoryChanged(); } // recovering: rows, not the failure, are showing
        }
        if (definitive) publishDefinitive(std::move(*definitive));
        return dry;
    }
    // The order is final and the rows are complete; only the identity baseline is still on its way.
    void publishDefinitive(Listing listing) {
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer publicationClock;publicationClock.start();
#endif
        glancelot::perf::ScopedSpan publication(glancelot::perf::Stage::Publish, generation);
        publication.setBytes(listing.rows.size());
        drainTimer.stop(); // the queue is finished; the scan's end wakes drain() itself
        const bool wasAccessible = accessible, wasTruncated = truncated;
        accessible = true; truncated = listing.truncated;
        const bool partial = listing.sortPartial;
        publishRows(std::move(listing));
        if (!cursorKey.isEmpty()) emit q->selectionChanged(); // the cursor's row moved with the order
        setArriving(false);
        setSortState(false, partial);
        if (wasAccessible != accessible || wasTruncated != truncated) emit q->directoryChanged();
#ifdef GLANCELOT_FS_WATCH_TESTING
        definitiveStats.ms=publicationClock.elapsed();
#endif
    }
    void publishFinished() {
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer publicationClock;publicationClock.start();
        publicationStats={};
#endif
        Listing listing = std::move(*finished);
        finished.reset(); arrivals.reset(); drainTimer.stop();
        { glancelot::perf::ScopedSpan publication(glancelot::perf::Stage::Publish, generation);
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.rows=listing.rowsPublished?listing.rowCount:qsizetype(listing.rows.size());
        publicationStats.observedIdentities=listing.identities.entries.size();
        publicationStats.complete=listing.identities.complete;
#endif
        publication.setBytes(listing.rows.size());
        if (!listing.accessible) publication.setFlags(glancelot::perf::Failed);
        apply(std::move(listing)); }
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.totalMs=publicationClock.elapsed()+definitiveStats.ms;
        publicationStats.acceptedIdentities=identities.entries.size();
        if(publicationTiming)publicationTiming(publicationStats);
        definitiveStats={};
#endif
        if (refreshAfterArrival) { refreshAfterArrival = false; request(); }
    }
    void keepTick(const QString& key, const glancelot::SeenFile& was) {
        if (!was.known || !selected.contains(key) || ticked.contains(key)) return;
        ticked.insert(key, was);
        ++tickChanges;
    }
    void leaveFacts() {
        if (facts && !selected.isEmpty()) tickedIn = std::move(facts);
        facts.reset();
    }
    // Only together with the rows they belong to. The worker has compared them, so this costs as much as has changed.
    void takeFacts(Listing& listing) {
        if (!listing.facts) { leaveFacts(); return; } // the folder can't be listed
        for (const auto& [key, was] : listing.changed) {
            if (pictures.value(key).known) continue;
            pictures.remove(key); // one that says nothing of its file could be the earlier one's
            keepTick(key, was);
        }
        facts = std::move(listing.facts); tickedIn.reset();
        newFacts = true;
    }
    // After a listing: a tick goes along with a file that was renamed. What isn't ticked any more, or is as it was, needs no memory.
    // `renamed`: those that were ticked. A tick whose file is gone stays behind, whoever has the name now.
    void settleTicks(const QHash<QString, QString>& renamed) {
        QHash<QString, glancelot::SeenFile> moved;
        for (auto it = renamed.cbegin(); it != renamed.cend(); ++it) if (ticked.contains(it.key())) moved.insert(keyFor(it.value()), ticked.take(it.key()));
        for (const auto& path : renamed) ticked.remove(keyFor(path));
        ticked.insert(moved);
        if (!moved.isEmpty()) ++tickChanges;
        ticked.removeIf([&](QHash<QString, glancelot::SeenFile>::iterator tick) {
            return !selected.contains(tick.key()) || (facts && tick.value().identity.file == 0 && directory_scan::RowFacts::agree(tick.value(), facts->find(tick.key())));
        });
    }
    void publishRows(Listing listing) {
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer phase;phase.start();
#endif
        const int oldCount = int(rows.size());
        // Filtering is a projection: identity matching/pruning uses the full
        // physical listing, never just the visible rows.
        // Rows of the other kind, with or without hidden items, don't stay either.
        if (!truncated || provisional || rowsWithHidden != includeHidden || (filtering() ? rawListing.rows.empty() : rows.empty())) {
#ifdef GLANCELOT_FS_WATCH_TESTING
            publicationStats.applied=true;publicationStats.filtered=filtering();
#endif
            rowsWithHidden = includeHidden;
            takeFacts(listing);
            if (!filtering()) {
                merge(std::move(listing));
#ifdef GLANCELOT_FS_WATCH_TESTING
                publicationStats.mergeMs=phase.restart();
#endif
                rawListing.rows = rows;
                rawListing.index = index;
                if (int(rows.size()) != oldCount) emit q->countChanged();
            } else {
                rawListing = std::move(listing);
                applyFilter(true);
            }
            renewMetadata();
        }
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.projectionMs=phase.restart();
#endif
    }
    void apply(Listing listing) {
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer phase;phase.start();
#endif
        const bool wasAccessible = accessible, wasTruncated = truncated;
        accessible = listing.accessible; truncated = listing.truncated;
        const bool rowsWerePublished = listing.rowsPublished, partial = rowsWerePublished ? sortPartial : listing.sortPartial;
        const QSet<QString> selectedBefore = rowsWerePublished ? selected : QSet<QString>{};
        const QString cursorBefore = cursorKey;
        // Identity matching was bounded and performed on the listing worker. Keep
        // selection/cursor/anchor on a proven renamed object, including noncurrent rows.
        QHash<QString,QString> renamed; // of the selection
        if(listing.identities.complete) {
            if(listing.renamedDirectory) {
                ticked=previousTicked;
                selected=previousSelection;anchorKey=previousAnchor;cursorKey=previousCursor;
            }
            QSet<QString> renamedSelection;
            for(auto it=listing.renamed.cbegin();it!=listing.renamed.cend();++it)if(selected.contains(it.key()))renamed.insert(it.key(),it.value());
            for(const auto& value:selected)renamedSelection.insert(listing.renamed.contains(value)?keyFor(listing.renamed[value]):value);
            selected=std::move(renamedSelection);
            if(listing.renamed.contains(anchorKey))anchorKey=keyFor(listing.renamed[anchorKey]);
            if(listing.renamed.contains(cursorKey))cursorKey=keyFor(listing.renamed[cursorKey]);
            previousSelection.clear();previousTicked.clear();previousAnchor.clear();previousCursor.clear();
        }
        // An incomplete identity scan cannot replace the last complete baseline
        // for this scope. Do not carry that baseline across unrelated navigation.
        if(listing.identities.complete)identities=listing.identities;
        else if(keyFor(identities.directory)!=directoryKey)identities={};
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.identityMs=phase.restart();
#endif
        if (!rowsWerePublished) publishRows(std::move(listing));
#ifdef GLANCELOT_FS_WATCH_TESTING
        else { publicationStats.applied=true;publicationStats.filtered=filtering(); }
        phase.restart();
#endif
        if (accessible && !truncated) {
            for (auto it = selected.begin(); it != selected.end();) {
                if (rawListing.index.contains(*it)) ++it; else it = selected.erase(it);
            }
            if (!rawListing.index.contains(anchorKey)) anchorKey.clear();
            if (!rawListing.index.contains(cursorKey)) cursorKey.clear();
        }
        settleTicks(renamed);
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.selectionMs=phase.elapsed();
#endif

        // Rows published before the identities arrived: delegates read selection from data(), so tell them it moved.
        if (rowsWerePublished && (selected != selectedBefore || cursorKey != cursorBefore)) {
            changedRows(QSet<QString>(selectedBefore).unite(selected), {SelectedRole});
            changedRows({cursorBefore, cursorKey}, {CursorRole});
        }
        setArriving(false);
        setSortState(false, partial);
        setHiddenOnly(finishedHiddenOnly);
        setLoading(false);
        if (wasAccessible != accessible || wasTruncated != truncated) emit q->directoryChanged();
        emit q->selectionChanged(); emit q->ticksBehindChanged();
        // A tile whose picture is of another file than the listing found asks for a new one, also if nobody has reported a change.
        const auto behind = [this] {
            for (auto it = pictures.cbegin(); it != pictures.cend(); ++it)
                if (const auto found = facts->find(it.key()); it->known && found.known && !found.folder && (it->folder || it->bytes != found.bytes || it->modified != found.modified)) return true;
            return false;
        };
        if (std::exchange(newFacts, false) && facts && behind()) emit q->picturesBehind();
        if (!accessible) emit q->listingFailed(QCoreApplication::translate("Grid","This folder can't be opened. It may have been moved or deleted, or you may not have permission to read it."));
    }
    // Same folder relisted: remove vanished rows and insert new ones in place when the surviving order is
    // unchanged, so delegates, scroll position and in-flight previews survive a refresh. Otherwise reset.
    void merge(Listing listing) {
        const ChangingRows changing(changingRows);
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer scanClock;scanClock.start();
#endif
        auto& incoming = listing.rows;
        const bool arrived = provisional; // every path below ends it where it replaces the index
        if (rows.empty() || incoming.empty()) { reset(std::move(listing)); return; }
        // A file-content notification usually leaves membership and order intact.
        // Prove that directly before building survivors and repeatedly hashing
        // every path to discover that no insertion/removal is needed.
        if (rows.size() == incoming.size() && std::equal(rows.cbegin(), rows.cend(), incoming.cbegin(),
                [](const Row& oldRow, const Row& newRow) { return oldRow.key == newRow.key; })) {
#ifdef GLANCELOT_FS_WATCH_TESTING
            publicationStats.mergeScanMs=scanClock.elapsed();
#endif
            updateMetadata(listing);
            return;
        }
        // The definitive order of rows already showing: same rows, so views keep their delegates and position.
        if (arrived && rows.size() == incoming.size()) { reorder(std::move(listing)); return; }
        // So is the whole order after a partial one, unless files came or went as well.
        const bool completes = sortPartial && !listing.sortPartial && glancelot::detail::needsSortKeys(sort.key);
        std::vector<int> survivors;
        survivors.reserve(incoming.size());
        for (int i = 0; i < int(rows.size()); ++i) if (listing.index.contains(rows[std::size_t(i)].key)) survivors.push_back(i);
        // Retained rows must appear in the same relative order in the new listing.
        int last = -1;
        for (int i : survivors) {
            const int at = listing.index.value(rows[std::size_t(i)].key);
            if (at <= last) {
#ifdef GLANCELOT_FS_WATCH_TESTING
                publicationStats.mergeScanMs=scanClock.elapsed();
#endif
                if (completes && survivors.size() == rows.size() && rows.size() == incoming.size()) reorder(std::move(listing));
                else reset(std::move(listing));
                return;
            }
            last = at;
        }
        // Every removal or insertion run costs an O(rows) vector move plus one model signal on the GUI thread, so
        // many scattered changes (a sync tool touching a large folder) would stall the UI for seconds. Count the
        // runs first (O(rows)) and replace the listing in one reset when the in-place merge would be expensive.
        int runs = 0;
        for (int i = 0; i < int(rows.size()); ++i)
            if (!listing.index.contains(rows[std::size_t(i)].key) && (i == 0 || listing.index.contains(rows[std::size_t(i - 1)].key))) ++runs;
        for (int i = 0; i < int(incoming.size()); ++i)
            if (!index.contains(incoming[std::size_t(i)].key) && (i == 0 || index.contains(incoming[std::size_t(i - 1)].key))) ++runs;
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.mergeScanMs=scanClock.elapsed();
#endif
        if (runs > kMaxMergeRuns) { reset(std::move(listing)); return; }
        // Removals, back to front in contiguous runs.
        for (int i = int(rows.size()) - 1; i >= 0;) {
            if (listing.index.contains(rows[std::size_t(i)].key)) { --i; continue; }
            int first = i;
            while (first > 0 && !listing.index.contains(rows[std::size_t(first - 1)].key)) --first;
            q->beginRemoveRows({}, first, i);
            rows.erase(rows.begin() + first, rows.begin() + i + 1);
            q->endRemoveRows();
            i = first - 1;
        }
        // Insertions, front to back: at each position either the surviving row matches or new rows go in.
        for (int i = 0; i < int(incoming.size());) {
            if (i < int(rows.size()) && rows[std::size_t(i)].key == incoming[std::size_t(i)].key) { ++i; continue; }
            int end = i;
            // rows[i], when present, is a survivor that appears later in `incoming`; new rows fill the gap.
            while (end < int(incoming.size()) && (i >= int(rows.size()) || rows[std::size_t(i)].key != incoming[std::size_t(end)].key)) ++end;
            q->beginInsertRows({}, i, end - 1);
            rows.insert(rows.begin() + i, incoming.begin() + i, incoming.begin() + end);
            q->endInsertRows();
            i = end;
        }
        updateMetadata(listing);
    }
    // Both merge paths have established identical row keys and order here.
    // Preserve delegates and publish changed metadata through the same signal.
    void updateMetadata(Listing& listing) {
        const auto& incoming = listing.rows;
        int firstChanged = -1, lastChanged = -1;
        std::vector<int> moved; // the content came to this computer or went
        for (int i = 0; i < int(rows.size()); ++i) {
            if (!(rows[std::size_t(i)] == incoming[std::size_t(i)])) {
                rows[std::size_t(i)] = incoming[std::size_t(i)];
                if (firstChanged < 0) firstChanged = i;
                lastChanged = i;
            } else if (rows[std::size_t(i)].remote != incoming[std::size_t(i)].remote) { rows[std::size_t(i)].remote = !rows[std::size_t(i)].remote; moved.push_back(i); }
        }
        index = std::move(listing.index);
        endProvisional();
        if (firstChanged >= 0) emit q->dataChanged(q->index(firstChanged), q->index(lastChanged));
        metadataChanged(std::move(moved));
    }
    // Publishes a new order of the same rows. VerticalSortHint makes QML item views rebind in place instead of resetting.
    void reorder(Listing listing) {
        const QList<QPersistentModelIndex> everything;
        emit q->layoutAboutToBeChanged(everything, QAbstractItemModel::VerticalSortHint);
        const auto before = q->persistentIndexList();
        QStringList keys;
        keys.reserve(before.size());
        for (const auto& at : before) keys << (at.row() < int(rows.size()) ? rows[std::size_t(at.row())].key : QString());
        rows = std::move(listing.rows);
        index = std::move(listing.index);
        endProvisional();
        QModelIndexList after;
        after.reserve(before.size());
        for (const auto& key : keys) after << q->index(index.value(key, -1));
        q->changePersistentIndexList(before, after);
        emit q->layoutChanged(everything, QAbstractItemModel::VerticalSortHint);
    }
    void reset(Listing listing) {
#ifdef GLANCELOT_FS_WATCH_TESTING
        QElapsedTimer resetClock;resetClock.start();
#endif
        q->beginResetModel();
        endProvisional();
        rows = std::move(listing.rows);
        index = std::move(listing.index);
        q->endResetModel();
#ifdef GLANCELOT_FS_WATCH_TESTING
        publicationStats.resetMs+=resetClock.elapsed();
#endif
    }
    void release() {
        if (rows.empty() && rawListing.rows.empty()) { endProvisional(); leaveFacts(); return; }
        q->beginResetModel();
        endProvisional();
        // Freeing 100,000 rows takes several frames, so a worker does it.
        struct Rows { std::vector<Row> rows, raw; QHash<QString, int> index, rawIndex; };
        auto old = std::make_shared<Rows>();
        old->rows.swap(rows); old->raw.swap(rawListing.rows);
        old->index.swap(index); old->rawIndex.swap(rawListing.index); leaveFacts();
        q->endResetModel();
        emit q->countChanged();
        if (old->raw.size() > 1000) QThreadPool::globalInstance()->start([old = std::move(old)]() mutable { old.reset(); });
    }
    // Hidden items are about to go. Nothing that doesn't show stays selected, also in a folder whose listing was cut off.
    void deselectHidden() {
        QSet<QString> gone;
        for (const auto& row : rawListing.rows)
            if (row.hidden && (selected.contains(row.key) || row.key == cursorKey || row.key == anchorKey)) gone.insert(row.key);
        if (gone.isEmpty()) return;
        selected.subtract(gone);
        if (gone.contains(cursorKey)) cursorKey.clear();
        if (gone.contains(anchorKey)) anchorKey.clear();
        changedRows(gone, {SelectedRole, CursorRole});
        emit q->selectionChanged();
    }
    void changedRows(const QSet<QString>& keys, const QList<int>& roles) {
        int first = -1, last = -1, n = 0;
        QList<int> found;
        for (const auto& key : keys) {
            const int row = rowOfKey(key);
            if (row < 0) continue;
            found << row; ++n;
            first = first < 0 ? row : std::min(first, row);
            last = std::max(last, row);
        }
        if (n == 0) return;
        if (n > 64) { emit q->dataChanged(q->index(first), q->index(last), roles); return; }
        for (int row : found) emit q->dataChanged(q->index(row), q->index(row), roles);
    }
};

DirectoryEntryModel::DirectoryEntryModel(QObject* parent) : QAbstractListModel(parent), d(std::make_unique<Private>(this)) {}
DirectoryEntryModel::~DirectoryEntryModel() = default;
int DirectoryEntryModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(d->rows.size()); }
QVariant DirectoryEntryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= int(d->rows.size())) return {};
    const Row& row = d->rows[std::size_t(index.row())];
    switch (role) {
    case NameRole: return row.name;
    case PathRole: return row.path;
    case KindRole: return kindAt(index.row());
    case LinkRole: return row.link;
    case HiddenRole: return row.hidden;
    case kOnlineOnlyRole: return row.remote && row.kind == glancelot::EntryKind::Image;
    case SizeRole: return row.size;
    case ModifiedRole: return row.modified < 0 ? QVariant{} : QVariant(QDateTime::fromMSecsSinceEpoch(row.modified));
    case SelectedRole: return d->selected.contains(row.key);
    case CursorRole: return row.key == d->cursorKey;
    case CurrentRole: return !d->currentKey.isEmpty() && row.key == d->currentKey;
    case MetaStateRole: return d->metaState(row);
    case CaptureTimeRole: case PixelWidthRole: case PixelHeightRole: case RatingRole: case OwnRatingRole: {
        const auto keys = Private::metadataOf(row);
        if (!keys) return {};
        if (role == OwnRatingRole) return keys->ownRating ? QVariant(int(*keys->ownRating)) : QVariant{};
        if (role == RatingRole) return keys->rating && glancelot::hasRating(*keys) ? QVariant(int(*keys->rating)) : QVariant{};
        if (role != CaptureTimeRole) { const auto size = role == PixelWidthRole ? keys->pixelWidth : keys->pixelHeight; return size ? QVariant(int(size)) : QVariant{}; }
        if (!keys->captureTime) return {};
        const auto wall = QDateTime::fromMSecsSinceEpoch(*keys->captureTime, QTimeZone::UTC); // the camera's own clock fields
        return QDateTime(wall.date(), wall.time());
    }
    default: return {};
    }
}
QHash<int, QByteArray> DirectoryEntryModel::roleNames() const {
    return {{NameRole, "name"}, {PathRole, "path"}, {KindRole, "kind"}, {LinkRole, "isLink"}, {HiddenRole, "isHidden"}, {kOnlineOnlyRole, "onlineOnly"},
            {SizeRole, "size"}, {ModifiedRole, "modified"}, {SelectedRole, "isSelected"}, {CursorRole, "isCursor"},
            {CurrentRole, "isCurrent"}, {CaptureTimeRole, "captureTime"}, {PixelWidthRole, "pixelWidth"},
            {PixelHeightRole, "pixelHeight"}, {RatingRole, "rating"}, {MetaStateRole, "metaState"}, {OwnRatingRole, "ownRating"}};
}
QString DirectoryEntryModel::directory() const { return d->directory; }
int DirectoryEntryModel::count() const { return int(d->rows.size()); }
bool DirectoryEntryModel::loading() const { return d->loading; }
bool DirectoryEntryModel::accessible() const { return d->accessible; }
bool DirectoryEntryModel::truncated() const { return d->truncated; }
bool DirectoryEntryModel::arriving() const { return d->arriving; }
bool DirectoryEntryModel::hiddenOnly() const { return d->hiddenOnly; }
bool DirectoryEntryModel::sortPending() const { return d->sortPending; }
bool DirectoryEntryModel::sortPartial() const { return d->sortPartial; }

void DirectoryEntryModel::setDirectory(const QString& directory) {
    const QString key = keyFor(directory);
    if (key == d->directoryKey) { refresh(); return; }
    const QString previous = d->directoryKey;
    // Only a worker-proven renamed directory may restore these values. Ordinary
    // navigation continues to start with a new selection.
    d->previousTicked=d->ticked;
    d->previousSelection=d->selected;d->previousAnchor=d->anchorKey;d->previousCursor=d->cursorKey;
    if (!d->filter.isPersistent() && d->filter.isActive()) {
        d->filter.clear();
        emit filterChanged();
    }
    d->abandonScan();
    d->setSortState(false, false);
    d->dropMetadata(); d->setPassState(PassState::None);
    d->directory = directory; d->directoryKey = key;
    d->holdSortKeys();
    d->accessible = true; d->truncated = false;
    d->release();
    d->selected.clear(); d->anchorKey.clear(); d->cursorKey.clear();
    d->tickedIn.reset(); d->ticked.clear();
    // Going up a level puts the cursor on the folder that was just left, as file managers do.
    if (!previous.isEmpty() && !key.isEmpty() && previous.startsWith(key)
        && (key.endsWith('/') || previous.at(key.size()) == '/') && !previous.mid(key.size() + (key.endsWith('/') ? 0 : 1)).contains('/')) {
        d->cursorKey = d->anchorKey = previous; d->selected.insert(previous);
    }
    emit directoryChanged(); emit selectionChanged();
    if (d->active && !directory.isEmpty()) d->request(); else d->setLoading(false);
}
void DirectoryEntryModel::refresh() { d->refresh(); }
void DirectoryEntryModel::setActive(bool active) {
    if (active == d->active) return;
    d->active = active;
    d->holdSortKeys();
    if (active) { d->request(); return; }
    d->abandonScan();
    d->setSortState(false, false);
    d->dropMetadata(); d->setPassState(PassState::None);
    d->setLoading(false);
    d->release(); // keys (selection/cursor) are kept and re-filtered against the next listing
}
void DirectoryEntryModel::setSort(const QString& key, bool descending, quint64 seed) {
    auto next = sortSpec(key, descending);
    next.seed = seed;
    if (next == d->sort) return;
    d->sort = next;
    d->holdSortKeys();
    d->request();
}
void DirectoryEntryModel::requestMetadata(int firstRow, int lastRow) {
    if (!d->active || lastRow < firstRow) return;
    d->metaWindow = {firstRow, lastRow};
    d->requestWindow();
}
void DirectoryEntryModel::requestAllMetadata() {
    if (!d->active || d->directory.isEmpty() || d->passState != PassState::None) return;
    // A folder that is still arriving gets its pass with the definitive rows.
    if (d->arriving) d->setPassState(PassState::Waiting); else d->startPass();
}
bool DirectoryEntryModel::metadataPending() const { return d->passState == PassState::Waiting || d->passState == PassState::Running; }
bool DirectoryEntryModel::metadataPartial() const { return d->passState == PassState::Partial; }
void DirectoryEntryModel::setIncludeHidden(bool include) {
    if (include == d->includeHidden) return;
    d->includeHidden = include;
    if (!include) d->deselectHidden();
    d->request();
}

void DirectoryEntryModel::select(int row, SelectMode mode) {
    if (row < 0 || row >= count()) return;
    const QString key = d->rows[std::size_t(row)].key;
    QSet<QString> touched = d->selected;
    const QString oldCursor = d->cursorKey;
    switch (mode) {
    case Replace: d->selected = {key}; d->anchorKey = key; d->ticked.clear(); break;
    case Toggle:
        d->ticked.remove(key);
        if (d->selected.contains(key)) d->selected.remove(key); else d->selected.insert(key);
        d->anchorKey = key; break;
    case Range: case ExtendRange: {
        // Range (Shift): the selection becomes anchor..row. ExtendRange (Ctrl+Shift): anchor..row is added.
        if (d->anchorKey.isEmpty() || d->rowOfKey(d->anchorKey) < 0) d->anchorKey = key;
        const int anchor = d->rowOfKey(d->anchorKey);
        if (mode == Range) { d->selected.clear(); d->ticked.clear(); }
        for (int i = std::min(anchor, row); i <= std::max(anchor, row); ++i) d->selected.insert(d->rows[std::size_t(i)].key);
        break;
    }
    }
    d->cursorKey = key;
    touched.unite(d->selected);
    d->changedRows(touched, {SelectedRole});
    d->changedRows({oldCursor, key}, {CursorRole});
    emit selectionChanged();
}
void DirectoryEntryModel::selectAll() {
    if (d->rows.empty()) return;
    for (const auto& row : d->rows) d->selected.insert(row.key);
    if (d->cursorKey.isEmpty()) d->cursorKey = d->rows.front().key;
    if (d->anchorKey.isEmpty()) d->anchorKey = d->cursorKey;
    emit dataChanged(index(0), index(count() - 1), {SelectedRole, CursorRole});
    emit selectionChanged();
}
void DirectoryEntryModel::clearSelection() {
    if (d->selected.isEmpty()) return;
    const auto previous = d->selected;
    d->selected.clear(); d->ticked.clear();
    d->changedRows(previous, {SelectedRole});
    emit selectionChanged();
}
void DirectoryEntryModel::invertSelection() {
    if (d->rows.empty()) return;
    QSet<QString> newSelected;
    for (const auto& row : d->rows) {
        if (!d->selected.contains(row.key)) newSelected.insert(row.key);
    }
    d->selected = std::move(newSelected); d->ticked.clear();
    emit dataChanged(index(0), index(count() - 1), {SelectedRole});
    emit selectionChanged();
}
int DirectoryEntryModel::findMatch(const QString& query, int startRow, bool forward) const {
    if (query.isEmpty() || d->rows.empty()) return -1;
    const int total = int(d->rows.size());
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) return -1;
    int cur = std::clamp(startRow, 0, total - 1);
    for (int step = 0; step < total; ++step) {
        if (d->rows[std::size_t(cur)].name.toLower().contains(q)) return cur;
        cur = forward ? (cur + 1) % total : (cur - 1 + total) % total;
    }
    return -1;
}
int DirectoryEntryModel::matchCount(const QString& query) const {
    if (query.isEmpty() || d->rows.empty()) return 0;
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) return 0;
    int matches = 0;
    for (const auto& row : d->rows) {
        if (row.name.toLower().contains(q)) ++matches;
    }
    return matches;
}
int DirectoryEntryModel::matchIndex(const QString& query, int row) const {
    if (query.isEmpty() || row < 0 || row >= int(d->rows.size())) return 0;
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) return 0;
    int index = 0;
    for (int i = 0; i <= row; ++i) {
        if (d->rows[std::size_t(i)].name.toLower().contains(q)) ++index;
    }
    return index;
}
int DirectoryEntryModel::selectedCount() const { return d->totals().count; }
qint64 DirectoryEntryModel::selectedBytes() const { return d->totals().bytes; }
QString DirectoryEntryModel::selectedBytesFormatted() const {
    return glancelot::sizeText(selectedBytes());
}
QString DirectoryEntryModel::selectedSummary() const {
    const int count = selectedCount();
    if (count <= 0) return {};
    const qint64 bytes = selectedBytes();
    const QString countStr = count == 1 ? QCoreApplication::translate("Grid","1 item") : QCoreApplication::translate("Grid","%1 items").arg(QLocale().toString(count));
    if (bytes > 0) {
        return QCoreApplication::translate("Grid","Selected: %1 (%2)").arg(countStr, selectedBytesFormatted());
    }
    return QCoreApplication::translate("Grid","Selected: %1").arg(countStr);
}
int DirectoryEntryModel::cursorRow() const { return d->rowOfKey(d->cursorKey); }
QVariant DirectoryEntryModel::seenFiles() const {
    if (!d->active) return QVariant::fromValue(glancelot::SeenFiles([pictures = d->pictures](const QString& path) { return pictures.value(keyFor(path)); }));
    // A folder that is still arriving has rows, and nothing to share yet.
    const auto facts = d->facts ? d->facts : std::make_shared<const directory_scan::RowFacts>(d->rawListing.rows);
    const auto before = d->facts ? nullptr : d->tickedIn; // and its ticks may be older
    return QVariant::fromValue(glancelot::SeenFiles([ticked = d->ticked, pictures = d->pictures, facts, before, selected = before ? d->selected : QSet<QString>{}](const QString& path) {
        const QString key = keyFor(path);
        if (const auto tick = ticked.constFind(key); tick != ticked.cend()) return *tick;
        if (const auto picture = pictures.value(key); picture.known) return picture;
        if (before && selected.contains(key)) if (const auto was = before->find(key); was.known) return was;
        return facts->find(key);
    }));
}
void DirectoryEntryModel::pictureRead(const QString& path, quint64 epoch, const glancelot::SeenFile& file) {
    if (epoch != d->epoch) return;
    const QString key = keyFor(path);
    const auto first = d->pictures.find(key);
    if (first == d->pictures.end() || !first->known) {
        const int before = d->tickChanges;
        const auto& facts = d->facts ? d->facts : d->tickedIn;
        if (const auto listed = facts ? facts->find(key) : glancelot::SeenFile{}; file.known && !directory_scan::RowFacts::agree(listed, file)) d->keepTick(key, listed);
        d->pictures.insert(key, file);
        if (before != d->tickChanges) emit ticksBehindChanged();
    } else if (file.known && !glancelot::detail::sameContents(*first, file) && (first->identity != file.identity || first->born != file.born)) {
        first->folder = true; // two sizes of it show two files, and nobody knows which one is on the tile: it counts as neither until the next epoch
    }
}
void DirectoryEntryModel::tileShown(const QString& path) {
    const QString key = keyFor(path);
    if (d->pictures.contains(key)) d->ticked.remove(key); // else the picture is of an earlier epoch
}
int DirectoryEntryModel::ticksBehind() const { return d->ticked.isEmpty() ? 0 : d->tickChanges; }
bool DirectoryEntryModel::standsForEarlier(const QString& path) const { return d->ticked.contains(keyFor(path)); }
QStringList DirectoryEntryModel::selectedPaths() const {
    QStringList paths;
    if (d->selected.isEmpty()) return paths;
    if (d->changingRows) {
        for (const auto& row : d->rows) if (d->selected.contains(row.key)) paths << row.path;
        return paths;
    }
    std::vector<int> found;
    found.reserve(std::size_t(d->selected.size()));
    for (const auto& key : d->selected) {
        const int row = d->rowOfKey(key);
        if (row >= 0 && row < int(d->rows.size()) && d->rows[std::size_t(row)].key == key) found.push_back(row);
    }
    std::sort(found.begin(), found.end()); // listing order
    paths.reserve(qsizetype(found.size()));
    for (const int row : found) paths << d->rows[std::size_t(row)].path;
    return paths;
}
int DirectoryEntryModel::rowOf(const QString& path) const { return d->rowOfKey(keyFor(path)); }
QString DirectoryEntryModel::pathAt(int row) const { return row >= 0 && row < count() ? d->rows[std::size_t(row)].path : QString{}; }
QString DirectoryEntryModel::kindAt(int row) const {
    if (row < 0 || row >= count()) return {};
    switch (d->rows[std::size_t(row)].kind) {
    case glancelot::EntryKind::Folder: return QStringLiteral("folder");
    case glancelot::EntryKind::Image: return QStringLiteral("image");
    default: return QStringLiteral("file");
    }
}
QString DirectoryEntryModel::currentImage() const { return d->currentImage; }
void DirectoryEntryModel::setCurrentImage(const QString& path) {
    if (path == d->currentImage) return;
    const QString previous = d->currentKey;
    d->currentImage = path; d->currentKey = keyFor(path);
    if (previous != d->currentKey) d->changedRows({previous, d->currentKey}, {CurrentRole});
    emit currentImageChanged();
}
quint64 DirectoryEntryModel::epoch() const { return d->epoch; }
void DirectoryEntryModel::invalidate() {
    ++d->epoch;
    const int before = d->tickChanges;
    for (auto it = d->pictures.cbegin(); it != d->pictures.cend(); ++it) d->keepTick(it.key(), *it);
    d->pictures = {};
    emit epochChanged();
    if (before != d->tickChanges) emit ticksBehindChanged(); // after the tiles have let their pictures go
}
QString DirectoryEntryModel::thumbnailSource(int row, int edge) const {
    if (row < 0 || row >= count() || d->rows[std::size_t(row)].kind != glancelot::EntryKind::Image) return {};
    return "image://thumb/" + thumbnail_id::encode(d->epoch, edge, d->rows[std::size_t(row)].path);
}

QString DirectoryEntryModel::filterPattern() const { return d->filter.pattern; }
void DirectoryEntryModel::setFilterPattern(const QString& pattern) {
    if (d->filter.pattern == pattern) return;
    d->filter.pattern = pattern;
    d->applyFilter();
}
bool DirectoryEntryModel::isFilterPersistent() const { return d->filter.isPersistent(); }
void DirectoryEntryModel::setFilterPersistent(bool persistent) {
    const auto mode = persistent ? glancelot::FilterPersistence::Persistent : glancelot::FilterPersistence::Temporary;
    if (d->filter.persistence == mode) return;
    d->filter.persistence = mode;
    emit filterChanged();
}
bool DirectoryEntryModel::hasFilter() const { return d->filtering(); }
QString DirectoryEntryModel::kindFilter() const {
    return d->kindWanted == int(glancelot::EntryKind::Folder) ? QStringLiteral("folder") : d->kindWanted == int(glancelot::EntryKind::Image) ? QStringLiteral("image") : d->kindWanted == int(glancelot::EntryKind::File) ? QStringLiteral("file") : QString();
}
void DirectoryEntryModel::setKindFilter(const QString& kind) {
    const int wanted = kind == "folder" ? int(glancelot::EntryKind::Folder) : kind == "image" ? int(glancelot::EntryKind::Image) : kind == "file" ? int(glancelot::EntryKind::File) : -1;
    if (wanted == d->kindWanted) return;
    d->kindWanted = wanted;
    d->applyFilter();
}
void DirectoryEntryModel::setFilter(const QString& pattern, bool persistent) {
    const auto mode = persistent ? glancelot::FilterPersistence::Persistent : glancelot::FilterPersistence::Temporary;
    if (d->filter.pattern == pattern && d->filter.persistence == mode) return;
    d->filter.pattern = pattern;
    d->filter.persistence = mode;
    d->applyFilter();
}
void DirectoryEntryModel::setPhotoPass(std::shared_ptr<const QSet<QString>> keys) {
    if (keys == d->photoPass) return;
    const bool news = !keys != !d->photoPass;
    d->photoPass = std::move(keys);
    if (!d->provisional) d->project(news);
    else if (news) d->applyFilter(); // else the rows that arrive follow it, and the definitive order has them all
}
QStringList DirectoryEntryModel::photoPaths() const {
    QStringList paths;
    for (const auto& row : d->rows) if (row.kind == glancelot::EntryKind::Image) paths << row.path;
    return paths;
}
void DirectoryEntryModel::clearFilter() {
    if (!d->filter.isActive() && d->kindWanted < 0) return;
    d->filter.clear();
    d->kindWanted = -1;
    d->applyFilter();
}
void DirectoryEntryModel::toggleFilterPersistence() {
    d->filter.persistence = d->filter.isPersistent() ? glancelot::FilterPersistence::Temporary : glancelot::FilterPersistence::Persistent;
    emit filterChanged();
}
