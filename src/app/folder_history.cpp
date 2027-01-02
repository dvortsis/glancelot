#include "glancelot/folder_history.hpp"
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QTimer>
#include <algorithm>
#include <utility>
#include "drive_look.hpp"
#include "folder_history_press.hpp"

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
// whenPressed(). The public header is a frozen contract, so the history can't be asked for its private part.
QHash<const FolderHistory*, std::function<void(const QString&)>*>& listeners() {
    static QHash<const FolderHistory*, std::function<void(const QString&)>*> all;
    return all;
}
} // namespace

struct FolderHistory::Private {
    FolderHistory* q;
    QList<FolderHistoryEntry> backStack;
    QList<FolderHistoryEntry> forwardStack;
    std::optional<FolderHistoryEntry> current;
    int maxCapacity{50};
    // E4: Back and Forward are requests. Nothing below changes until the view stands in the folder that they ask for (recordVisit()
    // of it), however long its drive takes. A visit of the folder that is still shown says that the request has ended without
    // arriving, and then nothing has happened. updateCurrent() says nothing about a request.
    struct Request {
        bool back{};
        int steps{1};       // presses, counted from `current`
        QString target{};   // what the view has been asked for since the last press; "": nothing yet
        QStringList gone{}; // folders that aren't there any more; they are passed over
    };
    std::optional<Request> request;
    std::function<void(const QString&)> tell; // whenPressed()
    // The drive is asked whether a folder is still there, away from the GUI thread. A drive that doesn't answer in time isn't passed
    // over: the view waits for it, and says so. If the answer comes meanwhile and the folder is gone, the next one is asked for.
    static constexpr int kAnswerMs = 200, kMostAsks = 8;
    quint64 serial{0};
    int running{0};
    QTimer patience;

    explicit Private(FolderHistory* parent) : q(parent) {
        patience.setSingleShot(true);
        QObject::connect(&patience, &QTimer::timeout, q, [this] { send(); });
    }

    bool press(bool back) {
        const auto& stack = back ? backStack : forwardStack;
        const bool couldBack = q->canGoBack(), couldForward = q->canGoForward();
        if (request && request->back != back) { // one step less
            if (--request->steps == 0) { drop(); said({}); return true; }
        } else if (stack.isEmpty()) { emitChanges(false, false, false); return false; }
        else if (!request) request = Request{back};
        else if (request->steps < stack.size()) ++request->steps;
        else return true; // it goes to the last one already
        request->target.clear();
        ask();
        emitChanges(q->canGoBack() != couldBack, q->canGoForward() != couldForward, false);
        const int at = find(request->steps).first;
        const auto& way = request->back ? backStack : forwardStack;
        said(way[way.size() - 1 - std::max(at, 0)].directory);
        return true;
    }
    void said(const QString& folder) { if (const auto told = tell) told(folder); }
    void drop() {
        if (!request) return;
        const bool couldBack = q->canGoBack(), couldForward = q->canGoForward();
        request.reset(); patience.stop();
        emitChanges(q->canGoBack() != couldBack, q->canGoForward() != couldForward, false);
    }

