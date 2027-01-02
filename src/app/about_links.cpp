#include "about_links.hpp"
#include "build_info.hpp"
#include "own_parts.hpp"
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFuture>
#include <QGuiApplication>
#include <QSysInfo>
#include <QtConcurrent>
#include <QtQml/qqml.h>

namespace {
// Registered here, not in app/main.cpp, so the app and every test that compiles this unit see the same type (as BuildInfo).
void registerAboutLinks() {
    qmlRegisterSingletonType<AboutLinks>("Glancelot", 1, 0, "AboutLinks",
                                         [](QQmlEngine*, QJSEngine*) -> QObject* { return new AboutLinks; });
}
Q_COREAPP_STARTUP_FUNCTION(registerAboutLinks)

AboutLinks::UrlOpener& urlOpener() {
    static AboutLinks::UrlOpener opener;
    return opener;
}

QString textFile(const QString& id) {
    if (id == QLatin1String("license")) return QStringLiteral(":/about/LICENSE");
    if (id == QLatin1String("notices")) return QStringLiteral(":/about/THIRD_PARTY_NOTICES.md");
    return {};
}
}

AboutLinks::AboutLinks(QObject* parent) : QObject(parent) {}

QString AboutLinks::qtVersion() const { return QString::fromLatin1(qVersion()); }

QString AboutLinks::system() const {
    return QStringLiteral("%1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
}

QString AboutLinks::address(const QString& id) const {
    if (id == QLatin1String("source")) return QStringLiteral("https://github.com/dvortsis/glancelot");
    if (id == QLatin1String("issues")) return QStringLiteral("https://github.com/dvortsis/glancelot/issues");
    if (id == QLatin1String("support")) return QStringLiteral("https://ko-fi.com/dvortsis");
    return {};
}

bool AboutLinks::open(const QString& id) {
    const QString target = address(id);
    if (target.isEmpty()) return false;
    const QUrl url(target);
    const glancelot::own_parts::OpeningAProgram opening;
    return urlOpener() ? urlOpener()(url) : QDesktopServices::openUrl(url);
}

void AboutLinks::copyAddress(const QString& id) {
    const QString target = address(id);
    if (!target.isEmpty()) QGuiApplication::clipboard()->setText(target);
}

QString AboutLinks::details() const {
    const auto& build = glancelot::build::current();
    return QStringLiteral("Glancelot %1\nCommit: %2\nBuild: %3, %4\nQt: %5\nSystem: %6\n")
        .arg(build.version, build.sha, build.kind, build.builtAt, qtVersion(), system());
}

void AboutLinks::copyDetails() { QGuiApplication::clipboard()->setText(details()); }

void AboutLinks::loadText(const QString& id) {
    QtConcurrent::run([path = textFile(id)] {
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
        return QString::fromUtf8(file.readAll());
    }).then(this, [this, id](const QString& text) { emit textLoaded(id, text); });
}

void AboutLinks::setUrlOpener(UrlOpener opener) { urlOpener() = std::move(opener); }
