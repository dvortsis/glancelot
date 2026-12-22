#pragma once
// SAFETY-02: the QML engine never loads anything from another computer. ui/ shows file text literally
// (tests/literal_text_ui_tests.cpp checks that); this is the second barrier, for an element that is missed.
//
//  - Network requests: every request the engine would send (images, fonts, QML, XMLHttpRequest, images inside
//    marked-up text) fails before a connection is opened.
//  - URLs the engine resolves (Image.source, Loader.source, imports, FontLoader): only the app's own resources,
//    its image providers and files on this computer are accepted. A file on a network share is refused, except
//    under the folders the app itself was started from, so an install on a share still finds its QML modules.
//
// It does not cover a network-share image inside marked-up text: Qt opens local-file URLs there itself, without
// asking the engine. Photos are not affected: the decoder process opens them, never the QML engine.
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

// True for a file URL that names another computer, in any spelling Qt turns into a \\host\share path.
inline QString slashPath(const QUrl& url) { return url.toLocalFile().replace(QLatin1Char('\\'), QLatin1Char('/')); }
inline bool isNetworkFile(const QUrl& url) { return slashPath(url).startsWith(QLatin1String("//")); }

inline bool engineMayLoad(const QUrl& url, const QStringList& ownFolders) {
    const QString scheme = url.scheme().toLower();
    if (scheme.isEmpty()) return url.host().isEmpty(); // relative; resolved against a URL that passes here too
    if (scheme == QLatin1String("qrc") || scheme == QLatin1String("image")) return true;
    if (scheme != QLatin1String("file")) return false;
    if (!isNetworkFile(url)) return true;
    const QString path = QDir::cleanPath(slashPath(url));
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
