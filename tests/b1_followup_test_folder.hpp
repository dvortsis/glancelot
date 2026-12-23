#pragma once
// B1-FOLLOWUP: these suites change folders and then cut, delete and rename, so a mistake must not reach a real file. Every temporary
// folder they make is at least two levels below the PC's own one, and a command on anything outside fails.
#include "ui_test_support.hpp"
#include <optional>

namespace b1_followup {
class TestFolder {
    std::optional<QTemporaryDir> dir;
    QString root;
public:
    // In initTestCase: from here on QTemporaryDir makes its folders in this one.
    void use() {
        dir.emplace();
        QVERIFY(dir->isValid() && QDir(dir->path()).mkpath("box/files"));
        root = QDir(dir->filePath("box")).canonicalPath();
        const QByteArray files = QDir::toNativeSeparators(root + "/files").toLocal8Bit();
        for (const char* name : {"TMPDIR", "TMP", "TEMP"}) qputenv(name, files);
        QTemporaryDir probe;
        QVERIFY2(probe.isValid() && holds(probe.path()), qPrintable(probe.path()));
    }
    bool holds(const QString& path) const {
        if (root.isEmpty() || path.isEmpty()) return false;
        QFileInfo info(QDir::cleanPath(path));
        QString rest;
        while (!info.exists() && info.path() != info.filePath()) { rest = "/" + info.fileName() + rest; info.setFile(info.path()); } // gone, or not there yet
        return (info.canonicalFilePath() + rest + "/").startsWith(root + "/", Qt::CaseInsensitive);
    }
    // Whether a command may run: what the window shows, and what the command would take, is inside. If not, the test has failed.
    bool allows(Harness& h) const {
        QVariant target;
        QMetaObject::invokeMethod(h.window, "actionTarget", Q_RETURN_ARG(QVariant, target));
        QStringList paths = target.toMap()["paths"].toStringList();
        paths << target.toMap()["current"].toString() << h.viewer.filePath() << h.viewer.directory() << h.fileGrid.directory();
        for (const QString& path : paths) if (!path.isEmpty() && !holds(path)) {
            QTest::qFail(qPrintable("Refused, outside the test folder: " + path), __FILE__, __LINE__);
            return false;
        }
        return true;
    }
};
inline TestFolder testFolder;
}
