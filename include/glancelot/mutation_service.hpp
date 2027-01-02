#pragma once
#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

namespace glancelot {

// Mutation service (RENAME-01 / F018 / SYS-06):
// Provides safe, atomic in-browser file and folder renaming and new folder creation.
//
// Validation rules:
// - Rejects empty or whitespace-only names.
// - Rejects illegal filesystem characters (\ / : * ? " < > |) and ASCII control characters (< 32).
// - Rejects Windows reserved device names (CON, PRN, AUX, NUL, COM1..9, LPT1..9) with or without extensions.
// - Rejects trailing periods and trailing spaces on Windows.
// - Enforces 255 character component length limit.
//
// Collision & Case-only rules:
// - Live validation checks whether parentDirectory/newName already exists.
// - If currentPath is supplied and matches newName case-insensitively, it is treated as a valid
//   case-only rename of the existing item rather than a collision.
//
// State reconciliation:
// - On successful rename, emits pathRenamed(oldPath, newPath).
// - On successful folder creation, emits folderCreated(folderPath).
class MutationService : public QObject {
    Q_OBJECT
public:
    explicit MutationService(QObject* parent = nullptr);
    ~MutationService() override;

    // Checks whether `name` is a syntactically valid single filename or folder name.
    static bool isValidFileName(const QString& name, QString* error = nullptr);

    // Live validation for UI: checks syntax and collisions in `parentDirectory`.
    // If `currentPath` is supplied and points to the item being renamed, a case-only
    // rename of the same item is permitted rather than flagged as an existing collision.
    // Returns QVariantMap:
    //   "valid": bool
    //   "error": QString (empty if valid)
    //   "isCaseOnly": bool (true if this is a valid case-only rename)
    Q_INVOKABLE QVariantMap validateTargetName(const QString& parentDirectory,
                                             const QString& newName,
                                             const QString& currentPath = QString()) const;

    // Suggests an unused folder name in `parentDirectory` starting from `baseName`.
    // E.g. "New Folder", "New Folder (2)", etc.
    Q_INVOKABLE QString suggestNewFolderName(const QString& parentDirectory,
                                            const QString& baseName = QStringLiteral("New Folder")) const;

    // Renames `sourcePath` (file or folder) to `newName`.
    // Performs validation, case-only handling, and atomic filesystem rename.
    // Returns QVariantMap:
    //   "success": bool
    //   "oldPath": QString
    //   "newPath": QString
    //   "error": QString
    // Emits pathRenamed(oldPath, newPath) on success.
    Q_INVOKABLE QVariantMap renamePath(const QString& sourcePath, const QString& newName);

    // scope: "file" | "sidecars" | "asset". Summary: renames [{from, to}], collisions, excluded. Asset scope returns a refusal until B2 lands.
    // "sidecars": the file's own .xmp files get the new name with it, or none of them does (docs/contracts/ASSET-GROUP.md). When they can't,
    // the summary has `sidecarProblem`, the text that says why. The first row of renameFinished is always the file's.
    // seen: a SeenFiles (glancelot/seen_files.hpp) of the file the person saw under this path, or nothing. Another file by now isn't
    // renamed: the summary then has `error`.
    Q_INVOKABLE quint64 planRename(const QString& sourcePath, const QString& newName, const QString& scope, const QVariant& seen = {});
    Q_INVOKABLE bool confirmRename(quint64 id);

    // Creates a new folder named `folderName` inside `parentDirectory`.
    // Returns QVariantMap:
    //   "success": bool
    //   "path": QString
    //   "error": QString
    // Emits folderCreated(path) on success.
    Q_INVOKABLE QVariantMap createFolder(const QString& parentDirectory, const QString& folderName);

    // The same on a worker, and recorded in the operation journal, which the calls that return a result at once never do. The answer
    // is folderFinished(id, result) with createFolder's result; folderCreated comes first when there is a new folder, whoever still
    // waits. 0 when one is still being created. When it couldn't be recorded nothing was created, the result has "unrecorded": true
    // and the notice as its error, and asking again for the same folder creates it without a record.
    Q_INVOKABLE quint64 startCreateFolder(const QString& parentDirectory, const QString& folderName);

signals:
    void pathRenamed(const QString& oldPath, const QString& newPath);
    void folderCreated(const QString& folderPath);
    void folderFinished(quint64 id, const QVariantMap& result);
    void renamePlanReady(quint64 id, const QVariantMap& summary);
    void renameFinished(quint64 id, const QVariantList& results);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace glancelot
