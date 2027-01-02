#include "glancelot/folder_tree_model.hpp"
#include "../core/link_policy.hpp"
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QHash>
#include <QSet>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
QString displayPath(const fs::path& path) {
#ifdef Q_OS_WIN
    return QString::fromStdWString(path.native());
#else
    return QFile::decodeName(path.native().c_str());
#endif
}
fs::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return fs::path(path.toStdWString());
#else
    return fs::path(QFile::encodeName(path).constData());
#endif
}
// Comparison key: forward slashes, no trailing separator (except a bare root), case-folded where the OS is.
QString keyFor(const QString& path) {
    if (path.isEmpty()) return {};
    QString key = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    key = key.toLower();
#endif
    return key;
}
bool isSameOrUnder(const QString& key, const QString& ancestor) {
    if (key == ancestor) return true;
    if (!key.startsWith(ancestor)) return false;
    return ancestor.endsWith(QLatin1Char('/')) || key.at(ancestor.size()) == QLatin1Char('/');
}
}

struct FolderTreeModel::Private {
    struct Node {
        QString path, name, key;
        int depth{};
        bool expanded{}, loading{};
        NodeState state{Unknown};
        quint64 seq{};
    };
    struct Load { std::stop_source stop; quint64 seq{}; bool started{}; };
    // Checks the one child that leads to the revealed folder when its parent's listing doesn't have it: it is hidden, or the
    // listing was cut off before it.
    // At most one is wanted at a time; a newer reveal replaces it.
    struct Probe { std::stop_source stop; QString parentKey, key; fs::path path; quint64 seq{}; bool active{}, started{}; };

    FolderTreeModel* q;
    std::vector<Node> rows;
    QString rootKey, currentKey, revealKey, rootText;
    quint64 epoch{1}, nextSeq{1};
    fs::path currentPath; // currentKey as the viewer spelled it: keys are case-folded on Windows
    Probe probe;
    int current{-1}, inFlight{};
    bool canRaise{}, computer{};
    Lister lister{[](const fs::path& path, std::stop_token cancel) { return glancelot::childFolders(path, cancel, kMaxChildren, true); }};
    // Heap-allocated so a listing that ignores cancellation (dead network share) can be abandoned at teardown
    // instead of freezing the GUI thread; the leaked pool and its thread hold only by-value captures.
    QThreadPool* pool = new QThreadPool;
    QHash<QString, Load> loads;

    // Two workers: one wedged listing (e.g. a dead network share) must not stall every other expansion.
    explicit Private(FolderTreeModel* owner) : q(owner) { pool->setMaxThreadCount(kMaxConcurrentLoads); }
    ~Private() {
        cancelProbe();
        for (auto& load : loads) load.stop.request_stop();
        if (pool->waitForDone(1000)) delete pool;
        // else: abandon the pool; its worker finishes (or stays wedged in the OS) without touching this object.
    }

