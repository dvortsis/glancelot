// WINDOW-START-COST: what opening the window makes, counted, so that a slower start shows on every machine in the same way.
#include "ui_test_support.hpp"
#include "glancelot/command_registry.hpp"
#include <QMutex>
#include <QSet>
#include <QThread>
#include <QTranslator>
#include <QtCore/private/qhooks_p.h>
#include <algorithm>
#include <memory>

namespace {
QMutex liveLock;
QSet<QObject*> live;
void objectMade(QObject* object) { QMutexLocker lock(&liveLock); live.insert(object); }
void objectGone(QObject* object) { QMutexLocker lock(&liveLock); live.remove(object); }

QString fileOf(const QQmlContext* context) { return context->baseUrl().fileName(); }
QQmlContext* contextOf(QObject* object) {
    for (QObject* at = object; at; at = at->parent()) if (QQmlContext* context = qmlContext(at)) return context;
    if (auto* item = qobject_cast<QQuickItem*>(object))
        for (QQuickItem* at = item->parentItem(); at; at = at->parentItem()) if (QQmlContext* context = qmlContext(at)) return context;
    return nullptr;
}
// The objects by the component that Main.qml itself uses, the largest number first.
QString byComponent(const QSet<QObject*>& objects) {
    QHash<QString, int> parts;
    for (QObject* object : objects) {
        if (object->thread() != QThread::currentThread()) continue;
        QString part = QStringLiteral("no component");
        if (QQmlContext* context = contextOf(object)) {
            part = QStringLiteral("Main.qml");
            for (QQmlContext* at = context; at && !fileOf(at).isEmpty() && fileOf(at) != "Main.qml"; at = at->parentContext()) part = fileOf(at);
        }
        ++parts[part];
    }
    QStringList names = parts.keys(), lines;
    std::sort(names.begin(), names.end(), [&](const QString& a, const QString& b) { return parts[a] != parts[b] ? parts[a] > parts[b] : a < b; });
    for (const QString& name : std::as_const(names)) lines << QStringLiteral("%1 %2").arg(parts[name]).arg(name);
    return lines.join(", ");
}

// An icon of ui/UiIcon.qml, whatever its type is called in the meta-object.
bool isIcon(const QObject* object) { return object->metaObject()->indexOfProperty("paths") >= 0 && object->metaObject()->indexOfProperty("lineWidth") >= 0; }
QList<QObject*> animationsOf(const QObject* icon) {
    QList<QObject*> found;
    for (QObject* one : icon->findChildren<QObject*>()) if (one->inherits("QQuickAbstractAnimation")) found << one;
    return found;
}

// Counts how often the name of a command is asked for, and can give one command another name.
struct Names final : QTranslator {
    mutable int asked = 0;
    QString rotate;
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (qstrcmp(context, "Commands") != 0) return {};
        ++asked;
        return qstrcmp(source, "Rotate view clockwise") == 0 ? rotate : QString();
    }
    bool isEmpty() const override { return false; }
};
QVariantMap command(const ViewerController& viewer, const QString& id) {
    for (const auto& row : viewer.commands()) if (row.toMap().value("id").toString() == id) return row.toMap();
    return {};
}
}

class WindowStartUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    Names names;
    std::unique_ptr<Harness> h;
    int askedAtStart = 0, objectsAtStart = 0, iconsAtStart = 0, idleAnimations = 0;
    QString components;