    // Where the request goes: how far down its stack (from the end), and how many steps that is. -1: nowhere. Folders that are gone
    // don't count, and neither does one twice in a row, which is what stays on both sides of a folder that is gone.
    std::pair<int, int> find(int steps) const {
        const auto& stack = request->back ? backStack : forwardStack;
        QString before = current ? current->directory : QString();
        int found = -1, counted = 0;
        for (int at = 0; at < stack.size() && counted < steps; ++at) {
            const QString& folder = stack[stack.size() - 1 - at].directory;
            if (request->gone.contains(folder) || pathsEqual(folder, before)) continue;
            before = folder; found = at; ++counted;
        }
        return {found, counted};
    }
    void ask() {
        int wait = kAnswerMs;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if (glancelot::drive_look::testPatienceMs > 0) wait = glancelot::drive_look::testPatienceMs;
#endif
        ++serial; patience.start(wait);
        if (running >= kMostAsks) return; // they hang; the time alone decides
        const auto& stack = request->back ? backStack : forwardStack;
        QStringList folders; // the nearest first
        for (auto at = stack.crbegin(); at != stack.crend(); ++at) folders << at->directory;
        const auto gone = std::make_shared<QStringList>();
        ++running;
        glancelot::drive_look::ask(q, [folders, gone, steps = request->steps + 1] { // one more, as one of them may be where the view is
            int there = 0;
            for (const QString& folder : folders) {
                if (QDir::isAbsolutePath(folder)) glancelot::drive_look::before(folder);
                if (isGone(folder)) *gone << folder; else if (++there >= steps) break;
            }
            return 0;
        }, [this, gone, asked = serial](int) {
            --running;
            if (!request || asked != serial) return;
            request->gone = *gone; send();
        });
    }
    // Not there, although the folder above it is. Otherwise its drive or share may only be out of reach, and it stays in the history.
    static bool isGone(const QString& folder) {
        return QDir::isAbsolutePath(folder) && !QDir(folder).exists() && QDir(QFileInfo(folder).path()).exists();
    }
    void send() {
        patience.stop();
        if (!request) return;
        const auto [at, steps] = find(request->steps);
        if (at < 0) { // nothing is left that way; a view that has been asked says itself that the folder isn't there
            if (!request->target.isEmpty()) return;
            const bool back = request->back;
            (back ? backStack : forwardStack).clear();
            request.reset(); emitChanges(true, true, false); said({});
            return;
        }
        request->steps = steps;
        const auto& stack = request->back ? backStack : forwardStack;
        const FolderHistoryEntry entry = stack[stack.size() - 1 - at];
        if (pathsEqual(request->target, entry.directory)) return;
        request->target = entry.directory;
        emit q->navigationRequested(entry.directory, entry.filePath, entry.selectedPath, entry.scrollPosition);
    }
    // The view stands in the folder it was asked for.
    bool arrive() {
        const bool back = request->back, hadBack = q->canGoBack(), hadForward = q->canGoForward(); const QString was = q->currentDirectory();
        auto& from = back ? backStack : forwardStack;
        auto& to = back ? forwardStack : backStack;
        int left = find(request->steps).first;
        if (left < 0) { drop(); return false; }
        const auto keep = [&](const FolderHistoryEntry& entry) {
            if (!to.isEmpty() && pathsEqual(to.last().directory, entry.directory)) return;
            to.append(entry);
            while (to.size() > maxCapacity) to.removeFirst();
        };
        if (current) keep(*current);
        for (; left > 0; --left) {
            const auto passed = from.takeLast();
            if (!request->gone.contains(passed.directory)) keep(passed);
        }
        current = from.takeLast();
        request.reset(); patience.stop();
        emitChanges(q->canGoBack() != hadBack, q->canGoForward() != hadForward, q->currentDirectory() != was);
        return true;
    }

    void emitChanges(bool backChanged, bool forwardChanged, bool currentChanged) {
        if (backChanged) emit q->canGoBackChanged();
        if (forwardChanged) emit q->canGoForwardChanged();
        if (currentChanged) emit q->currentDirectoryChanged();
        emit q->historyChanged();
    }
};

FolderHistory::FolderHistory(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) { listeners().insert(this, &d->tell); }

FolderHistory::~FolderHistory() { listeners().remove(this); }

void folder_history::whenPressed(const FolderHistory& history, std::function<void(const QString& folder)> tell) { *listeners().value(&history) = std::move(tell); }

bool FolderHistory::canGoBack() const {
    return !d->backStack.isEmpty() || (d->request && !d->request->back); // it takes a Forward back that is on its way
}

bool FolderHistory::canGoForward() const {
    return !d->forwardStack.isEmpty() || (d->request && d->request->back);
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
    d->drop();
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

    const auto note = [&](FolderHistoryEntry& entry) {
        if (!filePath.isEmpty()) entry.filePath = filePath;
        if (!selectedPath.isEmpty()) entry.selectedPath = selectedPath;
        if (scrollPosition >= 0) entry.scrollPosition = scrollPosition;
    };
    if (d->request && !d->request->target.isEmpty() && pathsEqual(d->request->target, normalizedDir) && d->arrive()) { note(*d->current); return; }
    d->drop(); // E4: whatever was asked for, the view is somewhere else

    if (d->current.has_value() && pathsEqual(d->current->directory, normalizedDir)) {
        // Intra-folder update: do not push a duplicate entry onto history.
        note(*d->current);
        return;
    }

    const bool prevCanBack = canGoBack();
    const bool prevCanForward = canGoForward();
    const QString prevCurrentDir = currentDirectory();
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
    d->drop();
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
    d->drop();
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
    d->drop();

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
    if (d->request) replacePrefix(d->request->target, oldPath, newPath);
    emit historyChanged();
    emit currentDirectoryChanged();
}

bool FolderHistory::navigateBack() { return d->press(true); }
bool FolderHistory::navigateForward() { return d->press(false); }
