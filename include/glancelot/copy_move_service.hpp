#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <memory>

namespace glancelot {

// Asynchronous file copy and move queue service (COPY-MOVE-01 / F020 / META-07 / SYS-06).
// Features:
// - Non-blocking background worker queue.
// - Cross-volume moves verify target size/copy before deleting source (META-07).
// - Pause, resume, and cancel lifecycle controls.
// - Bounded chunked I/O transfer with real-time byte and item progress.
// - Collision policies: RenameBoth, Overwrite, Skip, KeepNames.
// - Clipboard Cut / Copy / Paste routing (Ctrl+X, Ctrl+C, Ctrl+V).
class CopyMoveService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(int totalItems READ totalItems NOTIFY progressChanged)
    Q_PROPERTY(int completedItems READ completedItems NOTIFY progressChanged)
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY progressChanged)
    Q_PROPERTY(qint64 transferredBytes READ transferredBytes NOTIFY progressChanged)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString currentItem READ currentItem NOTIFY progressChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY progressChanged)
    Q_PROPERTY(bool hasClipboardTargets READ hasClipboardTargets NOTIFY clipboardChanged)
    Q_PROPERTY(QString clipboardMode READ clipboardMode NOTIFY clipboardChanged)

public:
    enum class TransferMode {
        Copy,
        Move
    };
    Q_ENUM(TransferMode)

    enum class CollisionPolicy {
        Skip,
        Overwrite,
        RenameBoth,
        KeepNames   // only for confirmTransfer: as RenameBoth, but what would only share an .xmp file with another photo keeps its name
    };
    Q_ENUM(CollisionPolicy)

    explicit CopyMoveService(QObject* parent = nullptr);
    ~CopyMoveService() override;

    bool active() const;
    bool paused() const;
    int totalItems() const;
    int completedItems() const;
    qint64 totalBytes() const;
    qint64 transferredBytes() const;
    qreal progress() const;
    QString currentItem() const;
    QString statusMessage() const;

    // Clipboard integration
    bool hasClipboardTargets() const;
    QString clipboardMode() const;
    QStringList clipboardTargets() const;

    Q_INVOKABLE quint64 enqueueTransfer(const QStringList& sourcePaths,
                                       const QString& destinationDirectory,
                                       glancelot::CopyMoveService::TransferMode mode,
                                       glancelot::CopyMoveService::CollisionPolicy collision = glancelot::CopyMoveService::CollisionPolicy::RenameBoth);

    // scope: "file" | "asset" | "sidecars". Summary as planScoped, plus collisions [{path, target, requestedBy}] and, from B2, replaceFate
    // "trash" | "permanent" per the trash probe. confirmTransfer executes exactly the snapshotted list; one collision policy per plan.
    // A collision with `sharedWith` has no name that is taken: the files named there would read the same .xmp file. `ratings` names that
    // file when it isn't the one that comes, and `arriving` is there when they come from different folders in one command (ASSET-GROUP).
    // seen: a SeenFiles (glancelot/seen_files.hpp) of the files the person saw under these paths, or nothing; as in planScoped.
    Q_INVOKABLE quint64 planTransfer(const QStringList& sourcePaths, const QString& destinationDirectory,
                                     glancelot::CopyMoveService::TransferMode mode, const QString& scope, const QVariant& seen = {});
    Q_INVOKABLE bool confirmTransfer(quint64 id, glancelot::CopyMoveService::CollisionPolicy collision,
                                     bool permanentReplaceConsent = false);

    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void cancel();

    // Clipboard cut/copy/paste
    Q_INVOKABLE void markCut(const QStringList& paths);
    Q_INVOKABLE void markCopy(const QStringList& paths);
    Q_INVOKABLE void pasteTo(const QString& destinationDirectory);
    Q_INVOKABLE void clearClipboard();

signals:
    void activeChanged();
    void pausedChanged();
    void progressChanged();
    void clipboardChanged();
    void itemStarted(const QString& sourcePath, const QString& destPath);
    void itemFinished(const QString& sourcePath, const QString& destPath, bool success, const QString& error);
    void batchFinished(quint64 batchId, int successfulCount, int failedCount);
    void pathsMutated(const QStringList& sourcePaths, const QStringList& destPaths, bool isMove);
    void transferPlanReady(quint64 id, const QVariantMap& summary);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace glancelot