private slots:
    void initTestCase() {
        QVERIFY(config.isValid()); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QVERIFY(QCoreApplication::installTranslator(&names));
        qtHookData[QHooks::RemoveQObject] = reinterpret_cast<quintptr>(&objectGone);
        qtHookData[QHooks::AddQObject] = reinterpret_cast<quintptr>(&objectMade);
        h = std::make_unique<Harness>();
        askedAtStart = names.asked;
        qtHookData[QHooks::AddQObject] = 0; // looking for an object's component can make one
        {
            QMutexLocker lock(&liveLock); // nothing goes away meanwhile
            objectsAtStart = int(live.size());
            components = byComponent(live);
            for (const QObject* object : std::as_const(live)) if (object->thread() == QThread::currentThread() && isIcon(object)) {
                ++iconsAtStart;
                if (object->property("name").toString() != "spinner") idleAnimations += int(animationsOf(object).size());
            }
        }
        qtHookData[QHooks::RemoveQObject] = 0;
        QVERIFY(h->window);
    }
    void cleanupTestCase() { h.reset(); QCoreApplication::removeTranslator(&names); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    // The window, Settings and the list of shortcuts each go through all commands. While the list was made anew for each of their steps,
    // opening the window asked for about a hundred thousand names.
    void theCommandListIsMadeOnceForTheWindow() {
        const int commands = int(glancelot::commandRegistry().size());
        qInfo("%d names asked for, %d commands", askedAtStart, commands);
        QVERIFY2(askedAtStart >= commands, qPrintable(QString::number(askedAtStart))); // it was counted at all
        QVERIFY2(askedAtStart <= 3 * commands, qPrintable(QStringLiteral("%1 names for %2 commands").arg(askedAtStart).arg(commands)));
        names.asked = 0;
        for (int read = 0; read < 10; ++read) h->viewer.commands();
        QCOMPARE(names.asked, 0);
    }
    void theCommandListFollowsTheShortcuts() {
        const QString before = command(h->viewer, "rotate").value("binding").toString();
        QVERIFY(h->viewer.setBinding("rotate", "Ctrl+Alt+Shift+F9"));
        QCOMPARE(command(h->viewer, "rotate").value("binding").toString(), QString("Ctrl+Alt+Shift+F9"));
        QCOMPARE(command(h->viewer, "rotate").value("steps").toStringList(), QStringList{"Ctrl+Alt+Shift+F9"});
        h->viewer.resetBindings();
        QCOMPARE(command(h->viewer, "rotate").value("binding").toString(), before);
    }
    void theCommandListFollowsTheLanguage() {
        const QString before = command(h->viewer, "rotate").value("label").toString();
        names.rotate = "Drehen";
        QCoreApplication::removeTranslator(&names);
        QVERIFY(QCoreApplication::installTranslator(&names));
        QCOMPARE(command(h->viewer, "rotate").value("label").toString(), QString("Drehen"));
        names.rotate.clear();
        QCoreApplication::removeTranslator(&names);
        QCOMPARE(command(h->viewer, "rotate").value("label").toString(), before);
        QVERIFY(QCoreApplication::installTranslator(&names));
    }
    // Everything that Main.qml declares is made before the window shows, also dialogs that nobody opens. When this is over the limit, look
    // for the component that has grown in the message. Make what a person doesn't see at the start on first use, or raise the limit and say
    // in the pull request what the objects are for. There were 21,800 before batch 22 and 27,900 with batch 25, when every icon still had two animations.
    void theWindowIsMadeOfALimitedNumberOfObjects() {
        constexpr int kMostObjects = 30000;
        const QString found = QStringLiteral("%1 objects, at most %2: %3").arg(objectsAtStart).arg(kMostObjects).arg(components);
        qInfo("%s", qPrintable(found));
        QVERIFY2(objectsAtStart > 10000, qPrintable(found)); // they were counted at all
        QVERIFY2(objectsAtStart <= kMostObjects, qPrintable(found));
    }
    // Every icon used to have the two animations of a spinner.
    void onlyASpinnerHasAnAnimation() {
        const QString found = QStringLiteral("%1 icons, and those that aren't a spinner have %2 animations").arg(iconsAtStart).arg(idleAnimations);
        qInfo("%s", qPrintable(found));
        QVERIFY2(iconsAtStart > 100, qPrintable(found)); // they were counted at all
        QVERIFY2(idleAnimations == 0, qPrintable(found));
    }
    void anIconTurnsWhileItIsASpinner() {
        QQmlComponent component(&h->engine, QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/UiIcon.qml")));
        QQuickItem place; // without a parent an item that was hidden never counts as visible again
        for (const bool first : {false, true}) { // it becomes a spinner, or is one from the start
            std::unique_ptr<QObject> icon(component.createWithInitialProperties({{"name", first ? "spinner" : "check"}}));
            QVERIFY2(icon, qPrintable(component.errorString()));
            qobject_cast<QQuickItem*>(icon.get())->setParentItem(&place);
            const auto running = [&] {
                const auto all = animationsOf(icon.get());
                return int(std::count_if(all.begin(), all.end(), [](const QObject* one) { return one->property("running").toBool(); }));
            };
            QCOMPARE(running(), first ? 1 : 0);
            icon->setProperty("name", "spinner"); QCOMPARE(running(), 1);
            icon->setProperty("visible", false); QCOMPARE(running(), 0);
            icon->setProperty("visible", true); QCOMPARE(running(), 1);
            icon->setProperty("rotation", 40.0);
            icon->setProperty("name", "check"); QCOMPARE(running(), 0);
            QCOMPARE(icon->property("rotation").toDouble(), 0.0); // what takes the place of a spinner stands upright
            icon->setProperty("name", "spinner"); QCOMPARE(running(), 1);
            QCOMPARE(int(animationsOf(icon.get()).size()), 2); // they aren't made again each time
        }
    }
};
QTEST_MAIN(WindowStartUiTests)
#include "window_start_ui_tests.moc"
