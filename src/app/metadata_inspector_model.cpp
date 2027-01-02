#include "metadata_inspector_model.hpp"
#include "locale_format.hpp"
#include "metadata_tag_names.hpp"
#include "metadata_text.hpp"
#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <algorithm>
#include <cmath>
#include <utility>

using glancelot::RawTag;
using glancelot::detail::displayLine;
using glancelot::detail::displayName;
using glancelot::detail::displayText;

namespace {
constexpr int kFirstBlock = 10; // the sections of the raw tags have the numbers from here on, in the order of RawTag::Block

// Words that the parser writes into the record in English.
[[maybe_unused]] const char* const kSaid[] = {
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Manual"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Normal Program (Auto)"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Aperture Priority"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Shutter Priority"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Creative (Depth of Field)"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Action (High Shutter)"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Portrait Mode"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Landscape Mode"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Average"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Center-Weighted Average"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Spot"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Multi-Spot"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Pattern / Multi-Segment"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Partial"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Flash fired"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Flash did not fire"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Not calibrated"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Mirrored horizontal (2)"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Rotated 180° (3)"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Mirrored vertical (4)"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Mirrored & 270° CW (5)"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Rotated 90° CW (6)"), QT_TRANSLATE_NOOP("MetadataInspectorModel", "Mirrored & 90° CW (7)"),
    QT_TRANSLATE_NOOP("MetadataInspectorModel", "Rotated 270° CW (8)"),
};
// "2026:05:01 14:03:22" in the system's format, with the offset. A camera whose clock isn't set writes zeros or blanks.
QString dateText(QString date, const QString& offset) {
    if (date.size() < 10 || date.startsWith(QLatin1StringView("0000")) || !date[0].isDigit()) return {};
    date = glancelot::cameraDateText(date);
    return offset.startsWith(u'+') || offset.startsWith(u'-') || offset.startsWith(u'Z') ? date + u' ' + offset : date; // it can be blank
}
} // namespace

MetadataInspectorModel::MetadataInspectorModel(MetadataModel* source) : QAbstractListModel(source), source_(source) {}

int MetadataInspectorModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant MetadataInspectorModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()) return {};
    const Row& row = rows_.at(index.row());
    switch (role) {
    case KindRole: {
        constexpr const char* names[] = {"section", "block", "value", "tag", "note"};
        return QString::fromLatin1(names[row.kind]);
    }
    case LabelRole: return row.label;
    case IdRole: return row.id;
    case ValueRole: return row.value;
    case OpenRole: return row.kind == Block && open_[std::size_t(row.section - kFirstBlock)];
    default: return {};
    }
}

QHash<int, QByteArray> MetadataInspectorModel::roleNames() const {
    return {{KindRole, "kind"}, {LabelRole, "label"}, {IdRole, "tagId"}, {ValueRole, "value"}, {OpenRole, "open"}};
}

void MetadataInspectorModel::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    refill();
    emit activeChanged();
}

void MetadataInspectorModel::refill() {
    if (!active_ && rows_.isEmpty()) return;
    emit aboutToRefill();
    beginResetModel();
    rows_ = active_ && source_->record().valid ? build() : QList<Row>();
    endResetModel();
    emit countChanged();
    emit refilled();
}

