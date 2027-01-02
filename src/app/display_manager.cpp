#include "glancelot/display_manager.hpp"
#include "monitor_customization_topology.hpp"
#include "window_placement.hpp"
#include "../render/monitor_colour.hpp"
#include "glancelot/resource_ledger.hpp"

#include <QGuiApplication>
#include <QScreen>
#include <QCryptographicHash>
#include <QColorSpace>
#include <QPointer>
#include <algorithm>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QFileInfo>
#include <array>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot {

static PresentationWindowFactory s_presentationWindowFactory = nullptr;
// 256 MiB of retained decoded pixels across current/pinned/comparison/previous/pending and the F040 reference;
// GPU textures are budgeted separately per canvas (see PresentationWindow).
static qint64 s_imageBudgetBytes = 256LL * 1024 * 1024;

void DisplayManager::setImageBudgetBytes(qint64 bytes) { s_imageBudgetBytes = std::max<qint64>(0, bytes); }
qint64 DisplayManager::imageBudgetBytes() { return s_imageBudgetBytes; }

namespace {
#ifdef Q_OS_WIN
// Windows adapter: map QScreen::name() (\\.\DISPLAYn) to the monitor device interface path
// (\\?\DISPLAY#DEL40F4#...) and return its hardware id segment ("DEL40F4"), which encodes the EDID
// manufacturer + product code. The per-port instance segment is deliberately not used.
// UNVERIFIED on real multi-monitor hardware.
QString platformMonitorCode(const QScreen* screen) {
    const std::wstring adapterName = screen->name().toStdWString();
    DISPLAY_DEVICEW adapter{}; adapter.cb = sizeof(adapter);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &adapter, 0); ++i) {
        if (adapterName != adapter.DeviceName) { adapter = {}; adapter.cb = sizeof(adapter); continue; }
        DISPLAY_DEVICEW mon{}; mon.cb = sizeof(mon);
        if (!EnumDisplayDevicesW(adapter.DeviceName, 0, &mon, 0x00000001 /*EDD_GET_DEVICE_INTERFACE_NAME*/)) return {};
        const QStringList parts = QString::fromWCharArray(mon.DeviceID).split(QLatin1Char('#'));
        return parts.size() > 2 ? parts[1] : QString();
    }
    return {};
}
#else
QString platformMonitorCode(const QScreen*) { return {}; }
#endif
} // namespace

void DisplayManager::setPresentationWindowFactory(PresentationWindowFactory factory) {
    s_presentationWindowFactory = std::move(factory);
}

QVariantMap DisplayInfo::toVariantMap() const {
    QVariantMap map;
    map[QStringLiteral("index")] = index;
    map[QStringLiteral("id")] = id;
    map[QStringLiteral("name")] = name;
    map[QStringLiteral("manufacturer")] = manufacturer;
    map[QStringLiteral("model")] = model;
    map[QStringLiteral("serialNumber")] = serialNumber;
    map[QStringLiteral("label")] = QStringLiteral("Display %1 · %2").arg(index+1).arg(name);
    map[QStringLiteral("x")] = geometry.x();
    map[QStringLiteral("y")] = geometry.y();
    map[QStringLiteral("width")] = geometry.width();
    map[QStringLiteral("height")] = geometry.height();
    map[QStringLiteral("devicePixelRatio")] = devicePixelRatio;
    map[QStringLiteral("refreshRate")] = refreshRate;
    map[QStringLiteral("colorDepth")] = colorDepth;
    map[QStringLiteral("colorSpace")] = colorSpace;
    map[QStringLiteral("isPrimary")] = isPrimary;
    map[QStringLiteral("isAvailable")] = isAvailable;
    return map;
}

struct DisplayManager::Private {
    DisplayManager* q;
    PresentationMode mode{PresentationMode::Mirror};
    bool active{false};
    QString activeId;
    QString activeName;

    QString currentPath;
    PhotoImage currentImage;
    quint64 currentGeneration{0};
    quint64 displayedGeneration{};
    QString routeStatus{QStringLiteral("Output disabled")};
    QVariantMap routingPolicy;
    QString preferredId;
    QTimer cadence;
    PhotoImage pendingImage;
    QString pendingPath,followFolder;
    quint64 pendingGeneration{};
    int tierFloor{};                  // DECODE-TIER: tierRank of the newest image of currentGeneration; 0 when it was a clear
    bool folderHeld{},publishingTimed{},pendingValid{};

    QString pinnedPath;
    PhotoImage pinnedImage;
    quint64 pinnedGeneration{0};

    QString comparisonPath;
    PhotoImage comparisonImage;
    quint64 comparisonGeneration{0};
    quint64 comparisonGenerationHighWater{0};

    QString previousPath;
    PhotoImage previousImage;

    // F040 reference window. Its generation high-water rejects stale pins even after a clear.
    QString referencePath;
    PhotoImage referenceImage;
    quint64 referenceGenerationHighWater{0};
    bool currentWithheld{false};      // pinned output kept its photo; the newer main frame is fetched again on release
    // pinCurrentImage() while a frame is withheld: the controller's answer to currentImageRequested is captured here
    // instead of being routed, so the new pin can be admitted before anything changes.
    bool capturingWithheld{false};
    QString capturedPath;
    PhotoImage capturedImage;
    quint64 capturedGeneration{0};

    QHash<QString, QString> fitModes;           // per display id
    QHash<QString, QVariantMap> viewports;      // bounded session state by display identity
    std::function<QString(const QString&)> outputBindingProvider;
    std::function<QString()> toggleBindingProvider;

    std::unique_ptr<IPresentationWindow> presentationWindow;
    QPointer<QScreen> presentationScreen;

