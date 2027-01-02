#include "glancelot/capability_model.hpp"
#include <QCoreApplication>
#include <QLocale>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace glancelot {
namespace {
constexpr int kSections = 4;
constexpr const char* kSectionNames[kSections] = {"decoder", "colour", "display", "source"};
const QString kDisplayPrefix = QStringLiteral("display.");

QString supportName(Support support) {
    switch (support) {
    case Support::Unsupported: return QStringLiteral("unsupported");
    case Support::Partial: return QStringLiteral("partial");
    case Support::Supported: return QStringLiteral("supported");
    case Support::Unknown: break;
    }
    return QStringLiteral("unknown");
}
QString evidenceName(Evidence evidence) {
    switch (evidence) {
    case Evidence::BuildFact: return QStringLiteral("build");
    case Evidence::RuntimeProbe: return QStringLiteral("checked");
    case Evidence::Assumed: return QStringLiteral("assumed");
    case Evidence::UserSetting: return QStringLiteral("setting");
    case Evidence::None: break;
    }
    return QStringLiteral("none");
}
bool same(const CapabilityItem& a, const CapabilityItem& b) {
    return a.id == b.id && a.section == b.section && a.support == b.support && a.evidence == b.evidence && a.label == b.label
        && a.detail == b.detail && a.value == b.value;
}
QVariantMap toMap(const CapabilityItem& item) {
    return {{"id", item.id}, {"section", QString::fromLatin1(kSectionNames[int(item.section)])}, {"support", supportName(item.support)},
            {"evidence", evidenceName(item.evidence)}, {"label", item.label}, {"detail", item.detail}, {"value", item.value}};
}
}

struct CapabilityModel::Private {
    struct Stored { quint64 revision{}; QList<CapabilityItem> items; };
    std::array<QMap<QString, Stored>, kSections> stored;
    QStringList screens;          // the scopes of displays, the one used last at the end
    QString sourceScope, screenScope;
    QList<CapabilityItem> rows;   // what is shown: the sections in their order
    bool serverPaths = qgetenv("GLANCELOT_DEPLOYMENT") == "container";

    bool current(CapabilitySection section, const QString& scope) const {
        switch (section) {
        case CapabilitySection::Decoder: return scope.isEmpty();
        case CapabilitySection::Source: return scope == sourceScope;
        case CapabilitySection::Colour:
        case CapabilitySection::Display: return scope.isEmpty() || scope == screenScope;
        }
        return false;
    }
    // What holds for the whole process, with what the window's screen says instead or in addition.
    QList<CapabilityItem> itemsOf(CapabilitySection section) const {
        const auto& scopes = stored[std::size_t(section)];
        if (section == CapabilitySection::Source) return scopes.value(sourceScope).items;
        QList<CapabilityItem> items = scopes.value(QString()).items;
        if (section == CapabilitySection::Decoder || screenScope.isEmpty()) return items;
        for (const CapabilityItem& own : scopes.value(screenScope).items) {
            const auto at = std::find_if(items.begin(), items.end(), [&](const CapabilityItem& item) { return item.id == own.id; });
            if (at == items.end()) items.append(own);
            else *at = own;
        }
        return items;
    }
    const CapabilityItem* find(const QString& id) const {
        const auto at = std::find_if(rows.cbegin(), rows.cend(), [&](const CapabilityItem& item) { return item.id == id; });
        return at == rows.cend() ? nullptr : &*at;
    }
    Support support(const QString& id) const { const auto* item = find(id); return item ? item->support : Support::Unknown; }
    QString detail(const QString& id) const { const auto* item = find(id); return item ? item->detail : QString(); }
    void keepScreen(const QString& scope) {
        if (scope.isEmpty()) return;
        screens.removeAll(scope);
        screens.append(scope);
        while (screens.size() > kMaxDisplays) {
            const qsizetype oldest = screens.first() == screenScope ? 1 : 0;
            const QString gone = screens.takeAt(oldest);
            stored[std::size_t(CapabilitySection::Colour)].remove(gone);
            stored[std::size_t(CapabilitySection::Display)].remove(gone);
        }
    }
    // Takes over what the sections hold now. Says so only if that changed, so that nothing is drawn again for the same facts.
    void refresh(CapabilityModel* q, std::initializer_list<CapabilitySection> sections) {
        QList<CapabilityItem> next;
        for (int section = 0; section < kSections; ++section) next += itemsOf(CapabilitySection(section));
        if (next.size() > kMaxItems) next.resize(kMaxItems);
        const auto changed = [&](CapabilitySection section) {
            const auto of = [section](const QList<CapabilityItem>& from) {
                QList<CapabilityItem> items;
                std::copy_if(from.cbegin(), from.cend(), std::back_inserter(items), [section](const auto& item) { return item.section == section; });
                return items;
            };
            const auto before = of(rows), after = of(next);
            return !std::equal(before.cbegin(), before.cend(), after.cbegin(), after.cend(), same);
        };
        QList<CapabilitySection> news;
        for (const CapabilitySection section : sections) if (changed(section)) news.append(section);
        if (news.isEmpty()) return;
        if (std::equal(next.cbegin(), next.cend(), rows.cbegin(), rows.cend(), [](const auto& a, const auto& b) { return a.id == b.id; })) {
            rows = std::move(next);
            emit q->dataChanged(q->index(0), q->index(int(rows.size()) - 1));
        } else {
            q->beginResetModel();
            rows = std::move(next);
            q->endResetModel();
        }
        for (const CapabilitySection section : news) emit q->sectionChanged(section);
    }
};

