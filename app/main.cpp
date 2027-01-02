#include "glancelot/perf_trace.hpp"
#include "glancelot/pane_layout.hpp"
#include "glancelot/monitor_customization.hpp"
#include "glancelot/viewer_controller.hpp"
#include "image_canvas.hpp"
#include "glancelot/theme_manager.hpp"
#include "glancelot/window_slot.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/filmstrip_model.hpp"
#include "glancelot/folder_tree_model.hpp"
#include "glancelot/favorites_model.hpp"
#include "glancelot/folder_history.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "file_grid_wiring.hpp"
#include "folder_history_wiring.hpp"
#include "metadata_keys.hpp"
#include "resource_limit_probe.hpp"
#include "file_operation_wiring.hpp"
#include "viewer_context.hpp"
#include "capability_service.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "thumbnail_provider.hpp"
#include "native_title_bar.hpp"
#include "startup_intent.hpp"
#include "own_parts.hpp"
#include "startup_window_geometry.hpp"
#include "startup_environment.hpp"
#include "settings_maintenance.hpp"
#include "presentation_window.hpp"
#include "restart_report.hpp"
#include "restore_offer.hpp"
#include "sidecar_service.hpp"
#include "build_info.hpp"
#include "diagnostics.hpp"
#include "instance_router.hpp"
#include "open_requests.hpp"
#include "file_opening.hpp"
#include "file_associations.hpp"
#include "shell_associations.hpp"
#include "../core/link_policy.hpp"
#include "perf_replay.hpp" // last: it brings windows.h
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QScreen>
#include <QQuickStyle>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QSysInfo>
#include <QLibraryInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <array>
#include <algorithm>
#include <limits>
#include <vector>
#include <QTimer>
#include <QLocale>
#include <QTranslator>
#include <cstdio>
#include <QIcon>
#include <QFontDatabase>
#include <QDir>
#include <rhi/qrhi.h>
#include <atomic>
#include <mutex>
#include <memory>
#include <optional>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace {
void applicationMetadata() {
    QCoreApplication::setApplicationName("Glancelot");
    QCoreApplication::setOrganizationName("Glancelot");
    QCoreApplication::setApplicationVersion(glancelot::build::current().version); // REL-01: project() plus GLANCELOT_VERSION_SUFFIX
}
bool writeOutput(const QByteArray& bytes) {
#ifdef Q_OS_WIN
    // JSON is UTF8 with an explicitly budgeted newline. CRT text expansion
    // must not add an unaccounted CR after bounded serialization.
    static const auto binaryMode=_setmode(_fileno(stdout),_O_BINARY);
    if(binaryMode==-1)return false;
#endif
    return std::fwrite(bytes.constData(),1,size_t(bytes.size()),stdout)==size_t(bytes.size());
}
int startupError(const QString& code,const QString& detail,int exitCode) {
    const QJsonObject result{{"schema",1},{"code",code},{"detail",detail.left(1024)},{"generation","0"}};
    return writeOutput(QJsonDocument(result).toJson(QJsonDocument::Compact)+'\n')?exitCode:7;
}
QJsonObject rectangleEvidence(const QRect& rect) {
    return {{"x",rect.x()},{"y",rect.y()},{"width",rect.width()},{"height",rect.height()}};
}
QJsonObject windowSnapshot(QQuickWindow* window) {
    if (!window) return {};
    QJsonObject result{{"visible",window->isVisible()},{"exposed",window->isExposed()},
        {"visibility",int(window->visibility())},{"state",int(window->windowState())},
        {"x",window->x()},{"y",window->y()},{"width",window->width()},{"height",window->height()},
        {"frame_geometry",rectangleEvidence(window->frameGeometry())}};
    if (const auto* screen=window->screen()) {
        auto info=rectangleEvidence(screen->geometry());
        info["name"]=screen->name().left(256); info["available"]=rectangleEvidence(screen->availableGeometry());
        info["device_pixel_ratio"]=screen->devicePixelRatio(); info["logical_dpi"]=screen->logicalDotsPerInch();
        result["screen"]=info;
    }
    QJsonArray available;
    const auto screens=QGuiApplication::screens();
    for (qsizetype i=0;i<std::min(screens.size(),qsizetype(glancelot::startup::maximumStartupScreens));++i)
        available.append(rectangleEvidence(screens[i]->availableGeometry()));
    result["available_screens"]=available;
    result["screen_count"]=double(screens.size());
    result["screen_list_truncated"]=screens.size()>qsizetype(glancelot::startup::maximumStartupScreens);
    return result;
}
QJsonObject recoverStartupPlacement(QQuickWindow* window) {
    using namespace glancelot::startup;
    if (!window) return {{"status","NoWindow"}};
    window->create(); // Resolve the actual native frame and its margins before applying logical geometry.
    const auto before=windowSnapshot(window);
    // Fullscreen/maximized windows retain the platform's existing policy.
    if (window->visibility()==QWindow::FullScreen || window->visibility()==QWindow::Maximized
        || window->windowStates().testFlag(Qt::WindowFullScreen) || window->windowStates().testFlag(Qt::WindowMaximized))
        return {{"status","PreservedWindowState"},{"before",before}};
    const auto screens=QGuiApplication::screens();
    std::array<QRect,maximumStartupScreens> available{};
    std::size_t preferred=maximumStartupScreens;
    const auto count=std::min(screens.size(),qsizetype(maximumStartupScreens));
    for (qsizetype i=0;i<count;++i) {
        available[size_t(i)]=screens[i]->availableGeometry();
        if (screens[i]==window->screen()) preferred=size_t(i);
    }
    const auto margins=window->frameMargins();
    const auto bounded=[](qint64 value){return int(std::clamp(value,qint64(std::numeric_limits<int>::min()),qint64(std::numeric_limits<int>::max())));};
    const QSize minimum(bounded(qint64(std::max(1,window->minimumWidth()))+margins.left()+margins.right()),
                        bounded(qint64(std::max(1,window->minimumHeight()))+margins.top()+margins.bottom()));
    const auto placement=screens.size()>qsizetype(maximumStartupScreens)
        ? StartupPlacement{window->frameGeometry(),StartupPlacementStatus::TooManyScreens}
        : recoverStartupWindowGeometry(window->frameGeometry(),std::span<const QRect>(available.data(),size_t(count)),preferred,minimum);
    const char* status="Unchanged";
    switch (placement.status) {
    case StartupPlacementStatus::Recovered: {
        status="Recovered";
        const auto outer=placement.geometry;
        window->setGeometry(bounded(qint64(outer.x())+margins.left()),bounded(qint64(outer.y())+margins.top()),
            std::max(window->minimumWidth(),bounded(qint64(outer.width())-margins.left()-margins.right())),
            std::max(window->minimumHeight(),bounded(qint64(outer.height())-margins.top()-margins.bottom())));
        break;
    }
    case StartupPlacementStatus::NoUsableScreen: status="NoUsableScreen"; break;
    case StartupPlacementStatus::TooManyScreens: status="TooManyScreens"; break;
    case StartupPlacementStatus::Unchanged: break;
    }
    return {{"status",status},{"before",before},{"after",windowSnapshot(window)},
        {"chosen_frame",rectangleEvidence(placement.geometry)},
        {"frame_margins",QJsonObject{{"left",margins.left()},{"top",margins.top()},{"right",margins.right()},{"bottom",margins.bottom()}}}};
}
struct GraphicsEvidence {
    std::atomic_bool observed{};
    std::atomic<quint64> renderCallbacks{},invalidations{};
    std::mutex mutex;
    int backend{-1},deviceType{-1};
    QString deviceName;
};
// The plugins that ship with the app come first; QT_PLUGIN_PATH can still add kinds that don't, such as input methods.
// Qt needs an application object to find the app's folder (qt.conf), and this must happen before the real one.
void useOwnPluginsFirst(char* program) {
    if(qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH"))return;
    QStringList paths;
    {
        int count=1;char* values[]{program,nullptr};const QCoreApplication probe(count,values);
        const auto own=QDir(QLibraryInfo::path(QLibraryInfo::PluginsPath)).canonicalPath();
        paths=QCoreApplication::libraryPaths();
        if(!own.isEmpty()){paths.removeAll(own);paths.prepend(own);}
    }
    QCoreApplication::setLibraryPaths(paths);
}
// The modules that ship with the app, in Qt's own order (the last one added is searched first), and each module's plugin from its own folder.
void useOwnModules(QQmlEngine& engine) {
    engine.setImportPathList({});
    for(const auto& path:{QLibraryInfo::path(QLibraryInfo::QmlImportsPath),QStringLiteral("qrc:/qt/qml"),QStringLiteral("qrc:/qt-project.org/imports"),QCoreApplication::applicationDirPath()})
        engine.addImportPath(path);
    engine.setPluginPathList({QStringLiteral(".")});
}
}
int main(int argc,char** argv) {
    glancelot::own_parts::ownLibrariesOnly();
    const auto perfStartupBegin=glancelot::perf::Recorder::nowNs();
    glancelot::detail::showOnlineOnlyFiles();
    const auto arguments=glancelot::startup::originalArguments(argc,argv);
    const auto originalConfig=glancelot::startup::captureOriginalConfig();
    std::optional<glancelot::startup::QmlEngineSettings> qmlSettings(std::in_place); // before any thread starts
    useOwnPluginsFirst(argv[0]);
    QCommandLineParser parser;glancelot::startup::configure(parser);
    const auto intent=glancelot::startup::parse(arguments,parser);
    using glancelot::startup::Mode;
    if(intent.mode==Mode::Error)return startupError("ArgumentError",intent.error,2);
    if(intent.mode==Mode::Help||intent.mode==Mode::Version||intent.mode==Mode::Associations||intent.maintenance()) {
        QCoreApplication app(argc,argv);applicationMetadata();
        if(intent.mode==Mode::Help)return writeOutput(parser.helpText().toUtf8())?0:7;
        if(intent.mode==Mode::Version)return writeOutput(glancelot::build::versionText().toUtf8())?0:7; // REL-01
        namespace entry=glancelot::shell_associations;
        if(intent.mode==Mode::Associations) // F6: the installer and the uninstaller
            return entry::apply(intent.associationStep,entry::ownPlace(),entry::ownProgram())?0:startupError("AssociationError","The entry in the file manager could not be changed.",7);
        const auto result=glancelot::startup::maintenance(intent,{glancelot::startup::resolveOriginalConfig(originalConfig)});
        return writeOutput(result.json)?result.exitCode:7;
    }
    glancelot::startup::SafeEnvironment safeEnvironment;
    if(intent.safeMode) {
        safeEnvironment=glancelot::startup::prepareSafeEnvironment();
        if(safeEnvironment.status.code!=glancelot::recovery::Code::Ok)
            return startupError(glancelot::startup::codeName(safeEnvironment.status.code),safeEnvironment.status.detail,glancelot::startup::exitCode(safeEnvironment.status.code));
    }
    applicationMetadata();
    // B8A: files from the file manager go to the window that was used last. Before everything that takes time or leaves a trace.
    const QString configDirectory=glancelot::startup::resolveOriginalConfig(originalConfig);
    glancelot::InstanceRouter router(glancelot::InstanceRouter::Options{.settingsDirectory=intent.safeMode||intent.noResume?QString():configDirectory});
    const bool newWindow=!intent.safeMode&&glancelot::FileOpening::newWindowWanted();
    if(!intent.onlyFiles)router.listen(!intent.files.isEmpty(),newWindow);
    else if(router.handOver(intent.files,newWindow))return 0;
    glancelot::startup::showRunning();
    const glancelot::diagnostics::Session diagnostics(glancelot::diagnostics::Process::App,glancelot::settingsDirectory());
    glancelot::own_parts::forTheRun().emplace({"QT_OPENGL_DLL","QT_VULKAN_LIB","QML_DISK_CACHE"}); // with the last one, Qt could compile our QML again
    const glancelot::own_parts::LeftOut atTheStart{"QT_QPA_PLATFORM_PLUGIN_PATH","QT_LOAD_TESTABILITY"}; // Qt reads them once, in the next lines
    auto qtTexts=glancelot::startup::argumentsForQt(parser);qtTexts.prepend(argv[0]);
    std::vector<char*> qtArguments;for(auto& text:qtTexts)qtArguments.push_back(text.data());
    int qtArgumentCount=int(qtArguments.size());qtArguments.push_back(nullptr);
    QGuiApplication app(qtArgumentCount,qtArguments.data());
    atTheStart.putBack();
    const auto settingsNamespace=intent.safeMode?safeEnvironment.context.directory:glancelot::startup::resolveOriginalConfig(originalConfig);
    // Input methods and themes from QT_PLUGIN_PATH are loaded by now; from here on, only the plugins that ship with the app.
    if(!qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH"))QCoreApplication::setLibraryPaths({QLibraryInfo::path(QLibraryInfo::PluginsPath)});
    QQuickStyle::setStyle("Basic");
    // F054: a translation catalog resource ":/i18n/glancelot_<language>.qm" is installed when one exists for GLANCELOT_LANGUAGE or the
    // system language. QGuiApplication already follows the locale's text direction, which the UI mirrors for right-to-left languages.
    QTranslator translator;
    {
        const QString requested=qEnvironmentVariable("GLANCELOT_LANGUAGE");
        const QLocale locale=requested.isEmpty()?QLocale::system():QLocale(requested);
        // An explicit GLANCELOT_LANGUAGE names a catalog file directly (so the pseudo-locale en_XA, which is not a real QLocale,
        // can be tried); otherwise the system locale picks one.
        const bool loaded=(!requested.isEmpty()&&translator.load(QStringLiteral("glancelot_")+requested,QStringLiteral(":/i18n")))
            ||translator.load(locale,QStringLiteral("glancelot"),QStringLiteral("_"),QStringLiteral(":/i18n"));
        if(loaded)app.installTranslator(&translator);
        else if(!requested.isEmpty())std::fprintf(stderr,"Glancelot: no translation catalog for GLANCELOT_LANGUAGE=%s; the interface stays English\n",qPrintable(requested));
    }
    glancelot::registerPresentationWindowFactory();
    // Bundled interface typefaces; Theme.qml falls back to system fonts if any of these fail to register.
    for(const char* face:{"Geist-Light","Geist-Regular","Geist-Medium","Geist-SemiBold","GeistMono-Regular"})
        if(QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)))<0)
            std::fprintf(stderr,"Glancelot: bundled font %s could not be registered; using a system font\n",face);
    if (parser.isSet("perf-report")) glancelot::perf::Recorder::instance().setEnabled(true);
    QElapsedTimer elapsed;elapsed.start();
    QString settingsMoved;
    if(parser.isSet("reset-settings")){if(!glancelot::resetSettings(&settingsMoved))settingsMoved.clear();else if(!settingsMoved.isEmpty())std::fprintf(stderr,"Glancelot: settings set aside as %s\n",qPrintable(settingsMoved));}
    // The slot is claimed before the window shows; it is released on normal exit, and a crashed window's slot is
    // reclaimed by the next claim (pid plus process start time).
    std::unique_ptr<WindowSlot> windowSlot;
    if(!intent.noResume)windowSlot=std::make_unique<WindowSlot>(settingsNamespace,0,safeEnvironment.context.lifetime);
    glancelot::installSortKeyReader(); // before the controller, which owns the first worker
    // B2-SLIM-B: from here on, every change to files is recorded first. Declared before all file services, so that it goes last. Safe mode
    // uses the same place, because its own settings folder is deleted when it ends.
    glancelot::RestartReport restartReport;
    restartReport.install(QDir(glancelot::startup::resolveOriginalConfig(originalConfig)).filePath("journal"));
    // Keep ownership until after the controller destructor has finished its final save.
    ViewerController viewer;
    viewer.setRestartReport(&restartReport);
    const glancelot::resource::LimitProbe memoryLimits; // after the controller, which sets up the ledger
    viewer.setSafeMode(intent.safeMode);
    if(!intent.safeMode)viewer.keepDecoderReady(QDir(settingsNamespace).filePath("decoder-ahead.lock")); // DECODER-AHEAD
    if(!settingsMoved.isEmpty())qobject_cast<glancelot::RestoreOffer*>(viewer.workspaceRestore())->settingsReset(settingsMoved); // B9
    if(windowSlot)viewer.setWindowClaim(windowSlot->claimIdentity());
    if(auto* culling=qobject_cast<glancelot::CullingController*>(viewer.culling()))culling->keepIn(glancelot::startup::resolveOriginalConfig(originalConfig)); // safe mode's own folder goes when it ends
    QObject::connect(&app,&QGuiApplication::aboutToQuit,&app,[&]{viewer.flushWindowPosition();});
    // If coordination was busy at startup, keep trying for a while instead of silently running without memory.
    QTimer slotRetry;slotRetry.setInterval(4000);int slotAttempts=0;
    if(windowSlot&&windowSlot->number()==0){
        QObject::connect(&slotRetry,&QTimer::timeout,&app,[&]{if(windowSlot->claim(0)){viewer.setWindowClaim(windowSlot->claimIdentity());viewer.restoreWindow();slotRetry.stop();}else if(++slotAttempts>=8)slotRetry.stop();});
        slotRetry.start();
    }
    PaneLayout paneLayout;paneLayout.setSlot(viewer.windowSlot());
    QObject::connect(&viewer,&ViewerController::stateChanged,&paneLayout,[&]{paneLayout.setSlot(viewer.windowSlot());});
    glancelot::MonitorCustomization monitorCustomization(viewer.displayManager(), &paneLayout);
    monitorCustomization.setSlot(viewer.windowSlot());
    QObject::connect(&viewer,&ViewerController::configurationReloaded,&monitorCustomization,&glancelot::MonitorCustomization::reloadPreferences);
    QObject::connect(&viewer,&ViewerController::stateChanged,&monitorCustomization,[&]{monitorCustomization.setSlot(viewer.windowSlot());});
    ThemeManager theme;
    if(parser.isSet("theme"))theme.setFamily(parser.value("theme"));
    if(parser.isSet("theme-mode"))theme.setMode(parser.value("theme-mode"));
    app.setWindowIcon(QIcon(":/brand/icons/app/dark/glancelot-256.png"));
    qmlRegisterType<ImageCanvas>("Glancelot",1,0,"ImageCanvas");
    // Declared before the engine so image-provider consumers are destroyed before the service and its workers.
    QString decoderProgram=QCoreApplication::applicationDirPath()+"/glancelot-decoder";
