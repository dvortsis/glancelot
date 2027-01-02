#include "main_thread_warnings.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/settings_file.hpp"
#include <functional>
#include <QColorSpace>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QGuiApplication>
#include <QImageWriter>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QString writePng(const QString& directory, const QString& name, const QColor& color,
                 const QSize size = QSize(17, 11)) {
    QImage image(size, QImage::Format_RGBA8888);
    image.fill(color);
    image.setColorSpace(QColorSpace::SRgb);
    const auto path = directory + "/" + name;
    return image.save(path, "PNG") ? path : QString{};
}
QString writeOrientedJpeg(const QString& directory, int orientation) {
    QImage image(30, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    for (int y=0; y<20; ++y)
        for (int x=0; x<30; ++x) image.setPixelColor(x,y,y<10 ? (x<15 ? Qt::red : Qt::green) : (x<15 ? Qt::blue : Qt::yellow));
    image.setColorSpace(QColorSpace::SRgb);
    const auto base = directory + "/orientation-source.jpg";
    if (!image.save(base,"JPEG",100)) return {};
    QFile input(base);
    if (!input.open(QIODevice::ReadOnly)) return {};
    const auto bytes=input.readAll();
    // Insert a minimal TIFF IFD with the requested EXIF orientation.
    auto exif=QByteArray::fromHex("45786966000049492a0008000000010012010300010000000600000000000000");
    exif[24]=char(orientation);
    QByteArray segment=QByteArray::fromHex("ffe1");
    const auto length=exif.size()+2;
    segment.append(char(length>>8)); segment.append(char(length&255)); segment+=exif;
    const auto path=directory+"/oriented.jpg";
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly)) return {};
    output.write(bytes.first(2)); output.write(segment); output.write(bytes.sliced(2));
    output.close(); input.close(); QFile::remove(base);
    return path;
}
}

class AcceptanceTests final : public QObject {
    Q_OBJECT
private slots:
    void init() { failOnMainThreadWarning(QRegularExpression("QProcess: Destroyed while process.*still running.*")); }
    void generatedTreeReverseOracle();
    void malformedInputTerminates();
    void pngPreservesDimensionsAlphaAndColor();
    void jpegOrientationApplied_data();
    void jpegOrientationApplied();
    void newestOpenWins();
    void explicitOpenDoesNotReuseSameSizeTimestampPixels();
    void duplicateBindingRejectedAndSettingsPersist();
    void escapeAndChordPrefixesCannotDisableCommands();
    void stopAndLoopBoundaries();
    void boundaryChangeWhileScanPending();
    void consecutiveNavigationPreservesStepCount();
    void folderJumpsAfterExactEmptyVisits();
};

void AcceptanceTests::generatedTreeReverseOracle() {
    QTemporaryDir tree; QVERIFY(tree.isValid());
    QStringList expected;
    std::function<void(const QString&,int)> enumerate=[&](const QString& directory,int depth) {
        expected << directory+"/n2.png" << directory+"/n10.png";
        if (depth==0) return;
        // Numeric names intentionally differ from lexical ordering.
        for (const auto& child : {"d2","d10","d30"}) enumerate(directory+"/"+child,depth-1);
    };
    enumerate(tree.path(),3);
    // Filesystem insertion order must not determine traversal order.
    for (auto it=expected.crbegin(); it!=expected.crend(); ++it) {
        QVERIFY(QDir().mkpath(QFileInfo(*it).absolutePath()));
        QFile file(*it); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("fixture");
    }
    glancelot::Navigator navigator;
    std::error_code error;
    QVERIFY(navigator.open(std::filesystem::path(expected.front().toStdWString()),error));
    for (int index=1; index<expected.size(); ++index) {
        const auto next=navigator.step(1); QVERIFY2(next.has_value(),qPrintable(QString("ended at %1").arg(index)));
        QCOMPARE(QString::fromStdWString(next->wstring()),QDir::toNativeSeparators(expected.at(index)));
    }
    QVERIFY(!navigator.step(1));
    for (int index=expected.size()-2; index>=0; --index) {
        const auto previous=navigator.step(-1); QVERIFY(previous.has_value());
        QCOMPARE(QString::fromStdWString(previous->wstring()),QDir::toNativeSeparators(expected.at(index)));
    }
    QVERIFY(!navigator.step(-1));
}
void AcceptanceTests::malformedInputTerminates() {
    QTemporaryDir files; QVERIFY(files.isValid());
    QFile broken(files.filePath("broken.jpg"));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write(QByteArray::fromHex("ffd8ffe000104a464946000102") + QByteArray("invalid")); broken.close();
    ViewerController controller;
    QSignalSpy changed(&controller,&ViewerController::stateChanged);
    controller.open(broken.fileName());
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading() && changed.count()>0,10000);
    QVERIFY(controller.image().isNull());
    QVERIFY2(!controller.status().isEmpty(),"Decode failure needs an actionable status");
    const auto good=writePng(files.path(),"recovery.png",Qt::green);
    QVERIFY(!good.isEmpty()); controller.open(good);
    QTRY_VERIFY2_WITH_TIMEOUT(!controller.loading() && !controller.image().isNull(),qPrintable(controller.status()),10000);
    QCOMPARE(controller.image().pixelColor(0,0),QColor(Qt::green));
}