CapabilityModel::CapabilityModel(QObject* parent) : QAbstractListModel(parent), d(std::make_unique<Private>()) {}
CapabilityModel::~CapabilityModel() = default;

int CapabilityModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(d->rows.size()); }

QVariant CapabilityModel::data(const QModelIndex& index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) return {};
    const CapabilityItem& item = d->rows[index.row()];
    switch (role) {
    case IdRole: return item.id;
    case SectionRole: return QString::fromLatin1(kSectionNames[int(item.section)]);
    case SupportRole: return supportName(item.support);
    case EvidenceRole: return evidenceName(item.evidence);
    case Qt::DisplayRole:
    case LabelRole: return item.label;
    case DetailRole: return item.detail;
    case ValueRole: return item.value;
    default: return {};
    }
}

QHash<int, QByteArray> CapabilityModel::roleNames() const {
    // Not "id", "label" or "section" alone: a delegate has properties with these names.
    return {{IdRole, "capabilityId"}, {SectionRole, "capabilitySection"}, {SupportRole, "support"}, {EvidenceRole, "evidence"},
            {LabelRole, "capabilityLabel"}, {DetailRole, "detail"}, {ValueRole, "value"}};
}

bool CapabilityModel::apply(CapabilitySnapshot snapshot) {
    if (!d->current(snapshot.section, snapshot.scope)) return false;
    auto& scopes = d->stored[std::size_t(snapshot.section)];
    if (const auto known = scopes.constFind(snapshot.scope); known != scopes.cend() && snapshot.revision <= known->revision) return false;
    if (snapshot.items.size() > kMaxItemsPerSection) {
        snapshot.items.resize(kMaxItemsPerSection - 1); // the note takes the last place
        snapshot.items.append(CapabilityItem{QString::fromLatin1(kSectionNames[int(snapshot.section)]) + QStringLiteral(".truncated"), snapshot.section, Support::Unknown,
            Evidence::None, QCoreApplication::translate("Capabilities", "More"), QCoreApplication::translate("Capabilities", "This list is too long to show in full."), {}});
    }
    for (CapabilityItem& item : snapshot.items) item.section = snapshot.section;
    scopes.insert(snapshot.scope, {snapshot.revision, std::move(snapshot.items)});
    d->refresh(this, {snapshot.section});
    return true;
}

void CapabilityModel::setSourceScope(const QString& directoryKey) {
    if (directoryKey == d->sourceScope) return;
    d->sourceScope = directoryKey;
    d->stored[std::size_t(CapabilitySection::Source)].clear();
    d->refresh(this, {CapabilitySection::Source});
}

void CapabilityModel::setScreenScope(const QString& displayId) {
    if (displayId == d->screenScope) return;
    d->screenScope = displayId;
    d->keepScreen(displayId);
    d->refresh(this, {CapabilitySection::Colour, CapabilitySection::Display});
}

QString CapabilityModel::support(const QString& id) const { return supportName(d->support(id)); }
QVariantMap CapabilityModel::item(const QString& id) const { const auto* item = d->find(id); return item ? toMap(*item) : QVariantMap(); }

QVariantList CapabilityModel::section(const QString& name) const {
    QVariantList items;
    for (const CapabilityItem& item : std::as_const(d->rows)) if (name == QLatin1String(kSectionNames[int(item.section)])) items.append(toMap(item));
    return items;
}

