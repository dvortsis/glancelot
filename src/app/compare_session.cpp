#include "glancelot/compare_panes.hpp"
#include "compare_messages.hpp"
#include "glancelot/contracts.hpp"
#include <QFileInfo>
#include <array>
#include <optional>
#include <utility>

// C3: which photo is in which pane, and what it holds in the ledger. No decoding, no file access and no file operation: it knows
// neither of the services that change files, so removing a photo from the comparison can't touch the file.
namespace glancelot {
namespace {
constexpr qint64 kCompareCpuQuota = 256LL * 1024 * 1024;   // as much as the textures of all panes together
QString stateName(PaneState state) {
    switch (state) {
    case PaneState::Empty: return QStringLiteral("empty");
    case PaneState::Loading: return QStringLiteral("loading");
    case PaneState::Ready: return QStringLiteral("ready");
    case PaneState::Failed: return QStringLiteral("failed");
    case PaneState::Refused: return QStringLiteral("refused");
    case PaneState::TooLarge: return QStringLiteral("tooLarge");
    }
    return QStringLiteral("empty");
}
int rankOf(const QString& tier) {
    const auto known = parseDecodeTier(tier.toStdString());
    return known ? tierRank(*known) : -1;
}
}

QVariantMap compareStateFromPresentation(const QVariantMap& presentation) {
    return {{"panes", QVariantList{presentation.value("primary").toMap(), presentation.value("secondary").toMap()}},
            {"linked", presentation.value("linked", true).toBool()},
            {"active", presentation.value("activeSecondary").toBool() ? 1 : 0}};
}
QVariantMap presentationStateFromCompare(const QVariantMap& compare) {
    const auto panes = compare.value("panes").toList();
    return {{"primary", panes.value(0).toMap()}, {"secondary", panes.value(1).toMap()},
            {"linked", compare.value("linked", true).toBool()}, {"activeSecondary", compare.value("active").toInt() == 1}};
}

struct CompareSession::Private {
    struct Pane {
        QString path, tier, message;
        PaneState state{PaneState::Empty};
        quint64 generation{};            // of its request; 0: none
        QImage image;
        resource::Reservation held;
    };
    CompareSession* q;
    GenerationSource generations;        // for DisplayManager::setComparisonImage only; panes are fenced by `counter`
    resource::OwnerId owner;
    ICompareSurface* surface{};
    std::array<Pane, kMaxComparePanes> panes;
    CompareLayout layout{CompareLayout::Off};
    int active{};
    bool linked{true};
    quint64 counter{};

