// B8A: the entry of the app among those that the file manager offers for photos: made, brought up to date, and removed with nothing
// left behind. Everything happens in a place of the test's own (association_scratch.hpp). What Explorer and the desktops make of it is
// a case for a person (docs/handoff/B8A-HANDOFF.md).
#include "association_scratch.hpp"
#include "glancelot/navigation.hpp"
#include <QtTest>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

using namespace glancelot::shell_associations;

class ShellAssociationsTests final : public QObject {
    Q_OBJECT
    QTemporaryDir programs;
    QString program(const QString& name) const { // a file that is there
        const QString path = programs.filePath(name);
        QFile file(path);
        if (!file.exists() && file.open(QIODevice::WriteOnly)) { file.close(); file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); }
        return QDir::toNativeSeparators(path);
    }
private slots:
    void initTestCase() { QVERIFY(programs.isValid()); }

    void theTypesAreThoseThatTheAppReads() {
        const QStringList known = types();
        QVERIFY(known.size() > 10 && known.contains(".jpg") && known.contains(".cr3"));
        QCOMPARE(QSet<QString>(known.begin(), known.end()).size(), known.size());
        for (const QString& type : known) QVERIFY2(glancelot::isSupportedImage(std::filesystem::path(("a" + type).toStdString())), qPrintable(type));
        QVERIFY(!known.contains(".txt"));
    }
    void addAndRemoveLeaveNothing() {
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        const auto place = scratch.place();
        const QString own = program("glancelot one $ 50%.exe");
#ifdef Q_OS_WIN
        // What other programs have there stays, also beside ours.
        QVERIFY(scratch.put("RegisteredApplications", "Other", "Software\\Other\\Capabilities"));
        QVERIFY(scratch.put("Classes\\.jpg\\OpenWithProgids", "Other.jpg", ""));
        QVERIFY(scratch.put("Classes\\.png", "", "Other.png"));
        QVERIFY(scratch.put("Classes\\Directory\\shell\\Other", "", "Open in Other"));
#else
        QVERIFY(QDir(place.base).mkdir("applications"));
        QFile other(place.base + "/applications/other.desktop");
        QVERIFY(other.open(QIODevice::WriteOnly) && other.write("[Desktop Entry]\nName=Other\n") > 0);
        other.close();
#endif
        const auto before = scratch.contents();
        QCOMPARE(state(place, own), State::Off);
        QVERIFY(remove(place)); // also when there is nothing
        QCOMPARE(scratch.contents(), before);
        QVERIFY(add(place, own));
        QCOMPARE(state(place, own), State::On);
        const auto added = scratch.contents();
        for (auto it = before.begin(); it != before.end(); ++it) QCOMPARE(added.value(it.key(), "gone"), it.value());
#ifdef Q_OS_WIN
        const QString command = "\"" + own + "\" \"%1\"";
        for (const QString& type : types()) {
            QCOMPARE(added.value("Classes\\" + type + "\\OpenWithProgids\\|Glancelot" + type, "missing"), QString());
            QCOMPARE(added.value("Classes\\Glancelot" + type + "\\shell\\open\\command\\|"), command);
            QCOMPARE(added.value("Classes\\Glancelot" + type + "\\shell\\open\\|MultiSelectModel"), QString("Player")); // more than 15 files
            QCOMPARE(added.value("Glancelot\\Capabilities\\FileAssociations\\|" + type), "Glancelot" + type);
            QVERIFY(!added.value("Classes\\Glancelot" + type + "\\|").isEmpty());
            if (type != ".png") QVERIFY2(!added.contains("Classes\\" + type + "\\|"), qPrintable(type)); // the default of a type is never ours
        }
        QCOMPARE(added.value("Classes\\Directory\\shell\\Glancelot\\command\\|"), command);
        QCOMPARE(added.value("RegisteredApplications\\|Glancelot"), QString("Software\\Glancelot\\Capabilities"));
#else
        const QString entry = added.value("/applications/io.github.dvortsis.glancelot.desktop");
        const QString path = programs.path() + "/glancelot one ";
        QVERIFY2(entry.contains("\nExec=\"" + path + "\\\\$ 50%%.exe\" %F\n"), qPrintable(entry));
        QVERIFY2(entry.contains("\nTryExec=" + path + "$ 50%.exe\n"), qPrintable(entry));
        QVERIFY2(entry.contains(QRegularExpression("\nMimeType=(.*;)?image/jpeg;")) && entry.contains("image/png;"), qPrintable(entry));
        QVERIFY(!entry.contains("inode/") && !entry.contains("octet-stream"));
        QVERIFY(QFileInfo(place.base + "/icons/hicolor/256x256/apps/io.github.dvortsis.glancelot.png").size() > 1000);
        if (const QString tool = QStandardPaths::findExecutable("desktop-file-validate"); !tool.isEmpty()) {
            QProcess check;
            check.start(tool, {place.base + "/applications/io.github.dvortsis.glancelot.desktop"});
            QVERIFY(check.waitForFinished(30000));
            QVERIFY2(check.exitCode() == 0, (check.readAllStandardOutput() + check.readAllStandardError()).constData());
        } else qInfo("desktop-file-validate isn't installed here: the entry's format is unverified");
#endif
        QVERIFY(add(place, own)); // twice is once
        QCOMPARE(scratch.contents(), added);
        QVERIFY(remove(place));
        QCOMPARE(state(place, own), State::Off);
        QCOMPARE(scratch.contents(), before);
    }
    void aProgramThatMovedIsNoticed() {
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        const auto place = scratch.place();
        const auto before = scratch.contents();
        const QString first = program("first.exe"), second = program("second.exe");
        QVERIFY(add(place, first));
        QCOMPARE(state(place, second), State::OtherCopy); // the first one is still there
        QVERIFY(QFile::remove(first));
        QCOMPARE(state(place, second), State::Outdated);
        QVERIFY(add(place, second));
        QCOMPARE(state(place, second), State::On);
        QVERIFY(remove(place));
        QCOMPARE(scratch.contents(), before);
    }
    void theInstallersSteps() { // F6
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        const auto place = scratch.place();
        const auto before = scratch.contents();
        const QString portable = program("portable.exe"), installed = program("installed.exe");
        QVERIFY(apply("update", place, installed));
        QCOMPARE(scratch.contents(), before); // an upgrade doesn't bring back what the person has switched off
        QVERIFY(apply("add", place, portable));
        QCOMPARE(state(place, portable), State::On);
        QVERIFY(apply("remove", place, installed));
        QVERIFY(apply("update", place, installed));
        QCOMPARE(state(place, portable), State::On); // another copy keeps its entry
        QVERIFY(QFile::remove(portable));
        QVERIFY(apply("update", place, installed));
        QCOMPARE(state(place, installed), State::On); // the other one has gone
        QVERIFY(!apply("everything", place, installed));
        QVERIFY(apply("remove", place, installed));
        QCOMPARE(scratch.contents(), before);
    }
    void theSystemIsToldOnce() { // and not while there is nothing: the person may have chosen this app
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        const QString first = program("first.exe"), second = program("second.exe");
        auto place = scratch.place();
        QList<State> told;
        place.tell = [&told, second, quiet = scratch.place()] { told << state(quiet, second); };
        QVERIFY(add(place, first));
        QCOMPARE(told, QList<State>{State::OtherCopy});
        QVERIFY(add(place, second)); // brings it up to date
        QCOMPARE(told, (QList<State>{State::OtherCopy, State::On}));
        QVERIFY(remove(place));
        QCOMPARE(told, (QList<State>{State::OtherCopy, State::On, State::Off}));
    }