// Only what the app itself wrote: ids, states and machine values. Labels and details stay out, because they can name a monitor or a
// profile. A display's id can hold its serial number, so displays are numbered; a value that could be a path or a name is left out.
QString CapabilityModel::exportText() const {
    static const QRegularExpression plain(QStringLiteral("\\A[A-Za-z0-9 .,%+-]{0,48}\\z"));
    QStringList lines, displays;
    for (const CapabilityItem& item : std::as_const(d->rows)) {
        QString id = item.id;
        const qsizetype end = id.lastIndexOf(QLatin1Char('.'));
        if (id.startsWith(kDisplayPrefix) && end >= kDisplayPrefix.size()) {
            const QString display = id.sliced(kDisplayPrefix.size(), end - kDisplayPrefix.size());
            if (!displays.contains(display)) displays.append(display);
            id = kDisplayPrefix + QString::number(displays.indexOf(display) + 1) + id.sliced(end);
        }
        QString line = id + QStringLiteral(": ") + supportName(item.support) + QStringLiteral(" (") + evidenceName(item.evidence) + QLatin1Char(')');
        if (!plain.match(item.value).hasMatch()) line += item.section == CapabilitySection::Source ? QStringLiteral(" <source>") : QStringLiteral(" <removed>");
        else if (!item.value.isEmpty()) line += QLatin1Char(' ') + item.value;
        lines.append(line);
    }
    lines.append(QStringLiteral("source.serverPaths: ") + (d->serverPaths ? QStringLiteral("yes") : QStringLiteral("no")));
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString CapabilityModel::decoderSummary() const {
    QStringList open, closed;
    for (const CapabilityItem& item : std::as_const(d->rows)) {
        if (item.section != CapabilitySection::Decoder || !item.id.endsWith(QLatin1String(".still"))) continue;
        if (item.support == Support::Supported) open.append(item.label);
        if (item.support == Support::Unsupported) closed.append(item.label);
    }
    if (open.isEmpty() && closed.isEmpty()) {
        const auto first = std::find_if(d->rows.cbegin(), d->rows.cend(), [](const auto& item) { return item.section == CapabilitySection::Decoder; });
        return first != d->rows.cend() && !first->detail.isEmpty() ? first->detail : QCoreApplication::translate("Capabilities", "Not checked yet.");
    }
    QStringList text;
    if (!open.isEmpty()) text.append(QCoreApplication::translate("Capabilities", "Opens %1.").arg(QLocale().createSeparatedList(open)));
    if (!closed.isEmpty()) text.append(QCoreApplication::translate("Capabilities", "Can't open %1 here.").arg(QLocale().createSeparatedList(closed)));
    if (d->support(QStringLiteral("decoder.raw")) == Support::Partial) text.append(d->detail(QStringLiteral("decoder.raw")));
    return text.join(QLatin1Char(' '));
}

QString CapabilityModel::colourSummary() const {
    if (d->support(QStringLiteral("colour.output.main")) == Support::Supported) return QCoreApplication::translate("Capabilities", "Colours are matched to this monitor.");
    if (d->support(QStringLiteral("colour.working")) == Support::Supported) return QCoreApplication::translate("Capabilities", "Colours are shown in sRGB.");
    return QCoreApplication::translate("Capabilities", "Not checked yet.");
}

QString CapabilityModel::displaySummary() const {
    const auto monitors = std::count_if(d->rows.cbegin(), d->rows.cend(), [](const auto& item) { return item.id.startsWith(kDisplayPrefix) && item.id.endsWith(QLatin1String(".dpr")); });
    if (monitors == 0) return QCoreApplication::translate("Capabilities", "Not checked yet.");
    QString text = monitors == 1 ? QCoreApplication::translate("Capabilities", "1 monitor is connected.")
                                 : QCoreApplication::translate("Capabilities", "%1 monitors are connected.").arg(monitors);
    const QString renderer = QStringLiteral("display.renderer"), reference = QString::fromLatin1(kReferenceWindowCapabilityId);
    if (d->support(renderer) == Support::Partial) text += QLatin1Char(' ') + d->detail(renderer);
    if (d->support(reference) == Support::Unsupported) text += QLatin1Char(' ') + d->detail(reference);
    return text;
}

QString CapabilityModel::sourceSummary() const {
    QString text;
    const QString readOnly = QStringLiteral("source.readOnly"), reachable = QStringLiteral("source.reachable");
    if (d->sourceScope.isEmpty()) text = QCoreApplication::translate("Capabilities", "No folder is open.");
    else if (d->support(reachable) == Support::Unsupported) text = d->detail(reachable);
    else if (d->support(readOnly) == Support::Supported) text = d->detail(readOnly);
    else if (d->support(readOnly) == Support::Unsupported) text = QCoreApplication::translate("Capabilities", "The drive of this folder isn't read-only.");
    else text = d->detail(reachable).isEmpty() ? QCoreApplication::translate("Capabilities", "Not checked yet.") : d->detail(reachable);
    if (d->serverPaths) text += QLatin1Char(' ') + QCoreApplication::translate("Capabilities", "Photos and folders are on the server, not on this computer.");
    return text;
}

QString CapabilityModel::sourceReadOnly() const {
    const Support support = d->support(QStringLiteral("source.readOnly"));
    return support == Support::Supported ? QStringLiteral("yes") : support == Support::Unsupported ? QStringLiteral("no") : QStringLiteral("unknown");
}
bool CapabilityModel::serverPaths() const { return d->serverPaths; }
QString CapabilityModel::referenceWindow() const { return support(QString::fromLatin1(kReferenceWindowCapabilityId)); }
}