QList<MetadataInspectorModel::Row> MetadataInspectorModel::build() const {
    const auto& record = source_->record();
    QList<Row> rows;
    int section = 0;
    QString heading; // is added with its first row, so that an empty section doesn't show
    const auto begin = [&](const QString& title) { ++section; heading = title; };
    const auto add = [&](const QString& label, const QString& text) {
        const QString value = displayText(text);
        if (value.isEmpty()) return;
        if (!heading.isEmpty()) rows.append(Row{Section, section, std::exchange(heading, {}), {}, {}});
        rows.append(Row{Value, section, label, {}, value});
    };
    const auto note = [&](const QString& text) { rows.append(Row{Note, 0, text, {}, {}}); };
    const auto item = [&](QLatin1StringView key) {
        for (const auto& item : record.items) if (item.key == key) return item.value;
        return QString();
    };
    const auto said = [](const QString& english) { return english.isEmpty() || english == QLatin1StringView("Unknown") ? QString() : tr(english.toUtf8().constData()); };

    if (record.damaged) note(tr("Some details of this photo are damaged and can't be read."));
    if (record.leftOut) note(tr("This photo has more details than are read here."));
    if (record.unseen) note(tr("Only the beginning of this file was read. It may have more details."));
    if (record.unopened) note(tr("This file can't be read, so its details aren't known."));
    else if (!record.known) note(tr("EXIF, IPTC and XMP aren't read from this type of file."));
    else if (record.rawTags.isEmpty() && !record.damaged && !record.leftOut && !record.unseen) note(tr("This photo has no EXIF, IPTC or XMP."));

    begin(tr("Photo"));
    add(tr("Camera"), source_->cameraSummary());
    add(tr("Lens"), record.lensModel);
    const QString& full = record.focalLength35mm;
    if (record.focalLength.isEmpty()) add(tr("Focal length in 35 mm terms"), full);
    else add(tr("Focal length"), full.isEmpty() || full == record.focalLength ? record.focalLength : tr("%1 (like %2 in 35 mm terms)").arg(record.focalLength, full));
    add(tr("Aperture"), record.fNumber);
    add(tr("Shutter speed"), record.exposureTime);
    add(tr("ISO"), record.isoRating == QLatin1StringView("0") ? QString() : record.isoRating);
    const QString taken = dateText(record.dateTimeOriginal, record.dateOffset);
    add(tr("Date taken"), taken);
    add(tr("Size"), source_->dimensionsSummary());

    begin(tr("Place"));
    if (!record.gpsLatitudeStr.isEmpty() && !record.gpsLongitudeStr.isEmpty()) {
        const QString position = record.gpsLatitudeStr + QStringLiteral(", ") + record.gpsLongitudeStr;
        add(tr("Position"), record.hasGps ? position : tr("%1 (direction not given)").arg(position));
    }
    if (!record.gpsAltitudeStr.isEmpty()) {
        const QString altitude = tr("%1 m").arg(QLocale().toString(std::abs(record.altitude), 'f', 1));
        add(tr("Altitude"), record.altitude < 0 ? tr("%1 below sea level").arg(altitude) : altitude);
    }
    add(tr("Location"), record.sublocation);
    add(tr("City"), record.city);
    add(tr("State or province"), record.region);
    add(tr("Country"), record.country);

    begin(tr("Author and rights"));
    add(tr("Author"), record.iptcCreator);
    add(tr("Credit"), record.credit);
    add(tr("Copyright"), record.iptcCopyright);

    begin(tr("Caption and keywords"));
    add(tr("Title"), record.iptcTitle);
    add(tr("Headline"), record.headline);
    add(tr("Caption"), record.iptcDescription);
    // Some cameras write their own name here, such as "OLYMPUS DIGITAL CAMERA".
    const QString& described = record.imageDescription;
    if (described != record.iptcDescription && !described.endsWith(QLatin1StringView("DIGITAL CAMERA"))) add(record.iptcDescription.isEmpty() ? tr("Caption") : tr("Image description"), described);
    add(tr("Keywords"), record.iptcKeywords.join(QStringLiteral(", ")));

    begin(tr("Colour"));
    add(tr("Colour space"), said(item(QLatin1StringView("Exif.Photo.ColorSpace"))));
    add(tr("Colour profile"), !record.iccProfileName.isEmpty() ? record.iccProfileName : record.hasIccProfile ? tr("Yes, without a name") : QString());

    begin(tr("More"));
    if (!item(QLatin1StringView("Exif.Image.Orientation")).isEmpty() && record.orientationCode > 1) add(tr("Orientation"), said(record.orientationDescription));
    add(tr("Exposure compensation"), item(QLatin1StringView("Exif.Photo.ExposureBiasValue")));
    add(tr("Exposure program"), said(record.exposureProgram));
    add(tr("Metering"), said(record.meteringMode));
    add(tr("Flash"), said(record.flash));
    add(tr("Software"), item(QLatin1StringView("Exif.Image.Software")));
    if (const QString changed = dateText(record.dateTimeChanged, {}); !taken.startsWith(changed)) add(tr("Changed"), changed);
    if (const QString digitized = dateText(record.dateTimeDigitized, {}); !taken.startsWith(digitized)) add(tr("Date digitized"), digitized);
    const auto before = rows.size();
    add(tr("File name"), displayName(record.fileName));
    if (rows.size() > before) rows.last().copied = record.fileName;
    add(tr("File size"), glancelot::sizeText(record.fileSize));
    add(tr("File format"), record.fileFormat);

    const QString titles[] = {QStringLiteral("EXIF"), QStringLiteral("IPTC"), QStringLiteral("XMP"), tr("PNG text")};
    for (int block = 0; block < 4; ++block) {
        const int found = record.rawTagCounts[std::size_t(block)];
        if (found == 0) continue;
        const auto listed = std::count_if(record.rawTags.begin(), record.rawTags.end(), [&](const RawTag& raw) { return int(raw.block) == block; });
        const QLocale locale;
        rows.append(Row{Block, kFirstBlock + block, titles[block], {}, listed < found ? tr("%1 of %2").arg(locale.toString(qlonglong(listed)), locale.toString(found)) : locale.toString(found)});
        if (open_[std::size_t(block)]) rows += tags(block);
    }
    return rows;
}

