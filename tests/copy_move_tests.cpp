#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QSignalSpy>
#include <QThread>
#include <QCryptographicHash>
#include <QStorageInfo>
#include <atomic>
#include "glancelot/copy_move_service.hpp"
#include "glancelot/viewer_controller.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"

class CopyMoveTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void testSingleFileCopy();
    void testSingleFileMove();
    void testCollisionPolicies();
    void testDirectoryRecursiveTransfer();
    void testPauseResumeCancel();
    void testClipboardCutCopyPaste();
    void testViewerControllerReconciliation();

    // COPY-SAFETY-01: Overwrite never destroys the existing target
    void testOverwriteTemporaryNaming();
    void testOverwriteReplacesTargetOnlyAfterCompleteCopy();
    void testOverwriteSourceReadFailureKeepsTarget();
    void testOverwriteShrinkingSourceKeepsTarget();
    void testOverwriteWriteFailureKeepsTarget();
    void testOverwriteSyncFailureKeepsTarget();
    void testOverwriteCancelMidCopyKeepsTarget();
    void testOverwriteReplaceFailureKeepsTargetAndSource();
    void testOverwriteRemovesCrashLeftover();
    void testOverwriteCrashLeftoverWithFailedCopyKeepsTarget();
    void testOverwriteMoveSameVolume();
    void testOverwriteMoveCrossVolume();
    void testOverwriteReadOnlyTargetKeepsTarget();
    void testOverwriteOntoItselfKeepsFile();

    // COPY-SAFETY-01 review round 1: Windows replace fallback and partial-failure recovery, and the sweep
    void testOverwriteFallbackKeepsAttributes();
    void testOverwriteFallbackRefusesExplicitPermissions();
    void testOverwritePartialReplaceRestoresOriginal();
    void testOverwritePartialReplaceUnrecoverableKeepsBackup();
    void testOverwriteSweepSkipsInFlightTemporaryInAnyCase();

private:
    std::unique_ptr<QTemporaryDir> m_tempDir;
};

void CopyMoveTests::initTestCase() {
    m_tempDir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_tempDir->isValid());
}

