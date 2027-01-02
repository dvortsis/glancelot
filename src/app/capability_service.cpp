#include "capability_service.hpp"
#include "compare_controller.hpp"
#include "decode_client.hpp"
#include "file_grid_wiring.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/viewer_controller.hpp"
#include "output_color.hpp"
#include "window_placement.hpp"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QScreen>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>
#include <rhi/qrhi.h>
#include <utility>

namespace glancelot {
namespace {
using Section = CapabilitySection;

// How people call a format.
QString formatName(const QString& format) {
    if (format == QLatin1String("webp")) return QStringLiteral("WebP");
    return format.toUpper();
}

// What the app does with a format beyond showing one picture of it. Facts of this build: the decoder reads the files that way and the
// viewer plays them (docs/SUPPORTED-CAPABILITIES.md, tests/format_fixture_tests.cpp).
struct FormatFeature { const char* format; const char* feature; Support support; const char* label; const char* detail; };
constexpr FormatFeature kFeatures[] = {
    {"gif", "animated", Support::Supported, QT_TRANSLATE_NOOP("Capabilities", "Animated GIF"), ""},
    {"webp", "animated", Support::Supported, QT_TRANSLATE_NOOP("Capabilities", "Animated WebP"), ""},
    {"png", "animated", Support::Unsupported, QT_TRANSLATE_NOOP("Capabilities", "Animated PNG"), QT_TRANSLATE_NOOP("Capabilities", "Only the first picture is shown.")},
    {"tiff", "multiPage", Support::Supported, QT_TRANSLATE_NOOP("Capabilities", "TIFF with several pages"), ""},
    {"png", "highPrecision", Support::Partial, QT_TRANSLATE_NOOP("Capabilities", "PNG with 16 bits per colour"), QT_TRANSLATE_NOOP("Capabilities", "Shown with 8 bits per colour.")},
    {"tiff", "highPrecision", Support::Partial, QT_TRANSLATE_NOOP("Capabilities", "TIFF with 16 bits per colour"), QT_TRANSLATE_NOOP("Capabilities", "Shown with 8 bits per colour.")},
};

// Called while the window is drawn, on the thread that draws it.
RendererFacts rendererOf(QQuickWindow* window) {
    auto* renderer = window->rendererInterface();
    const auto api = renderer->graphicsApi();
    RendererFacts facts;
    switch (api) {
    case QSGRendererInterface::Direct3D11: facts.name = QStringLiteral("Direct3D 11"); break;
    case QSGRendererInterface::Direct3D12: facts.name = QStringLiteral("Direct3D 12"); break;
    case QSGRendererInterface::OpenGL: facts.name = QStringLiteral("OpenGL"); break;
    case QSGRendererInterface::Vulkan: facts.name = QStringLiteral("Vulkan"); break;
    case QSGRendererInterface::Metal: facts.name = QStringLiteral("Metal"); break;
    case QSGRendererInterface::Software: facts.name = QStringLiteral("Software"); facts.software = true; break;
    default: break;
    }
    if (!QSGRendererInterface::isApiRhiBased(api)) return facts;
    if (auto* rhi = static_cast<QRhi*>(renderer->getResource(window, QSGRendererInterface::RhiResource))) {
        const auto driver = rhi->driverInfo();
        const QByteArray device = driver.deviceName.toLower();
        // Windows' own software renderer says what it is. Those of Linux only have their names.
        facts.software = driver.deviceType == QRhiDriverInfo::CpuDevice || device.contains("llvmpipe") || device.contains("softpipe") || device.contains("swrast");
    }
    return facts;
}

// The part of a folder's key that names its drive, as far as the path tells.
QString driveOf(const QString& key) {
#ifdef Q_OS_WIN
    if (key.startsWith(QLatin1String("//"))) return key.section(QLatin1Char('/'), 0, 3) + QLatin1Char('/');
    return key.left(3);
#else
    return key.endsWith(QLatin1Char('/')) ? key : key + QLatin1Char('/');
#endif
}
}

CapabilityService::CapabilityService(ViewerController& viewer, QObject* parent) : CapabilityService(viewer, Options(), parent) {}

CapabilityService::CapabilityService(ViewerController& viewer, Options options, QObject* parent)
    : CapabilityModel(parent), m_viewer(viewer), m_options(std::move(options)) {
    DisplayManager* displays = m_viewer.displayManager();
    publishDecoder(std::nullopt, QCoreApplication::translate("Capabilities", "Checked shortly after the start."));
    publishColour();
    publishDisplay();
    connect(displays, &DisplayManager::outputColorStatusChanged, this, &CapabilityService::publishColour);
    connect(displays, &DisplayManager::displaysChanged, this, [this] {
        publishDisplay();
        if (!m_asked) return;
        m_profileTries = 0;
        askForProfiles();
    });
    m_profileRetry.setSingleShot(true);
    connect(&m_profileRetry, &QTimer::timeout, this, &CapabilityService::askForProfiles);

    m_askTimer.setSingleShot(true);
    connect(&m_askTimer, &QTimer::timeout, this, &CapabilityService::ask);
    m_askTimer.start(m_options.askAfterStartMs);
    connect(&m_viewer, &ViewerController::imageChanged, this, [this, first = true]() mutable {
        publishColour();
        if (!first || m_asked || m_viewer.image().isNull()) return;
        first = false;
        m_askTimer.start(m_options.askAfterPhotoMs);
    });

    if (const auto* compare = qobject_cast<CompareController*>(m_viewer.compare())) // C3
        connect(compare, &CompareController::changed, this, [this, compare, was = false]() mutable {
            const bool now = compare->isOpen();
            if (std::exchange(was, now) != now) publishColour();
        });

    m_sourceDeadline.setSingleShot(true);
    connect(&m_sourceDeadline, &QTimer::timeout, this, [this] {
        m_silent.insert(m_questionScope);
        const bool current = m_questionScope == m_scope;
        endQuestion();
        if (current) publishSource(std::nullopt, QCoreApplication::translate("Capabilities", "The drive didn't answer in time."));
        if (m_folderWaits) lookAtFolder();
    });
    m_sourcePatience.setSingleShot(true);
    connect(&m_sourcePatience, &QTimer::timeout, this, [this] { if (m_folderWaits) lookAtFolder(true); });
    auto& scheduler = IoScheduler::instance();
    connect(&scheduler, &IoScheduler::admissionAvailable, this, [this] { if (m_folderWaits) lookAtFolder(); });
    connect(&scheduler, &IoScheduler::profileChanged, this, [this] { lookAtFolder(); }); // the person said what kind of drive it is
    connect(&m_viewer, &ViewerController::stateChanged, this, &CapabilityService::followFolder);
    followFolder();
}
CapabilityService::~CapabilityService() = default;

void CapabilityService::publish(CapabilitySection section, const QString& scope, QList<CapabilityItem> items) {
    apply({section, scope, ++m_revision, std::move(items)});
}

// ---- Decoder

void CapabilityService::ask() {
    if (m_asked) return;
    if (m_viewer.loading() && m_viewer.image().isNull()) { m_askTimer.start(m_options.askAfterPhotoMs); return; } // the first photo comes first
    m_asked = true;
    m_decoder = std::make_unique<detail::DecoderProbe>(this, [this](const std::optional<detail::DecoderFacts>& facts, detail::DecoderFailure failure) {
        QString reason;
        if (!facts) {
            if (failure == detail::DecoderFailure::NotStarted) reason = QCoreApplication::translate("Capabilities", "The part of Glancelot that reads photos didn't start.");
            else if (failure == detail::DecoderFailure::TimedOut) reason = QCoreApplication::translate("Capabilities", "The part of Glancelot that reads photos didn't answer in time.");
            else reason = QCoreApplication::translate("Capabilities", "The part of Glancelot that reads photos gave no usable answer.");
        }
        publishDecoder(facts, reason);
    });
    m_decoder->start(m_options.decoder.isEmpty() ? detail::DecodeClient::defaultProgram() : m_options.decoder, m_options.decoderDeadlineMs);
    askForProfiles();
}

void CapabilityService::publishDecoder(const std::optional<detail::DecoderFacts>& facts, const QString& reason) {
    QList<CapabilityItem> items;
    if (!facts) {
        items.append(CapabilityItem{QStringLiteral("decoder.formats"), Section::Decoder, Support::Unknown, Evidence::None,
            QCoreApplication::translate("Capabilities", "Photo formats"), reason, {}});
        publish(Section::Decoder, {}, items);
        return;
    }
    const auto add = [&](const QString& id, Support support, Evidence evidence, const QString& label, const QString& detail = {}, const QString& value = {}) {
        items.append(CapabilityItem{QStringLiteral("decoder.") + id, Section::Decoder, support, evidence, label, detail, value});
    };
    for (const QString& format : facts->formats) {
        QString limit; // docs/SUPPORTED-CAPABILITIES.md has the limits
        if (!isSupportedImage(std::filesystem::path("x." + format.toStdString()))) limit = QCoreApplication::translate("Capabilities", "Folders don't list these files.");
        else if (format == QLatin1String("tga")) limit = QCoreApplication::translate("Capabilities", "Only uncompressed colour files of version 2.");
        add(format + QStringLiteral(".still"), limit.isEmpty() ? Support::Supported : Support::Partial, Evidence::RuntimeProbe, formatName(format), limit);
    }
    for (const QString& format : facts->missing)
        add(format + QStringLiteral(".still"), Support::Unsupported, Evidence::RuntimeProbe, formatName(format),
            QCoreApplication::translate("Capabilities", "This installation has no reader for these files."));
    for (const FormatFeature& feature : kFeatures)
        if (facts->formats.contains(QLatin1String(feature.format)))
            add(QString::fromLatin1(feature.format) + QLatin1Char('.') + QLatin1String(feature.feature), feature.support, Evidence::BuildFact,
                QCoreApplication::translate("Capabilities", feature.label), *feature.detail ? QCoreApplication::translate("Capabilities", feature.detail) : QString());
    const bool previews = facts->formats.contains(QLatin1String("jpeg")); // that is what a RAW file's preview is
    add(QStringLiteral("raw"), previews ? Support::Partial : Support::Unsupported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "Camera RAW"),
        previews ? QCoreApplication::translate("Capabilities", "RAW files show their embedded preview.")
                 : QCoreApplication::translate("Capabilities", "This installation has no reader for these files."));
    add(QStringLiteral("qt"), Support::Supported, Evidence::RuntimeProbe, QCoreApplication::translate("Capabilities", "Qt version of the photo reader"), facts->qt, facts->qt);
    publish(Section::Decoder, {}, items);
}