QList<MetadataInspectorModel::Row> MetadataInspectorModel::tags(int block) const {
    const auto& record = source_->record();
    const int section = kFirstBlock + block;
    QList<Row> rows;
    for (const RawTag& raw : record.rawTags) {
        if (int(raw.block) != block) continue;
        Row row{Tag, section, raw.name, {}, raw.value};
        if (raw.block == RawTag::Block::Exif || raw.block == RawTag::Block::Iptc) {
            const bool exif = raw.block == RawTag::Block::Exif;
            const QLatin1StringView name = !exif ? glancelot::detail::tagName(glancelot::detail::kIptcNames, raw.number)
                : raw.name == QLatin1StringView("GPS") ? glancelot::detail::tagName(glancelot::detail::kGpsNames, raw.number) : glancelot::detail::tagName(glancelot::detail::kExifNames, raw.number);
            row.label = name.isEmpty() ? tr("Tag without a name") : QString(name);
            row.id = exif ? QStringLiteral("0x%1 %2").arg(QString::number(raw.number, 16).toUpper().rightJustified(4, u'0'), raw.name) : QStringLiteral("%1:%2").arg(raw.number >> 8).arg(raw.number & 0xFF);
        }
        if (row.value.isEmpty()) row.value = raw.bytes < 0 ? tr("Can't be read") : raw.bytes == 0 ? tr("Empty") : tr("Data, %1").arg(glancelot::sizeText(raw.bytes));
        rows.append(std::move(row));
    }
    if (const auto more = record.rawTagCounts[std::size_t(block)] - rows.size(); more > 0)
        rows.append(Row{Note, section, tr("The list ends here. Tags that aren't shown: %1").arg(QLocale().toString(qlonglong(more))), {}, {}});
    return rows;
}

bool MetadataInspectorModel::toggle(int row) {
    if (row < 0 || row >= rows_.size() || rows_.at(row).kind != Block) return false;
    const int section = rows_.at(row).section;
    bool& open = open_[std::size_t(section - kFirstBlock)];
    open = !open;
    if (open) {
        const QList<Row> more = tags(section - kFirstBlock);
        if (!more.isEmpty()) {
            beginInsertRows({}, row + 1, row + int(more.size()));
            rows_ = rows_.first(row + 1) + more + rows_.sliced(row + 1);
            endInsertRows();
        }
    } else {
        int last = row;
        while (last + 1 < rows_.size() && rows_.at(last + 1).section == section) ++last;
        if (last > row) {
            beginRemoveRows({}, row + 1, last);
            rows_.remove(row + 1, last - row);
            endRemoveRows();
        }
    }
    emit dataChanged(index(row), index(row), {OpenRole});
    emit countChanged();
    return true;
}

bool MetadataInspectorModel::copy(int row) const {
    if (row < 0 || row >= rows_.size() || rows_.at(row).kind == Note) return false;
    const Row& from = rows_.at(row);
    const auto valueOf = [](const Row& one) { return one.copied.isEmpty() ? one.value : one.copied; };
    QString text = valueOf(from);
    if (from.kind == Section || from.kind == Block) { // also the tags of a block that is folded
        QStringList lines{from.label};
        for (const Row& one : from.kind == Block ? tags(from.section - kFirstBlock) : rows_)
            if (one.section == from.section && (one.kind == Value || one.kind == Tag)) lines << (one.id.isEmpty() ? QString() : one.id + u' ') + one.label + QStringLiteral(": ") + valueOf(one);
        text = lines.join(u'\n');
    }
    QClipboard* const clipboard = QGuiApplication::clipboard();
    if (!clipboard) return false;
    clipboard->setText(text);
    return true;
}

// The section, what is in the line, and the how-manieth it is of its kind: a keyword can be there several times.
QString MetadataInspectorModel::key(int row) const {
    if (row < 0 || row >= rows_.size()) return {};
    const Row& wanted = rows_.at(row);
    int before = 0;
    for (int i = 0; i < row; ++i) before += rows_.at(i).section == wanted.section && rows_.at(i).label == wanted.label && rows_.at(i).id == wanted.id;
    return QStringLiteral("%1\n%2\n").arg(wanted.section).arg(before) + wanted.id + u'\n' + wanted.label;
}
int MetadataInspectorModel::rowOf(const QString& key) const {
    const int section = key.section(u'\n', 0, 0).toInt();
    int before = key.section(u'\n', 1, 1).toInt();
    const QString tagId = key.section(u'\n', 2, 2), label = key.section(u'\n', 3);
    for (int i = 0; i < rows_.size(); ++i)
        if (rows_.at(i).section == section && rows_.at(i).label == label && rows_.at(i).id == tagId && before-- == 0) return i;
    return -1;
}