void CopyMoveTests::testSingleFileCopy() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("src_copy"));
    const QString dstDir = rootDir.filePath(QStringLiteral("dst_copy"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir);

    const QString srcFile = QDir(srcDir).filePath(QStringLiteral("photo.jpg"));
    const QByteArray testData(128 * 1024, 'X');
    {
        QFile f(srcFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(testData);
        f.close();
    }

    glancelot::CopyMoveService service;
    QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
    QSignalSpy mutatedSpy(&service, &glancelot::CopyMoveService::pathsMutated);

    const quint64 batchId = service.enqueueTransfer({srcFile}, dstDir,
                                                    glancelot::CopyMoveService::TransferMode::Copy,
                                                    glancelot::CopyMoveService::CollisionPolicy::RenameBoth);
    QVERIFY(batchId > 0);

    QVERIFY(batchSpy.wait(5000));
    QCOMPARE(batchSpy.count(), 1);
    QCOMPARE(batchSpy.at(0).at(0).toULongLong(), batchId);
    QCOMPARE(batchSpy.at(0).at(1).toInt(), 1); // successfulCount
    QCOMPARE(batchSpy.at(0).at(2).toInt(), 0); // failedCount

    // Source must still exist
    QVERIFY(QFile::exists(srcFile));
    // Destination must exist with matching size
    const QString dstFile = QDir(dstDir).filePath(QStringLiteral("photo.jpg"));
    QVERIFY(QFile::exists(dstFile));
    QCOMPARE(QFileInfo(dstFile).size(), static_cast<qint64>(testData.size()));

    QCOMPARE(mutatedSpy.count(), 1);
    QCOMPARE(mutatedSpy.at(0).at(2).toBool(), false); // isMove == false
}

void CopyMoveTests::testSingleFileMove() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("src_move"));
    const QString dstDir = rootDir.filePath(QStringLiteral("dst_move"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir);

    const QString srcFile = QDir(srcDir).filePath(QStringLiteral("document.pdf"));
    const QByteArray testData(64 * 1024, 'M');
    {
        QFile f(srcFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(testData);
        f.close();
    }

    glancelot::CopyMoveService service;
    QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
    QSignalSpy mutatedSpy(&service, &glancelot::CopyMoveService::pathsMutated);

    const quint64 batchId = service.enqueueTransfer({srcFile}, dstDir,
                                                    glancelot::CopyMoveService::TransferMode::Move,
                                                    glancelot::CopyMoveService::CollisionPolicy::RenameBoth);
    QVERIFY(batchId > 0);

    QVERIFY(batchSpy.wait(5000));
    QCOMPARE(batchSpy.count(), 1);
    QCOMPARE(batchSpy.at(0).at(1).toInt(), 1); // successfulCount

    // Source must NO LONGER exist
    QVERIFY(!QFile::exists(srcFile));
    // Destination must exist with matching size
    const QString dstFile = QDir(dstDir).filePath(QStringLiteral("document.pdf"));
    QVERIFY(QFile::exists(dstFile));
    QCOMPARE(QFileInfo(dstFile).size(), static_cast<qint64>(testData.size()));

    QCOMPARE(mutatedSpy.count(), 1);
    QCOMPARE(mutatedSpy.at(0).at(2).toBool(), true); // isMove == true
}

void CopyMoveTests::testCollisionPolicies() {
    QDir rootDir(m_tempDir->path());
    const QString baseDir = rootDir.filePath(QStringLiteral("collisions"));
    const QString srcDir = QDir(baseDir).filePath(QStringLiteral("src"));
    const QString dstDir = QDir(baseDir).filePath(QStringLiteral("dst"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir);

    const QString testFileName = QStringLiteral("item.txt");
    const QString srcFile = QDir(srcDir).filePath(testFileName);
    const QString dstFile = QDir(dstDir).filePath(testFileName);

    // Initial destination content
    {
        QFile f(dstFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("ORIGINAL_DESTINATION");
        f.close();
    }

    // Source content
    {
        QFile f(srcFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("NEW_SOURCE_CONTENT");
        f.close();
    }

    glancelot::CopyMoveService service;

    // 1. Skip Policy
    {
        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.enqueueTransfer({srcFile}, dstDir,
                                glancelot::CopyMoveService::TransferMode::Copy,
                                glancelot::CopyMoveService::CollisionPolicy::Skip);
        QVERIFY(batchSpy.wait(5000));

        // Destination should remain unchanged
        QFile f(dstFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("ORIGINAL_DESTINATION"));
    }

    // 2. Overwrite Policy
    {
        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.enqueueTransfer({srcFile}, dstDir,
                                glancelot::CopyMoveService::TransferMode::Copy,
                                glancelot::CopyMoveService::CollisionPolicy::Overwrite);
        QVERIFY(batchSpy.wait(5000));

        // Destination should now have source content
        QFile f(dstFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("NEW_SOURCE_CONTENT"));
    }

    // 3. RenameBoth Policy
    {
        // Set dstFile back to original
        {
            QFile f(dstFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("ORIGINAL_DESTINATION");
            f.close();
        }

        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.enqueueTransfer({srcFile}, dstDir,
                                glancelot::CopyMoveService::TransferMode::Copy,
                                glancelot::CopyMoveService::CollisionPolicy::RenameBoth);
        QVERIFY(batchSpy.wait(5000));

        // Original dstFile still exists with original content
        {
            QFile f(dstFile);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("ORIGINAL_DESTINATION"));
        }

        // New candidate file exists: item (2).txt
        const QString renamedDst = QDir(dstDir).filePath(QStringLiteral("item (2).txt"));
        QVERIFY(QFile::exists(renamedDst));
        {
            QFile f(renamedDst);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), QByteArray("NEW_SOURCE_CONTENT"));
        }
    }
}

void CopyMoveTests::testDirectoryRecursiveTransfer() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("tree_src"));
    const QString subDir = QDir(srcDir).filePath(QStringLiteral("nested"));
    const QString dstDir = rootDir.filePath(QStringLiteral("tree_dst"));
    QDir().mkpath(subDir);
    QDir().mkpath(dstDir);

    const QString file1 = QDir(srcDir).filePath(QStringLiteral("top.txt"));
    const QString file2 = QDir(subDir).filePath(QStringLiteral("leaf.txt"));
    {
        QFile f(file1);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("TOP_DATA");
    }
    {
        QFile f(file2);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("LEAF_DATA");
    }

    glancelot::CopyMoveService service;

    // Test recursive copy
    {
        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.enqueueTransfer({srcDir}, dstDir,
                                glancelot::CopyMoveService::TransferMode::Copy,
                                glancelot::CopyMoveService::CollisionPolicy::RenameBoth);
        QVERIFY(batchSpy.wait(5000));

        const QString copiedRootDir = QDir(dstDir).filePath(QStringLiteral("tree_src"));
        QVERIFY(QDir(copiedRootDir).exists());
        QVERIFY(QFile::exists(QDir(copiedRootDir).filePath(QStringLiteral("top.txt"))));
        QVERIFY(QFile::exists(QDir(copiedRootDir).filePath(QStringLiteral("nested/leaf.txt"))));
        // Source should still exist
        QVERIFY(QFile::exists(file1));
        QVERIFY(QFile::exists(file2));
    }
}