// ---- Colour

void CapabilityService::publishColour() {
    QList<CapabilityItem> items;
    const auto add = [&](const char* id, Support support, Evidence evidence, const QString& label, const QString& detail = {}, const QString& value = {}) {
        items.append(CapabilityItem{QLatin1String(id), Section::Colour, support, evidence, label, detail, value});
    };
    // While photos are compared, "this photo" would be one of several, or none of them.
    if (!m_viewer.image().isNull() && !m_viewer.compare()->property("open").toBool()) {
        // Read only after the controller took the photo over, so it is never that of another one.
        const QVariantMap colour = m_viewer.imageColour();
        const QString label = QCoreApplication::translate("Capabilities", "Colours of this photo");
        if (!colour.contains(QStringLiteral("tagged"))) add("colour.source", Support::Unknown, Evidence::None, label);
        else if (colour.value(QStringLiteral("tagged")).toBool())
            add("colour.source", Support::Supported, Evidence::RuntimeProbe, label, QCoreApplication::translate("Capabilities", "Converted from its colour profile"), QStringLiteral("profile"));
        else if (colour.value(QStringLiteral("description")).toString() == QLatin1String(detail::kAdobeRgbByExif))
            add("colour.source", Support::Supported, Evidence::RuntimeProbe, label, QCoreApplication::translate("Capabilities", "Converted from Adobe RGB, which the photo's details name"), QStringLiteral("Adobe RGB"));
        else if (colour.value(QStringLiteral("description")).toString() == QLatin1String(detail::kPlainInk))
            add("colour.source", Support::Supported, Evidence::Assumed, label, QCoreApplication::translate("Capabilities", "CMYK without a colour profile; colours may differ"), QStringLiteral("CMYK"));
        else add("colour.source", Support::Supported, Evidence::Assumed, label, QCoreApplication::translate("Capabilities", "It has no colour profile, so sRGB is assumed"), QStringLiteral("sRGB"));
        add("colour.sourceBitDepth", Support::Unknown, Evidence::None, QCoreApplication::translate("Capabilities", "Bits per colour in this photo"),
            QCoreApplication::translate("Capabilities", "Glancelot doesn't read this yet."));
    }
    add("colour.working", Support::Supported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "Colours on screen"),
        QCoreApplication::translate("Capabilities", "sRGB, 8 bits per colour"), QStringLiteral("sRGB 8-bit"));
    add("colour.embeddedProfiles", Support::Supported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "Colour profiles in photos"));
    add("colour.output.main", Support::Unsupported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "Colours matched to the monitor"),
        QCoreApplication::translate("Capabilities", "The main window shows sRGB and doesn't use the monitor's colour profile."));
    // The texts of src/render/output_color.hpp and presentation_window.cpp.
    const QString status = m_viewer.displayManager()->outputColorStatus(), profile = QStringLiteral("SDR output profile: ");
    const QString presentation = QCoreApplication::translate("Capabilities", "Colours matched in a presentation");
    if (status.startsWith(profile))
        add("colour.output.presentation", Support::Supported, Evidence::RuntimeProbe, presentation,
            QCoreApplication::translate("Capabilities", "Uses the monitor's profile: %1").arg(status.sliced(profile.size())), QStringLiteral("profile"));
    else if (status.startsWith(QLatin1String("sRGB fallback")))
        add("colour.output.presentation", Support::Unknown, Evidence::RuntimeProbe, presentation, status.contains(QLatin1String("pending"))
            ? QCoreApplication::translate("Capabilities", "The monitor's colour profile is being read.")
            : QCoreApplication::translate("Capabilities", "Shown in sRGB, because the monitor's colour profile couldn't be used."));
    else add("colour.output.presentation", Support::Unknown, Evidence::None, presentation, QCoreApplication::translate("Capabilities", "Known once a presentation is open."));
    add("colour.hdr", Support::Unsupported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "HDR"),
        QCoreApplication::translate("Capabilities", "HDR photos are shown in the normal range."));
    add("colour.physical", Support::Unknown, Evidence::None, QCoreApplication::translate("Capabilities", "How exact the monitor's colours are"),
        QCoreApplication::translate("Capabilities", "Only a measurement at the monitor can tell."));
    publish(Section::Colour, {}, items);
}