    // E1 (RESOURCE-LEDGER M1): every retained slot holds a CpuPixels reservation keyed by QImage::cacheKey(), so a
    // buffer held by several slots (or by the controller) is charged once. The owner quota is the image budget, so the
    // ledger's owner view equals the deduplicated legacy count. enforceBudget() and the transactional pin and
    // reference admission still decide what is kept; syncLedger() then reconciles the reservations with the slots.
    struct LedgerSlot { resource::Reservation held; quint64 key{}; qint64 bytes{}; };
    resource::OwnerId ledgerOwner;
    std::array<LedgerSlot, 6> ledgerSlots;
    bool syncingAgain{};
    qint64 unaccountedBytes{};   // slots the ledger refused (only a lone current frame above a lowered budget)
    // The output's fixed colour reservation (CPU atlas, two GPU atlases, uploads), held while its window exists. It is
    // charged here and not to the window's canvas group, whose owner quota is its whole texture budget.
    resource::Reservation colorHeld;
    void syncColorReservation(resource::ResourceLedger& ledger) {
        const qint64 bytes = presentationWindow ? presentationWindow->colorResourceBytes() : 0;
        if (colorHeld.bytes() == bytes) return;
        colorHeld.release();
        if (bytes <= 0) return;
        colorHeld = ledger.tryReserve({resource::Ledger::GpuTextures, resource::Priority::Visible, ledgerOwner, bytes, 0,
                                       currentGeneration, "presentation-color"});
        colorHeld.commit(bytes);
    }
    void syncLedger() {
        auto& ledger = resource::ResourceLedger::instance();
        if (!ledgerOwner) {
            ledgerOwner = ledger.registerOwner(QStringLiteral("presentation"));
            // When memory runs short, the photo before goes, unless the output shows it. The reclaimer goes with the owner.
            ledger.addReclaimer(resource::ResourceLedger::ReclaimTier::Hidden, ledgerOwner, [this, &ledger](qint64) {
                if (previousImage.isNull() || previousShown()) return qint64(0);
                const auto before = ledger.snapshot().aggregate;
                previousImage = PhotoImage(); previousPath.clear();
                syncLedger();
                return before - ledger.snapshot().aggregate;
            });
        }
        if (!ledgerOwner) return;   // kMaxOwners reached: retainedImageBytes() falls back to the local count
        ledger.setOwnerQuota(ledgerOwner, resource::Ledger::CpuPixels, s_imageBudgetBytes);
        syncColorReservation(ledger);
        // Most essential first. The current frame, the output pin and the reference are never refused for pressure.
        const std::array<std::pair<const PhotoImage*, resource::Priority>, 6> images{{
            {&currentImage, resource::Priority::Foreground}, {&pinnedImage, resource::Priority::Foreground},
            {&referenceImage, resource::Priority::Foreground}, {&pendingImage, resource::Priority::Visible},
            {&comparisonImage, resource::Priority::Visible}, {&previousImage, resource::Priority::Background}}};
        const auto identity = [](const PhotoImage& image) {
            return std::pair<quint64, qint64>(image.isNull() ? 0 : quint64(image.cacheKey()), image.isNull() ? 0 : image.sizeInBytes());
        };
        // Release every slot that changed first, so the new set is admitted against the quota it will really occupy.
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto [key, bytes] = identity(*images[i].first);
            auto& slot = ledgerSlots[i];
            if (slot.key != key || slot.bytes != bytes) { slot.held.release(); slot.held = {}; slot.key = 0; slot.bytes = 0; }
        }
        QSet<quint64> refused, accounted;
        bool tooEarly = false;
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto [key, bytes] = identity(*images[i].first);
            auto& slot = ledgerSlots[i];
            if (!key) continue;
            if (!(slot.key == key && slot.held)) {
                slot.held = ledger.tryReserve({resource::Ledger::CpuPixels, images[i].second, ledgerOwner, bytes, key,
                                               currentGeneration, "presentation"});
                slot.key = key; slot.bytes = bytes;
                tooEarly |= slot.held.refusal() == resource::Refusal::InvalidRequest;
            }
            if (slot.held) accounted.insert(key); else refused.insert(key);
        }
        unaccountedBytes = 0;
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto [key, bytes] = identity(*images[i].first);
            if (key && refused.contains(key) && !accounted.contains(key)) { unaccountedBytes += bytes; refused.remove(key); }
        }
        // While a reclaimer runs, the ledger refuses every reservation. So once more after it, and only once.
        if (tooEarly && !std::exchange(syncingAgain, true))
            QMetaObject::invokeMethod(q, [this] { syncLedger(); syncingAgain = false; }, Qt::QueuedConnection);
    }
    struct LedgerSync { Private& d; ~LedgerSync() { d.syncLedger(); } };

    explicit Private(DisplayManager* owner) : q(owner) {
        cadence.setInterval(3000);cadence.setSingleShot(true);
        QObject::connect(&cadence,&QTimer::timeout,q,[this]{
            if(!active||!pendingValid)return;
            const auto image=pendingImage;const auto path=pendingPath;const auto generation=pendingGeneration;
            pendingValid=false;pendingImage=PhotoImage();pendingPath.clear();publishingTimed=true;q->updatePhoto(path,image,generation);publishingTimed=false;
        });
    }
    void status(const QString& value){if(routeStatus==value)return;routeStatus=value;emit q->routingStatusChanged();}

    DisplayInfo screenToInfo(const QScreen* screen, int index) const {
        if (!screen) return {};
        DisplayInfo info;
        info.index = index;
        info.id = DisplayManager::computeDisplayId(screen);
        info.name = !screen->name().trimmed().isEmpty() ? screen->name().trimmed() : QStringLiteral("Display %1").arg(index + 1);
        info.manufacturer = screen->manufacturer().trimmed();
        info.model = screen->model().trimmed();
        info.serialNumber = screen->serialNumber().trimmed();
        info.geometry = screen->geometry();
        info.availableGeometry = screen->availableGeometry();
        info.physicalSizeMm = screen->physicalSize().toSize();
        info.devicePixelRatio = screen->devicePixelRatio();
        info.refreshRate = screen->refreshRate() > 0 ? screen->refreshRate() : 60.0;
        info.colorDepth = screen->depth() > 0 ? screen->depth() : 24;
        info.colorSpace = DisplayManager::colorSpaceName(screen);
        info.isPrimary = (screen == QGuiApplication::primaryScreen());
        info.isAvailable = true;
        return info;
    }

    mutable bool displaysDirty{true};
    mutable QList<DisplayInfo> cachedDisplays;
    void notifyDisplays(){displaysDirty=true;emit q->displaysChanged();}
    QList<DisplayInfo> enumerateDisplays() const {
        if(!displaysDirty)return cachedDisplays;
        QList<DisplayInfo> result;
        const auto screens = QGuiApplication::screens();
        result.reserve(screens.size());
        for (int i = 0; i < screens.size(); ++i) {
            result.append(screenToInfo(screens[i], i));
        }
        cachedDisplays=result;displaysDirty=false;return result;
    }

    QScreen* findScreenById(const QString& id) const {
        if (id.isEmpty()) return nullptr;
        for (QScreen* s : QGuiApplication::screens()) {
            if (DisplayManager::computeDisplayId(s) == id) return s;
        }
        return nullptr;
    }

    PhotoImage secondaryImage() const {
        if (!comparisonImage.isNull()) return comparisonImage;
        return !pinnedImage.isNull() ? pinnedImage : previousImage;
    }

    qint64 retainedBytes() const {
        QSet<qint64> keys; qint64 total = 0;
        for (const PhotoImage* im : {&currentImage, &pinnedImage, &comparisonImage, &previousImage, &pendingImage, &referenceImage}) {
            if (im->isNull() || keys.contains(im->cacheKey())) continue;
            keys.insert(im->cacheKey()); total += im->sizeInBytes();
        }
        return total;
    }

    // Budget order when a new frame needs room (review round 2, lead decision):
    //   1. speculative caches: the previous frame, and a comparison frame the output is not showing;
    //   2. the F040 reference window's photo, unless it is the frame being admitted or shares pixels with a frame that
    //      stays (it closes with a notice saying how to reopen it), or is the first step of the frame being admitted;
    //   3. refuse the new frame: a waiting (held/timed) output frame or a comparison being admitted, with the existing
    //      status. A comparison the output shows is dropped only after that, as before. Output pins are admitted by
    //      admitPin(), which refuses a pin that does not fit and never runs this pass.
    // The current frame is never dropped, and a photo pinned on the output is never dropped for a newer main frame:
    // the output keeps the pin, does not retain the newer frame, says so, and fetches it again when the pin is released.
    // `arriving` is the photo that updatePhoto() just took. A pin, a reference or a comparison that holds its first step
    // follows it to full detail as soon as the budget has room for that; the holder then shares its pixels. Until then it
    // keeps the first step: no photo goes to make room for its own full detail.
    void enforceBudget(const PhotoImage arriving = {}) {
        if (arriving.isScaled()) sharePixels(arriving);
        const auto firstStep = [&](const PhotoImage& im) { return arriving.hasMoreDetailThan(im); };
        const auto fits = [&] {
            if (!arriving.isNull() && essentialBytesWith(arriving, arriving.sizeInBytes()) <= s_imageBudgetBytes) giveDetail(arriving);
            return retainedBytes() <= s_imageBudgetBytes;
        };
        if (fits()) return;
        const auto done = [this] { applyImagesToWindow(); };
        previousImage = PhotoImage(); previousPath.clear();
        if (mode != PresentationMode::Comparison) { comparisonImage = PhotoImage(); comparisonPath.clear(); comparisonGeneration = 0; }
        if (fits()) return done();
        const auto kept = [&](const PhotoImage& im) {
            return !im.isNull() && (firstStep(im) || im.cacheKey() == currentImage.cacheKey() || im.cacheKey() == pinnedImage.cacheKey()
                || (pendingValid && im.cacheKey() == pendingImage.cacheKey()));
        };
        const auto shedReference = [&] {
            if (referenceImage.isNull() || kept(referenceImage)) return;
            const auto shed=referencePath;
            referenceImage = PhotoImage(); referencePath.clear();
            emit q->referenceShed(shed);
            emit q->referenceChanged();
        };
        shedReference();
        if (fits()) return done();
        if(pendingValid){pendingValid=false;pendingImage=PhotoImage();pendingPath.clear();status("Output holds its last photo: the latest photo doesn't fit in image memory.");}
        if (fits()) return done();
        shedReference();   // it may have shared the pixels of the frame that just went
        if (fits()) return done();
        if (!firstStep(comparisonImage)) { comparisonImage = PhotoImage(); comparisonPath.clear(); comparisonGeneration = 0; }
        if (fits()) return done();
        const bool holdingPin = mode == PresentationMode::Pinned;   // a pin being admitted never reaches this pass
        if (!pinnedImage.isNull() && !holdingPin && !firstStep(pinnedImage)) {
            pinnedImage = PhotoImage(); pinnedPath.clear(); pinnedGeneration = 0;
            emit q->pinnedPathChanged(pinnedPath);
            if (mode == PresentationMode::Pinned) q->setMode(PresentationMode::Mirror);
            if (fits()) return done();
            shedReference();   // the same
            if (fits()) return done();
        }
        if (holdingPin && !pinnedImage.isNull() && !currentImage.isNull() && currentImage.cacheKey() != pinnedImage.cacheKey()) {
            currentImage = PhotoImage(); currentWithheld = true;
            status("Output keeps its pinned photo: the newer photo doesn't fit in image memory.");
            if (!fits()) shedReference();   // the same
        }
        done();
    }
    // Output pin admission (review round 3, transactional). The new pin is decided before the old one is touched.
    // Kept after the swap: the current frame (the adopted withheld frame when `adoptAsCurrent`), the new pin and a
    // waiting output frame; shared pixels count once and the old pin does not count, because it is being replaced. If
    // that does not fit, nothing changes: the old pin, the output mode and the reference stay and the status says so.
    // Otherwise the pin is swapped in one step (no unpin, no pass through mirror), and room is made in the documented
    // order: speculative caches (in pinned mode the comparison frame is not shown), then the reference with its notice.
    bool admitPin(const QString& path, const PhotoImage& image, quint64 generation, bool adoptAsCurrent) {
        const PhotoImage& nextCurrent = adoptAsCurrent ? image : currentImage;
        QSet<qint64> keys; qint64 essential = 0;
        for (const PhotoImage* im : {&nextCurrent, &image, pendingValid ? &pendingImage : static_cast<const PhotoImage*>(nullptr)}) {
            if (!im || im->isNull() || keys.contains(im->cacheKey())) continue;
            keys.insert(im->cacheKey()); essential += im->sizeInBytes();
        }
        if (essential > s_imageBudgetBytes) {
            status(pinnedImage.isNull()
                ? QStringLiteral("Not enough image memory to pin this photo on the output.")
                : QStringLiteral("Not enough image memory to pin this photo on the output. The output keeps its pinned photo."));
            return false;
        }
        pinnedPath = path; pinnedImage = image; pinnedGeneration = generation;
        if (adoptAsCurrent) {
            currentPath = path; currentImage = image; currentWithheld = false;
            currentGeneration = (std::max)(currentGeneration, generation); displayedGeneration = generation;
            comparisonGenerationHighWater = (std::max)(comparisonGenerationHighWater, generation);
        }
        const auto fits = [&] { sharePixels(image); return retainedBytes() <= s_imageBudgetBytes; };
        if (!fits()) { previousImage = PhotoImage(); previousPath.clear(); }
        if (!fits()) { comparisonImage = PhotoImage(); comparisonPath.clear(); comparisonGeneration = 0; }
        if (!fits() && !referenceImage.isNull()) {
            const auto shed = referencePath;
            referenceImage = PhotoImage(); referencePath.clear();
            emit q->referenceShed(shed);
            emit q->referenceChanged();
        }
        if (!fits() && !pendingImage.isNull() && !pendingValid) { pendingImage = PhotoImage(); pendingPath.clear(); }
        Q_ASSERT(fits());
        return true;
    }
    // The pin was released: fetch the withheld main frame again (queued, so it never re-enters a budget pass).
    void restoreWithheldCurrent() {
        if (!currentWithheld || mode == PresentationMode::Pinned) return;
        currentWithheld = false;
        QMetaObject::invokeMethod(q, [owner = q] { emit owner->currentImageRequested(); }, Qt::QueuedConnection);
    }

    // Whole pixels of `photo` that are here, its own or those of a holder that stays, serve every holder of it.
    void sharePixels(const PhotoImage photo) {
        for (const PhotoImage held : {photo, currentImage, pinnedImage, referenceImage, pendingValid ? pendingImage : PhotoImage()})
            if (!held.isNull() && !held.isScaled() && (held.cacheKey() == photo.cacheKey() || held.hasMoreDetailThan(photo))
                && essentialBytesWith(held, held.sizeInBytes()) <= s_imageBudgetBytes) giveDetail(held);
    }
    bool giveDetail(PhotoImage photo) {
        // The holder stays the photo it was, so every canvas keeps its view.
        const auto follow = [&photo](PhotoImage& holder) {
            if (!photo.hasMoreDetailThan(holder)) return false;
            holder.pixels = photo.pixels; holder.tier = photo.tier; holder.moreDetail = photo.moreDetail;
            return true;
        };
        const bool reference = follow(referenceImage);
        bool output = false;
        for (auto* holder : {&comparisonImage, &pinnedImage, &previousImage, &pendingImage}) output = follow(*holder) || output;
        if (follow(currentImage)) { output = true; tierFloor = (std::max)(tierFloor, tierRank(photo.tier)); }
        if (output) applyImagesToWindow();
        if (reference) emit q->referenceChanged();
        return reference || output;
    }
    bool comparing() const { return mode == PresentationMode::Comparison; }
    bool previousShown() const { return comparing() && comparisonImage.isNull() && pinnedImage.isNull(); }
    // The bytes that must stay if every holder that `photo` would refine had its pixels, `bytes` large.
    qint64 essentialBytesWith(const PhotoImage& photo, qint64 bytes) const {
        QSet<qint64> keys;
        qint64 total = bytes;
        keys.insert(photo.cacheKey());
        for (const PhotoImage* im : {&currentImage, &pinnedImage, &referenceImage, pendingValid ? &pendingImage : nullptr,
                                     comparing() ? &comparisonImage : nullptr, previousShown() ? &previousImage : nullptr}) {
            if (!im || im->isNull() || keys.contains(im->cacheKey()) || photo.hasMoreDetailThan(*im)) continue;
            keys.insert(im->cacheKey()); total += im->sizeInBytes();
        }
        return total;
    }

    void applyImagesToWindow() {
        if (!presentationWindow) return;

        const bool isComp = (mode == PresentationMode::Comparison);
        presentationWindow->setComparisonMode(isComp);

        if (mode == PresentationMode::Pinned) {
            presentationWindow->setPrimaryPhoto(pinnedImage);
            presentationWindow->setSecondaryPhoto(PhotoImage());
        } else if (mode == PresentationMode::Comparison) {
            presentationWindow->setPrimaryPhoto(currentImage);
            presentationWindow->setSecondaryPhoto(secondaryImage());
        } else {
            // Mirror
            presentationWindow->setPrimaryPhoto(currentImage);
            presentationWindow->setSecondaryPhoto(PhotoImage());
        }
    }
};

