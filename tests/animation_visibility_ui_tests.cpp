// ANIMATION-STREAM: through the shipped Main.qml, an animation runs only while its photo can be seen: not behind the grid
// or in a minimised or hidden window, but in a detached pane.
#include "glancelot/animation_controller.hpp"
#include "ui_test_support.hpp"
#include <QFile>

namespace {
constexpr int kWait = 15000;

// Three pictures of 2 x 2 pixels, for 50 ms each.
bool writeGif(const QString& path) {
    QByteArray bytes("GIF89a\2\0\2\0\x80\0\0\0\xFF\0\0\0\xFF", 19);
    for (int n = 0; n < 3; ++n) bytes += QByteArray("\x21\xF9\x04\0\5\0\0\0,\0\0\0\0\2\0\2\0\0\2\2", 20) + (n % 2 ? '\x4C' : '\x44') + QByteArray("\1\0", 2);
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes + ';') == bytes.size() + 1;
}
} // namespace

class AnimationVisibilityUiTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(m_settings.isValid() && qputenv("GLANCELOT_CONFIG_DIR", m_settings.path().toUtf8()));
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void runsOnlyWhileItIsSeen();

private:
    QTemporaryDir m_settings;
};

void AnimationVisibilityUiTests::runsOnlyWhileItIsSeen() {
    QTemporaryDir folder;
    QVERIFY(folder.isValid() && writeGif(folder.filePath("moving.gif")));
    Harness h;
    QVERIFY(h.window);
    auto* animation = h.viewer.animationController();
    int shown = 0;
    connect(animation, &glancelot::AnimationController::currentFrameChanged, this, [&] { ++shown; });
    // Still playing for the user, whether it runs or not.
    const auto runs = [&] {
        const int before = shown;
        return QTest::qWaitFor([&] { return animation->isVisible() && shown > before + 3; }, kWait) && animation->isPlaying();
    };
    const auto stands = [&] {
        if (!QTest::qWaitFor([&] { return !animation->isVisible(); }, kWait)) return false;
        const int before = shown;
        return !QTest::qWaitFor([&] { return shown > before; }, 400) && animation->isPlaying(); // sleep-ok: nothing may happen
    };
    h.viewer.setFilmstripVisible(false);
    h.viewer.open(folder.filePath("moving.gif"));
    QVERIFY(QTest::qWaitFor([&] { return animation->isActive() && animation->frameCount() == 3; }, kWait));
    QVERIFY(runs());

    h.viewer.trigger("grid");
    QVERIFY(QTest::qWaitFor([&] { return flag(h, "gridMode"); }, kWait));
    QVERIFY(stands());
    h.viewer.trigger("grid");
    QVERIFY(runs());

    h.viewer.trigger("view-combined"); // the grid and the photo
    QVERIFY(QTest::qWaitFor([&] { return flag(h, "combinedMode"); }, kWait));
    QVERIFY(runs());
    h.viewer.trigger("view-preview");
    QVERIFY(QTest::qWaitFor([&] { return !flag(h, "combinedMode") && !flag(h, "gridMode"); }, kWait));
    QVERIFY(runs());

    h.window->showMinimized();
    QCOMPARE(h.window->visibility(), QWindow::Minimized);
    QVERIFY(stands());
    h.window->showNormal();
    QVERIFY(runs());
    h.window->hide();
    QVERIFY(stands());
    h.window->show();
    QVERIFY(runs());

    // In a window of its own the photo is seen beside the grid, and the main window doesn't matter.
    QVERIFY(h.monitor.detachPane("preview", h.viewer.displayManager()->displays().first().id));
    QVERIFY(QTest::qWaitFor([&] { return h.canvas() && h.canvas()->window() != h.window; }, kWait));
    if (!flag(h, "gridMode")) h.viewer.trigger("grid");
    QVERIFY(QTest::qWaitFor([&] { return flag(h, "gridMode"); }, kWait));
    QVERIFY(runs());
    h.window->showMinimized();
    QVERIFY(runs());
    h.canvas()->window()->showMinimized();
    QVERIFY(stands());
    h.canvas()->window()->showNormal();
    QVERIFY(runs());
}

QTEST_MAIN(AnimationVisibilityUiTests)
#include "animation_visibility_ui_tests.moc"
