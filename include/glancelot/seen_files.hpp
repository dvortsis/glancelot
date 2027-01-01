#pragma once
#include "file_operations.hpp"
#include <QString>
#include <QVariant>
#include <functional>
#include <memory>
#include <utility>

// Which files the person saw when a command began, by path. What shows pictures hands it out (ViewerController::seenFiles() and
// DirectoryEntryModel::seenFiles()), QML passes it on unread, and the service looks the paths up on its worker. Copying it is free
// however many files it covers, and what it says of a file never changes, so a question or the clipboard can hold it for as long as it likes.
namespace glancelot {
class SeenFiles {
public:
    // Called on any worker, at any time later: it may only use what it owns. It may look at a file that nobody has looked at yet, so it
    // is never called on the UI thread. An unknown SeenFile for a path it doesn't cover.
    using Find = std::function<SeenFile(const QString& path)>;
    SeenFiles() = default;
    explicit SeenFiles(Find find) : find_(std::make_shared<const Find>(std::move(find))) {}
    SeenFile find(const QString& path) const { return find_ ? (*find_)(path) : SeenFile{}; }
    // From QML: nothing, or something else, is no SeenFiles, and then the paths alone decide.
    static SeenFiles from(const QVariant& value) { return value.metaType() == QMetaType::fromType<SeenFiles>() ? value.value<SeenFiles>() : SeenFiles{}; }
private:
    std::shared_ptr<const Find> find_;
};
}