DisplayManager::DisplayManager(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) {
    auto observe=[this](QScreen* screen) {
        connect(screen,&QScreen::geometryChanged,this,[this]{d->notifyDisplays();});
        connect(screen,&QScreen::availableGeometryChanged,this,[this]{d->notifyDisplays();});
        connect(screen,&QScreen::logicalDotsPerInchChanged,this,[this]{d->notifyDisplays();});
        connect(screen,&QScreen::refreshRateChanged,this,[this]{d->notifyDisplays();});
    };
    for(auto* screen:QGuiApplication::screens())observe(screen);
    // Listen to screen topology changes
    if (qApp) {
        render::MonitorColours::all().listen(this,[this]{emit outputColorStatusChanged();});
        connect(qApp, &QGuiApplication::screenAdded, this, [this,observe](QScreen* screen) {
            observe(screen); d->notifyDisplays();
        });
        connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen* screen) {
            if (d->presentationScreen == screen) {
                closePresentation();
            }
            d->notifyDisplays();
        });
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen*) {
            d->notifyDisplays();
        });
    }
}

DisplayManager::~DisplayManager() {
    closePresentation();
    for (auto& slot : d->ledgerSlots) slot.held.release();
    d->colorHeld.release();
    if (d->ledgerOwner) resource::ResourceLedger::instance().unregisterOwner(d->ledgerOwner);
}

