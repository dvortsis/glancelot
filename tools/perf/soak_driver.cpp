// F4: lets tools/perf/soak.py drive the app as it ships. Qt loads this plugin into the app because of QT_QPA_GENERIC_PLUGINS; the app
// has no code for it, and it is never installed. It runs soak_driver.qml in the app's own QML engine once the main window is there.
#include <QFile>
#include <QGenericPlugin>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSaveFile>
#include <QTimer>
#include <QVariantMap>
#include <cstring>
#include <memory>
#include <vector>

class SoakDriver final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap plan MEMBER plan CONSTANT)
public:
    explicit SoakDriver(const QString& planFile) {
        QFile file(planFile);
        if (file.open(QIODevice::ReadOnly)) plan = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
        connect(&search, &QTimer::timeout, this, &SoakDriver::attach);
        // The plugin is made while the application object still is.
        QMetaObject::invokeMethod(this, [this] { search.start(100); }, Qt::QueuedConnection);
    }
    // False when the script is just reading the last one; the next call brings it up to date.
    Q_INVOKABLE bool save(const QVariantMap& progress) const {
        QSaveFile file(plan.value("progress").toString());
        return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(QJsonObject::fromVariantMap(progress)).toJson()) > 0 && file.commit();
    }
    Q_INVOKABLE QObject* find(const QString& name) const {
        auto* found = window ? window->findChild<QObject*>(name) : nullptr;
        if (found) QQmlEngine::setObjectOwnership(found, QQmlEngine::CppOwnership);
        return found;
    }
    // The fault mode. Written to, so that the memory is really in use.
    Q_INVOKABLE void leak(double bytes) {
        if (bytes < 1) return;
        leaked.push_back(std::make_unique<char[]>(size_t(bytes)));
        std::memset(leaked.back().get(), 0x5a, size_t(bytes));
    }

private:
    void attach() {
        for (auto* each : QGuiApplication::topLevelWindows()) {
            auto* candidate = qobject_cast<QQuickWindow*>(each);
            auto* engine = candidate ? qmlEngine(candidate) : nullptr;
            if (!engine || !candidate->isVisible() || !candidate->property("gridMode").isValid()) continue;
            search.stop();
            window = candidate;
            auto* context = new QQmlContext(engine->rootContext(), candidate);
            context->setContextProperty("soak", this);
            context->setContextProperty("win", candidate);
            QFile source(plan.value("driver").toString());
            auto* component = new QQmlComponent(engine, candidate);
            if (source.open(QIODevice::ReadOnly)) component->setData(source.readAll(), {});
            if (auto* driver = component->create(context)) driver->setParent(candidate);
            else save({{"errors", QStringList{component->errorString()}}, {"done", true}});
            return;
        }
    }
    QVariantMap plan;
    QTimer search;
    QQuickWindow* window{};
    std::vector<std::unique_ptr<char[]>> leaked;
};

class SoakPlugin final : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "soak_driver.json")
public:
    QObject* create(const QString&, const QString&) override {
        const auto planFile = qEnvironmentVariable("GLANCELOT_SOAK_PLAN");
        qunsetenv("QT_QPA_GENERIC_PLUGINS"); // not for the app's own child processes
        return planFile.isEmpty() ? nullptr : new SoakDriver(planFile);
    }
};
#include "soak_driver.moc"