#ifdef Q_OS_WIN
    decoderProgram+=".exe";
#endif
    ThumbnailService thumbnails(decoderProgram);
    thumbnails.setWorkerCount(2);
    glancelot::OpenRequests openRequests(viewer);glancelot::FileOpening fileOpening(viewer);glancelot::FileAssociations fileAssociations; // B8A
    FilmstripModel filmstrip;
    QObject::connect(&viewer,&ViewerController::stateChanged,&filmstrip,[&]{filmstrip.sync(viewer.snapshot());});
    QObject::connect(&viewer,&ViewerController::filesInvalidated,&filmstrip,[&]{filmstrip.invalidate();});
    // The tree only follows navigation while it is wanted, so a hidden tree never lists folders.
    FolderTreeModel folderTree;
    // Root enumeration does not list contents. Defer listings until the panel is wanted.
    QObject::connect(&viewer,&ViewerController::stateChanged,&folderTree,[&]{if(viewer.treeVisible()){if(folderTree.count()==0)folderTree.browseComputer();folderTree.sync(viewer.snapshot());}});
    if(viewer.treeVisible())folderTree.browseComputer();
    // Mixed file-manager grid. It follows the controller's folder, sort and opened photo; PhotoGrid activates it
    // only while visible. A directory change is detected by key so ordinary image steps never relist the folder.
    DirectoryEntryModel fileGrid;
    // Shared with the grid UI test harness (src/app/file_grid_wiring.hpp) so tests run the shipped wiring.
    file_grid_wiring::followViewer(viewer,fileGrid);
    // One thumbnail epoch: the service accepts a single epoch, so the grid's URLs advance in lockstep with the
    // filmstrip's (directory changes and on-disk invalidation both pass through FilmstripModel::invalidate).
    file_grid_wiring::followThumbnails(thumbnails,filmstrip,fileGrid);
    // DELETE-01: the one user-initiated mutation path (Trash/Recycle Bin only). Viewing never reaches it.
    FileOperationService fileOperations;
    file_operation_wiring::follow(fileOperations,viewer,folderTree);
    // B2-SLIM-B: what a change left behind shows up in the list without a restart.
    QObject::connect(&fileOperations,&FileOperationService::finished,&restartReport,[&]{restartReport.refresh();});
    QObject::connect(viewer.copyMoveService(),&glancelot::CopyMoveService::batchFinished,&restartReport,[&]{restartReport.refresh();});
    QObject::connect(viewer.mutationService(),&glancelot::MutationService::renameFinished,&restartReport,[&]{restartReport.refresh();});
    QObject::connect(viewer.mutationService(),&glancelot::MutationService::folderFinished,&restartReport,[&]{restartReport.refresh();});
    QObject::connect(viewer.sidecarService(),&glancelot::SidecarService::finished,&restartReport,[&]{restartReport.refresh();});
    FavoritesModel favorites;
    favorites.setCurrentDirectory(viewer.directory());
    QObject::connect(&viewer,&ViewerController::stateChanged,&favorites,[&]{favorites.setCurrentDirectory(viewer.directory());});
    FolderHistory folderHistory;
    folder_history_wiring::follow(viewer, folderHistory); // E4
    glancelot::CapabilityService capabilities(viewer); // D2; before the engine, whose windows use it
    const auto qmlVariables=[]{return QString(qEnvironmentVariable("QV4_GC_TIMELIMIT","-")+' '+qEnvironmentVariable("QV4_FORCE_INTERPRETER","-"));};
    QQmlApplicationEngine engine;
    useOwnModules(engine);
    const auto qmlMadeWith=qmlVariables(); // here, so that an end that comes too early shows in the report
    qmlSettings.reset(); // the engine has read them
    engine.rootContext()->setContextProperty("fileOpening",&fileOpening);engine.rootContext()->setContextProperty("fileAssociations",&fileAssociations);
    engine.addImageProvider("thumb",new ThumbnailProvider(&thumbnails));
    // The same helper wires every shipped-QML test harness (src/app/viewer_context.hpp).
    installViewerContext(*engine.rootContext(),{.viewer=viewer,.paneLayout=paneLayout,.monitorCustomization=monitorCustomization,
        .filmstrip=filmstrip,.folderTree=folderTree,.favoritesModel=favorites,.folderHistory=folderHistory,.fileGrid=fileGrid,
        .theme=theme,.fileOperations=fileOperations,.capabilities=&capabilities});
    QObject::connect(&engine,&QQmlApplicationEngine::objectCreationFailed,&app,[]{QCoreApplication::exit(2);},Qt::QueuedConnection);
    engine.loadFromModule("Glancelot","Main");
    if(engine.rootObjects().isEmpty())return 2;
    if(parser.isSet("show-themes"))QTimer::singleShot(100,engine.rootObjects().first(),[&]{QMetaObject::invokeMethod(engine.rootObjects().first(),"openThemes");});
    if(parser.isSet("show-settings"))QTimer::singleShot(100,&viewer,[&]{viewer.trigger("settings");});
    if(parser.isSet("show-grid"))QTimer::singleShot(100,&viewer,[&]{viewer.trigger("grid");});
    auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    monitorCustomization.setControllerWindow(window);
    capabilities.setWindow(window);
    const auto graphicsEvidence=std::make_shared<GraphicsEvidence>();
    if(window) {
        QObject::connect(window,&QQuickWindow::beforeRendering,&app,[window,graphicsEvidence]{
            ++graphicsEvidence->renderCallbacks;
            if(graphicsEvidence->observed.load())return;
            auto* rhi=static_cast<QRhi*>(window->rendererInterface()->getResource(window,QSGRendererInterface::RhiResource));
            if(!rhi)return;
            const auto info=rhi->driverInfo();
            std::lock_guard lock(graphicsEvidence->mutex);
            graphicsEvidence->backend=int(rhi->backend());graphicsEvidence->deviceType=int(info.deviceType);
            graphicsEvidence->deviceName=QString::fromUtf8(info.deviceName.left(256));graphicsEvidence->observed=true;
        },Qt::DirectConnection);
        QObject::connect(window,&QQuickWindow::sceneGraphInvalidated,&app,[graphicsEvidence]{
            ++graphicsEvidence->invalidations;graphicsEvidence->observed=false;
        },Qt::DirectConnection);
    }
    if(window&&parser.isSet("window-size")) { const auto value=parser.value("window-size").trimmed(); const auto dimensions=value.split(QLatin1Char('x')); bool wide=false,tall=false; const int width=dimensions.size()==2?dimensions[0].trimmed().toInt(&wide):0,height=dimensions.size()==2?dimensions[1].trimmed().toInt(&tall):0; if(!wide||!tall||width<=0||height<=0)std::fprintf(stderr,"Glancelot: --window-size needs WIDTHxHEIGHT in pixels, such as 1280x800, not \"%s\"; the window keeps its size\n",qPrintable(value)); else { const QRect area=window->screen()?window->screen()->availableGeometry():QRect(0,0,width,height); const QSize size(std::clamp(width,540,std::max(540,area.width())),std::clamp(height,360,std::max(360,area.height()))); if(size!=QSize(width,height))std::fprintf(stderr,"Glancelot: --window-size %dx%d is outside the 540x360 minimum or the %dx%d screen area; using %dx%d\n",width,height,area.width(),area.height(),size.width(),size.height()); window->resize(size); } }
    if(window&&parser.isSet("frameless"))window->setProperty("frameless",true);
    // The decorated title bar follows the theme where the OS allows it (Windows); a no-op elsewhere.
    QPointer<glancelot::NativeTitleBarSync> titleBar=window?new glancelot::NativeTitleBarSync(window,&theme):nullptr;
    // Changing the frameless flag can restyle or recreate the native window; re-apply once Qt has done so.
    QTimer titleBarRefresh;titleBarRefresh.setSingleShot(true);titleBarRefresh.setInterval(0);
    QObject::connect(&titleBarRefresh,&QTimer::timeout,&app,[&]{if(titleBar)titleBar->apply();});
    if(window)QQmlProperty(window,"frameless").connectNotifySignal(&titleBarRefresh,SLOT(start()));
    // PERF-MEASURE-01: frameSwapped is Qt's swap notification, not physical presentation.
    bool perfStartupRecorded=false, perfReportFailed=false;
    if(window) QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&] {
        if(perfStartupRecorded || viewer.image().isNull()) return;
        perfStartupRecorded=true;
        auto& recorder=glancelot::perf::Recorder::instance();
        if(recorder.enabled()) recorder.record({glancelot::perf::Stage::Startup,glancelot::perf::Cold,0,
            std::uint64_t(viewer.image().cacheKey()),perfStartupBegin,glancelot::perf::Recorder::nowNs(),0});
    });
    QObject::connect(&app,&QGuiApplication::aboutToQuit,&app,[&] {
        if(!parser.isSet("perf-report")) return;
        auto& recorder=glancelot::perf::Recorder::instance();
        auto spans=recorder.drain();
        const auto build=QCoreApplication::applicationVersion()+"-"+qEnvironmentVariable("GLANCELOT_PERF_BUILD","unversioned");
        glancelot::perf::ReportContext context{build.toStdString(),
            (QSysInfo::productType()+"-"+QSysInfo::productVersion()+"-"+QSysInfo::kernelVersion()).toStdString(),
            std::string("qt-api-")+std::to_string(window?int(window->rendererInterface()->graphicsApi()):0),
            qEnvironmentVariable("GLANCELOT_PERF_FIXTURE_ID","unspecified").toStdString()};
        const auto json=glancelot::perf::toJsonReport(spans,context,recorder.dropped(),true);
        QSaveFile report(parser.value("perf-report"));
        if(!report.open(QIODevice::WriteOnly) || report.write(json.data(),qint64(json.size()))!=qint64(json.size()) || !report.commit()) {
            perfReportFailed=true; std::fprintf(stderr,"Glancelot: performance report could not be saved\n");
        }
    });
    qint64 firstImage=-1,firstFrame=-1; int frames=0;
    QObject::connect(&viewer,&ViewerController::imageChanged,&app,[&]{if(firstImage<0&&!viewer.image().isNull())firstImage=elapsed.elapsed();});
    if(window)QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&]{++frames;if(firstFrame<0&&!viewer.image().isNull())firstFrame=elapsed.elapsed();});
    // B2-SLIM-B: the first check waits for the first picture on screen, or until it's clear that there is none. Safe mode checks only
    // when the person asks (the command "Show files kept after an interruption").
    QTimer firstCheck;firstCheck.setInterval(2000);bool journalChecked=intent.safeMode;
    const auto checkJournal=[&]{firstCheck.stop();if(!journalChecked){journalChecked=true;restartReport.check();}};
    QObject::connect(&firstCheck,&QTimer::timeout,&app,[&]{if(!viewer.loading()||!viewer.image().isNull())checkJournal();});
    if(window)QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&]{if(!journalChecked&&!viewer.image().isNull())checkJournal();});
    if(!journalChecked)firstCheck.start();
    const auto captureRhi=[graphicsEvidence] {
        QJsonObject actualRhi;
        {
            std::lock_guard lock(graphicsEvidence->mutex);
            const bool cpu=graphicsEvidence->deviceType==int(QRhiDriverInfo::CpuDevice);
            const auto name=graphicsEvidence->deviceName.toLower();
            const bool softwareName=name.contains("llvmpipe")||name.contains("softpipe")||name.contains("swrast");
            actualRhi={{"observed",graphicsEvidence->observed.load()},{"backend",graphicsEvidence->backend},
                {"device_type",graphicsEvidence->deviceType},{"device_name",graphicsEvidence->deviceName},
                {"render_callbacks",double(graphicsEvidence->renderCallbacks.load())},
                {"scenegraph_invalidations",double(graphicsEvidence->invalidations.load())},
                {"software_detection",cpu?"cpu-device-type":softwareName?"renderer-name":"not-detected"}};
        }
        return actualRhi;
    };
    QJsonObject startupPlacement;
    // One startup turn consumes Qt's native creation/geometry notifications. It never waits for exposure.
    const auto beginViewing=[&]() -> int {
        startupPlacement=recoverStartupPlacement(window);
        // An explicit file wins over resume and is remembered only once it decodes successfully.
        QTimer::singleShot(0,&viewer,[&]{if(!openRequests.follow(router,window,intent.files))viewer.restoreWindow();});
        if(parser.isSet("quit-after")) {
            bool valid=false;const int duration=parser.value("quit-after").toInt(&valid);
            if(!valid || duration<100 || duration>3600000)return 2;
            const auto quitTimerStartedMs=elapsed.elapsed();
            QTimer::singleShot(duration,&app,[&,quitTimerStartedMs,duration]{
                const auto quitCallbackMs=elapsed.elapsed();
                const QJsonObject preGrab{{"window",windowSnapshot(window)},{"rhi",captureRhi()},
                    {"frames",frames},{"first_image_frame_ms",firstFrame},{"snapshot_ms",elapsed.elapsed()}};
                if(window&&parser.isSet("screenshot"))window->grabWindow().save(parser.value("screenshot"));
                if(parser.isSet("report")) {
                    const auto actualRhi=captureRhi();
                    const auto windowEvidence=windowSnapshot(window);
                    auto* canvas=engine.rootObjects().first()->findChild<ImageCanvas*>("canvas");
                    const auto origin=canvas?canvas->mapToScene(QPointF{}):QPointF{};
                    const QJsonObject canvasEvidence{{"x",origin.x()},{"y",origin.y()},
                        {"width",canvas?canvas->width():0},{"height",canvas?canvas->height():0},
                        {"zoom",canvas?canvas->zoom():0},{"visible",canvas&&canvas->isVisible()},
                        {"renderer_error",canvas?canvas->rendererError():QStringLiteral("Canvas unavailable")}};
                    QJsonObject report{{"version",QCoreApplication::applicationVersion()},{"qt",qVersion()},
                        {"safe_mode",intent.safeMode},{"settings_directory",settingsNamespace},
                        {"requested_backend",safeEnvironment.requestedBackend},{"rhi",actualRhi},{"canvas",canvasEvidence},
                        {"window",windowEvidence},{"pre_grab",preGrab},{"startup_placement",startupPlacement},
                        {"wheel_mode",viewer.wheelMode()},{"qml_made_with",qmlMadeWith},{"qml_variables",qmlVariables()},
                        {"decoded_ms",firstImage},{"first_image_frame_ms",firstFrame},{"frames",frames},
                        {"quit_timer_started_ms",quitTimerStartedMs},{"quit_after_ms",duration},{"quit_callback_ms",quitCallbackMs},{"report_ms",elapsed.elapsed()},
                        {"width",viewer.imageWidth()},{"height",viewer.imageHeight()},
                        {"loading",viewer.loading()},{"status",viewer.status()},
                        {"window_slot",viewer.windowSlot()},{"image_path",viewer.filePath()},
                        {"grid_visible",engine.rootObjects().first()->property("gridMode").toBool()},
                        {"grid_live_cells",engine.rootObjects().first()->findChild<QObject*>("photoGrid") ? engine.rootObjects().first()->findChild<QObject*>("photoGrid")->property("liveDelegateCount").toInt() : 0},
                        {"folder_count",filmstrip.count()},
                        {"thumbnail_pending",thumbnails.pending()},{"thumbnail_active",thumbnails.active()},
                        {"thumbnail_cache_bytes",double(thumbnails.cacheBytes())},
                        {"theme",theme.family()},{"theme_mode",theme.mode()},
                        {"frameless",window?window->property("frameless").toBool():false},{"window_active",window?window->isActive():false},
                        {"native_title_bar",QJsonObject{{"dark_mode",titleBar&&titleBar->last().darkMode},{"caption_color",titleBar&&titleBar->last().caption},
                            {"text_color",titleBar&&titleBar->last().text},{"border_color",titleBar&&titleBar->last().border}}},
                        {"graphics_api",window?int(window->rendererInterface()->graphicsApi()):0},
                        {"device_pixel_ratio",window?window->devicePixelRatio():1.0}};
                    QFile file(parser.value("report"));if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(report).toJson());
                }
                app.exit(viewer.loading()?3:0);
            });
        }
        if(!glancelot::perf::installReplay(app,viewer,fileGrid,thumbnails,engine.rootObjects().first(),parser.isSet("perf-report")&&parser.isSet("no-resume")))return 2;
        return 0;
    };
    QTimer::singleShot(0,&app,[&] { if (const int code=beginViewing()) app.exit(code); });
    const int result=app.exec();
    return perfReportFailed ? 4 : result;
}