    int indexOfKey(const QString& key) const {
        for (int i = 0; i < int(rows.size()); ++i) if (rows[std::size_t(i)].key == key) return i;
        return -1;
    }
    void changed(int row, const QList<int>& roles) { if (row >= 0 && row < int(rows.size())) emit q->dataChanged(q->index(row), q->index(row), roles); }
    void refreshCurrent() {
        const int row = currentKey.isEmpty() ? -1 : indexOfKey(currentKey);
        if (row == current) return;
        const int previous = current;
        current = row;
        changed(previous, {IsCurrentRole});
        changed(row, {IsCurrentRole});
        emit q->currentRowChanged();
    }
    void cancelProbe() { probe.stop.request_stop(); probe = {}; }
    void cancelAll() {
        cancelProbe();
        for (auto& load : loads) load.stop.request_stop();
        loads.clear();
    }
    void resetRoot(const fs::path& root) {
        cancelAll();
        ++epoch;
        const bool hadRows = !rows.empty();
        q->beginResetModel();
        rows.clear();
        current = -1;
        if (!root.empty()) {
            Node node;
            node.path = displayPath(root);
            node.key = keyFor(node.path);
            node.depth = 0;
            const auto leaf = root.filename();
            node.name = leaf.empty() ? node.path : displayPath(leaf);
            rows.push_back(node);
        }
        q->endResetModel();
        rootKey = rows.empty() ? QString{} : rows.front().key;
        const auto parent = root.parent_path();
        canRaise = !root.empty() && !parent.empty() && parent != root;
        if (hadRows || !rows.empty()) { emit q->countChanged(); }
        emit q->rootChanged();
        if (!rows.empty()) startLoad(0);
    }
    void startLoad(int row) {
        Node& node = rows[std::size_t(row)];
        if (loads.contains(node.key)) return;
        node.expanded = true; node.loading = true;
        node.seq = nextSeq++;
        Load load; load.seq = node.seq;
        loads.insert(node.key, load); // one pending entry per visible node, bounded by kMaxRows
        changed(row, {ExpandedRole, LoadingRole});
        pumpLoads();
    }
    void pumpLoads() {
        // Canceled OS calls still occupy their slot until completion. Do not create a future,
        // watcher or QThreadPool job for a waiting node; newest current work goes first.
        while(inFlight<kMaxConcurrentLoads) {
            if(probe.active && !probe.started){launchProbe();continue;}
            auto selected=loads.end();
            for(auto it=loads.begin();it!=loads.end();++it)
                if(!it->started && (selected==loads.end() || it->seq>selected->seq))selected=it;
            if(selected==loads.end())return;
            const QString key=selected.key();
            const int row=indexOfKey(key);
            if(row<0){loads.erase(selected);continue;}
            selected->started=true;
            const auto token=selected->stop.get_token();
            const quint64 seq=selected->seq,startEpoch=epoch;
            const auto path=nativePath(rows[std::size_t(row)].path);
            auto* watcher=new QFutureWatcher<glancelot::FolderListing>(q);
            ++inFlight;
            QObject::connect(watcher,&QFutureWatcher<glancelot::FolderListing>::finished,q,[this,watcher,key,seq,startEpoch]{
                auto listing=watcher->result();watcher->deleteLater();--inFlight;
                applyListing(key,seq,startEpoch,std::move(listing));
                pumpLoads();
            });
            watcher->setFuture(QtConcurrent::run(pool,[lister=lister,path,token]{return lister(path,token);}));
        }
    }
    void applyListing(const QString& key, quint64 seq, quint64 startEpoch, glancelot::FolderListing listing) {
        QString finishedPath;
        const int row = startEpoch == epoch ? indexOfKey(key) : -1;
        if (row >= 0 && rows[std::size_t(row)].expanded && rows[std::size_t(row)].seq == seq && !listing.cancelled) {
            loads.remove(key);
            Node& node = rows[std::size_t(row)];
            finishedPath = node.path;
            node.loading = false;
            const bool whole = takeChildren(row, listing);
            Node& listed = rows[std::size_t(row)];
            listed.expanded = hasChildRows(row);
            listed.state = !listing.accessible ? Inaccessible : !whole ? Truncated : listed.expanded ? HasChildren : Empty;
            changed(row, {ExpandedRole, LoadingRole, StateRole});
            refreshCurrent();
        } else if (row >= 0 && rows[std::size_t(row)].seq == seq && !rows[std::size_t(row)].expanded) {
            // Collapsed while loading; collapse() already cleaned up.
        } else if (row >= 0 && rows[std::size_t(row)].seq == seq && listing.cancelled) {
            loads.remove(key);
            Node& node = rows[std::size_t(row)];
            node.loading = false; node.expanded = hasChildRows(row);
            changed(row, {ExpandedRole, LoadingRole});
        }
        if (!finishedPath.isEmpty()) {
            // Without a reveal nothing more is opened, but the way to the current folder doesn't end at one that isn't listed.
            if (revealKey.isEmpty()) lookForChild(rows[std::size_t(row)]); else processReveal();
        }
        emit q->loadFinished(finishedPath.isEmpty() ? key : finishedPath);
    }
    bool hasChildRows(int row) const { return row + 1 < int(rows.size()) && rows[std::size_t(row + 1)].depth > rows[std::size_t(row)].depth; }
    // Shows the folders of a new listing below `row`. Those that show already stay as they are, with what is open below them.
    // False if the listing has more than could be shown.
    bool takeChildren(int row, const glancelot::FolderListing& listing) {
        const int depth = rows[std::size_t(row)].depth + 1;
        const std::size_t wanted = std::min(listing.folders.size(), std::size_t(kMaxChildren));
        std::vector<Node> listed(wanted);
        QSet<QString> keys;
        for (std::size_t i = 0; i < wanted; ++i) {
            listed[i].path = displayPath(listing.folders[i]);
            listed[i].key = keyFor(listed[i].path);
            listed[i].name = displayPath(listing.folders[i].filename());
            listed[i].depth = depth;
            keys.insert(listed[i].key);
        }
        const auto inside = [&](int at) { return at < int(rows.size()) && rows[std::size_t(at)].depth >= depth; };
        QSet<QString> shown;
        for (int at = row + 1; inside(at);) {
            int next = at + 1;
            while (next < int(rows.size()) && rows[std::size_t(next)].depth > depth) ++next;
            const QString key = rows[std::size_t(at)].key;
            if (keys.contains(key) || (listing.accessible && isSameOrUnder(currentKey, key))) { shown.insert(key); at = next; }
            else removeRows(at, next - 1);
        }
        const auto before = [&](int at, const Node& child) { return glancelot::naturalLess(nativePath(rows[std::size_t(at)].path), nativePath(child.path)); };
        int at = row + 1;
        bool whole = !listing.truncated && wanted == listing.folders.size(), added = false;
        for (std::size_t i = 0; i < wanted;) {
            if (shown.contains(listed[i].key)) { ++i; continue; }
            if (int(rows.size()) >= kMaxRows) { whole = false; break; }
            while (inside(at) && (rows[std::size_t(at)].depth > depth || before(at, listed[i]))) ++at;
            const std::size_t most = std::min(wanted, i + std::size_t(kMaxRows - int(rows.size())));
            std::size_t end = i + 1; // as many as belong here are added at once
            while (end < most && !shown.contains(listed[end].key) && !(inside(at) && before(at, listed[end]))) ++end;
            const int count = int(end - i);
            q->beginInsertRows({}, at, at + count - 1);
            rows.insert(rows.begin() + at, listed.begin() + std::ptrdiff_t(i), listed.begin() + std::ptrdiff_t(end));
            q->endInsertRows();
            added = true; at += count; i = end;
        }
        if (added) emit q->countChanged();
        return whole;
    }
    // Asks for the child of `node` on the way to the current folder, if it doesn't show. False if there is nothing to ask for.
    bool lookForChild(const Node& node) {
        const auto path = node.state == Inaccessible ? fs::path{} : childTowardsCurrent(node);
        if (path.empty()) return false;
        const auto key = keyFor(displayPath(path));
        if (indexOfKey(key) >= 0) return false;
        if (probe.active && probe.key == key) return true;
        cancelProbe();
        probe.parentKey = node.key; probe.key = key; probe.path = path; probe.seq = nextSeq++; probe.active = true;
        pumpLoads();
        return true;
    }
    void launchProbe() {
        probe.started = true;
        auto* watcher = new QFutureWatcher<bool>(q);
        ++inFlight;
        QObject::connect(watcher, &QFutureWatcher<bool>::finished, q, [this, watcher, seq = probe.seq] {
            const bool usable = watcher->result(); watcher->deleteLater(); --inFlight;
            applyProbe(seq, usable);
            pumpLoads();
        });
        // The parent was listed under the link policy already, so only the child itself needs checking.
        watcher->setFuture(QtConcurrent::run(pool, [path = probe.path, token = probe.stop.get_token()] {
            std::error_code ec;
            return !token.stop_requested() && fs::is_directory(glancelot::detail::systemPath(path), ec) && !glancelot::detail::isLink(path);
        }));
    }
    void applyProbe(quint64 seq, bool usable) {
        if (!probe.active || probe.seq != seq) return; // replaced by a newer reveal or root
        const Probe done = std::exchange(probe, {});
        const int row = indexOfKey(done.parentKey);
        if (!usable || row < 0 || !(rows[std::size_t(row)].expanded || rows[std::size_t(row)].state == Empty)) { revealKey.clear(); return; }
        if (rows[std::size_t(row)].loading) return; // relisted meanwhile; its completion calls processReveal() again
        if (indexOfKey(done.key) < 0) insertUnlistedChild(row, done);
        if (indexOfKey(done.key) < 0) { revealKey.clear(); return; } // no room
        if (rows[std::size_t(row)].state == Empty && hasChildRows(row)) {
            rows[std::size_t(row)].state = HasChildren; rows[std::size_t(row)].expanded = true;
            changed(row, {ExpandedRole, StateRole});
        }
        refreshCurrent();
        processReveal();
    }
    // Adds the probed child in natural order. When a cap is reached it takes the place of another child, by
    // preference one that is not expanded.
    void insertUnlistedChild(int parent, const Probe& found) {
        const int depth = rows[std::size_t(parent)].depth + 1;
        int children = 0, victim = -1, collapsed = -1;
        for (int i = parent + 1; i < int(rows.size()) && rows[std::size_t(i)].depth >= depth; ++i) {
            if (rows[std::size_t(i)].depth != depth) continue;
            ++children; victim = i;
            if (!rows[std::size_t(i)].expanded) collapsed = i;
        }
        if (collapsed >= 0) victim = collapsed;
        if (victim >= 0 && (children >= kMaxChildren || int(rows.size()) >= kMaxRows)) {
            int last = victim;
            while (last + 1 < int(rows.size()) && rows[std::size_t(last + 1)].depth > depth) ++last;
            removeRows(victim, last);
        }
        if (int(rows.size()) >= kMaxRows) return;
        int at = parent + 1;
        while (at < int(rows.size()) && rows[std::size_t(at)].depth >= depth
               && (rows[std::size_t(at)].depth > depth || glancelot::naturalLess(nativePath(rows[std::size_t(at)].path), found.path))) ++at;
        Node child;
        child.path = displayPath(found.path);
        child.key = found.key;
        child.name = displayPath(found.path.filename());
        child.depth = depth;
        q->beginInsertRows({}, at, at);
        rows.insert(rows.begin() + at, std::move(child));
        q->endInsertRows();
        emit q->countChanged();
    }
    // Loads below the removed rows are cancelled with them.
    void removeRows(int first, int last) {
        for (int i = first; i <= last; ++i) {
            const auto it = loads.find(rows[std::size_t(i)].key);
            if (it != loads.end()) { it->stop.request_stop(); loads.erase(it); }
        }
        q->beginRemoveRows({}, first, last);
        rows.erase(rows.begin() + first, rows.begin() + last + 1);
        q->endRemoveRows();
        emit q->countChanged();
    }
    void collapseRow(int row) {
        Node& node = rows[std::size_t(row)];
        if (node.loading) {
            const auto it = loads.find(node.key);
            if (it != loads.end()) { it->stop.request_stop(); loads.erase(it); }
            node.loading = false;
        }
        if (node.expanded) {
            int last = row;
            while (last + 1 < int(rows.size()) && rows[std::size_t(last + 1)].depth > node.depth) ++last;
            if (last > row) removeRows(row + 1, last);
            node.expanded = false;
        }
        changed(row, {ExpandedRole, LoadingRole});
        refreshCurrent();
    }
    // The child of `parent` on the way to the current folder, spelled like the listed children; empty when there is none.
    fs::path childTowardsCurrent(const Node& parent) const {
        for (fs::path path = currentPath; path.has_relative_path(); path = path.parent_path())
            if (keyFor(displayPath(path.parent_path())) == parent.key) return nativePath(parent.path) / path.filename();
        return {};
    }
    // Expand ancestors of the revealed folder one listed level at a time; stop when the path cannot be followed.
    void processReveal() {
        if (revealKey.isEmpty()) return;
        if (!computer && !isSameOrUnder(revealKey, rootKey)) { revealKey.clear(); return; }
        int best = -1;
        for (int i = 0; i < int(rows.size()); ++i)
            if (isSameOrUnder(revealKey, rows[std::size_t(i)].key) && (best < 0 || rows[std::size_t(i)].depth > rows[std::size_t(best)].depth)) best = i;
        if (best < 0) { revealKey.clear(); return; }
        Node& node = rows[std::size_t(best)];
        if (node.key == revealKey) { revealKey.clear(); refreshCurrent(); return; }
        if (node.loading) return; // its completion calls processReveal() again
        if (node.expanded || node.state == Empty) { // the next folder may be hidden, or beyond the listing's limit
            if (!lookForChild(node)) revealKey.clear();
            return;
        }
        // A truncated folder that is closed can be listed again, unless the row limit left no room for its children.
        const bool full = node.state == Truncated && int(rows.size()) >= kMaxRows;
        if (node.state == Inaccessible || full) { revealKey.clear(); return; }
        startLoad(best);
    }
};