// ---- Display

SecondaryWindowFacts CapabilityService::currentWindowFacts() {
    SecondaryWindowFacts facts;
    if (const auto* platform = QGuiApplicationPrivate::platformIntegration()) facts.multipleWindows = platform->hasCapability(QPlatformIntegration::MultipleWindows);
    facts.canPosition = detail::canPositionWindows();
    facts.containerDeployment = qgetenv("GLANCELOT_DEPLOYMENT") == "container";
    return facts;
}

QList<DisplayInfo> CapabilityService::displays() const {
    if (m_options.displays) return m_options.displays();
    QList<DisplayInfo> found = m_viewer.displayManager()->displays();
    const auto screens = QGuiApplication::screens();
    for (DisplayInfo& display : found) { // the list has usual values in place of what the system doesn't say
        const QScreen* screen = screens.value(display.index);
        if (!screen || screen->refreshRate() <= 0) display.refreshRate = 0;
        if (!screen || screen->depth() <= 0) display.colorDepth = 0;
    }
    return found;
}

void CapabilityService::publishDisplay() {
    QList<CapabilityItem> items;
    const auto add = [&](const QString& id, Support support, const QString& label, const QString& detail, const QString& value = {}) {
        items.append(CapabilityItem{QStringLiteral("display.") + id, Section::Display, support, support == Support::Unknown ? Evidence::None : Evidence::RuntimeProbe, label, detail, value});
    };
    const QLocale locale;
    const QString notSaid = QCoreApplication::translate("Capabilities", "The system doesn't say.");

    if (!m_renderer || m_renderer->name.isEmpty()) add(QStringLiteral("renderer"), Support::Unknown, QCoreApplication::translate("Capabilities", "Graphics"), notSaid);
    else if (m_renderer->software)
        add(QStringLiteral("renderer"), Support::Partial, QCoreApplication::translate("Capabilities", "Graphics"),
            QCoreApplication::translate("Capabilities", "Glancelot draws without a graphics card. Large photos can feel slow."), m_renderer->name);
    else add(QStringLiteral("renderer"), Support::Supported, QCoreApplication::translate("Capabilities", "Graphics"), m_renderer->name, m_renderer->name);

    SecondaryWindowFacts facts = m_options.windowFacts ? m_options.windowFacts() : currentWindowFacts();
    const QString reference = QCoreApplication::translate("Capabilities", "Reference window");
    const QString referenceId = QString::fromLatin1(kReferenceWindowCapabilityId).sliced(8); // without "display."
    if (m_referenceFailed) add(referenceId, Support::Unsupported, reference, QCoreApplication::translate("Capabilities", "The reference window couldn't open on this display system."));
    else switch (const Support support = referenceWindowSupport(facts)) {
    case Support::Unsupported: add(referenceId, support, reference, QCoreApplication::translate("Capabilities", "This display system shows one window at a time.")); break;
    case Support::Partial:
        add(referenceId, support, reference, facts.containerDeployment
            ? QCoreApplication::translate("Capabilities", "Opens on the same remote desktop. It can't be moved to another monitor.")
            : QCoreApplication::translate("Capabilities", "Your compositor decides where it opens."));
        break;
    default: add(referenceId, support, reference, {}); break;
    }

    const QList<DisplayInfo> all = displays(), monitors = all.first((std::min)(all.size(), qsizetype(kMaxDisplays)));
    for (qsizetype i = 0; i < monitors.size(); ++i) {
        const DisplayInfo& monitor = monitors[i];
        const QString id = monitor.id + QLatin1Char('.');
        // One monitor needs no name.
        const QString name = monitor.model.isEmpty() ? QCoreApplication::translate("Capabilities", "Monitor %1").arg(i + 1) : monitor.model;
        const auto label = [&](const QString& what) { return monitors.size() == 1 ? what : QCoreApplication::translate("Capabilities", "%1 (%2)").arg(what, name); };
        const QString scale = locale.toString(qRound(monitor.devicePixelRatio * 100));
        add(id + QStringLiteral("dpr"), Support::Supported, label(QCoreApplication::translate("Capabilities", "Scale")),
            QCoreApplication::translate("Capabilities", "%1 percent").arg(scale), QString::number(monitor.devicePixelRatio));
        const QString rate = label(QCoreApplication::translate("Capabilities", "Refresh rate"));
        if (monitor.refreshRate > 0)
            add(id + QStringLiteral("refresh"), Support::Supported, rate, QCoreApplication::translate("Capabilities", "%1 Hz").arg(locale.toString(qRound(monitor.refreshRate))), QString::number(monitor.refreshRate));
        else add(id + QStringLiteral("refresh"), Support::Unknown, rate, notSaid);
        const QString depth = label(QCoreApplication::translate("Capabilities", "Colour depth"));
        if (monitor.colorDepth > 0)
            add(id + QStringLiteral("colorDepth"), Support::Supported, depth, QCoreApplication::translate("Capabilities", "%1 bits per pixel").arg(monitor.colorDepth), QString::number(monitor.colorDepth));
        else add(id + QStringLiteral("colorDepth"), Support::Unknown, depth, notSaid);
        const QString space = label(QCoreApplication::translate("Capabilities", "Colour space"));
        if (monitor.colorSpace.isEmpty() || monitor.colorSpace == QLatin1String("Unknown")) add(id + QStringLiteral("colorSpace"), Support::Unknown, space, notSaid);
        else add(id + QStringLiteral("colorSpace"), Support::Supported, space, monitor.colorSpace, monitor.colorSpace);
        const QString profile = label(QCoreApplication::translate("Capabilities", "Colour profile"));
        const auto found = m_profiles.constFind(monitor.name);
        if (found == m_profiles.cend()) add(id + QStringLiteral("icc"), Support::Unknown, profile, QCoreApplication::translate("Capabilities", "Not checked yet."));
        else if (found->isEmpty()) add(id + QStringLiteral("icc"), Support::Unknown, profile, QCoreApplication::translate("Capabilities", "Glancelot found none that it can read."));
        else add(id + QStringLiteral("icc"), Support::Supported, profile, *found, QStringLiteral("found"));
    }
    publish(Section::Display, {}, items);
}

