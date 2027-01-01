#pragma once
// C3: the canvases that show the photos of a comparison (docs/contracts/COMPARE-PANES.md). It knows a canvas only by its
// properties and methods, which are ImageCanvas's, so that what compiles the controller needs no renderer.
#include "glancelot/compare_panes.hpp"
#include "glancelot/photo_image.hpp"
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <array>
#include <functional>
#include <utility>

namespace glancelot::detail {

class CompareSurface final : public QObject, public ICompareSurface {
    Q_OBJECT
public:
    static constexpr qint64 kTextureBudget = 256LL * 1024 * 1024;   // of all panes together: what one large canvas has
    // Turns the pixels of a request into a photo with its size, tier and contents.
    using Photos = std::function<PhotoImage(quint64 generation, const QImage& image)>;
    explicit CompareSurface(Photos photos, QObject* parent = nullptr);

    void attach(int pane, QObject* canvas);      // null detaches
    QObject* canvas(int pane) const;
    int paneOf(quint64 generation) const;        // -1: not shown
    PhotoImage photo(int pane) const { return pane >= 0 && pane < int(m_panes.size()) ? m_panes[pane].photo : PhotoImage{}; }
    static constexpr qint64 share(CompareLayout layout) { return kTextureBudget / (layout == CompareLayout::Four ? 4 : 2); }
    qint64 share() const { return share(m_layout); }
    // Gives the panes' textures back while nobody can see the window; they come back from the pixels when it is shown again.
    qint64 releaseHiddenTextures();

    void setLayout(CompareLayout layout) override;
    void setPaneImage(int pane, const QImage& image, quint64 generation) override;
    void setActivePane(int pane) override;
    void setFitMode(const QString& mode) override;
    QVariantMap viewportState() const override;
    void restoreViewport(const QVariantMap& state) override;
    void viewportCommand(const QString& command) override;
    qint64 admittedTextureBytes() const override;

private slots:
    void canvasViewChanged();

private:
    struct Pane {
        QPointer<QObject> canvas;
        PhotoImage photo;
        quint64 generation{};
        QVariantMap waiting;                     // the view for the photo that is still to come
    };
    bool shows(int pane) const { return pane >= 0 && pane < int(m_panes.size()) && m_panes[pane].canvas && !m_panes[pane].photo.isNull(); }
    int leader(int except) const;                // the pane whose view the others take: the active one if it shows a photo
    QVariantMap view(int pane) const;
    void setView(int pane, const QVariantMap& state);
    void copyView(int from);
    void show(int pane, const QVariantMap& own);
    void fit(int pane, const QString& mode);

    Photos m_photos;
    std::array<Pane, kMaxComparePanes> m_panes;
    CompareLayout m_layout{CompareLayout::Off};
    int m_active{};
    bool m_linked{true};
    bool m_copying{};                            // a view that is being set is no one's wish, so it isn't copied
    QString m_fitMode{QStringLiteral("shrink")};
    std::pair<quint64, QVariantMap> m_last;      // the view of the photo that was replaced last: a swap shows it in the other pane
};

}