#ifdef Q_OS_WIN
    void typesOfAnOlderVersionGoToo() {
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        const auto place = scratch.place();
        const auto before = scratch.contents();
        const QString own = program("glancelot.exe");
        QVERIFY(add(place, own));
        QVERIFY(scratch.put("Glancelot\\Capabilities\\FileAssociations", ".old", "Glancelot.old"));
        QVERIFY(scratch.put("Classes\\.old\\OpenWithProgids", "Glancelot.old", ""));
        QVERIFY(scratch.put("Classes\\Glancelot.old\\shell\\open\\command", "", "gone"));
        QVERIFY(remove(place));
        QCOMPARE(scratch.contents(), before);
    }
    void aFailureLeavesNothing() {
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        auto place = scratch.place();
        const auto before = scratch.contents();
        place.base += '\\' + QString(300, 'x'); // a name that Windows doesn't allow
        QVERIFY(!add(place, program("glancelot.exe")));
        QCOMPARE(scratch.contents(), before);
    }
#else
    void aFailureLeavesNothing() {
        const AssociationScratch scratch;
        const auto place = scratch.place();
        QFile file(place.base + "/applications"); // a file where the folder should be
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        const auto before = scratch.contents();
        QVERIFY(!add(place, program("glancelot")));
        QCOMPARE(scratch.contents(), before); // no icon either
        QCOMPARE(state(place, program("glancelot")), State::Off);
    }
    void somebodysOwnEntryStays_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<bool>("readable");
        QTest::newRow("another entry") << QByteArray("[Desktop Entry]\nName=Mine\n") << true;
        QTest::newRow("an empty file") << QByteArray() << true;
        QTest::newRow("a file that can't be read") << QByteArray("[Desktop Entry]\nName=Mine\n") << false;
    }
    void somebodysOwnEntryStays() {
        QFETCH(QByteArray, text);
        QFETCH(bool, readable);
        const AssociationScratch scratch;
        const auto place = scratch.place();
        QVERIFY(QDir(place.base).mkdir("applications"));
        QFile file(place.base + "/applications/io.github.dvortsis.glancelot.desktop");
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
        file.close();
        if (!readable) QVERIFY(file.setPermissions(QFileDevice::WriteOwner)); // the administrator reads it nevertheless, and it stays too
        const QString icons = place.base + "/icons/hicolor/256x256/apps";
        QVERIFY(QDir().mkpath(icons));
        QFile icon(icons + "/io.github.dvortsis.glancelot.png"); // theirs too
        QVERIFY(icon.open(QIODevice::WriteOnly) && icon.write("theirs") > 0);
        icon.close();
        const auto before = scratch.contents();
        QCOMPARE(state(place, program("glancelot")), State::Foreign);
        QVERIFY(!add(place, program("glancelot")));
        QVERIFY(remove(place));
        QCOMPARE(scratch.contents(), before);
    }
#endif
};

QTEST_GUILESS_MAIN(ShellAssociationsTests)
#include "shell_associations_tests.moc"