void CapabilityService::askForProfiles() {
    if (m_askingProfiles) { m_profilesChanged = true; return; }
    bool expected = false; // the presentation window asks the same way; whoever comes second tries again
    if (!output_color::workerBusy.compare_exchange_strong(expected, true)) { retryProfiles(); return; }
    QStringList screens;
    for (const DisplayInfo& display : displays()) screens.append(display.name);
    m_askingProfiles = m_work.run([screens] {
        struct Release { ~Release() { output_color::workerBusy.store(false); } } release;
        QHash<QString, QString> profiles;
        for (const QString& screen : screens) {
            const QColorSpace profile = output_color::systemProfile(screen);
            const QString name = profile.description();
            profiles.insert(screen, !profile.isValid() ? QString() : name.isEmpty() ? QStringLiteral("ICC") : name);
        }
        return profiles;
    }, [this](const QHash<QString, QString>& profiles) {
        m_askingProfiles = false;
        m_profileTries = 0;
        m_profiles = profiles;
        publishDisplay();
        if (std::exchange(m_profilesChanged, false)) askForProfiles();
    });
    if (!m_askingProfiles) { output_color::workerBusy.store(false); retryProfiles(); }
}
// A few times only. The next change of a monitor asks again.
void CapabilityService::retryProfiles() {
    constexpr int kTries = 5;
    if (m_profileTries < kTries) m_profileRetry.start(m_options.profileRetryMs << m_profileTries++);
}

