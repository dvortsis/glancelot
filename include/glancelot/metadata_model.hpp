#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QList>
#include <QVariantMap>
#include <array>
#include <memory>

namespace glancelot {

struct MetadataItem {
    QString key;
    QString label;
    QString value;
    QString rawValue;
    QString category; // "Summary", "Camera", "Image", "GPS", "IPTC", "Raw"
};

// META-01-FULL: one tag as the file has it. The texts are cut and cleaned for display (src/app/display_text.hpp).
struct RawTag {
    enum class Block : quint8 { Exif, Iptc, Xmp, Text }; // Text: the text fields of a PNG
    Block block = Block::Exif;
    int number = -1;  // EXIF: the tag. IPTC: the record times 256 plus the dataset
    QString name;     // EXIF: the directory, such as "IFD0". XMP: the path of the property. Text: the keyword
    QString value;    // empty for data that isn't text or a few numbers
    qint64 bytes = 0; // then its size, or -1 if it can't be read
};

struct MetadataRecord {
    quint64 generation = 0;
    QString filePath;
    bool valid = false;
    bool hasMetadata = false;

    // File / Dimensions
    QString fileName;
    qint64 fileSize = 0;
    QString fileFormat;
    int storedWidth = 0;
    int storedHeight = 0;
    int displayWidth = 0;
    int displayHeight = 0;
    int orientationCode = 1;
    QString orientationDescription;
    QString colorSpace;
    QString iccProfileName;
    int bitDepth = 0;

    // Camera / Lens / Exposure
    QString cameraMake;
    QString cameraModel;
    QString lensModel;
    QString exposureTime;
    QString fNumber;
    QString isoRating;
    QString focalLength;
    QString focalLength35mm;
    QString exposureProgram;
    QString meteringMode;
    QString flash;
    QString whiteBalance;

    // Timestamps
    QString dateTimeOriginal;
    QString dateTimeDigitized;

    // Location / GPS
    bool hasGps = false; // both numbers, with N or S and E or W; the texts alone can be without them
    double latitude = 0.0;
    double longitude = 0.0;
    double altitude = 0.0;
    QString gpsLatitudeStr;
    QString gpsLongitudeStr;
    QString gpsAltitudeStr;

    // IPTC / Authorship
    QString iptcTitle;
    QString iptcCreator;
    QString iptcCopyright;
    QString iptcDescription;
    QStringList iptcKeywords;

    // Full item list
    QList<MetadataItem> items;

    // META-01-FULL: what the list of all details shows beyond the fields above.
    QString dateTimeChanged;  // when the file was last changed, which isn't when the photo was taken
    QString dateOffset;       // of the time the photo was taken, such as "+02:00"
    QString imageDescription; // EXIF's own, which some cameras fill with their name
    QString headline, credit;
    QString sublocation, city, region, country;
    bool hasIccProfile = false; // iccProfileName is empty if the profile has no name
    QList<RawTag> rawTags;              // in the order of the file, up to a limit for each block
    std::array<int, 4> rawTagCounts{};  // how many the file has in each block
    bool known = false;                 // a type of file whose metadata is read
    bool damaged = false;               // part of the metadata can't be read
    bool leftOut = false;               // part of it lies beyond what is read
    bool unseen = false;                // the file goes on, and nobody looked whether there is more of it
    bool unopened = false;              // the file can't be opened or read
};

} // namespace glancelot

// Metadata inspection model for the right HUD (META-HUD-01 / META-01 / UX-04).
// Contract (frozen by the lead; change only through the lead):
//  * Parsing runs asynchronously off the UI thread; never stalls viewing or rendering.
//  * Generation tracking ensures stale async results are discarded.
//  * Exposes categorized items and fast summary properties for high-priority display.
//  * Provides live search and category filtering for tag discovery.
class MetadataModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool hasMetadata READ hasMetadata NOTIFY recordChanged)
    Q_PROPERTY(QString searchFilter READ searchFilter WRITE setSearchFilter NOTIFY filterChanged)
    Q_PROPERTY(QString categoryFilter READ categoryFilter WRITE setCategoryFilter NOTIFY filterChanged)
    Q_PROPERTY(QString cameraSummary READ cameraSummary NOTIFY recordChanged)
    Q_PROPERTY(QString exposureSummary READ exposureSummary NOTIFY recordChanged)
    Q_PROPERTY(QString dimensionsSummary READ dimensionsSummary NOTIFY recordChanged)
    Q_PROPERTY(QString dateTimeSummary READ dateTimeSummary NOTIFY recordChanged)
    Q_PROPERTY(QString locationSummary READ locationSummary NOTIFY recordChanged)
    Q_PROPERTY(bool hasGps READ hasGps NOTIFY recordChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY recordChanged)
    Q_PROPERTY(QObject* details READ details CONSTANT) // META-01-FULL: all details by category (src/app/metadata_inspector_model.hpp)
public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        LabelRole,
        ValueRole,
        RawValueRole,
        CategoryRole
    };
    Q_ENUM(Role)

    explicit MetadataModel(QObject* parent = nullptr);
    ~MetadataModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    bool loading() const;
    bool hasMetadata() const;
    QString searchFilter() const;
    void setSearchFilter(const QString& filter);
    QString categoryFilter() const;
    void setCategoryFilter(const QString& category);

    QString cameraSummary() const;
    QString exposureSummary() const;
    QString dimensionsSummary() const;
    QString dateTimeSummary() const;
    QString locationSummary() const;
    bool hasGps() const;
    QString filePath() const;
    QObject* details() const;

    const glancelot::MetadataRecord& record() const;
    void setRecord(const glancelot::MetadataRecord& record);
    void setLoading(bool loading);
    void clear();

    Q_INVOKABLE QString copySummary() const;
    Q_INVOKABLE QString copyGps() const;
    Q_INVOKABLE QString copyTag(const QString& key) const;
    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();
    void loadingChanged();
    void filterChanged();
    void recordChanged();

private:
    struct Private;
    std::unique_ptr<Private> d;
};