QList<DisplayInfo> DisplayManager::displays() const {
    return d->enumerateDisplays();
}

QVariantList DisplayManager::displaysVariant() const {
    const auto list = d->enumerateDisplays();
    const auto screens = QGuiApplication::screens();
    QVariantList varList;
    varList.reserve(list.size());
    for (const auto& item : list) {
        auto row=item.toVariantMap();
        row["identityConfidence"]=monitor_topology::strongIdentity(item,list)?"strong":"weak";
        row["canPosition"]=detail::canPositionWindows();
        row["colorStatus"]=render::MonitorColours::all().look(screens.value(item.index)).sentence(); // D4. outputColorStatusChanged when it changes
        varList.append(row);
    }
    return varList;
}

int DisplayManager::displayCount() const {
    return QGuiApplication::screens().size();
}

DisplayInfo DisplayManager::displayForId(const QString& id) const {
    for (const auto& info : d->enumerateDisplays()) {
        if (info.id == id) return info;
    }
    return {};
}

DisplayInfo DisplayManager::preferredPresentationDisplay() const {
    const auto screens = QGuiApplication::screens();
    if (screens.isEmpty()) return {};

    // If multiple monitors, pick first non-primary screen
    if (screens.size() > 1) {
        const QScreen* primary = QGuiApplication::primaryScreen();
        for (int i = 0; i < screens.size(); ++i) {
            if (screens[i] != primary) {
                return d->screenToInfo(screens[i], i);
            }
        }
    }

    // Single screen fallback
    return d->screenToInfo(screens.first(), 0);
}

