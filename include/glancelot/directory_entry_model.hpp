#pragma once
#include "file_operations.hpp"
#include <QAbstractListModel>
#include <QSet>
#include <QStringList>
#include <QVariant>
#include <memory>

// Lead-frozen FILE-GRID-01 model contract: the mixed file-manager grid (folders + all regular files).
// Image traversal and the filmstrip keep their eligible-image semantics; this model never feeds navigation.
//  * Listing runs on a worker; each request carries a generation and results older than the newest are dropped.
//  * Selection is a set of stable path keys (case-insensitive on Windows), never row indices. A relisting keeps
//    the keys that still exist and drops the rest; anchor and cursor follow the same rule.
//  * A selected row stays selected when another file has taken its name, and a command leaves that one out (seenFiles()).
//  * The model holds no listing while inactive (setActive(false)) and bounds entries via listDirectory's limit.
//  * Activation decisions are reported, not executed: QML calls viewer.navigateDirectory/open itself. Unsupported
//    files are never decoded, thumbnailed or launched.
class DirectoryEntryModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString directory READ directory NOTIFY directoryChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool accessible READ accessible NOTIFY directoryChanged)
    Q_PROPERTY(bool truncated READ truncated NOTIFY directoryChanged)
    // True during a folder's first listing until its definitive order is published; rows may reorder once when it clears.
    Q_PROPERTY(bool arriving READ arriving NOTIFY arrivingChanged)
    // The folder has entries, and all of them were left out as hidden. Only true once a listing has ended, until the next begins.
    Q_PROPERTY(bool hiddenOnly READ hiddenOnly NOTIFY hiddenOnlyChanged)
    Q_PROPERTY(bool sortPending READ sortPending NOTIFY sortStateChanged)   // keys still being read; old order shown
    Q_PROPERTY(bool sortPartial READ sortPartial NOTIFY sortStateChanged)   // budget ended; unread files are last
    Q_PROPERTY(bool metadataPending READ metadataPending NOTIFY sortStateChanged)
    Q_PROPERTY(bool metadataPartial READ metadataPartial NOTIFY sortStateChanged)  // budget ended; unread rows stay unknown
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 selectedBytes READ selectedBytes NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedBytesFormatted READ selectedBytesFormatted NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedSummary READ selectedSummary NOTIFY selectionChanged)
    Q_PROPERTY(int cursorRow READ cursorRow NOTIFY selectionChanged)
    // Another number each time that a selected row begins to stand for an earlier file than its name has now, so that the tiles on
    // screen answer with tileShown(). 0: there is no such row. Only a new number is told.
    Q_PROPERTY(int ticksBehind READ ticksBehind NOTIFY ticksBehindChanged)
    Q_PROPERTY(QString currentImage READ currentImage WRITE setCurrentImage NOTIFY currentImageChanged)
    Q_PROPERTY(quint64 epoch READ epoch NOTIFY epochChanged)
    Q_PROPERTY(QString filterPattern READ filterPattern WRITE setFilterPattern NOTIFY filterChanged)
    Q_PROPERTY(bool filterPersistent READ isFilterPersistent WRITE setFilterPersistent NOTIFY filterChanged)
    Q_PROPERTY(bool hasFilter READ hasFilter NOTIFY filterChanged)
    // F042 type chip: "" shows everything; "folder", "image" or "file" shows only that kind. Combines with the name filter.
    Q_PROPERTY(QString kindFilter READ kindFilter WRITE setKindFilter NOTIFY filterChanged)