void AcceptanceTests::pngPreservesDimensionsAlphaAndColor() {
    QTemporaryDir files; QVERIFY(files.isValid());
    const QColor expected(51,102,153,128);
    const auto path=writePng(files.path(),"known-color.png",expected);
    QVERIFY(!path.isEmpty()); ViewerController controller; controller.open(path);
    QTRY_VERIFY2_WITH_TIMEOUT(!controller.loading() && !controller.image().isNull(),qPrintable(controller.status()),10000);
    QCOMPARE(controller.imageWidth(),17); QCOMPARE(controller.imageHeight(),11);
    const auto actual=controller.image().pixelColor(8,5);
    QVERIFY(qAbs(actual.red()-expected.red())<=1);
    QVERIFY(qAbs(actual.green()-expected.green())<=1);
    QVERIFY(qAbs(actual.blue()-expected.blue())<=1);
    QCOMPARE(actual.alpha(),expected.alpha());
    QVERIFY(controller.image().colorSpace().isValid());
}

void AcceptanceTests::jpegOrientationApplied_data() {
    QTest::addColumn<int>("orientation");
    QTest::addColumn<QString>("corners");
    QTest::newRow("normal") << 1 << "RGBY";
    QTest::newRow("mirror-horizontal") << 2 << "GRYB";
    QTest::newRow("rotate-180") << 3 << "YBGR";
    QTest::newRow("mirror-vertical") << 4 << "BYRG";
    QTest::newRow("transpose") << 5 << "RBGY";
    QTest::newRow("rotate-clockwise") << 6 << "BRYG";
    QTest::newRow("transverse") << 7 << "YGBR";
    QTest::newRow("rotate-counterclockwise") << 8 << "GYRB";
}
void AcceptanceTests::jpegOrientationApplied() {
    QFETCH(int,orientation); QFETCH(QString,corners);
    QTemporaryDir files; QVERIFY(files.isValid()); const auto path=writeOrientedJpeg(files.path(),orientation);
    QVERIFY(!path.isEmpty()); ViewerController controller; controller.open(path);
    QTRY_VERIFY2_WITH_TIMEOUT(!controller.loading() && !controller.image().isNull(),qPrintable(controller.status()),10000);
    const QSize expected=orientation<5 ? QSize(30,20) : QSize(20,30);
    QCOMPARE(controller.image().size(),expected);
    const QList<QPoint> points{{4,4},{expected.width()-5,4},{4,expected.height()-5},{expected.width()-5,expected.height()-5}};
    const auto reference=[](QChar color) { return color=='R' ? QColor(Qt::red) : color=='G' ? QColor(Qt::green) : color=='B' ? QColor(Qt::blue) : QColor(Qt::yellow); };
    for(int index=0;index<points.size();++index) {
        const auto actual=controller.image().pixelColor(points[index]);
        const auto target=reference(corners[index]);
        QVERIFY2(qAbs(actual.red()-target.red())<25 && qAbs(actual.green()-target.green())<25 && qAbs(actual.blue()-target.blue())<25,qPrintable(QString("EXIF %1 corner %2 color mismatch").arg(orientation).arg(index)));
    }
}
void AcceptanceTests::newestOpenWins() {
    QTemporaryDir files; QVERIFY(files.isValid());
    const auto slow=writePng(files.path(),"large.png",Qt::red,QSize(4096,4096));
    const auto final=writePng(files.path(),"final.png",Qt::blue,QSize(7,5));
    QVERIFY(!slow.isEmpty() && !final.isEmpty());
    ViewerController controller;
    controller.open(slow); controller.open(final);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading() && controller.image().size()==QSize(7,5),15000);
    QCOMPARE(controller.image().pixelColor(0,0),QColor(Qt::blue));
    // Exercise event delivery after a superseded decode could have completed.
    QTest::qWait(500);
    QCOMPARE(controller.image().size(),QSize(7,5));
    QCOMPARE(QFileInfo(controller.filePath()).canonicalFilePath(),QFileInfo(final).canonicalFilePath());
}