QStringList DisplayManager::assignDisplayIds(const QList<DisplayIdentitySource>& sources) {
    QStringList ids;
    QHash<QString, int> seen;
    for (const auto& s : sources) {
        const QString mfg = s.manufacturer.trimmed(), model = s.model.trimmed();
        const QString serial = s.serial.trimmed(), code = s.platformCode.trimmed();
        QString key;
        if (!serial.isEmpty() && (!mfg.isEmpty() || !model.isEmpty() || !code.isEmpty())) {
            key = QStringLiteral("serial:%1|%2|%3|%4").arg(mfg, model, code, serial);
        } else if (!mfg.isEmpty() || !model.isEmpty() || !code.isEmpty()) {
            key = QStringLiteral("model:%1|%2|%3|%4x%5").arg(mfg, model, code)
                      .arg(s.physicalSizeMm.width()).arg(s.physicalSizeMm.height());
        } else {
            // Last resort: no hardware naming at all. The Windows \\.\DISPLAYn name is NOT used
            // because it changes with topology; the ordinal separates identical panels.
            key = QStringLiteral("geom:%1x%2|%3x%4").arg(s.pixelSize.width()).arg(s.pixelSize.height())
                      .arg(s.physicalSizeMm.width()).arg(s.physicalSizeMm.height());
        }
        const int ordinal = seen[key]++;
        const QString identity = QStringLiteral("%1#%2").arg(key).arg(ordinal);
        ids.append(QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(16)));
    }
    return ids;
}

static DisplayIdentitySource identitySourceFor(const QScreen* s) {
    DisplayIdentitySource src;
    src.manufacturer = s->manufacturer();
    src.model = s->model();
    src.serial = s->serialNumber();
    src.platformCode = platformMonitorCode(s);
    src.physicalSizeMm = s->physicalSize().toSize();
    src.pixelSize = s->geometry().size();
    return src;
}

QString DisplayManager::computeDisplayId(const QScreen* screen) {
    if (!screen) return QStringLiteral("none");
    const auto screens = QGuiApplication::screens();
    QList<DisplayIdentitySource> sources;
    int self = -1;
    for (int i = 0; i < screens.size(); ++i) {
        if (screens[i] == screen) self = i;
        sources.append(identitySourceFor(screens[i]));
    }
    if (self < 0) { sources.append(identitySourceFor(screen)); self = sources.size() - 1; }
    return assignDisplayIds(sources).value(self);
}

QString DisplayManager::colorSpaceName(const QScreen* screen) {
    // Qt 6.8 public QScreen exposes no display color space. Report honestly instead of "sRGB". What the photos do with the
    // monitor's profile is another question: src/render/monitor_colour.hpp.
    Q_UNUSED(screen);
    return QStringLiteral("Unknown");
}
bool DisplayManager::isPresentationActive() const {
    return d->active;
}

PresentationMode DisplayManager::presentationMode() const {
    return d->mode;
}

QString DisplayManager::presentationModeString() const {
    switch (d->mode) {
    case PresentationMode::Pinned: return QStringLiteral("pinned");
    case PresentationMode::Comparison: return QStringLiteral("comparison");
    case PresentationMode::Mirror:
    default:
        return QStringLiteral("mirror");
    }
}

QString DisplayManager::activeDisplayId() const {
    return d->activeId;
}

QString DisplayManager::activeDisplayName() const {
    return d->activeName;
}

QString DisplayManager::currentPath() const {
    return d->currentPath;
}

QString DisplayManager::pinnedPath() const {
    return d->pinnedPath;
}

bool DisplayManager::isPinned() const {
    return d->mode == PresentationMode::Pinned;
}

quint64 DisplayManager::currentGeneration() const {
    return d->currentGeneration;
}
quint64 DisplayManager::outputGeneration() const{return d->mode==PresentationMode::Pinned?d->pinnedGeneration:d->displayedGeneration;}
QString DisplayManager::routingStatus() const{return d->routeStatus;}

bool DisplayManager::openPresentation(const QString& displayId, PresentationMode mode) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if(!d->active){d->folderHeld=false;emit currentImageRequested();d->followFolder=d->currentPath.isEmpty()?QString{}:QFileInfo(d->currentPath).absolutePath();}
    if (d->presentationWindow && !d->activeId.isEmpty()) {
        if (d->viewports.size()>=64 && !d->viewports.contains(d->activeId)) d->viewports.erase(d->viewports.begin());
        d->viewports[d->activeId]=d->presentationWindow->viewportState();
    }
    QScreen* targetScreen = displayId.isEmpty()?d->findScreenById(d->preferredId):nullptr;
    if (!displayId.isEmpty()) {
        targetScreen = d->findScreenById(displayId);
    }
    if (!targetScreen) {
        const auto preferred = preferredPresentationDisplay();
        if (!preferred.id.isEmpty()) {
            targetScreen = d->findScreenById(preferred.id);
        }
    }
    if (!targetScreen && !QGuiApplication::screens().isEmpty()) {
        targetScreen = QGuiApplication::screens().first();
    }
    if (!targetScreen) return false;

    d->presentationScreen = targetScreen;
    d->activeId = computeDisplayId(targetScreen);
    d->activeName = targetScreen->name();
    d->mode = mode;

    if (!d->presentationWindow) {
        if (s_presentationWindowFactory) {
            d->presentationWindow = s_presentationWindowFactory(this);
        }
    }

    if (d->presentationWindow) {
        // The live window may still describe the previous display, or have no image yet.
        d->presentationWindow->setFitMode(d->fitModes.value(d->activeId,QStringLiteral("shrink")));
        d->presentationWindow->setScreen(targetScreen);
        d->presentationWindow->setGeometry(targetScreen->geometry());
        d->applyImagesToWindow();
        const auto defaultFit=d->fitModes.value(d->activeId,QStringLiteral("shrink"));
        const QVariantMap defaults{{"primary",QVariantMap{{"fit",defaultFit}}},{"secondary",QVariantMap{{"fit",defaultFit}}},{"linked",true},{"activeSecondary",false}};
        d->presentationWindow->restoreViewport(d->viewports.value(d->activeId,defaults));
        d->presentationWindow->show();
    }

    d->active = true;
    d->status(mode==PresentationMode::Pinned?QStringLiteral("Reference pinned"):QStringLiteral("Following controller"));
    emit activeDisplayIdChanged(d->activeId);
    emit presentationModeChanged(d->mode);
    emit presentationActiveChanged(true);
    emit outputColorStatusChanged();
    return true;
}

