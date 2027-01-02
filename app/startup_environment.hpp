#pragma once
#include "glancelot/settings_recovery.hpp"

namespace glancelot::startup {
struct OriginalConfig {
    bool useDefault{true};
    QString overrideDirectory;
};
// Call before the first QML engine, and before any thread starts. Since Qt 6.8 a collection of QML memory runs in slices with the
// app's own work in between, and in 6.8.3 it can then free objects that are still in use (QTBUG-152364, QTBUG-152994). A limit of 0
// makes each collection run in one go, as before 6.8. A value that is set already stays. Tests get it from cmake/TestLabels.cmake.
void collectQmlMemoryInOneGo();
// Capture before redirection; resolve defaults only after application metadata.
OriginalConfig captureOriginalConfig();
QString resolveOriginalConfig(const OriginalConfig&);
bool setConfigOverride(const QString&); // Unicode-preserving process-local setter
struct SafeEnvironment {
    recovery::Status status;
    recovery::Context context;
    QString requestedBackend; // a request, never proof of the actual RHI device
};
// Must precede QCore/QGuiApplication and all settings/session/theme/layout owners.
// Optional parent is a private test seam; the viewer uses the system TEMP root.
SafeEnvironment prepareSafeEnvironment(const QString& temporaryParent = {});
}
