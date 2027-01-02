// MKPATH-RACE: several windows make the settings folder at the same moment, and each of them has it then. Everything is made below a folder
// of the test's own.
#include "make_folder.hpp"
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <atomic>
#include <barrier>
#include <thread>
#include <vector>

class MakeFolderTests : public QObject {
    Q_OBJECT
private slots:
    void everyOneOfManyHasTheFolder() {
        constexpr int kThreads = 16, kRounds = 300;
        QTemporaryDir own; QVERIFY(own.isValid());
        const QString root = own.filePath("work"); QVERIFY(QDir(own.path()).mkdir("work"));
        std::atomic<int> refused{0}, missing{0};
        std::barrier together(kThreads);
        std::vector<std::thread> threads;
        for (int i = 0; i < kThreads; ++i) threads.emplace_back([&] {
            for (int round = 0; round < kRounds; ++round) {
                const QString place = root + QString("/%1/config/glancelot").arg(round); // three that are missing
                together.arrive_and_wait();
                refused += !glancelot::makeFolder(place);
                missing += !QFileInfo(place).isDir();
            }
        });
        for (auto& thread : threads) thread.join();
        QCOMPARE(refused.load(), 0); QCOMPARE(missing.load(), 0);
    }
    void whatCannotBeMadeIsSaid() {
        QTemporaryDir own; QVERIFY(own.isValid());
        QFile file(own.filePath("file")); QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        QVERIFY(!glancelot::makeFolder(own.filePath("file"))); QVERIFY(!glancelot::makeFolder(own.filePath("file/below/it")));
        QVERIFY(!glancelot::makeFolder(QString()));
        QVERIFY(QFileInfo(own.filePath("file")).isFile());
        QVERIFY(glancelot::makeFolder(own.path())); QVERIFY(glancelot::makeFolder(own.filePath("new/folder/"))); QVERIFY(QFileInfo(own.filePath("new/folder")).isDir());
    }
};

QTEST_GUILESS_MAIN(MakeFolderTests)
#include "make_folder_tests.moc"