void DisplayManager::closePresentation() {
    Private::LedgerSync ledgerSync{*d};   // E1
    d->cadence.stop();
    if(d->pendingValid){d->currentImage=d->pendingImage;d->currentPath=d->pendingPath;d->displayedGeneration=d->pendingGeneration;}
    d->pendingValid=false;d->pendingImage=PhotoImage();d->pendingPath.clear();d->folderHeld=false;d->followFolder.clear();
    if (!d->active && !d->presentationWindow) return;
    if (d->presentationWindow && !d->activeId.isEmpty()) {
        if (d->viewports.size()>=64 && !d->viewports.contains(d->activeId)) d->viewports.erase(d->viewports.begin());
        d->viewports[d->activeId]=d->presentationWindow->viewportState();
    }

    d->active = false;
    d->activeId.clear();
    d->activeName.clear();
    d->presentationScreen = nullptr;
    // Closing releases the window (and its canvases/textures) and the non-essential pixel copies.
    d->previousImage = PhotoImage(); d->previousPath.clear();
    d->comparisonImage = PhotoImage(); d->comparisonPath.clear(); d->comparisonGeneration = 0;

    if (d->presentationWindow) {
        d->presentationWindow->setPrimaryPhoto(PhotoImage());
        d->presentationWindow->setSecondaryPhoto(PhotoImage());
        d->presentationWindow->hide();
        d->presentationWindow->deleteLater();
        d->presentationWindow.reset();
    }

    emit activeDisplayIdChanged(d->activeId);
    emit presentationActiveChanged(false);
    emit presentationClosed();
    emit outputColorStatusChanged();
    d->currentWithheld=false;d->status("Output disabled");emit currentImageRequested();
}

void DisplayManager::togglePresentation() {
    if (isPresentationActive()) {
        closePresentation();
    } else {
        openPresentation();
    }
}

void DisplayManager::setPresentationMode(const QString& mode) {
    if (mode == QStringLiteral("pinned")) {
        setMode(PresentationMode::Pinned);
    } else if (mode == QStringLiteral("comparison")) {
        setMode(PresentationMode::Comparison);
    } else {
        setMode(PresentationMode::Mirror);
    }
}

void DisplayManager::setMode(PresentationMode mode) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (d->mode == mode) return;
    d->mode = mode;
    d->folderHeld=false;d->followFolder=d->currentPath.isEmpty()?QString{}:QFileInfo(d->currentPath).absolutePath();
    d->applyImagesToWindow();
    emit presentationModeChanged(d->mode);
    d->restoreWithheldCurrent();
}

void DisplayManager::updateImage(const QString& path, const QImage& image, quint64 generation, DecodeTier tier, QSize sourceSize) {
    updatePhoto(path, PhotoImage(image, sourceSize, 0, 0, tier), generation);
}

void DisplayManager::updatePhoto(const QString& path, const PhotoImage& photo, quint64 generation) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (d->capturingWithheld) {   // pinCurrentImage() asked for the withheld frame; it is admitted there, not routed
        if (generation >= d->currentGeneration) { d->capturedPath = path; d->capturedImage = photo; d->capturedGeneration = generation; }
        return;
    }
    if (generation < d->currentGeneration) return;
    if (generation == d->currentGeneration && !photo.isNull() && tierRank(photo.tier) < d->tierFloor) return;   // a late lower tier
    d->tierFloor = photo.isNull() ? 0 : tierRank(photo.tier);

    if(d->active&&d->mode!=PresentationMode::Pinned&&!d->publishingTimed) {
        const auto folder=QFileInfo(path).absolutePath();
        if(d->followFolder.isEmpty())d->followFolder=folder;
        if(folder!=d->followFolder) {
            const auto action=d->routingPolicy.value("folderChange","follow").toString();
            if(action=="disable"){closePresentation();}
            else if(action=="hold")d->folderHeld=true;
            else d->followFolder=folder;
        }
        if(d->active&&(!d->routingPolicy.value("followSelection",true).toBool()||d->folderHeld)) {
            d->currentGeneration=generation;d->pendingGeneration=generation;d->pendingImage=photo;d->pendingPath=path;d->pendingValid=true;
            d->status(d->folderHeld?QStringLiteral("Output held after folder change; choose Follow to resume."):QStringLiteral("Output held; enable Follow controller selection to resume."));d->enforceBudget(photo);return;
        }
        if(d->active&&d->routingPolicy.value("slideshowTiming")=="independent") {
            d->currentGeneration=generation;d->pendingGeneration=generation;d->pendingPath=path;d->pendingImage=photo;d->pendingValid=true;
            d->status("Latest image pending independent presentation timing; viewport linking waits for matching images.");d->enforceBudget(photo);if(d->pendingValid&&!d->cadence.isActive())d->cadence.start();return;
        }
    }

    if (!d->active) { d->previousImage=PhotoImage(); d->previousPath.clear(); }
    else if (path != d->currentPath && !d->currentImage.isNull()) {
        d->previousPath = d->currentPath;
        d->previousImage = d->currentImage;
    }
    d->currentPath = path;
    d->currentImage = photo;
    d->currentWithheld = false;
    d->currentGeneration = generation;
    d->displayedGeneration=generation;
    d->comparisonGenerationHighWater = (std::max)(d->comparisonGenerationHighWater, generation);
    d->enforceBudget(photo);

    if (d->mode == PresentationMode::Mirror || d->mode == PresentationMode::Comparison) {
        d->applyImagesToWindow();
    }
    emit imageRouted(path, generation);
    if (!d->currentWithheld) d->status(!d->active?QStringLiteral("Output disabled"):d->mode==PresentationMode::Pinned?QStringLiteral("Reference pinned"):d->routingPolicy.value("slideshowTiming")=="independent"?QStringLiteral("Timed output: latest image presented"):QStringLiteral("Following controller"));
}

