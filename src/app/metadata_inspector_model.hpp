#pragma once
// META-01-FULL: all details of the shown photo as one flat list for the inspector: sections with their rows, and the tags of each
// block folded under one heading. It belongs to the MetadataModel, whose record it shows, and has rows only while it is on screen.
#include "glancelot/metadata_model.hpp"

class MetadataInspectorModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        KindRole = Qt::UserRole + 1, // "section", "block" (a section that unfolds), "value", "tag" or "note"
        LabelRole,
        IdRole,                      // of a tag, such as "0x829A Exif"
        ValueRole,
        OpenRole
    };
    explicit MetadataInspectorModel(MetadataModel* source);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool active() const { return active_; }
    void setActive(bool active);
    int count() const { return int(rows_.size()); }
    void refill(); // the record is another one

    Q_INVOKABLE bool toggle(int row);     // folds or unfolds a block; false for any other row
    Q_INVOKABLE bool copy(int row) const; // the value, or the whole section from its heading; false if there is nothing to copy
    // To find the same line again in the details of another photo.
    Q_INVOKABLE QString key(int row) const;
    Q_INVOKABLE int rowOf(const QString& key) const; // or -1

signals:
    void activeChanged();
    void countChanged();
    void aboutToRefill();
    void refilled();

private:
    enum Kind : quint8 { Section, Block, Value, Tag, Note };
    struct Row { Kind kind; int section; QString label, id, value, copied = {}; }; // `copied`: what the clipboard gets instead of the value
    QList<Row> build() const;
    QList<Row> tags(int block) const;

    MetadataModel* source_;
    QList<Row> rows_;
    std::array<bool, 4> open_{};
    bool active_ = false;
};