public:
    enum Role { NameRole = Qt::UserRole + 1, PathRole, KindRole, LinkRole, HiddenRole, SizeRole, ModifiedRole,
                SelectedRole, CursorRole, CurrentRole,
                // META-ROLES (appended; existing values unchanged). Undefined QVariant while unknown.
                CaptureTimeRole, PixelWidthRole, PixelHeightRole, RatingRole, MetaStateRole,
                OwnRatingRole }; // C2B: the rating inside the file, whatever a sidecar says
    enum SelectMode { Replace, Toggle, Range, ExtendRange };
    Q_ENUM(SelectMode)
    explicit DirectoryEntryModel(QObject* parent = nullptr);
    ~DirectoryEntryModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString directory() const; int count() const; bool loading() const; bool accessible() const; bool truncated() const; bool arriving() const; bool hiddenOnly() const;
    // Lists `directory` asynchronously (newest request wins). Same directory = refresh preserving selection.
    Q_INVOKABLE void setDirectory(const QString& directory);
    Q_INVOKABLE void refresh();
    // Inactive: cancel work and release the listing (grid hidden). Reactivating relists.
    Q_INVOKABLE void setActive(bool active);
    // "name" | "modified" | "size" | "shuffle" | "captured" | "dimensions"; folders stay first in natural order regardless. `seed` is the
    // controller's shuffle seed (ViewerController::sortSeed) so the grid's shuffle matches traversal.
    Q_INVOKABLE void setSort(const QString& key, bool descending, quint64 seed = 1);
    Q_INVOKABLE void setIncludeHidden(bool include);
    // Display path: fill metadata roles for rows [firstRow, lastRow] of the current listing. The range is clamped
    // to the listing and to kMaxMetadataWindow rows (centred on the middle of the request). Each call replaces the
    // previous window: queued rows outside it are cancelled. Only image rows are read; others report metaState
    // "unavailable" without I/O.
    static constexpr int kMaxMetadataWindow = 512;
    Q_INVOKABLE void requestMetadata(int firstRow, int lastRow);
    // Whole-folder key pass with no reorder: the order path's worker, budget, cancellation and fencing. Rows become ready through
    // the same dataChanged batching. Idempotent per listing generation; cleared by setDirectory, setActive(false) and a new listing.
    Q_INVOKABLE void requestAllMetadata();
    bool sortPending() const; bool sortPartial() const; bool metadataPending() const; bool metadataPartial() const;

    // Selection by row (rows are only addresses for the current listing).
    Q_INVOKABLE void select(int row, SelectMode mode = Replace);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void invertSelection();
    int selectedCount() const; int cursorRow() const;
    qint64 selectedBytes() const;
    QString selectedBytesFormatted() const;
    QString selectedSummary() const;
    Q_INVOKABLE QStringList selectedPaths() const;     // listing order
    // For a command that acts on rows: which files they stand for, as a SeenFiles (glancelot/seen_files.hpp). That is the file that a
    // tile's picture was read from, else what the listing had for the name: kind, size and modified time. A selected row stands for
    // the file that was selected until tileShown(). It shares what the model has, so it costs the same for one row and for all.
    Q_INVOKABLE QVariant seenFiles() const;
    // Which file the thumbnail of `path` was read from, of this epoch (ThumbnailService::pictureRead()).
    void pictureRead(const QString& path, quint64 epoch, const glancelot::SeenFile& file);
    // The tile is on screen with its picture, so from now on a selected row stands for that file.
    Q_INVOKABLE void tileShown(const QString& path);
    int ticksBehind() const;
    // The row is selected and stands for an earlier file, so selecting it again is what helps. Can change with ticksBehind.
    Q_INVOKABLE bool standsForEarlier(const QString& path) const;
    Q_INVOKABLE int rowOf(const QString& path) const;  // -1 when absent
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE QString kindAt(int row) const;         // "folder" | "image" | "file" | ""

    // Instant search (F004): case-insensitive substring match across listing names.
    // Returns matching row index or -1 if no match found.
    Q_INVOKABLE int findMatch(const QString& query, int startRow = 0, bool forward = true) const;
    Q_INVOKABLE int matchCount(const QString& query) const;
    Q_INVOKABLE int matchIndex(const QString& query, int row) const;

    // Filtering (FILTER-01 / NAV-05 / UX-02)
    QString filterPattern() const;
    void setFilterPattern(const QString& pattern);
    bool isFilterPersistent() const;
    void setFilterPersistent(bool persistent);
    bool hasFilter() const;
    QString kindFilter() const; void setKindFilter(const QString& kind);
    Q_INVOKABLE void setFilter(const QString& pattern, bool persistent = false);
    Q_INVOKABLE void clearFilter();
    Q_INVOKABLE void toggleFilterPersistence();
    // C2B, the filter by marks: of the photos only these show, by path key (directory_scan::keyFor), and nothing else does. Combines with the
    // other two. Null: no such filter. A later set of the same filter changes the rows in place, so the view and the selection stay. Its
    // owner is CullingController: clearFilter() leaves it alone, and hasFilter counts it.
    void setPhotoPass(std::shared_ptr<const QSet<QString>> keys);
    Q_INVOKABLE QStringList photoPaths() const; // C2B: all photos that the filters leave, in the order of the rows

    QString currentImage() const; void setCurrentImage(const QString& path);
    quint64 epoch() const;
    void invalidate();                                 // content changed on disk; thumbnails must re-request
    // image:// URL; empty for non-image rows so unsupported files never reach the decoder.
    Q_INVOKABLE QString thumbnailSource(int row, int edge) const;
signals:
    void directoryChanged(); void countChanged(); void loadingChanged(); void selectionChanged(); void arrivingChanged();
    void sortStateChanged(); void hiddenOnlyChanged(); void ticksBehindChanged();
    void picturesBehind(); // the listing found other files than some tiles show; thumbnails must re-request
    void currentImageChanged(); void epochChanged(); void filterChanged();
    // Listing failed or the folder became inaccessible; message is user-facing.
    void listingFailed(const QString& message);
private:
    struct Private;
    std::unique_ptr<Private> d;
};