void CopyMoveTests::testPauseResumeCancel() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("pause_src"));
    const QString dstDir = rootDir.filePath(QStringLiteral("pause_dst"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir);

    // Create a 5MB file to allow pause/cancel testing
    const QString bigFile = QDir(srcDir).filePath(QStringLiteral("bigfile.bin"));
    {
        QFile f(bigFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QByteArray chunk(256 * 1024, 'Z');
        for (int i = 0; i < 20; ++i) {
            f.write(chunk);
        }
    }

    glancelot::CopyMoveService service;
    QSignalSpy pausedSpy(&service, &glancelot::CopyMoveService::pausedChanged);
    QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);

    service.enqueueTransfer({bigFile}, dstDir, glancelot::CopyMoveService::TransferMode::Copy);

    // Pause
    service.pause();
    QVERIFY(service.paused());

    // Resume
    service.resume();
    QVERIFY(!service.paused());

    // Cancel
    service.cancel();

    QVERIFY(batchSpy.wait(5000));
}

void CopyMoveTests::testClipboardCutCopyPaste() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("clip_src"));
    const QString dstDir1 = rootDir.filePath(QStringLiteral("clip_dst1"));
    const QString dstDir2 = rootDir.filePath(QStringLiteral("clip_dst2"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir1);
    QDir().mkpath(dstDir2);

    const QString testFile = QDir(srcDir).filePath(QStringLiteral("clip.txt"));
    {
        QFile f(testFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("CLIPBOARD_CONTENT");
    }

    glancelot::CopyMoveService service;
    QSignalSpy clipSpy(&service, &glancelot::CopyMoveService::clipboardChanged);

    // 1. Mark Copy
    service.markCopy({testFile});
    QCOMPARE(clipSpy.count(), 1);
    QVERIFY(service.hasClipboardTargets());
    QCOMPARE(service.clipboardMode(), QStringLiteral("copy"));
    QCOMPARE(service.clipboardTargets(), QStringList{testFile});

    // Paste to dstDir1
    {
        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.pasteTo(dstDir1);
        QVERIFY(batchSpy.wait(5000));
        QVERIFY(QFile::exists(QDir(dstDir1).filePath(QStringLiteral("clip.txt"))));
        // Clipboard remains intact for copy mode
        QVERIFY(service.hasClipboardTargets());
    }

    // 2. Mark Cut
    service.markCut({testFile});
    QVERIFY(service.hasClipboardTargets());
    QCOMPARE(service.clipboardMode(), QStringLiteral("cut"));

    // Paste to dstDir2 (Move)
    {
        QSignalSpy batchSpy(&service, &glancelot::CopyMoveService::batchFinished);
        service.pasteTo(dstDir2);
        QVERIFY(batchSpy.wait(5000));
        QVERIFY(QFile::exists(QDir(dstDir2).filePath(QStringLiteral("clip.txt"))));
        // Source should now be moved
        QVERIFY(!QFile::exists(testFile));
        // Clipboard should be cleared after cut paste
        QVERIFY(!service.hasClipboardTargets());
    }
}

void CopyMoveTests::testViewerControllerReconciliation() {
    QDir rootDir(m_tempDir->path());
    const QString srcDir = rootDir.filePath(QStringLiteral("recon_src"));
    const QString dstDir = rootDir.filePath(QStringLiteral("recon_dst"));
    QDir().mkpath(srcDir);
    QDir().mkpath(dstDir);

    const QString imgFile = QDir(srcDir).filePath(QStringLiteral("sample.jpg"));
    {
        QFile f(imgFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("DUMMY_IMAGE_DATA");
    }

    ViewerController controller;
    controller.open(imgFile);
    QCOMPARE(QDir::cleanPath(controller.filePath()), QDir::cleanPath(imgFile));

    QVERIFY(controller.copyMoveService() != nullptr);
    QSignalSpy batchSpy(controller.copyMoveService(), &glancelot::CopyMoveService::batchFinished);

    controller.copyMoveService()->enqueueTransfer({imgFile}, dstDir, glancelot::CopyMoveService::TransferMode::Move);
    QVERIFY(batchSpy.wait(5000));

    // Verify destination exists and source is gone
    const QString dstFile = QDir(dstDir).filePath(QStringLiteral("sample.jpg"));
    QVERIFY(QFile::exists(dstFile));
    QVERIFY(!QFile::exists(imgFile));

    // Controller's filePath must be updated to the new destination path!
    QCOMPARE(QDir::cleanPath(controller.filePath()), QDir::cleanPath(dstFile));
}

// ---- COPY-SAFETY-01 ------------------------------------------------------------------------------------------

namespace {

using glancelot::CopyMoveService;
namespace copy_safety = glancelot::copy_safety;
namespace journal = glancelot::journal;
namespace mutation_journal = glancelot::mutation_journal;

// Deterministic, non-repeating bytes so a truncated or mixed-up file never matches by accident.
QByteArray makeData(int size, quint32 seed) {
    QByteArray data(size, Qt::Uninitialized);
    quint32 state = seed * 2654435761u + 1u;
    for (int i = 0; i < size; ++i) {
        state = state * 1664525u + 1013904223u;
        data[i] = static_cast<char>(state >> 24);
    }
    return data;
}

bool writeBytes(const QString& path, const QByteArray& data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}

QByteArray sha256Of(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray("<missing>");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&f);
    return hash.result().toHex();
}

// The sweep takes only temporaries older than 24 hours.
struct SweepADayLater {
    SweepADayLater() { copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000; }
    ~SweepADayLater() { copy_safety::sweepClockAheadForTesting = 0; }
};

// The sweep needs a journal. This one names nothing and records nothing.
struct EmptyJournal {
    struct Journal final : mutation_journal::Journal {
        journal::Status probe() override { return {journal::Code::Unwritable, {}}; }
        std::unique_ptr<mutation_journal::Record> begin(const journal::OperationHeader&, journal::Status* status) override {
            if (status) *status = probe();
            return nullptr;
        }
        QString reason(const journal::Status&) const override { return QStringLiteral("folder"); }
        copy_safety::Unnamed unnamedNow() const override { return [](const QStringList& files, const std::stop_token&) { return files; }; }
    };
    EmptyJournal() { mutation_journal::install(std::make_shared<Journal>()); }
    ~EmptyJournal() { mutation_journal::install(nullptr); }
};

// Temporaries and replace backups (".~gl*" and ".~gb*"), by prefix rather than the sweep's exact pattern, so a
// leaked file of either kind fails the test.
QStringList temporariesIn(const QString& dir) {
    QStringList found;
    const QStringList names = QDir(dir).entryList(QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString& name : names) {
        if (name.startsWith(QLatin1String(".~gl")) || name.startsWith(QLatin1String(".~gb"))) found.append(name);
    }
    found.sort();
    return found;
}

// Clears the process-wide fault hook when a test scope ends, even after a failed QVERIFY.
struct FaultHookScope {
    explicit FaultHookScope(copy_safety::FaultHook hook) { copy_safety::setFaultHookForTesting(std::move(hook)); }
    ~FaultHookScope() { copy_safety::setFaultHookForTesting({}); }
};

struct BatchOutcome {
    bool finished{false};
    int succeeded{-1};
    int failed{-1};
    QString lastError;
};

BatchOutcome runTransfer(CopyMoveService& service, const QString& source, const QString& destinationDir,
                         CopyMoveService::TransferMode mode,
                         CopyMoveService::CollisionPolicy policy = CopyMoveService::CollisionPolicy::Overwrite) {
    QSignalSpy batchSpy(&service, &CopyMoveService::batchFinished);
    QSignalSpy itemSpy(&service, &CopyMoveService::itemFinished);
    service.enqueueTransfer({source}, destinationDir, mode, policy);
    BatchOutcome outcome;
    outcome.finished = batchSpy.wait(15000) && QTest::qWaitFor([] { return copy_safety::sweepsPendingForTesting == 0; }, 15000);
    if (outcome.finished) {
        outcome.succeeded = batchSpy.at(0).at(1).toInt();
        outcome.failed = batchSpy.at(0).at(2).toInt();
    }
    for (const auto& args : itemSpy) {
        if (!args.at(2).toBool()) outcome.lastError = args.at(3).toString();
    }
    return outcome;
}

// A folder with "target.bin" (the user's existing file) and a source folder with a different "target.bin".
struct OverwriteFixture {
    QString targetDir;
    QString sourceDir;
    QString target;
    QString source;
    QByteArray targetHash;
    QByteArray sourceHash;
};

bool makeFixture(const QString& root, const QString& name, OverwriteFixture& fx, int sourceSize = 1024 * 1024,
                 const QString& sourceRoot = QString()) {
    fx.targetDir = QDir(root).filePath(name + QStringLiteral("/dst"));
    fx.sourceDir = QDir(sourceRoot.isEmpty() ? root : sourceRoot).filePath(name + QStringLiteral("/src"));
    if (!QDir().mkpath(fx.targetDir) || !QDir().mkpath(fx.sourceDir)) return false;
    fx.target = QDir(fx.targetDir).filePath(QStringLiteral("target.bin"));
    fx.source = QDir(fx.sourceDir).filePath(QStringLiteral("target.bin"));
    if (!writeBytes(fx.target, makeData(700 * 1024 + 13, 1)) || !writeBytes(fx.source, makeData(sourceSize, 2))) return false;
    fx.targetHash = sha256Of(fx.target);
    fx.sourceHash = sha256Of(fx.source);
    return fx.targetHash != fx.sourceHash;
}

} // namespace

void CopyMoveTests::testOverwriteTemporaryNaming() {
    const QString target = QDir(m_tempDir->path()).filePath(QStringLiteral("naming/photo [1].jpg"));
    const QString temp = copy_safety::temporaryPathFor(target);
    QCOMPARE(QFileInfo(temp).absolutePath(), QFileInfo(target).absolutePath());
    QVERIFY(copy_safety::isTemporaryName(QFileInfo(temp).fileName()));
    QVERIFY(temp != copy_safety::temporaryPathFor(target));
    // Short and independent of the target's name (review N2): ".~gl" + 8 hex + ".tmp".
    QCOMPARE(QFileInfo(temp).fileName().size(), 16);
    const QString longTarget = QDir(m_tempDir->path()).filePath(QString(240, QLatin1Char('x')) + QStringLiteral(".jpg"));
    QCOMPARE(QFileInfo(copy_safety::temporaryPathFor(longTarget)).fileName().size(), 16);

    QVERIFY(copy_safety::isTemporaryName(QStringLiteral(".~gl0123abcd.tmp")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral("a.jpg")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral("~gl0123abcd.tmp")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral(".~gl0123ABCD.tmp")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral(".~gl0123.tmp")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral(".~gl0123abcd.tmp.jpg")));
    QVERIFY(!copy_safety::isTemporaryName(QStringLiteral(".~gb0123abcd.tmp"))); // a replace backup is never swept
}

void CopyMoveTests::testOverwriteReplacesTargetOnlyAfterCompleteCopy() {
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_success"), fx));

    // Inspect the target after every chunk: a crash at any of these points would leave it intact.
    std::atomic<int> chunks{0};
    std::atomic<bool> targetChangedDuringCopy{false};
    std::atomic<bool> temporaryMissingDuringCopy{false};
    const QByteArray originalHash = fx.targetHash;
    const QString target = fx.target;
    const QString targetDir = fx.targetDir;
    FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) {
        if (point == copy_safety::FaultPoint::AfterChunk) {
            ++chunks;
            if (sha256Of(target) != originalHash) targetChangedDuringCopy = true;
            if (temporariesIn(targetDir).size() != 1) temporaryMissingDuringCopy = true;
        }
        return false;
    });

    CopyMoveService service;
    QSignalSpy mutatedSpy(&service, &CopyMoveService::pathsMutated);
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.succeeded, 1);
    QCOMPARE(outcome.failed, 0);
    QVERIFY(chunks.load() > 1);
    QVERIFY(!targetChangedDuringCopy.load());
    QVERIFY(!temporaryMissingDuringCopy.load());
    QCOMPARE(sha256Of(fx.target), fx.sourceHash);
    QCOMPARE(sha256Of(fx.source), fx.sourceHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
    QCOMPARE(service.transferredBytes(), QFileInfo(fx.source).size());
    QCOMPARE(mutatedSpy.count(), 1);
    QCOMPARE(mutatedSpy.at(0).at(1).toStringList(), QStringList{QDir::cleanPath(fx.target)});
}