FolderTreeModel::FolderTreeModel(QObject* parent) : QAbstractListModel(parent), d(std::make_unique<Private>(this)) {}
FolderTreeModel::~FolderTreeModel() = default;
int FolderTreeModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(d->rows.size()); }
int FolderTreeModel::count() const { return int(d->rows.size()); }
int FolderTreeModel::currentRow() const { return d->current; }
QString FolderTreeModel::rootPath() const { return d->rows.empty() ? QString{} : d->rows.front().path; }
bool FolderTreeModel::canRaiseRoot() const { return d->canRaise; }
int FolderTreeModel::pendingLoads() const { return d->inFlight; }
void FolderTreeModel::setLister(Lister lister) { d->lister = std::move(lister); }
QString FolderTreeModel::pathAt(int row) const { return row >= 0 && row < count() ? d->rows[std::size_t(row)].path : QString{}; }
QVariantMap FolderTreeModel::rowInfo(int row) const {
    if(row<0 || row>=count()) return {};
    const auto& node=d->rows[std::size_t(row)];
    return {{"path",node.path},{"depth",node.depth},{"expanded",node.expanded},
            {"loading",node.loading},{"isCurrent",row==d->current},
            {"expandable",node.state!=Empty && node.state!=Inaccessible}};
}
int FolderTreeModel::parentRow(int row) const {
    if (row <= 0 || row >= count()) return -1;
    const int depth = d->rows[std::size_t(row)].depth;
    for (int i = row - 1; i >= 0; --i) if (d->rows[std::size_t(i)].depth < depth) return i;
    return -1;
}