void AcceptanceTests::explicitOpenDoesNotReuseSameSizeTimestampPixels() {
    QTemporaryDir files; QVERIFY(files.isValid());
    const auto stamp=QDateTime::fromSecsSinceEpoch(1700000000,Qt::UTC);
    const auto path=files.filePath("replacement.png");
    const auto replace=[&](const QColor color) {
        if (writePng(files.path(),"replacement.png",color,QSize(7,5)).isEmpty()) return false;
        QFile file(path);
        if (!file.open(QIODevice::ReadWrite) || file.size()>4096 || !file.resize(4096)) return false;
        return file.setFileTime(stamp,QFileDevice::FileModificationTime);
    };
    QVERIFY(replace(Qt::red));
    ViewerController controller; controller.open(path);
    QTRY_VERIFY2_WITH_TIMEOUT(!controller.loading() && !controller.image().isNull(),qPrintable(controller.status()),10000);
    QCOMPARE(controller.image().pixelColor(0,0),QColor(Qt::red));
    QVERIFY(replace(Qt::blue));
    // Open before delivering watcher notifications. Equal byte size and timestamp
    // are insufficient proof that cached source pixels remain current.
    controller.open(path);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading(),10000);
    QCOMPARE(controller.image().pixelColor(0,0),QColor(Qt::blue));
}
void AcceptanceTests::duplicateBindingRejectedAndSettingsPersist() {
    QString first,second;
    {
        ViewerController controller; controller.resetBindings();
        for (const auto& item : controller.commands()) {
            const auto id=item.toMap().value("id").toString();
            if (id.isEmpty()) continue;
            if (first.isEmpty()) first=id; else { second=id; break; }
        }
        QVERIFY2(!first.isEmpty() && !second.isEmpty(),"Command registry exposes stable IDs");
        QVERIFY(controller.setBinding(first,"Ctrl+Alt+F11"));
        QVERIFY(!controller.setBinding(second,"Ctrl+Alt+F11"));
        QCOMPARE(controller.bindingFor(first),QString("Ctrl+Alt+F11"));
        controller.setBoundaryMode("stop"); controller.setWheelMode("zoom");
    }
    ViewerController restored;
    QCOMPARE(restored.bindingFor(first),QString("Ctrl+Alt+F11"));
    QCOMPARE(restored.boundaryMode(),QString("stop"));
    QCOMPARE(restored.wheelMode(),QString("zoom"));
    restored.resetBindings(); restored.setBoundaryMode("continue"); restored.setWheelMode("navigate");
}

