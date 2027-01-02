#pragma once
// A test fails when the main thread warns about `pattern`. Use this instead of QTest::failOnWarning, which in Qt 6.8.3 isn't made for warnings
// of other threads, such as the one that watches folders. What those say goes straight to the log. Call it in init(), for each test again.
// The window's own warnings, and those of the processes that decode photos and make thumbnails, come from the main thread. The processes for
// animations and sidecars belong to threads of their own, so no test fails on a warning of theirs.
#include <QCoreApplication>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <atomic>
#include <cstdio>

inline std::atomic<QtMessageHandler> testlibsHandler{nullptr};
inline void mainThreadsMessages(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    const auto* app = QCoreApplication::instance();
    const auto handler = testlibsHandler.load();
    if (handler && (type == QtFatalMsg || !app || QThread::currentThread() == app->thread())) return handler(type, context, text);
    std::fprintf(stderr, "%s\n", qPrintable(qFormatLogMessage(type, context, text)));
}
inline void failOnMainThreadWarning(const QRegularExpression& pattern) {
    // testlib puts the handler before its own back at the end, and its own again with -repeat.
    if (const auto before = qInstallMessageHandler(mainThreadsMessages); before != mainThreadsMessages) testlibsHandler = before;
    QTest::failOnWarning(pattern);
}