    int count() const { return comparePaneCount(layout); }
    bool valid(int pane) const { return pane >= 0 && pane < count(); }
    Pane* current(int pane, quint64 generation) {
        return valid(pane) && generation != 0 && panes[pane].generation == generation ? &panes[pane] : nullptr;
    }
    void show(int pane) {
        if (surface) surface->setPaneImage(pane, panes[pane].image, panes[pane].generation);
    }
    void showLink() {
        if (surface && surface->viewportState().value("linked", true).toBool() != linked) surface->viewportCommand(QStringLiteral("linked"));
    }
    // Empties a pane. Whoever works for it is told, also when its first picture is there: a better one may be on its way.
    void clear(int pane) {
        const quint64 retired = std::exchange(panes[pane], Pane{}).generation;
        show(pane);
        if (retired) emit q->cancelRequested(pane, retired);
    }
    void assign(int pane, const QString& path) {
        auto& target = panes[pane];
        target.path = path;
        target.state = PaneState::Loading;
        target.generation = ++counter;
    }
    void request(int pane) {
        const auto path = panes[pane].path;
        if (panes[pane].state == PaneState::Loading) emit q->decodeRequested(pane, path, panes[pane].generation, pane == active);
    }
    // Takes the memory for an image. A better tier replaces the one that is there, so both are counted together only if there is
    // room for both.
    bool hold(Pane& pane, const QImage& image, quint64 generation) {
        auto& ledger = resource::ResourceLedger::instance();
        const auto reserve = [&](const QImage& wanted) {
            return ledger.tryReserve({resource::Ledger::CpuPixels, resource::Priority::Foreground, owner, wanted.sizeInBytes(),
                                      quint64(wanted.cacheKey()), generation, "compare-pane"});
        };
        auto next = reserve(image);
        if (!next && pane.held) {
            pane.held.release();
            next = reserve(image);
            if (!next) { pane.held = reserve(pane.image); return false; }
        }
        if (!next) return false;
        pane.held = std::move(next);
        return true;
    }
};

CompareSession::CompareSession(GenerationSource generations, resource::OwnerId owner, QObject* parent)
    : QObject(parent), d(std::make_unique<Private>()) {
    d->q = this;
    d->generations = std::move(generations);
    d->owner = owner;
    resource::ResourceLedger::instance().setOwnerQuota(owner, resource::Ledger::CpuPixels, kCompareCpuQuota);
}
CompareSession::~CompareSession() = default;   // the reservations go with the panes

void CompareSession::setSurface(ICompareSurface* surface) {
    if (d->surface == surface) return;
    d->surface = surface;
    if (!surface) return;
    surface->setLayout(d->layout);
    for (int pane = 0; pane < d->count(); ++pane) d->show(pane);
    surface->setActivePane(d->active);
    d->showLink();
}
int CompareSession::paneCount() const { return d->count(); }
int CompareSession::activePane() const { return d->active; }
bool CompareSession::linked() const { return d->linked; }
QVariantList CompareSession::candidates() const {
    QVariantList rows;
    for (int pane = 0; pane < d->count(); ++pane) {
        const auto& one = d->panes[pane];
        rows.append(QVariantMap{{"pane", pane}, {"path", one.path}, {"name", QFileInfo(one.path).fileName()},
                                {"state", stateName(one.state)}, {"tier", one.tier}, {"message", one.message}});
    }
    return rows;
}
void CompareSession::setActivePane(int pane) {
    if (!d->valid(pane) || pane == d->active) return;
    d->active = pane;
    if (d->surface) d->surface->setActivePane(pane);
    emit changed();
}
void CompareSession::setLinked(bool linked) {
    if (d->linked == linked) return;
    d->linked = linked;
    d->showLink();
    emit changed();
}

bool CompareSession::begin(int panes, const QStringList& paths) {
    if ((panes != 2 && panes != 4) || paths.isEmpty() || paths.size() > panes) return false;
    for (const auto& path : paths) if (path.isEmpty()) return false;
    if (d->count() > 0) end();
    d->layout = panes == 2 ? CompareLayout::Two : CompareLayout::Four;
    d->active = 0;
    d->linked = true;
    for (int pane = 0; pane < paths.size(); ++pane) d->assign(pane, paths[pane]);
    if (d->surface) {
        d->surface->setLayout(d->layout);
        d->surface->setFitMode(QStringLiteral("shrink"));
        d->surface->setActivePane(0);
    }
    d->showLink();
    emit changed();
    for (int pane = 0; pane < d->count(); ++pane) d->request(pane);
    return true;
}
bool CompareSession::setCandidate(int pane, const QString& path) {
    if (!d->valid(pane) || path.isEmpty()) return false;
    const QString next = path;   // it may belong to whoever works for the old photo, and that ends now
    // The old photo goes at once: a name over the picture of another photo would be worse than an empty pane for a moment.
    d->clear(pane);
    if (!d->valid(pane)) return false;   // somebody who heard of it ended the comparison
    d->assign(pane, next);
    emit changed();
    d->request(pane);
    return true;
}
bool CompareSession::replaceActive(const QString& path) { return setCandidate(d->active, path); }
void CompareSession::swap(int a, int b) {
    if (!d->valid(a) || !d->valid(b) || a == b) return;
    std::swap(d->panes[a], d->panes[b]);
    // A photo that is still on its way was asked for under its old pane, so it is asked for again.
    std::array<std::pair<int, quint64>, 2> retired{};
    for (int i = 0; i < 2; ++i) {
        const int pane = i == 0 ? a : b, before = i == 0 ? b : a;
        auto& moved = d->panes[pane];
        if (moved.state != PaneState::Loading) continue;
        retired[i] = {before, moved.generation};
        moved.generation = ++d->counter;
    }
    // The person goes on looking at the same photo.
    if (d->active == a) d->active = b; else if (d->active == b) d->active = a;
    d->show(a);
    d->show(b);
    if (d->surface) d->surface->setActivePane(d->active);
    for (const auto& [pane, generation] : retired) if (generation) emit cancelRequested(pane, generation);
    emit changed();
    for (const int pane : {a, b}) if (d->valid(pane)) d->request(pane);
}
void CompareSession::removeCandidate(int pane) {
    if (!d->valid(pane) || d->panes[pane].state == PaneState::Empty) return;
    d->clear(pane);
    if (!d->valid(pane)) return;
    if (d->active == pane) {
        // The next photo, or the one before the last.
        const auto taken = [this](int at) { return d->valid(at) && d->panes[at].state != PaneState::Empty; };
        int next = pane + 1;
        while (next < d->count() && !taken(next)) ++next;
        if (!taken(next)) for (next = pane - 1; next > 0 && !taken(next);) --next;
        if (taken(next)) {
            d->active = next;
            if (d->surface) d->surface->setActivePane(next);
        }
    }
    emit changed();
}
void CompareSession::end() {
    if (d->count() == 0) return;
    for (int pane = 0; pane < d->count(); ++pane) d->clear(pane);
    d->layout = CompareLayout::Off;
    d->active = 0;
    if (d->surface) d->surface->setLayout(CompareLayout::Off);
    emit changed();
}

void CompareSession::deliver(int pane, quint64 generation, const QImage& image, const QString& tier) {
    auto* target = d->current(pane, generation);
    if (!target || (target->state != PaneState::Loading && target->state != PaneState::Ready)) return;   // for a photo that is no longer there
    if (image.isNull()) { fail(pane, generation, PaneState::Refused, compare_messages::memory(d->count())); return; }
    if (target->state == PaneState::Ready) {
        // DECODE-TIER's apply rule: within one photo, only a better tier takes the place of what is shown.
        const int now = rankOf(target->tier), next = rankOf(tier);
        if (next < now || (next == now && image.width() <= target->image.width())) return;
    }
    if (!d->hold(*target, image, generation)) {
        if (target->state == PaneState::Ready && target->held) return;   // the smaller picture stays
        target->held.release();
        target->image = {};
        target->tier.clear();
        target->state = PaneState::Refused;
        target->message = compare_messages::memory(d->count());
    } else {
        target->image = image;
        target->tier = tier;
        target->message.clear();
        target->state = PaneState::Ready;
    }
    d->show(pane);
    emit changed();
}
void CompareSession::fail(int pane, quint64 generation, PaneState state, const QString& message) {
    auto* target = d->current(pane, generation);
    if (!target || target->state != PaneState::Loading) return;
    target->state = state == PaneState::Refused || state == PaneState::TooLarge ? state : PaneState::Failed;
    target->message = message;
    emit changed();
}
}