void AcceptanceTests::escapeAndChordPrefixesCannotDisableCommands() {
    QTemporaryDir config; QVERIFY(config.isValid());
    const auto previous=qgetenv("GLANCELOT_CONFIG_DIR");
    qputenv("GLANCELOT_CONFIG_DIR",config.path().toUtf8());
    {
        ViewerController first; first.resetBindings();
        ViewerController stale;
        QVERIFY(!first.setBinding("fullscreen","Escape"));
        QVERIFY(!first.setBinding("fullscreen","Ctrl+O, Ctrl+K"));
        QCOMPARE(first.bindingFor("open"),QString("Ctrl+O"));
        QVERIFY(first.setBinding("fullscreen","Ctrl+Alt+K, Ctrl+Alt+F8"));
        QVERIFY(!first.setBinding("rotate","Ctrl+Alt+K"));
        QVERIFY(!stale.setBinding("rotate","Ctrl+Alt+K")); // persisted map, not stale local copy
        QCOMPARE(stale.bindingFor("rotate"),QString("R"));
    }
    for (const QString bad:{QString("Escape"),QString("Ctrl+O, Ctrl+K")}) {
        QVERIFY(glancelot::updateSettings([&](QJsonObject& object) {
            object["bindings"]=QJsonObject{{"fullscreen",bad},{"open",QString("Ctrl+O")}};
        }).ok());
        ViewerController reopened;
        QCOMPARE(reopened.bindingFor("fullscreen"),QString("F11"));
        QCOMPARE(reopened.bindingFor("open"),QString("Ctrl+O"));
        QVERIFY(reopened.status().contains("default shortcuts"));
    }
    qputenv("GLANCELOT_CONFIG_DIR",previous);
}

void AcceptanceTests::stopAndLoopBoundaries() {
    QTemporaryDir files; QVERIFY(files.isValid());
    const auto a=writePng(files.path(),"image2.png",Qt::red);
    const auto b=writePng(files.path(),"image10.png",Qt::blue);
    QVERIFY(!a.isEmpty() && !b.isEmpty());
    ViewerController controller; controller.setBoundaryMode("stop"); controller.open(a);
    QTRY_VERIFY2_WITH_TIMEOUT(!controller.loading() && !controller.image().isNull(),qPrintable(controller.status()),10000);
    QTRY_COMPARE_WITH_TIMEOUT(controller.fileCount(),2,10000);
    controller.previous(); QTest::qWait(100);
    QCOMPARE(QFileInfo(controller.filePath()).fileName(),QString("image2.png"));
    controller.next();
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(controller.filePath()).fileName(),QString("image10.png"),10000);
    controller.next(); QTest::qWait(100);
    QCOMPARE(QFileInfo(controller.filePath()).fileName(),QString("image10.png"));
    controller.setBoundaryMode("loop"); controller.next();
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(controller.filePath()).fileName(),QString("image2.png"),10000);
    controller.previous();
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(controller.filePath()).fileName(),QString("image10.png"),10000);
}