void CopyMoveTests::testOverwriteSourceReadFailureKeepsTarget() {
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_read_fail"), fx));
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
        return point == copy_safety::FaultPoint::Read && bytes >= 256 * 1024;
    });

    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.succeeded, 0);
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(sha256Of(fx.source), fx.sourceHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteShrinkingSourceKeepsTarget() {
    // A real short read: another program truncates the source while it is being copied.
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_shrinking_source"), fx));
    const QString source = fx.source;
    std::atomic<bool> truncated{false};
    FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
        if (point == copy_safety::FaultPoint::Read && bytes >= 128 * 1024 && !truncated.exchange(true)) {
            QFile::resize(source, 200 * 1024);
        }
        return false;
    });

    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QVERIFY(truncated.load());
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteWriteFailureKeepsTarget() {
    // Simulated full volume part-way through the copy.
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_write_fail"), fx));
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
        return point == copy_safety::FaultPoint::Write && bytes >= 512 * 1024;
    });

    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.succeeded, 0);
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(sha256Of(fx.source), fx.sourceHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteSyncFailureKeepsTarget() {
    // Simulated full volume when the written data is flushed to disk.
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_sync_fail"), fx));
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::Sync;
    });

    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteCancelMidCopyKeepsTarget() {
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_cancel"), fx, 4 * 1024 * 1024));
    CopyMoveService service;
    std::atomic<qint64> cancelledAt{-1};
    FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
        if (point == copy_safety::FaultPoint::AfterChunk && bytes >= 1024 * 1024 && cancelledAt.load() < 0) {
            cancelledAt = bytes;
            service.cancel();
        }
        return false;
    });

    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QVERIFY(cancelledAt.load() > 0);
    QVERIFY(cancelledAt.load() < QFileInfo(fx.source).size());
    QCOMPARE(outcome.succeeded, 0);
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(sha256Of(fx.source), fx.sourceHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteReplaceFailureKeepsTargetAndSource() {
    // The last step fails (Windows: access denied or a sharing violation on the target).
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::Replace;
    });
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), mode == CopyMoveService::TransferMode::Copy ? QStringLiteral("ow_replace_copy")
                                                                                         : QStringLiteral("ow_replace_move"), fx));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QVERIFY2(outcome.lastError.contains(QStringLiteral("Original kept")), qPrintable(outcome.lastError));
        QCOMPARE(sha256Of(fx.target), fx.targetHash);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
    }
}

