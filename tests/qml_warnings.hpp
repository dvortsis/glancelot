#pragma once
// A test fails when its window warns about `pattern`. Use this instead of QTest::failOnWarning, which takes no lock in Qt 6.8.3: a warning of
// another thread, such as the one that watches a folder which has just gone, reads the list while the end of a test empties it, and the program
// crashes. So what other threads say goes straight to the log. The window's own warnings come from the main thread.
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
inline void failOnQmlWarning(const QRegularExpression& pattern) {
    if (!testlibsHandler) testlibsHandler = qInstallMessageHandler(mainThreadsMessages); // testlib puts the one before it back at the end
    QTest::failOnWarning(pattern);
}
