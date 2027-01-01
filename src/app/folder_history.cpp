#include "glancelot/folder_history.hpp"
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include "drive_look.hpp"

namespace {
QString normalizePath(const QString& path) {
    if (path.isEmpty()) return QString();
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool pathsEqual(const QString& a, const QString& b) {
    const QString na = normalizePath(a);
    const QString nb = normalizePath(b);
#ifdef Q_OS_WIN
    return na.compare(nb, Qt::CaseInsensitive) == 0;
#else
    return na == nb;
#endif
}
} // namespace

struct FolderHistory::Private {
    FolderHistory* q;
    QList<FolderHistoryEntry> backStack;
    QList<FolderHistoryEntry> forwardStack;
    std::optional<FolderHistoryEntry> current;
    int maxCapacity{50};
    bool navigating{false};
    // E4: the history moves as soon as Back or Forward knows its folder, but the view gets there later, or never if the folder can't
    // be opened after all. Until it does, this is how things were, and a visit of any other folder goes on from here.
    struct Before { QList<FolderHistoryEntry> backStack, forwardStack; FolderHistoryEntry current; };
    std::optional<Before> before;
    // Back and Forward ask the drive whether a folder is still there, away from the GUI thread. A drive that doesn't answer in time
    // isn't passed over: the view goes there and says that it waits.
    static constexpr int kAnswerMs = 1000, kMostAsks = 8;
    bool asking{false}, askingBack{false};
    int more{0};          // presses in the same direction since
    quint64 serial{0};
    int running{0};
    QTimer patience;

    explicit Private(FolderHistory* parent) : q(parent) {
        patience.setSingleShot(true); patience.setInterval(kAnswerMs);
        QObject::connect(&patience, &QTimer::timeout, q, [this] { arrive(0); });
    }

    bool go(bool back) {
        if (asking) {
            if (back == askingBack) ++more; else if (more > 0) --more; else stopAsking();
            return true;
        }
        const auto& stack = back ? backStack : forwardStack;
        if (stack.isEmpty()) { emitChanges(false, false, false); return false; }
        asking = true; askingBack = back; ++serial;
        patience.start();
        if (running >= kMostAsks) return true; // they hang; this one is decided by the time alone
        QStringList folders; // the nearest first
        for (auto at = stack.crbegin(); at != stack.crend(); ++at) folders << at->directory;
        ++running;
        glancelot::drive_look::ask(q, [folders] { // how many of them are gone before the first that is there
            for (int gone = 0; gone < folders.size(); ++gone) {
                if (!QDir::isAbsolutePath(folders[gone])) return gone;
                glancelot::drive_look::before(folders[gone]);
                if (QDir(folders[gone]).exists()) return gone;
            }
            return int(folders.size());
        }, [this, asked = serial](int gone) { --running; if (asking && asked == serial) arrive(gone); });
        return true;
    }
    void stopAsking() { asking = false; more = 0; patience.stop(); }
    void arrive(int gone) {
        const bool back = askingBack; const int next = more;
        stopAsking();
        auto& from = back ? backStack : forwardStack;
        auto& to = back ? forwardStack : backStack;
        const bool hadOther = !to.isEmpty(); const QString was = q->currentDirectory();
        for (; gone > 0 && !from.isEmpty(); --gone) from.removeLast();
        if (from.isEmpty()) { emitChanges(back, !back, false); return; }
        if (current && !(navigating && before)) before = Before{backStack, forwardStack, *current};
        if (current) {
            to.append(*current);
            while (to.size() > maxCapacity) to.removeFirst();
        }
        const FolderHistoryEntry target = from.takeLast();
        current = target; navigating = true;
        emitChanges(back || !hadOther, !back || !hadOther, q->currentDirectory() != was);
        emit q->navigationRequested(target.directory, target.filePath, target.selectedPath, target.scrollPosition);
        if (next > 0 && !asking && go(back)) more = next - 1;
    }

