#pragma once
// The one way a web address leaves the app: to the default browser, and only after a press. The app itself requests nothing.
#include "own_parts.hpp"
#include <QDesktopServices>
#include <QUrl>
#include <functional>

namespace glancelot {
using UrlOpener = std::function<bool(const QUrl&)>;
// Test seam. An empty function stands for QDesktopServices::openUrl.
inline UrlOpener& urlOpener() { static UrlOpener opener; return opener; }
// False if the system could not open it.
inline bool openAddress(const QUrl& url) {
    const own_parts::OpeningAProgram opening;
    return urlOpener() ? urlOpener()(url) : QDesktopServices::openUrl(url);
}
}