void CopyMoveTests::testOverwriteRemovesCrashLeftover() {
    // State after a crash between writing the temporary and replacing the target: the target is the
    // original and a partial temporary sits beside it. The next Overwrite into that folder clears it.
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_crash_leftover"), fx));
    const QString leftover = QDir(fx.targetDir).filePath(QStringLiteral(".~gldeadbeef.tmp"));
    const QString otherLeftover = QDir(fx.targetDir).filePath(QStringLiteral(".~gl01234567.tmp"));
    QVERIFY(writeBytes(leftover, makeData(300 * 1024, 2)));
    QVERIFY(writeBytes(otherLeftover, makeData(10, 3)));
    // Look-alike user files, and a replace backup (which may hold the only copy of an original), are never touched.
    const QStringList userFiles = {QStringLiteral(".~gb0000beef.tmp"), QStringLiteral(".~gl1234.tmp"),
                                   QStringLiteral(".~gldeadbeef.tmp.txt"), QStringLiteral("~gldeadbeef.tmp")};
    for (const QString& name : userFiles) QVERIFY(writeBytes(QDir(fx.targetDir).filePath(name), QByteArray("user")));
    QCOMPARE(sha256Of(fx.target), fx.targetHash);

    // Young ones may be another window's; their modified time says nothing, because a copy is given its original's (B2-SLIM-B2).
    {
        QFile old(leftover);
        QVERIFY(old.open(QIODevice::ReadWrite));
        QVERIFY(old.setFileTime(QDateTime::currentDateTime().addYears(-2), QFileDevice::FileModificationTime));
    }
    QCOMPARE(copy_safety::removeStaleTemporaries(fx.targetDir), 0);
    QVERIFY(QFile::exists(leftover) && QFile::exists(otherLeftover));

    const SweepADayLater later;
    const EmptyJournal journal;
    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.succeeded, 1);
    QCOMPARE(sha256Of(fx.target), fx.sourceHash);
    QCOMPARE(temporariesIn(fx.targetDir), (QStringList{QStringLiteral(".~gb0000beef.tmp"), QStringLiteral(".~gl1234.tmp"),
                                                       QStringLiteral(".~gldeadbeef.tmp.txt")}));
    for (const QString& name : userFiles) QVERIFY2(QFile::exists(QDir(fx.targetDir).filePath(name)), qPrintable(name));
}

