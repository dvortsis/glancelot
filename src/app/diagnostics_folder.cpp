#include "diagnostics_folder.hpp"
#include "diagnostics.hpp"
#include "glancelot/platform_integration.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFuture>
#include <QtConcurrent>
#include <QtQml/qqml.h>
#include <filesystem>
#include <system_error>

namespace fs = std::filesystem;

namespace {
enum class Outcome { Opened, NothingRecorded, Failed };

// Registered here, not in app/main.cpp, so the app and every test that compiles this unit see the same type (as BuildInfo).
void registerDiagnosticsFolder() {
    qmlRegisterSingletonType<DiagnosticsFolder>("Glancelot", 1, 0, "DiagnosticsFolder",
                                                [](QQmlEngine*, QJSEngine*) -> QObject* { return new DiagnosticsFolder; });
}
Q_COREAPP_STARTUP_FUNCTION(registerDiagnosticsFolder)

fs::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return fs::path(QDir::toNativeSeparators(path).toStdWString());
#else
    return fs::path(QFile::encodeName(path).constData());
#endif
}

// The lock files are empty helpers, so only a file with something in it counts. A folder that can't be listed is a
// failure, not an empty one.
Outcome look(const QString& directory) {
    if (directory.isEmpty()) return Outcome::NothingRecorded;
    std::error_code error;
    fs::directory_iterator entry(nativePath(directory), error);
    if (error == std::errc::no_such_file_or_directory) return Outcome::NothingRecorded;
    if (error) return Outcome::Failed;
    for (const fs::directory_iterator end; entry != end; entry.increment(error)) {
        std::error_code ignored;
        if (entry->is_regular_file(ignored) && entry->file_size(ignored) > 0 && !ignored) return Outcome::Opened;
        if (error) return Outcome::Failed;
    }
    return error ? Outcome::Failed : Outcome::NothingRecorded;
}
}

DiagnosticsFolder::DiagnosticsFolder(QObject* parent)
    : QObject(parent), directory(glancelot::diagnostics::folder()), opener(glancelot::PlatformIntegration::revealInFileManagerAndWait) {}

void DiagnosticsFolder::open() {
    if (running) return;
    running = true;
    QtConcurrent::run([directory = directory, opener = opener] {
        const Outcome found = look(directory);
        return found == Outcome::Opened && !opener(directory) ? Outcome::Failed : found;
    }).then(this, [this, path = QDir::toNativeSeparators(directory)](Outcome outcome) {
        running = false;
        switch (outcome) {
        case Outcome::Opened: emit opened(); break;
        case Outcome::NothingRecorded: emit nothingRecorded(); break;
        case Outcome::Failed: emit openFailed(path); break;
        }
    });
}
