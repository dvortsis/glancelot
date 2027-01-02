#pragma once
// C2B: which photos of the open folder a filter by tag, pick, rejection or stars shows. CullingController makes it, and never changes one
// that it has handed out, so the grid and the workers of next and previous read it without a lock.
#include <QSet>
#include <QString>
#include <QtTypes>
#include <memory>

namespace glancelot {
struct MarkPass {
    std::shared_ptr<const QSet<QString>> keys; // the photos that show, by path key
    QSet<QString> open;                        // those whose marks aren't known yet. They don't show, and nothing says that they don't match
    bool unlisted{};                           // the folder's photos aren't listed here yet, so nothing is known of any
    quint64 number{};                          // another one each time
    // Of a photo by its path. Any thread.
    bool shows(const QString& path) const;
    bool isOpen(const QString& path) const;
};
using MarkPassPtr = std::shared_ptr<const MarkPass>; // null: there is no such filter
}