void CopyMoveTests::testOverwriteCrashLeftoverWithFailedCopyKeepsTarget() {
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_crash_then_fail"), fx));
    const QString leftover = QDir(fx.targetDir).filePath(QStringLiteral(".~gldeadbeef.tmp"));
    QVERIFY(writeBytes(leftover, makeData(1024 * 1024, 2)));
    const SweepADayLater later;
    const EmptyJournal journal;
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
        return point == copy_safety::FaultPoint::Read && bytes > 0;
    });

    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(outcome.failed, 1);
    QCOMPARE(sha256Of(fx.target), fx.targetHash);
    QCOMPARE(temporariesIn(fx.targetDir), QStringList());
}

void CopyMoveTests::testOverwriteMoveSameVolume() {
    // Success: one atomic rename replaces the target and the source is gone.
    {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_move_same"), fx));
        CopyMoveService service;
        QSignalSpy mutatedSpy(&service, &CopyMoveService::pathsMutated);
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Move);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.succeeded, 1);
        QCOMPARE(sha256Of(fx.target), fx.sourceHash);
        QVERIFY(!QFile::exists(fx.source));
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
        QCOMPARE(mutatedSpy.count(), 1);
        QCOMPARE(mutatedSpy.at(0).at(2).toBool(), true);
    }
    // Failure of every replace: the rename and the copy fallback both fail and nothing changes.
    {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_move_same_fail"), fx));
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
            return point == copy_safety::FaultPoint::Replace;
        });
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Move);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QCOMPARE(sha256Of(fx.target), fx.targetHash);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
    }
}

void CopyMoveTests::testOverwriteMoveCrossVolume() {
    // A folder on a different volume: GLANCELOT_CROSS_VOLUME_DIR (any platform), else /dev/shm on Linux.
    QString otherRoot = qEnvironmentVariable("GLANCELOT_CROSS_VOLUME_DIR");
#ifdef Q_OS_LINUX
    if (otherRoot.isEmpty() && QDir(QStringLiteral("/dev/shm")).exists()) otherRoot = QStringLiteral("/dev/shm");
#endif
    if (otherRoot.isEmpty()) QSKIP("Set GLANCELOT_CROSS_VOLUME_DIR to a folder on another volume to run this test.");
    QTemporaryDir otherVolume(QDir(otherRoot).filePath(QStringLiteral("glancelot-copy-safety-XXXXXX")));
    if (!otherVolume.isValid()) QSKIP("Cannot create a folder on the other volume.");
    if (QStorageInfo(otherVolume.path()).device() == QStorageInfo(m_tempDir->path()).device()) {
        QSKIP("The other folder is on the same volume as the test folder.");
    }

    // Success: verified copy into a temporary on the target volume, replace, then the source is deleted.
    {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_move_cross"), fx, 1024 * 1024, otherVolume.path()));
        std::atomic<bool> sourceGoneBeforeReplace{false};
        const QString source = fx.source;
        FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point == copy_safety::FaultPoint::Replace && !QFile::exists(source)) sourceGoneBeforeReplace = true;
            return false;
        });
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Move);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.succeeded, 1);
        QVERIFY(!sourceGoneBeforeReplace.load());
        QCOMPARE(sha256Of(fx.target), fx.sourceHash);
        QVERIFY(!QFile::exists(fx.source));
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
    }
    // Failure part-way: target and source both intact.
    {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_move_cross_fail"), fx, 1024 * 1024, otherVolume.path()));
        FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64 bytes) {
            return point == copy_safety::FaultPoint::Read && bytes >= 512 * 1024;
        });
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Move);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QCOMPARE(sha256Of(fx.target), fx.targetHash);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
        QCOMPARE(temporariesIn(fx.sourceDir), QStringList());
    }
}