void CapabilityService::setWindow(QQuickWindow* window) {
    if (!window) return;
    const auto follow = [this, window] { setScreenScope(window->screen() ? DisplayManager::computeDisplayId(window->screen()) : QString()); };
    connect(window, &QWindow::screenChanged, this, follow);
    follow();
    const auto seen = std::make_shared<std::atomic_bool>(false);
    connect(window, &QQuickWindow::beforeRendering, this, [this, window, seen] { // on the thread that draws
        if (seen->load() || seen->exchange(true)) return;
        QMetaObject::invokeMethod(this, [this, facts = rendererOf(window)] { setRenderer(facts); }, Qt::QueuedConnection);
    }, Qt::DirectConnection);
}
void CapabilityService::setRenderer(const RendererFacts& facts) { m_renderer = facts; publishDisplay(); }
void CapabilityService::referenceWindowFailed() { m_referenceFailed = true; publishDisplay(); }

// ---- Source

void CapabilityService::followFolder() {
    const QString folder = m_viewer.directory(), scope = folder.isEmpty() ? QString() : file_grid_wiring::directoryKey(folder);
    if (scope == m_scope) return;
    m_folder = folder;
    m_scope = scope;
    m_askedAgain = false;
    setSourceScope(scope); // before anything else: what an earlier question finds is not about this folder
    if (!scope.isEmpty()) publishSource(std::nullopt, QCoreApplication::translate("Capabilities", "Not checked yet."));
    lookAtFolder();
}

