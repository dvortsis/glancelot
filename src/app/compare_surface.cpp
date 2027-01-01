#include "compare_surface.hpp"
#include <QDebug>
#include <QPointF>
#include <QScopedValueRollback>
#include <QStringList>
#include <utility>

namespace glancelot::detail {
namespace {
bool fitModeValid(const QString& mode) {
    return QStringList{"shrink", "fit", "fill", "width", "height", "actual"}.contains(mode);
}
// A name that the canvas doesn't have is a mistake in the program, and nothing else would say so.
template <typename... Arguments>
void call(QObject* canvas, const char* method, Arguments&&... arguments) {
    if (!QMetaObject::invokeMethod(canvas, method, Qt::DirectConnection, std::forward<Arguments>(arguments)...))
        qWarning("CompareSurface: the canvas has no %s()", method);
}
}

CompareSurface::CompareSurface(Photos photos, QObject* parent) : QObject(parent), m_photos(std::move(photos)) {}

QObject* CompareSurface::canvas(int pane) const { return pane >= 0 && pane < int(m_panes.size()) ? m_panes[pane].canvas.data() : nullptr; }
int CompareSurface::paneOf(quint64 generation) const {
    for (int pane = 0; pane < int(m_panes.size()); ++pane)
        if (generation && m_panes[pane].generation == generation) return pane;
    return -1;
}
void CompareSurface::attach(int pane, QObject* canvas) {
    if (pane < 0 || pane >= int(m_panes.size()) || m_panes[pane].canvas == canvas) return;
    auto& target = m_panes[pane];
    if (target.canvas) target.canvas->disconnect(this);
    target.canvas = canvas;
    if (!canvas) return;
    for (const auto& other : m_panes)   // one budget for the textures of all panes
        if (other.canvas && other.canvas != canvas) { call(canvas, "joinTextureGroup", Q_ARG(QObject*, other.canvas.data())); break; }
    if (m_layout != CompareLayout::Off) canvas->setProperty("textureBudget", share());
    connect(canvas, SIGNAL(viewChanged()), this, SLOT(canvasViewChanged()));
    show(pane, {});
}

int CompareSurface::leader(int except) const {
    if (m_active != except && shows(m_active)) return m_active;
    for (int pane = 0; pane < int(m_panes.size()); ++pane) if (pane != except && shows(pane)) return pane;
    return -1;
}
QVariantMap CompareSurface::view(int pane) const {
    QVariantMap state;
    call(m_panes[pane].canvas, "viewState", Q_RETURN_ARG(QVariantMap, state));
    return state;
}
void CompareSurface::setView(int pane, const QVariantMap& state) { call(m_panes[pane].canvas, "setViewState", Q_ARG(QVariantMap, state)); }
void CompareSurface::copyView(int from) {
    if (!shows(from)) return;
    const QScopedValueRollback<bool> guard(m_copying, true);
    const auto state = view(from);
    for (int pane = 0; pane < int(m_panes.size()); ++pane) if (pane != from && shows(pane)) setView(pane, state);
}
void CompareSurface::canvasViewChanged() {
    if (m_copying || !m_linked) return;
    for (int pane = 0; pane < int(m_panes.size()); ++pane)
        if (m_panes[pane].canvas == sender()) { copyView(pane); return; }
}
void CompareSurface::fit(int pane, const QString& mode) {
    if (!m_panes[pane].canvas) return;
    if (mode == QLatin1String("actual")) call(m_panes[pane].canvas, "actualSize");
    else call(m_panes[pane].canvas, "fit", Q_ARG(QString, mode));
}
// Puts the pane's photo on its canvas. A better tier of the photo that is there keeps the view. Another photo takes the view of
// the linked panes, or `own`, the one it had before.
void CompareSurface::show(int pane, const QVariantMap& own) {
    auto& target = m_panes[pane];
    if (!target.canvas) return;
    const QScopedValueRollback<bool> guard(m_copying, true);
    const bool same = target.photo.samePhoto(target.canvas->property("image").value<PhotoImage>());
    target.canvas->setProperty("image", QVariant::fromValue(target.photo));
    if (same || target.photo.isNull()) return;
    const int other = m_linked ? leader(pane) : -1;
    const auto waiting = std::exchange(target.waiting, {});
    if (!waiting.isEmpty()) setView(pane, waiting);
    else if (other >= 0) setView(pane, view(other));
    else if (!own.isEmpty()) setView(pane, own);
    else fit(pane, m_fitMode);
}

void CompareSurface::setLayout(CompareLayout layout) {
    m_layout = layout;
    if (layout == CompareLayout::Off) { m_last = {}; for (auto& pane : m_panes) pane.waiting.clear(); return; }
    for (const auto& pane : m_panes) if (pane.canvas) pane.canvas->setProperty("textureBudget", share());
}
void CompareSurface::setPaneImage(int pane, const QImage& image, quint64 generation) {
    if (pane < 0 || pane >= int(m_panes.size())) return;
    auto& target = m_panes[pane];
    QVariantMap own;
    if (generation && generation != target.generation) {
        if (const int from = paneOf(generation); from >= 0 && shows(from)) own = view(from);   // the first half of a swap
        else if (m_last.first == generation) own = m_last.second;                              // the second half
    }
    if (generation != target.generation && shows(pane)) m_last = {target.generation, view(pane)};
    target.generation = generation;
    target.photo = image.isNull() ? PhotoImage{} : m_photos ? m_photos(generation, image) : PhotoImage(image);
    show(pane, own);
}
void CompareSurface::setActivePane(int pane) { if (pane >= 0 && pane < int(m_panes.size())) m_active = pane; }
void CompareSurface::setFitMode(const QString& mode) {
    if (!fitModeValid(mode)) return;
    m_fitMode = mode;
    const QScopedValueRollback<bool> guard(m_copying, true);
    for (int pane = 0; pane < int(m_panes.size()); ++pane) { m_panes[pane].waiting.clear(); fit(pane, mode); }
}
QVariantMap CompareSurface::viewportState() const {
    QVariantList panes;
    for (int pane = 0; pane < comparePaneCount(m_layout); ++pane) panes.append(shows(pane) ? view(pane) : m_panes[pane].waiting);
    return {{"panes", panes}, {"linked", m_linked}, {"active", m_active}};
}
void CompareSurface::restoreViewport(const QVariantMap& state) {
    if (state.isEmpty()) { m_linked = true; m_active = 0; setFitMode(QStringLiteral("shrink")); return; }
    const auto panes = state.value("panes").toList();
    m_linked = state.value("linked", true).toBool();
    setActivePane(state.value("active").toInt());
    const QScopedValueRollback<bool> guard(m_copying, true);
    for (int pane = 0; pane < int(m_panes.size()); ++pane) {
        const auto own = panes.value(pane).toMap();
        if (shows(pane) && !own.isEmpty()) setView(pane, own); else m_panes[pane].waiting = own;
    }
}
void CompareSurface::viewportCommand(const QString& command) {
    if (command == QLatin1String("linked")) {
        m_linked = !m_linked;
        if (m_linked) copyView(leader(-1));
        return;
    }
    const bool all = m_linked;
    const int pane = shows(m_active) ? m_active : all ? leader(-1) : -1;
    if (command == QLatin1String("actual") || command.startsWith(QLatin1String("fit:"))) {
        const auto mode = command == QLatin1String("actual") ? command : command.mid(4);
        if (all) setFitMode(mode); else if (pane >= 0 && fitModeValid(mode)) fit(pane, mode);
        return;
    }
    if (pane < 0) return;
    // The canvas says that its view has changed, and the linked ones follow (canvasViewChanged).
    auto* const on = m_panes[pane].canvas.data();
    if (command == QLatin1String("rotate")) call(on, "rotateClockwise");
    else if (command == QLatin1String("zoom-in") || command == QLatin1String("zoom-out"))
        call(on, "zoomAt", Q_ARG(qreal, command == QLatin1String("zoom-in") ? 1.25 : .8),
             Q_ARG(qreal, on->property("width").toReal() / 2), Q_ARG(qreal, on->property("height").toReal() / 2));
    else if (command.startsWith(QLatin1String("pan:"))) {
        const auto parts = command.mid(4).split(',');
        bool okX = false, okY = false;
        const qreal dx = parts.value(0).toDouble(&okX), dy = parts.value(1).toDouble(&okY);
        if (parts.size() == 2 && okX && okY) call(on, "panBy", Q_ARG(qreal, dx), Q_ARG(qreal, dy));
    }
}
qint64 CompareSurface::admittedTextureBytes() const {
    for (const auto& pane : m_panes) if (pane.canvas) return pane.canvas->property("admittedTextureBytes").toLongLong();
    return 0;
}
qint64 CompareSurface::releaseHiddenTextures() {
    qint64 released = 0;
    for (const auto& pane : m_panes) {
        if (!pane.canvas) continue;
        qint64 bytes = 0;
        call(pane.canvas, "releaseHiddenTextures", Q_RETURN_ARG(qint64, bytes));
        released += bytes;
    }
    return released;
}

}