void AcceptanceTests::boundaryChangeWhileScanPending() {
    QTemporaryDir files; QVERIFY(files.isValid());
    QVERIFY(QDir().mkpath(files.filePath("child")));
    const auto root=writePng(files.path(),"root.png",Qt::red);
    const auto child=writePng(files.filePath("child"),"child.png",Qt::blue);
    QVERIFY(!root.isEmpty() && !child.isEmpty());
    ViewerController controller; controller.setBoundaryMode("continue");
    controller.open(root);
    // No event-loop turn has published the scan result. Changing the preference
    // now must win over the preference captured by the pending scan job.
    controller.setBoundaryMode("stop");
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading() && controller.fileCount()==1,10000);
    QSignalSpy stateChanged(&controller,&ViewerController::stateChanged);
    controller.next();
    QTRY_VERIFY_WITH_TIMEOUT(stateChanged.count()>0 && !controller.loading(),10000);
    QCOMPARE(QFileInfo(controller.filePath()).canonicalFilePath(),QFileInfo(root).canonicalFilePath());
    QCOMPARE(controller.boundaryMode(),QString("stop"));
    controller.setBoundaryMode("continue");
}
void AcceptanceTests::consecutiveNavigationPreservesStepCount() {
    QTemporaryDir files; QVERIFY(files.isValid());
    QString first;
    for(int index=1; index<=5; ++index) {
        const auto path=writePng(files.path(),QString("n%1.png").arg(index),QColor(index*40,0,0));
        QVERIFY(!path.isEmpty()); if(index==1) first=path;
    }
    ViewerController controller; controller.setBoundaryMode("stop"); controller.open(first);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading() && controller.fileCount()==5,10000);
    controller.next(); controller.next(); controller.next();
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(controller.filePath()).fileName(),QString("n4.png"),10000);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading(),10000);
    controller.previous(); controller.previous();
    QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(controller.filePath()).fileName(),QString("n2.png"),10000);
    QTRY_VERIFY_WITH_TIMEOUT(!controller.loading(),10000);
    controller.setBoundaryMode("continue");
}
void AcceptanceTests::folderJumpsAfterExactEmptyVisits() {
    QTemporaryDir media; QVERIFY(media.isValid());
    for (const auto* name : {"1-before", "2-empty", "3-after"}) QVERIFY(QDir().mkpath(media.filePath(name)));
    const auto first=writePng(media.filePath("1-before"),"2.png",Qt::red);
    const auto last=writePng(media.filePath("1-before"),"10.png",Qt::green);
    const auto after=writePng(media.filePath("3-after"),"2.png",Qt::blue);
    QVERIFY(!first.isEmpty() && !last.isEmpty() && !after.isEmpty());
    ViewerController viewer; viewer.setBoundaryMode("stop");
    QCOMPARE(viewer.bindingFor("next-folder"),QString("PgDown"));
    QCOMPARE(viewer.bindingFor("previous-folder"),QString("PgUp"));
    viewer.navigateDirectory(media.path());
    QTRY_VERIFY(!viewer.directoryPending() && QDir::cleanPath(viewer.directory())==media.path());
    QVERIFY(viewer.filePath().isEmpty());
    viewer.trigger("next-folder");
    QTRY_COMPARE(viewer.filePath(),first);
    QTRY_VERIFY(!viewer.loading());
    // Exact visits within a traversal scope must keep it, including image-less folders.
    viewer.navigateDirectory(media.filePath("2-empty"));
    QTRY_VERIFY(!viewer.directoryPending() && QDir::cleanPath(viewer.directory())==media.filePath("2-empty"));
    QCOMPARE(QDir::cleanPath(QString::fromStdU16String(viewer.snapshot().root.u16string())),media.path());
    QVERIFY(viewer.filePath().isEmpty());
    viewer.trigger("previous-folder");
    QTRY_COMPARE(viewer.filePath(),last);
    QTRY_VERIFY(!viewer.loading());
    viewer.navigateDirectory(media.filePath("2-empty"));
    QTRY_VERIFY(!viewer.directoryPending() && viewer.filePath().isEmpty());
    viewer.trigger("next-folder");
    QTRY_COMPARE(viewer.filePath(),after);
    QTRY_VERIFY(!viewer.loading());
    // An explicit jump ignores Stop/Loop, but still cannot wrap the traversal root.
    viewer.setBoundaryMode("loop");
    QSignalSpy changed(&viewer,&ViewerController::stateChanged);
    viewer.trigger("next-folder");
    QTRY_VERIFY(changed.count()>0);
    QCOMPARE(viewer.filePath(),after);
    viewer.navigateDirectory(media.filePath("1-before"));
    QTRY_VERIFY(!viewer.directoryPending() && viewer.filePath()==first);
    QCOMPARE(QDir::cleanPath(QString::fromStdU16String(viewer.snapshot().root.u16string())),media.path());
    QTemporaryDir outside; QVERIFY(outside.isValid());
    viewer.navigateDirectory(outside.path());
    QTRY_VERIFY(!viewer.directoryPending() && QDir::cleanPath(viewer.directory())==outside.path());
    QCOMPARE(QDir::cleanPath(QString::fromStdU16String(viewer.snapshot().root.u16string())),outside.path());
    // Widening from an empty exact visit uses the same worker-only root command.
    viewer.raiseRoot();
    QTRY_VERIFY(viewer.snapshot().root==std::filesystem::path(outside.path().toStdWString()).parent_path());
}
int main(int argc,char** argv) {
    QTemporaryDir preferences;
    qputenv("GLANCELOT_CONFIG_DIR",preferences.path().toUtf8());
    qputenv("APPDATA",preferences.path().toUtf8());
    qputenv("LOCALAPPDATA",preferences.path().toUtf8());
    qputenv("XDG_CONFIG_HOME",preferences.path().toUtf8());
    QGuiApplication application(argc,argv);
    QCoreApplication::setOrganizationName("GlancelotAcceptance");
    QCoreApplication::setApplicationName("GlancelotAcceptance");
    AcceptanceTests tests;
    return QTest::qExec(&tests,argc,argv);
}
#include "acceptance_tests.moc"