QVariant FolderTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) return {};
    const auto& node = d->rows[std::size_t(index.row())];
    switch (role) {
    case NameRole: return node.name;
    case PathRole: return node.path;
    case DepthRole: return node.depth;
    case ExpandedRole: return node.expanded;
    case LoadingRole: return node.loading;
    case StateRole: return int(node.state);
    case IsCurrentRole: return index.row() == d->current;
    default: return {};
    }
}

QHash<int, QByteArray> FolderTreeModel::roleNames() const {
    return {{NameRole, "name"}, {PathRole, "path"}, {DepthRole, "depth"}, {ExpandedRole, "expanded"},
            {LoadingRole, "loading"}, {StateRole, "nodeState"}, {IsCurrentRole, "isCurrent"}};
}

void FolderTreeModel::browseComputer() {
    d->computer = true;
    d->cancelAll(); ++d->epoch;
    std::vector<Private::Node> explicitRoots;
    for(const auto& node:d->rows) if(node.depth==0 && node.key.startsWith("//")) {
        Private::Node root; root.path=node.path; root.key=node.key; root.name=node.name; explicitRoots.push_back(std::move(root));
    }
    beginResetModel(); d->rows.clear(); d->current = -1; d->revealKey=d->currentKey;
    // QDir::drives enumerates logical drive names, without listing their contents.
    for (const auto& drive : QDir::drives()) {
        Private::Node node; node.path = drive.absoluteFilePath(); node.key = keyFor(node.path);
        node.name = QDir::toNativeSeparators(node.path); d->rows.push_back(std::move(node));
    }
    for(auto& root:explicitRoots)d->rows.push_back(std::move(root));
    d->rootKey.clear(); d->canRaise = false;
    endResetModel(); emit countChanged(); emit rootChanged(); emit currentRowChanged();
    if (d->rows.size() == 1) d->startLoad(0);
    d->refreshCurrent(); d->processReveal();
}

