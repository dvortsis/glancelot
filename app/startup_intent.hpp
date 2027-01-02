#pragma once
#include <QByteArrayList>
#include <QCommandLineParser>
#include <QStringList>
#include "glancelot/settings_recovery.hpp"

namespace glancelot::startup {
enum class Mode { Viewer, Help, Version, Associations, Backup, Diff, Restore, Error };
struct Intent {
    Mode mode{Mode::Error};
    QString error,packageDirectory,expectedFingerprint;
    recovery::GlobalSection global{recovery::GlobalSection::All};
    std::optional<recovery::SlotSection> slotSection;
    int slot{};
    recovery::SourceMember source{recovery::SourceMember::Primary};
    bool safeMode{},noResume{};
    QStringList files;      // absolute local paths, in the order of the command line; the first one is shown
    QString associationStep; // Mode::Associations: add, update or remove
    bool onlyFiles{};       // B8A: nothing else was asked for, so a window that is open already may take them
    bool maintenance() const {return mode==Mode::Backup||mode==Mode::Diff||mode==Mode::Restore;}
};
// The same definitions and parser instance serve early validation and the viewer.
// parse never exits, constructs an application, or reads/writes preferences.
void configure(QCommandLineParser&);
Intent parse(const QStringList& arguments,QCommandLineParser&);
QStringList originalArguments(int argc,char** argv);
QByteArrayList argumentsForQt(const QCommandLineParser&); // after parse(): the options that are Qt's, and no file and no value of another option
void showRunning(); // F6: the installer and the uninstaller ask the person to close the app while this is held, which is until it ends
}
