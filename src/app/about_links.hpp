#pragma once
// ABOUT-PAGE: what the About page needs from outside QML: the web addresses it can open, the details for a bug report, and
// the license texts inside the program. The addresses are fixed here, so neither QML nor a settings file can add one. Nothing
// is opened, copied or read before the user asks for it.
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>

class AboutLinks final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString system READ system CONSTANT)
public:
    explicit AboutLinks(QObject* parent = nullptr);
    QString qtVersion() const; // the Qt that runs, which can be newer than the one built against
    QString system() const;    // name and version of the operating system and the processor type, never the computer's name

    // "source", "issues" or "support"; empty for any other id.
    Q_INVOKABLE QString address(const QString& id) const;
    // Opens the address in the default browser. False if the system could not, or the id is unknown.
    Q_INVOKABLE bool open(const QString& id);
    Q_INVOKABLE void copyAddress(const QString& id);
    // Version, commit, build, Qt and system, in English whatever the interface language, because they go into bug reports.
    Q_INVOKABLE QString details() const;
    Q_INVOKABLE void copyDetails();
    // Reads "license" or "notices" on another thread, then emits textLoaded; the text is empty if it could not be read.
    Q_INVOKABLE void loadText(const QString& id);

    // Test seam. Every address leaves through this opener; an empty function restores QDesktopServices::openUrl.
    using UrlOpener = std::function<bool(const QUrl&)>;
    static void setUrlOpener(UrlOpener opener);

signals:
    void textLoaded(const QString& id, const QString& text);
};
