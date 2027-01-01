#pragma once
// D2: the capability model with everything that fills it. One builder per section: each sends its whole section again when one of its
// facts changes. Interface thread only; what can block runs elsewhere (capability_probes.hpp). Contract: docs/contracts/CAPABILITY.md.
#include "capability_probes.hpp"
#include "glancelot/capability_model.hpp"
#include "glancelot/display_manager.hpp"
#include <QHash>
#include <QSet>
#include <QTimer>
#include <functional>
#include <memory>

class QQuickWindow;
class ViewerController;

namespace glancelot {
namespace detail { struct IoJobLease; }

// What the main window is drawn with.
struct RendererFacts { QString name; bool software{}; };

class CapabilityService : public CapabilityModel {
    Q_OBJECT
    Q_PROPERTY(int referenceWindowDeadline READ referenceWindowDeadline CONSTANT)
public:
    // The defaults are what the app uses; the tests replace what they can't have for real.
    struct Options {
        QString decoder;                    // empty: the one beside the app
        int askAfterPhotoMs = 1000;         // the first photo is on screen by then
        int askAfterStartMs = 3000;         // without a photo
        int decoderDeadlineMs = 5000;
        int sourceDeadlineMs = 2000;
        int sourcePatienceMs = 1000;        // for a free place among the reads; then the question goes ahead without one
        int profileRetryMs = 500;           // twice as long each time
        std::function<detail::SourceFacts(const QString&)> lookAtSource = detail::lookAtSource; // on a thread
        std::function<SecondaryWindowFacts()> windowFacts;
        std::function<QList<DisplayInfo>()> displays;
    };
    // `viewer` and its display manager must live longer than this.
    explicit CapabilityService(ViewerController& viewer, Options options, QObject* parent = nullptr);
    explicit CapabilityService(ViewerController& viewer, QObject* parent = nullptr);
    ~CapabilityService() override;

    // The main window: its screen and what draws it. It must go before this object does.
    void setWindow(QQuickWindow* window);
    // The reference window didn't appear in time. That holds until the app ends.
    Q_INVOKABLE void referenceWindowFailed();
    int referenceWindowDeadline() const { return kReferenceWindowExposeDeadlineMs; }

    // This display system and this installation, as far as the system tells.
    static SecondaryWindowFacts currentWindowFacts();

private:
    void publish(CapabilitySection section, const QString& scope, QList<CapabilityItem> items);
    void publishDecoder(const std::optional<detail::DecoderFacts>& facts, const QString& reason);
    void publishColour();
    void publishDisplay();
    void publishSource(const std::optional<detail::SourceFacts>& facts, const QString& reason);
    void ask();
    void askForProfiles();
    void retryProfiles();
    void followFolder();
    void lookAtFolder(bool waitedLong = false);
    void endQuestion();
    bool silent(const QString& scope) const;
    QList<DisplayInfo> displays() const;
    void setRenderer(const RendererFacts& facts);

    ViewerController& m_viewer;
    Options m_options;
    quint64 m_revision{};
    detail::DetachedWork m_work{this};
    // Decoder: asked once.
    std::unique_ptr<detail::DecoderProbe> m_decoder;
    QTimer m_askTimer;
    bool m_asked{};
    // Display
    std::optional<RendererFacts> m_renderer;
    bool m_referenceFailed{};
    QHash<QString, QString> m_profiles;     // by the system's name of the screen: the name of its colour profile, empty if none was found
    bool m_askingProfiles{}, m_profilesChanged{};
    QTimer m_profileRetry;
    int m_profileTries{};
    // Source: one question at a time. A newer folder takes the place of the one that waits.
    QString m_folder, m_scope;              // the folder and its key
    quint64 m_question{}, m_lastQuestion{}; // 0: nothing is asked
    QString m_questionScope;
    bool m_folderWaits{}, m_askedAgain{};   // the second: a late answer has led to another question about this folder
    std::shared_ptr<detail::IoJobLease> m_lease;
    QTimer m_sourceDeadline, m_sourcePatience;
    QSet<QString> m_silent;                 // keys of folders whose question hasn't come back. Each holds a thread, so they are few
};
}