bool CapabilityService::silent(const QString& scope) const {
    return std::any_of(m_silent.cbegin(), m_silent.cend(), [&](const QString& other) { return QString(scope + QLatin1Char('/')).startsWith(driveOf(other)); });
}

void CapabilityService::lookAtFolder(bool waitedLong) {
    m_folderWaits = false;
    if (m_scope.isEmpty()) return;
    if (m_question) { m_folderWaits = true; return; }
    const QString notChecked = QCoreApplication::translate("Capabilities", "The drive didn't answer in time.");
    if (silent(m_scope)) { publishSource(std::nullopt, notChecked); return; } // it still doesn't
    // Without the path: with it, the scheduler would ask the drive right here, on the interface thread.
    m_lease = detail::admitIoJob(JobPriority::Metadata, 0, {});
    if (!m_lease && !waitedLong) { // admissionAvailable comes, but thumbnails can take every free place
        m_folderWaits = true;
        if (!m_sourcePatience.isActive()) m_sourcePatience.start(m_options.sourcePatienceMs);
        return;
    }
    m_sourcePatience.stop();
    const quint64 question = ++m_lastQuestion;
    const bool asked = m_work.run([look = m_options.lookAtSource, folder = m_folder] { return look(folder); },
        [this, question, scope = m_scope](const detail::SourceFacts& facts) {
            const bool sameDrive = (m_scope + QLatin1Char('/')).startsWith(driveOf(scope));
            m_silent.remove(scope);
            if (question != m_question) { // too late to count, but the drive answers now: one new question for each folder, or a slow drive would be asked for ever
                if (sameDrive && !m_question && !silent(m_scope) && !std::exchange(m_askedAgain, true)) lookAtFolder();
                return;
            }
            endQuestion();
            if (scope == m_scope) publishSource(facts, QCoreApplication::translate("Capabilities", "Glancelot couldn't check this folder."));
            if (m_folderWaits) lookAtFolder();
        });
    if (!asked) { m_lease.reset(); publishSource(std::nullopt, notChecked); return; }
    m_question = question;
    m_questionScope = m_scope;
    m_sourceDeadline.start(m_options.sourceDeadlineMs);
}