void CopyMoveTests::testOverwriteReadOnlyTargetKeepsTarget() {
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), mode == CopyMoveService::TransferMode::Copy ? QStringLiteral("ow_readonly_copy")
                                                                                         : QStringLiteral("ow_readonly_move"), fx));
        const QFileDevice::Permissions original = QFile::permissions(fx.target);
        QVERIFY(QFile::setPermissions(fx.target, QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        const QByteArray targetHashAfter = sha256Of(fx.target);
        const bool targetStillReadOnly = !QFileInfo(fx.target).permission(QFileDevice::WriteOwner);
        QFile::setPermissions(fx.target, original);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QCOMPARE(outcome.lastError, QStringLiteral("Destination file is read-only."));
        QCOMPARE(targetHashAfter, fx.targetHash);
        QVERIFY(targetStillReadOnly);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(temporariesIn(fx.targetDir), QStringList());
    }
}

void CopyMoveTests::testOverwriteOntoItselfKeepsFile() {
    // Copy or move a file into its own folder with Overwrite: the "target" is the source itself.
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        const QString dir = QDir(m_tempDir->path()).filePath(mode == CopyMoveService::TransferMode::Copy
                                                                 ? QStringLiteral("ow_self_copy") : QStringLiteral("ow_self_move"));
        QVERIFY(QDir().mkpath(dir));
        const QString file = QDir(dir).filePath(QStringLiteral("self.bin"));
        QVERIFY(writeBytes(file, makeData(300 * 1024, 5)));
        const QByteArray hash = sha256Of(file);
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, file, dir, mode);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QCOMPARE(sha256Of(file), hash);
        QCOMPARE(temporariesIn(dir), QStringList());
    }
}

// ---- COPY-SAFETY-01 review round 1 -----------------------------------------------------------------------------

void CopyMoveTests::testOverwriteFallbackKeepsAttributes() {
#ifndef Q_OS_WIN
    QSKIP("The ReplaceFileW fallback exists only on Windows.");
#else
    // ReplaceFileW reports "not supported" (as on some redirectors): the MoveFileExW fallback still gives the
    // replaced file the target's hidden, system and not-indexed attributes.
    constexpr DWORD kept = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::ReplaceUnsupported;
    });
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_fallback_attrs_") + QLatin1String(cstest::modeName(mode)), fx));
        QVERIFY(cstest::addAttributes(fx.target, kept));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        const DWORD attributes = cstest::attributesOf(fx.target);
        cstest::clearAttributes(fx.target);
        QVERIFY(outcome.finished);
        QVERIFY2(outcome.succeeded == 1, qPrintable(outcome.lastError));
        QCOMPARE(sha256Of(fx.target), fx.sourceHash);
        QCOMPARE(attributes & kept, kept);
        QCOMPARE(QFile::exists(fx.source), mode == CopyMoveService::TransferMode::Copy);
        QCOMPARE(cstest::entriesIn(fx.targetDir), QStringList{QStringLiteral("target.bin")});
    }
#endif
}

void CopyMoveTests::testOverwriteFallbackRefusesExplicitPermissions() {
#ifndef Q_OS_WIN
    QSKIP("The ReplaceFileW fallback exists only on Windows.");
#else
    // The fallback cannot carry the target's own permissions over, so it refuses instead of loosening them.
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::ReplaceUnsupported;
    });
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_fallback_acl_") + QLatin1String(cstest::modeName(mode)), fx));
        QVERIFY(cstest::grantLocalServiceRead(fx.target));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QVERIFY2(outcome.lastError.contains(QStringLiteral("own permissions")) && outcome.lastError.contains(QStringLiteral("Original kept")),
                 qPrintable(outcome.lastError));
        QCOMPARE(sha256Of(fx.target), fx.targetHash);
        QVERIFY(cstest::aclStateOf(fx.target).localServiceExplicit);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(cstest::entriesIn(fx.targetDir), QStringList{QStringLiteral("target.bin")});
        QCOMPARE(cstest::entriesIn(fx.sourceDir), QStringList{QStringLiteral("target.bin")});
    }
