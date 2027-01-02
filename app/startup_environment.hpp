#pragma once
#include "glancelot/settings_recovery.hpp"

namespace glancelot::startup {
struct OriginalConfig {
    bool useDefault{true};
    QString overrideDirectory;
};
// Make it before any thread starts: on Linux, a thread that reads the environment while a variable is added can crash. End it once the
// QML engine is made, because Qt reads both variables only then; so no program that the app opens gets them.
// Since Qt 6.8 a collection of QML memory runs in slices with the app's own work in between, and in 6.8.3 it can then free objects that
// are still in use (QTBUG-152364, QTBUG-152994): QV4_GC_TIMELIMIT=0 makes each run in one go. JavaScript that Qt compiles while the app
// runs can lose a value during a collection as well: QV4_FORCE_INTERPRETER=1 leaves that compiler out.
// A value that is set already stays. Tests get both from cmake/TestLabels.cmake.
class QmlEngineSettings {
public:
    QmlEngineSettings();
    ~QmlEngineSettings();
    Q_DISABLE_COPY_MOVE(QmlEngineSettings)
private:
    bool limit_{},interpreter_{}; // set here
};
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