void DisplayManager::setRoutingPolicy(const QVariantMap& policy) {
    Private::LedgerSync ledgerSync{*d};   // E1
    d->preferredId=policy.value("displayId").toString();
    const QVariantMap next{{"followSelection",policy.value("followSelection",true)},
        {"folderChange",policy.value("folderChange","follow")},{"slideshowTiming",policy.value("slideshowTiming","shared")}};
    if(next==d->routingPolicy)return;
    const auto baseline=d->pendingValid?d->pendingPath:d->currentPath;
    d->routingPolicy=next;d->folderHeld=false;d->followFolder=baseline.isEmpty()?QString{}:QFileInfo(baseline).absolutePath();
    d->cadence.stop();
    if(d->active&&next.value("followSelection").toBool()) {
        if(d->pendingValid) {
            if(next.value("slideshowTiming")=="independent")d->cadence.start();
            else {const auto image=d->pendingImage;const auto path=d->pendingPath;const auto generation=d->pendingGeneration;d->pendingValid=false;d->pendingImage=PhotoImage();d->pendingPath.clear();d->publishingTimed=true;updatePhoto(path,image,generation);d->publishingTimed=false;}
        }else emit currentImageRequested();
    }
}

void DisplayManager::synchronizePresentationScreen(QScreen* screen) {
    if(!d->active||!screen||!QGuiApplication::screens().contains(screen))return;
    const auto id=computeDisplayId(screen);if(id==d->activeId)return;
    if(d->presentationWindow&&!d->activeId.isEmpty()) {
        if(d->viewports.size()>=64&&!d->viewports.contains(d->activeId))d->viewports.erase(d->viewports.begin());
        d->viewports[d->activeId]=d->presentationWindow->viewportState();
    }
    d->presentationScreen=screen;d->activeId=id;d->activeName=screen->name();
    emit activeDisplayIdChanged(id);emit outputColorStatusChanged();
}

void DisplayManager::pinCurrentImage() {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (!d->currentWithheld) { pinPhoto(d->currentPath, d->currentImage, d->displayedGeneration); return; }
    // The pinned output held back the newer main frame. Ask the controller for it without routing it anywhere, then
    // admit it as the new pin in one step (round 3: never drop the old pin first).
    d->capturedImage = PhotoImage(); d->capturedPath.clear(); d->capturedGeneration = 0;
    d->capturingWithheld = true;
    emit currentImageRequested();
    d->capturingWithheld = false;
    const PhotoImage image = std::exchange(d->capturedImage, PhotoImage());
    if (image.isNull()) {   // the controller is still decoding the next photo: nothing to pin yet
        d->status(QStringLiteral("The output keeps its pinned photo until the next photo finishes loading. Pin again when it shows."));
        return;
    }
    if (d->capturedGeneration < d->pinnedGeneration) {   // older than the pin already holding the output: nothing changes
        d->status(QStringLiteral("The photo changed while it was being pinned. The output keeps its pinned photo. Pin again to use the current photo."));
        return;
    }
    if (!d->admitPin(d->capturedPath, image, d->capturedGeneration, true)) return;
    d->applyImagesToWindow();
    setMode(PresentationMode::Pinned);
    d->status(QStringLiteral("Reference pinned"));
    emit pinnedPathChanged(d->pinnedPath);
}

void DisplayManager::pinImage(const QString& path, const QImage& image, quint64 generation) { pinPhoto(path, image, generation); }
void DisplayManager::pinPhoto(const QString& path, const PhotoImage& image, quint64 generation) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (generation < d->pinnedGeneration) return;   // stale pin request
    if (!d->admitPin(path, image, generation, false)) return;   // refused: old pin, mode and reference unchanged
    if (d->mode == PresentationMode::Pinned) d->applyImagesToWindow();
    setMode(PresentationMode::Pinned);
    emit pinnedPathChanged(path);
}
void DisplayManager::unpin() {
    Private::LedgerSync ledgerSync{*d};   // E1
    d->pinnedPath.clear();
    d->pinnedImage = PhotoImage();
    d->pinnedGeneration = 0;
    setMode(PresentationMode::Mirror);
    emit pinnedPathChanged(d->pinnedPath);
}

void DisplayManager::setComparisonImage(const QString& path, const QImage& image, quint64 generation) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (generation < d->comparisonGenerationHighWater) return;   // stale comparison request
    d->comparisonGenerationHighWater = (std::max)(d->comparisonGenerationHighWater, generation);
    d->comparisonPath = path;
    d->comparisonImage = image;
    d->comparisonGeneration = generation;
    d->enforceBudget();
    d->applyImagesToWindow();
    setMode(PresentationMode::Comparison);
}

void DisplayManager::compareWithPinnedOrPrevious() {
    Private::LedgerSync ledgerSync{*d};   // E1
    d->comparisonImage = PhotoImage(); d->comparisonPath.clear(); d->comparisonGeneration = 0;
    d->comparisonGenerationHighWater = (std::max)(d->comparisonGenerationHighWater, d->currentGeneration);
    setMode(PresentationMode::Comparison);
    d->applyImagesToWindow();
}

bool DisplayManager::setReferenceImage(const QString& path, const PhotoImage& image, quint64 generation) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (image.isNull() || generation < d->referenceGenerationHighWater) return false;   // nothing to pin, or stale
    if (image.cacheKey() == d->referenceImage.cacheKey() && path == d->referencePath) {
        d->referenceGenerationHighWater = generation;
        return true;
    }
    // Admission never changes what the output holds or shows, or its status. Everything it holds or may show next is
    // kept: the current and pinned frames, a held (pending) latest frame, the comparison frame while comparing, and the
    // previous frame while it is the visible comparison side. Only history the output is not showing may make room;
    // otherwise the reference is refused and nothing changes. The old reference is being replaced, so it does not count.
    const bool comparing = d->mode == PresentationMode::Comparison;
    const bool previousShown = comparing && d->comparisonImage.isNull() && d->pinnedImage.isNull();
    QSet<qint64> keys; qint64 essential = 0;
    const auto keep = [&](const PhotoImage& im) {
        if (im.isNull() || keys.contains(im.cacheKey())) return;
        keys.insert(im.cacheKey()); essential += im.sizeInBytes();
    };
    keep(d->currentImage); keep(d->pinnedImage); keep(image);
    if (d->pendingValid) keep(d->pendingImage);
    if (comparing) keep(d->comparisonImage);
    if (previousShown) keep(d->previousImage);
    if (essential > s_imageBudgetBytes) return false;
    d->referenceGenerationHighWater = generation;
    d->referencePath = path;
    d->referenceImage = image;
    d->sharePixels(image);
    if (d->retainedBytes() > s_imageBudgetBytes && !previousShown) { d->previousImage = PhotoImage(); d->previousPath.clear(); }
    if (d->retainedBytes() > s_imageBudgetBytes && !comparing) {
        d->comparisonImage = PhotoImage(); d->comparisonPath.clear(); d->comparisonGeneration = 0;
    }
    if (d->retainedBytes() > s_imageBudgetBytes && !d->pendingValid) { d->pendingImage = PhotoImage(); d->pendingPath.clear(); }
    Q_ASSERT(d->retainedBytes() <= s_imageBudgetBytes);
    emit referenceChanged();
    return true;
}

