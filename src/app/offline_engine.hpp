#pragma once
// SAFETY-02: a second barrier so the QML engine cannot load anything from the network. Two parts: a network manager
// that refuses every request, and a URL check that accepts only the app's own resources and files on this computer.
// Files under the folders the app was started from are accepted too. The decoder process opens photos, not the engine.
#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlEngine>
#include <QQmlNetworkAccessManagerFactory>
#include <QStringList>
#include <QUrl>
#include <atomic>

namespace glancelot::detail {

class RefusedReply final : public QNetworkReply {
public:
    RefusedReply(QNetworkAccessManager::Operation operation, const QNetworkRequest& request, QObject* parent) : QNetworkReply(parent) {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        setError(ContentAccessDenied, QStringLiteral("Glancelot does not use the network."));
        open(QIODevice::ReadOnly);
        setFinished(true);
        QMetaObject::invokeMethod(this, [this] { emit errorOccurred(error()); emit finished(); }, Qt::QueuedConnection);
    }
    void abort() override {}
protected:
    qint64 readData(char*, qint64) override { return -1; }
};

// The engine calls create() from its own loader threads as well as the GUI thread.
class OfflineAccessFactory final : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager* create(QObject* parent) override { return new Manager(parent, refused); }
    int refusals() const { return refused.load(); }
private:
    class Manager final : public QNetworkAccessManager {
    public:
        Manager(QObject* parent, std::atomic_int& refused) : QNetworkAccessManager(parent), refused(refused) {}
    protected:
        QNetworkReply* createRequest(Operation operation, const QNetworkRequest& request, QIODevice*) override {
            ++refused;
            return new RefusedReply(operation, request, this);
        }
    private:
        std::atomic_int& refused;
    };
    std::atomic_int refused{};
};

inline QString slashPath(const QUrl& url) { return url.toLocalFile().replace(QLatin1Char('\\'), QLatin1Char('/')); }

// On Windows only a drive-letter path counts as local.
inline bool isLocalPath(const QString& path) {
#ifdef Q_OS_WIN
    return path.size() >= 3 && path[0].unicode() < 0x80 && path[0].isLetter() && path[1] == u':' && path[2] == u'/';
#else
    return !path.startsWith(QLatin1String("//"));
#endif
}

inline bool engineMayLoad(const QUrl& url, const QStringList& ownFolders) {
    const QString scheme = url.scheme().toLower();
    if (scheme.isEmpty()) return url.host().isEmpty(); // relative; resolved against a URL that passes here too
    if (scheme == QLatin1String("qrc") || scheme == QLatin1String("image")) return true;
    if (scheme != QLatin1String("file")) return false;
    const QString decoded = slashPath(url);
    const QString path = QDir::cleanPath(decoded);
    if (isLocalPath(decoded) && isLocalPath(path)) return true;
    for (const QString& folder : ownFolders)
        if (path.startsWith(QDir::cleanPath(folder) + QLatin1Char('/'), Qt::CaseInsensitive)) return true;
    return false;
}

class OfflineUrlInterceptor final : public QQmlAbstractUrlInterceptor {
public:
    QUrl intercept(const QUrl& url, DataType) override { return engineMayLoad(url, ownFolders) ? url : QUrl(); }
private:
    const QStringList ownFolders{QCoreApplication::applicationDirPath(), QLibraryInfo::path(QLibraryInfo::QmlImportsPath)};
};

inline OfflineAccessFactory& offlineAccessFactory() {
    static OfflineAccessFactory factory;
    return factory;
}

// Call once per engine, before it loads anything. The engine owns neither object; both outlive it and are thread-safe.
inline void installOfflineEngine(QQmlEngine& engine) {
    static OfflineUrlInterceptor interceptor;
    engine.setNetworkAccessManagerFactory(&offlineAccessFactory());
    engine.addUrlInterceptor(&interceptor);
}

} // namespace glancelot::detail