    void emitChanges(bool backChanged, bool forwardChanged, bool currentChanged) {
        if (backChanged) emit q->canGoBackChanged();
        if (forwardChanged) emit q->canGoForwardChanged();
        if (currentChanged) emit q->currentDirectoryChanged();
        emit q->historyChanged();
    }
};

FolderHistory::FolderHistory(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) {}

FolderHistory::~FolderHistory() = default;

bool FolderHistory::canGoBack() const {
    return !d->backStack.isEmpty();
}

bool FolderHistory::canGoForward() const {
    return !d->forwardStack.isEmpty();
}

QString FolderHistory::backDirectory() const {
    return d->backStack.isEmpty() ? QString() : d->backStack.last().directory;
}

QString FolderHistory::forwardDirectory() const {
    return d->forwardStack.isEmpty() ? QString() : d->forwardStack.last().directory;
}

QString FolderHistory::currentDirectory() const {
    return d->current.has_value() ? d->current->directory : QString();
}

int FolderHistory::backCount() const {
    return d->backStack.size();
}

int FolderHistory::forwardCount() const {
    return d->forwardStack.size();
}

int FolderHistory::capacity() const {
    return d->maxCapacity;
}

void FolderHistory::setCapacity(int maxEntries) {
    if (maxEntries < 1) maxEntries = 1;
    d->maxCapacity = maxEntries;
    while (d->backStack.size() > d->maxCapacity) {
        d->backStack.removeFirst();
    }
    while (d->forwardStack.size() > d->maxCapacity) {
        d->forwardStack.removeFirst();
    }
    emit historyChanged();
}

void FolderHistory::recordVisit(const QString& directory,
                                 const QString& filePath,
                                 const QString& selectedPath,
                                 int scrollPosition) {
    const QString normalizedDir = normalizePath(directory);
    if (normalizedDir.isEmpty()) return;

    const bool prevCanBack = canGoBack();
    const bool prevCanForward = canGoForward();
    const QString prevCurrentDir = currentDirectory();

    if (d->navigating) {
        if (d->current.has_value() && pathsEqual(d->current->directory, normalizedDir)) {
            d->navigating = false; d->before.reset();
            if (!filePath.isEmpty()) d->current->filePath = filePath;
            if (!selectedPath.isEmpty()) d->current->selectedPath = selectedPath;
            if (scrollPosition >= 0) d->current->scrollPosition = scrollPosition;
            return;
        }
        if (d->before && pathsEqual(d->before->current.directory, normalizedDir)) { // the view is still where it was
            if (!filePath.isEmpty()) d->before->current.filePath = filePath;
            if (!selectedPath.isEmpty()) d->before->current.selectedPath = selectedPath;
            if (scrollPosition >= 0) d->before->current.scrollPosition = scrollPosition;
            return;
        }
        d->navigating = false;
        if (d->before) { // it never got there, and now somebody went elsewhere
            d->backStack = d->before->backStack; d->forwardStack = d->before->forwardStack; d->current = d->before->current;
            d->before.reset();
        }
    }

    if (d->current.has_value() && pathsEqual(d->current->directory, normalizedDir)) {
        // Intra-folder update: do not push a duplicate entry onto history.
        if (!filePath.isEmpty()) d->current->filePath = filePath;
        if (!selectedPath.isEmpty()) d->current->selectedPath = selectedPath;
        if (scrollPosition >= 0) d->current->scrollPosition = scrollPosition;
        return;
    }

    d->stopAsking(); // E4: somebody went elsewhere meanwhile
    if (d->current.has_value()) {
        d->backStack.append(*d->current);
        while (d->backStack.size() > d->maxCapacity) {
            d->backStack.removeFirst();
        }
        // Linear branching: a new navigation clears the forward stack.
        d->forwardStack.clear();
    }

    FolderHistoryEntry newEntry;
    newEntry.directory = normalizedDir;
    newEntry.filePath = filePath;
    newEntry.selectedPath = selectedPath;
    newEntry.scrollPosition = scrollPosition >= 0 ? scrollPosition : 0;
    d->current = newEntry;

    d->emitChanges(canGoBack() != prevCanBack,
                   canGoForward() != prevCanForward,
                   currentDirectory() != prevCurrentDir);
}

void FolderHistory::updateCurrent(const QString& filePath,
                                   const QString& selectedPath,
                                   int scrollPosition) {
    if (!d->current.has_value()) return;
    if (!filePath.isEmpty()) d->current->filePath = filePath;
    if (!selectedPath.isEmpty()) d->current->selectedPath = selectedPath;
    if (scrollPosition >= 0) d->current->scrollPosition = scrollPosition;
}

std::optional<FolderHistoryEntry> FolderHistory::goBack() {
    if (d->backStack.isEmpty()) return std::nullopt;

    const bool prevCanForward = canGoForward();
    const QString prevCurrentDir = currentDirectory();

    if (d->current.has_value()) {
        d->forwardStack.append(*d->current);
        while (d->forwardStack.size() > d->maxCapacity) {
            d->forwardStack.removeFirst();
        }
    }

    const FolderHistoryEntry target = d->backStack.takeLast();
    d->current = target;

    d->emitChanges(true, canGoForward() != prevCanForward, currentDirectory() != prevCurrentDir);
    return target;
}

std::optional<FolderHistoryEntry> FolderHistory::goForward() {
    if (d->forwardStack.isEmpty()) return std::nullopt;

    const bool prevCanBack = canGoBack();
    const QString prevCurrentDir = currentDirectory();

    if (d->current.has_value()) {
        d->backStack.append(*d->current);
        while (d->backStack.size() > d->maxCapacity) {
            d->backStack.removeFirst();
        }
    }

    const FolderHistoryEntry target = d->forwardStack.takeLast();
    d->current = target;

    d->emitChanges(canGoBack() != prevCanBack, true, currentDirectory() != prevCurrentDir);
    return target;
}

std::optional<FolderHistoryEntry> FolderHistory::currentEntry() const {
    return d->current;
}

void FolderHistory::clear() {
    const bool prevCanBack = canGoBack();
    const bool prevCanForward = canGoForward();
    const bool prevHasCurrent = d->current.has_value();

    d->backStack.clear();
    d->forwardStack.clear();
    d->current.reset();
    d->navigating = false; d->before.reset(); d->stopAsking();

    d->emitChanges(prevCanBack, prevCanForward, prevHasCurrent);
}

void FolderHistory::reconcileRenamedPath(const QString& oldPath, const QString& newPath) {
    if (oldPath.isEmpty() || newPath.isEmpty()) return;

    auto replacePrefix = [](QString& target, const QString& oldBase, const QString& newBase) {
        if (target.isEmpty()) return;
        if (pathsEqual(target, oldBase)) {
            target = newBase;
            return;
        }
        const QString nTarget = normalizePath(target);
        const QString nOld = normalizePath(oldBase);
        const QString prefix = nOld.endsWith(QLatin1Char('/')) ? nOld : (nOld + QLatin1Char('/'));
#ifdef Q_OS_WIN
        if (nTarget.startsWith(prefix, Qt::CaseInsensitive)) {
#else
        if (nTarget.startsWith(prefix)) {
#endif
            const QString suffix = nTarget.mid(prefix.length());
            target = normalizePath(newBase + QLatin1Char('/') + suffix);
        }
    };

    auto reconcile = [&](FolderHistoryEntry& entry) {
        replacePrefix(entry.directory, oldPath, newPath);
        replacePrefix(entry.filePath, oldPath, newPath);
        replacePrefix(entry.selectedPath, oldPath, newPath);
    };

    for (auto& entry : d->backStack) {
        reconcile(entry);
    }
    for (auto& entry : d->forwardStack) {
        reconcile(entry);
    }
    if (d->current.has_value()) {
        reconcile(*d->current);
    }
    if (d->before) {
        for (auto& entry : d->before->backStack) reconcile(entry);
        for (auto& entry : d->before->forwardStack) reconcile(entry);
        reconcile(d->before->current);
    }
    emit historyChanged();
    emit currentDirectoryChanged();
}

bool FolderHistory::navigateBack() { return d->go(true); }
bool FolderHistory::navigateForward() { return d->go(false); }