void DisplayManager::clearReferenceImage() {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (d->referenceImage.isNull() && d->referencePath.isEmpty()) return;
    d->referenceImage = PhotoImage(); d->referencePath.clear();
    emit referenceChanged();
}

QImage DisplayManager::referenceImage() const { return d->referenceImage.pixels; }
PhotoImage DisplayManager::referencePhoto() const { return d->referenceImage; }
QString DisplayManager::referencePath() const { return d->referencePath; }

QList<DisplayManager::HeldPhoto> DisplayManager::scaledHeld() const {
    QList<HeldPhoto> held;
    const auto add = [&](const QString& path, const PhotoImage& photo) {
        if (path.isEmpty() || photo.identity == 0 || !photo.isScaled()) return;
        for (const auto& other : held) if (other.photo.cacheKey() == photo.cacheKey()) return;
        const qint64 bytes = qint64(photo.size().width()) * photo.size().height() * 4;
        held.append({path, photo, d->essentialBytesWith(photo, bytes) <= s_imageBudgetBytes});
    };
    add(d->referencePath, d->referenceImage);
    add(d->pinnedPath, d->pinnedImage);
    if (d->active) add(d->currentPath, d->currentImage);
    if (d->comparing()) add(d->comparisonPath, d->comparisonImage);
    if (d->previousShown()) add(d->previousPath, d->previousImage);
    return held;
}

bool DisplayManager::refineHeld(const PhotoImage& photo) {
    Private::LedgerSync ledgerSync{*d};   // E1
    if (photo.isNull() || d->essentialBytesWith(photo, photo.sizeInBytes()) > s_imageBudgetBytes) return false;
    if (!d->giveDetail(photo)) return false;
    // Only what the output is not showing makes room.
    if (d->retainedBytes() > s_imageBudgetBytes && !d->previousShown()) { d->previousImage = PhotoImage(); d->previousPath.clear(); }
    if (d->retainedBytes() > s_imageBudgetBytes && !d->comparing()) {
        d->comparisonImage = PhotoImage(); d->comparisonPath.clear(); d->comparisonGeneration = 0;
    }
    if (d->retainedBytes() > s_imageBudgetBytes && !d->pendingValid) { d->pendingImage = PhotoImage(); d->pendingPath.clear(); }
    return true;
}

static bool isValidFitMode(const QString& mode) {
    return (mode == QLatin1String("shrink") || mode == QLatin1String("fit") ||
            mode == QLatin1String("fill") || mode == QLatin1String("width") ||
            mode == QLatin1String("height") || mode==QLatin1String("actual"));
}

void DisplayManager::setOutputFitMode(const QString& mode) {
    if (!isValidFitMode(mode)) return;
    if (!d->active || d->activeId.isEmpty()) return;
    if (d->fitModes.size()>=64 && !d->fitModes.contains(d->activeId)) d->fitModes.erase(d->fitModes.begin());
    d->fitModes[d->activeId] = mode;
    if (d->presentationWindow) d->presentationWindow->setFitMode(mode);
}
void DisplayManager::outputViewportCommand(const QString& command) {
    if (!d->active || !d->presentationWindow) return;
    d->presentationWindow->viewportCommand(command);
}
QVariantMap DisplayManager::outputViewportState(const QString& displayId) const {
    if (d->presentationWindow && (displayId.isEmpty() || displayId==d->activeId)) return d->presentationWindow->viewportState();
    return d->viewports.value(displayId);
}
void DisplayManager::setOutputBindingProvider(std::function<QString(const QString&)> provider) {
    d->outputBindingProvider=std::move(provider);
}
QString DisplayManager::outputBinding(const QString& command) const {
    return d->outputBindingProvider ? d->outputBindingProvider(command) : QString();
}

QString DisplayManager::outputFitMode(const QString& displayId) const {
    if (d->presentationWindow && (displayId.isEmpty() || displayId==d->activeId)) {
        const auto fit=d->presentationWindow->viewportState().value("primary").toMap().value("fit").toString();
        return fit.isEmpty()?QStringLiteral("custom"):fit;
    }
    return d->fitModes.value(displayId.isEmpty() ? d->activeId : displayId, QStringLiteral("shrink"));
}
QString DisplayManager::outputColorStatus() const {
    return d->presentationWindow?d->presentationWindow->outputColorStatus():QStringLiteral("Presentation closed");
}
qint64 DisplayManager::outputColorResourceBytes() const {
    return d->presentationWindow?d->presentationWindow->colorResourceBytes():0;
}

// M1: a read-only view over the ledger's owner bytes (deduplicated by buffer), equal to the local count.
qint64 DisplayManager::retainedImageBytes() const {
    if (!d->ledgerOwner) return d->retainedBytes();
    d->syncLedger();   // a signal handler runs before the change's LedgerSync, so reconcile first (GUI thread only)
    return resource::ResourceLedger::instance().ownerBytes(d->ledgerOwner, resource::Ledger::CpuPixels) + d->unaccountedBytes;
}

void DisplayManager::releaseCachedImages() {
    Private::LedgerSync ledgerSync{*d};   // E1
    d->pendingImage=PhotoImage();d->pendingPath.clear();d->pendingValid=false;d->cadence.stop();
    d->previousImage = PhotoImage(); d->previousPath.clear();
    d->comparisonImage = PhotoImage(); d->comparisonPath.clear(); d->comparisonGeneration = 0;
    d->applyImagesToWindow();
    if (d->presentationWindow && d->mode != PresentationMode::Comparison) {
        d->presentationWindow->setSecondaryPhoto(PhotoImage());
    }
}

void DisplayManager::setToggleBindingProvider(std::function<QString()> provider) {
    d->toggleBindingProvider = std::move(provider);
}

QString DisplayManager::toggleBinding() const {
    return d->toggleBindingProvider ? d->toggleBindingProvider() : QStringLiteral("F8");
}

QQuickWindow* DisplayManager::presentationWindow() const {
    return d->presentationWindow ? d->presentationWindow->quickWindow() : nullptr;
}

} // namespace glancelot
