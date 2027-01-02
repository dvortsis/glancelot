#pragma once
// The one way a web address leaves the app: to the default browser, and only after a press. The app itself requests nothing.
#include "own_parts.hpp"
#include <QDesktopServices>
#include <QLatin1StringView>
#include <QUrl>
#include <functional>

namespace glancelot {
using UrlOpener = std::function<bool(const QUrl&)>;
// Test seam. An empty function stands for QDesktopServices::openUrl.
inline UrlOpener& urlOpener() { static UrlOpener opener; return opener; }
// Only https: an address of another kind could start a program or show a file. False for those, and if the system could not open it.
inline bool openAddress(const QUrl& url) {
    if (!url.isValid() || url.scheme() != QLatin1StringView("https") || url.host().isEmpty()) return false;
    const own_parts::OpeningAProgram opening;
    return urlOpener() ? urlOpener()(url) : QDesktopServices::openUrl(url);
}
}