#endif
}

void CopyMoveTests::testOverwritePartialReplaceRestoresOriginal() {
#ifndef Q_OS_WIN
    QSKIP("ReplaceFileW partial failures exist only on Windows.");
#else
    // ReplaceFileW renamed the target to its backup name and then failed (ERROR_UNABLE_TO_MOVE_REPLACEMENT_2):
    // the original is moved back, so the target is byte-identical and no backup or temporary remains.
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::ReplacePartial;
    });
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_partial_") + QLatin1String(cstest::modeName(mode)), fx));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QVERIFY2(outcome.lastError.contains(QStringLiteral("Original kept")), qPrintable(outcome.lastError));
        QCOMPARE(sha256Of(fx.target), fx.targetHash);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(cstest::entriesIn(fx.targetDir), QStringList{QStringLiteral("target.bin")});
        QCOMPARE(cstest::entriesIn(fx.sourceDir), QStringList{QStringLiteral("target.bin")});
    }
#endif
}

void CopyMoveTests::testOverwritePartialReplaceUnrecoverableKeepsBackup() {
#ifndef Q_OS_WIN
    QSKIP("ReplaceFileW partial failures exist only on Windows.");
#else
    // Worst case: the original sits under the backup name and cannot be moved back. Nothing is written at the
    // target's name, the backup is reported and kept (the sweep never removes it), and the source is kept.
    FaultHookScope hook([](copy_safety::FaultPoint point, const QString&, qint64) {
        return point == copy_safety::FaultPoint::ReplacePartial || point == copy_safety::FaultPoint::RestoreBackup;
    });
    for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move}) {
        OverwriteFixture fx;
        QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_partial_lost_") + QLatin1String(cstest::modeName(mode)), fx));
        CopyMoveService service;
        const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, mode);
        QVERIFY(outcome.finished);
        QCOMPARE(outcome.failed, 1);
        QVERIFY2(outcome.lastError.contains(QStringLiteral("the original file is kept as")), qPrintable(outcome.lastError));
        QVERIFY2(!outcome.lastError.contains(QStringLiteral("Original kept")), qPrintable(outcome.lastError));
        QVERIFY(!QFile::exists(fx.target));
        const QStringList entries = cstest::entriesIn(fx.targetDir);
        QCOMPARE(entries.size(), 1);
        QVERIFY2(entries.first().startsWith(QLatin1String(".~gb")), qPrintable(entries.first()));
        QVERIFY2(outcome.lastError.contains(entries.first()), qPrintable(outcome.lastError));
        QCOMPARE(sha256Of(QDir(fx.targetDir).filePath(entries.first())), fx.targetHash);
        QCOMPARE(sha256Of(fx.source), fx.sourceHash);
        QCOMPARE(cstest::entriesIn(fx.sourceDir), QStringList{QStringLiteral("target.bin")});
    }
#endif
}

void CopyMoveTests::testOverwriteSweepSkipsInFlightTemporaryInAnyCase() {
#ifndef Q_OS_WIN
    QSKIP("Only Windows folder names compare case-insensitively.");
#else
    // Another batch sweeps the same folder spelled in different case (review N4) in the window between closing
    // the finished temporary and replacing the target, when nothing holds the file open: the in-flight
    // temporary must be recognised and kept.
    OverwriteFixture fx;
    QVERIFY(makeFixture(m_tempDir->path(), QStringLiteral("ow_sweep_case"), fx, 2 * 1024 * 1024));
    const QString otherSpelling = fx.targetDir.toUpper();
    QVERIFY(otherSpelling != fx.targetDir);
    std::atomic<int> removed{-1};
    std::atomic<int> temporariesAfterSweep{-1};
    const QString targetDir = fx.targetDir;
    const SweepADayLater later;
    FaultHookScope hook([&](copy_safety::FaultPoint point, const QString&, qint64) {
        if (point == copy_safety::FaultPoint::Replace && removed.load() < 0) {
            removed = copy_safety::removeStaleTemporaries(otherSpelling);
            temporariesAfterSweep = int(temporariesIn(targetDir).size());
        }
        return false;
    });
    CopyMoveService service;
    const BatchOutcome outcome = runTransfer(service, fx.source, fx.targetDir, CopyMoveService::TransferMode::Copy);
    QVERIFY(outcome.finished);
    QCOMPARE(removed.load(), 0);
    QCOMPARE(temporariesAfterSweep.load(), 1);
    QCOMPARE(outcome.succeeded, 1);
    QCOMPARE(sha256Of(fx.target), fx.sourceHash);
    QCOMPARE(cstest::entriesIn(fx.targetDir), QStringList{QStringLiteral("target.bin")});
#endif
}

QTEST_MAIN(CopyMoveTests)
#include "copy_move_tests.moc"