void CapabilityService::endQuestion() {
    m_question = 0;
    m_questionScope.clear();
    m_sourceDeadline.stop();
    m_lease.reset(); // a drive that hangs must not hold the place of other reads
}

void CapabilityService::publishSource(const std::optional<detail::SourceFacts>& facts, const QString& reason) {
    using Reach = detail::SourceFacts::Reach;
    QList<CapabilityItem> items;
    const auto add = [&](const char* id, Support support, Evidence evidence, const QString& label, const QString& detail = {}, const QString& value = {}) {
        items.append(CapabilityItem{QLatin1String(id), Section::Source, support, support == Support::Unknown ? Evidence::None : evidence, label, detail, value});
    };
    const detail::SourceFacts found = facts.value_or(detail::SourceFacts());
    const QString gone = QCoreApplication::translate("Capabilities", "This folder can't be found any more.");
    const QString why = found.reach == Reach::Gone ? gone : reason;
    add("source.reachable", found.reach == Reach::Here ? Support::Supported : found.reach == Reach::Gone ? Support::Unsupported : Support::Unknown,
        Evidence::RuntimeProbe, QCoreApplication::translate("Capabilities", "Folder found"), found.reach == Reach::Here ? QString() : why);
    add("source.readOnly", !found.readOnly ? Support::Unknown : *found.readOnly ? Support::Supported : Support::Unsupported, Evidence::RuntimeProbe,
        QCoreApplication::translate("Capabilities", "Read-only drive"), !found.readOnly ? why : *found.readOnly
            ? QCoreApplication::translate("Capabilities", "This folder is on a read-only drive. Its photos can't be renamed, moved or deleted.") : QString());
    const auto storage = [&]() -> QString {
        switch (found.storage) {
        case StorageDeviceType::Ssd: return QCoreApplication::translate("Capabilities", "SSD");
        case StorageDeviceType::Rotational: return QCoreApplication::translate("Capabilities", "Hard disk");
        case StorageDeviceType::Network: return QCoreApplication::translate("Capabilities", "Network");
        case StorageDeviceType::Unknown: break;
        }
        return {};
    }();
    const QString kind = QCoreApplication::translate("Capabilities", "Kind of drive");
    if (storage.isEmpty()) add("source.storage", Support::Unknown, Evidence::None, kind, facts ? QCoreApplication::translate("Capabilities", "The system doesn't say.") : reason);
    else add("source.storage", Support::Supported, found.storageIsSetting ? Evidence::UserSetting : Evidence::RuntimeProbe, kind, storage,
             QString::fromLatin1(storageDeviceTypeToString(found.storage)));
    add("source.serverPath", serverPaths() ? Support::Supported : Support::Unsupported, Evidence::BuildFact, QCoreApplication::translate("Capabilities", "Photos are on a server"),
        serverPaths() ? QCoreApplication::translate("Capabilities", "Paths are on the server, not this computer.") : QString());
    publish(Section::Source, m_scope, items);
}
}