void FolderTreeModel::sync(const glancelot::NavigationSnapshot& snapshot) {
    const QString root = snapshot.root.empty() ? QString{} : displayPath(snapshot.root);
    const QString rootKey = keyFor(root);
    const bool rootChanged=!d->computer && rootKey!=d->rootKey;
    if (rootChanged && !d->computer) d->resetRoot(snapshot.root);
    const QString directory = snapshot.directory.empty() ? QString{} : keyFor(displayPath(snapshot.directory));
    if (d->computer && !directory.isEmpty()) {
        bool covered=false;
        for (const auto& node:d->rows) if(node.depth==0 && isSameOrUnder(directory,node.key)) { covered=true; break; }
        // An explicitly opened UNC share may not have a mapped drive letter. Retain it as a location.
        if(!covered && !snapshot.root.empty() && count()<kMaxRows) {
            Private::Node node; node.path=displayPath(snapshot.root); node.key=keyFor(node.path); node.name=node.path;
            beginInsertRows({},count(),count()); d->rows.push_back(std::move(node)); endInsertRows(); emit countChanged();
        }
    }
    if (rootChanged || directory != d->currentKey) {
        d->cancelProbe();
        d->currentKey = directory;
        d->currentPath = snapshot.directory;
        d->revealKey = directory;
        d->refreshCurrent();
        d->processReveal();
    }
}

void FolderTreeModel::relist() {
    for (int row = 0; row < count(); ++row) {
        const auto& node = d->rows[std::size_t(row)];
        if (!node.expanded && !node.loading && node.state != Empty) continue; // listed when it is opened
        const auto it = d->loads.find(node.key);
        if (it != d->loads.end()) { it->stop.request_stop(); d->loads.erase(it); }
        d->startLoad(row);
    }
}
void FolderTreeModel::expand(int row) {
    if (row < 0 || row >= count()) return;
    auto& node = d->rows[std::size_t(row)];
    if (node.expanded || node.loading) return;
    d->startLoad(row);
}
void FolderTreeModel::collapse(int row) {
    if (row < 0 || row >= count()) return;
    d->collapseRow(row);
}
void FolderTreeModel::toggle(int row) {
    if (row < 0 || row >= count()) return;
    const auto& node = d->rows[std::size_t(row)];
    if (node.expanded || node.loading) collapse(row); else expand(row);
}
