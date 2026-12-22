// SAFETY-02: text from files, folders, settings and errors is shown character for character, and the QML engine
// loads nothing from another computer.
//
// everyTextElementIsLiteral reads the QML source, so it fails when a new element is added without a decision. Its
// message says how to fix it. The other cases check the shipped Main.qml and the engine barrier.
#include "ui_test_support.hpp"
#include "offline_engine.hpp"
#include <QBuffer>
#include <QDirIterator>
#include <QFontMetricsF>
#include <QQmlComponent>
#include <QQmlExpression>
#include <QSet>
#include <QTcpServer>
#include <QtEndian>

namespace {
// ---- The source check

// Elements that may keep a Controls default label, which treats markup as formatting: their text is fixed in the
// source. Add an entry only for text that can never hold a name, a path, a file's metadata, a setting or an error.
const QSet<QString>& fixedTextControls() {
    static const QSet<QString> ids{
        // The favourites menu: seven rows with constant captions.
        "FolderTree.qml#miOpen", "FolderTree.qml#miUp", "FolderTree.qml#miDown", "FolderTree.qml#miAlias",
        "FolderTree.qml#miRemoveAlias", "FolderTree.qml#miCopy", "FolderTree.qml#miRemove",
    };
    return ids;
}

struct Element {
    QString type;
    int line{};
    QString own; // this object's own source: comments dropped, strings emptied, nested blocks reduced to {}
    QString value(const char* property) const {
        const QRegularExpression pattern(QStringLiteral("(?:^|[;\\n])[ \\t]*%1[ \\t]*:[ \\t]*([^;\\n]*)").arg(QRegularExpression::escape(QLatin1String(property))));
        const auto match = pattern.match(own);
        return match.hasMatch() ? match.captured(1).trimmed() : QString();
    }
};

// Every object in a QML source, in closing order. JavaScript blocks come back with an empty type.
QList<Element> qmlElements(const QString& source) {
    static const QRegularExpression typeName(QStringLiteral("(?:[A-Za-z_]\\w*\\.)*([A-Z]\\w*)\\s*$"));
    QList<Element> done, open{{}};
    int line = 1;
    QChar previous; // last character that was not a space, to tell a regular expression from a division
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i), next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (c == '\r') continue;
        if (c == '\n') { ++line; open.last().own += c; continue; }
        if (c == '/' && next == '/') { while (i + 1 < source.size() && source.at(i + 1) != '\n') ++i; continue; }
        if (c == '/' && next == '*') {
            for (i += 2; i < source.size() && !(source.at(i) == '/' && source.at(i - 1) == '*'); ++i) if (source.at(i) == '\n') ++line;
            continue;
        }
        const bool regex = c == '/' && (previous.isNull() || QStringLiteral("(,=:[!&|?{};>").contains(previous));
        if (c == '"' || c == '\'' || c == '`' || regex) {
            bool set = false; // inside [...] of a regular expression, where / does not end it
            for (++i; i < source.size() && (source.at(i) != c || set); ++i) {
                if (source.at(i) == '\n') ++line;
                if (source.at(i) == '\\') ++i;
                else if (regex && source.at(i) == '[') set = true;
                else if (regex && source.at(i) == ']') set = false;
            }
            open.last().own += QStringLiteral("\"\"");
            previous = '"';
            continue;
        }
        if (c == '{') {
            const auto match = typeName.match(open.last().own);
            open.last().own += '{';
            open.append({match.hasMatch() ? match.captured(1) : QString(), line, {}});
        } else if (c == '}' && open.size() > 1) {
            done.append(open.takeLast());
            open.last().own += '}';
        } else {
            open.last().own += c;
        }
        if (!c.isSpace()) previous = c;
    }
    if (open.size() != 1) done.append({QStringLiteral("(unbalanced braces)"), line, {}});
    return done;
}

QStringList literalTextProblems(const QString& file, const QString& source) {
    static const QSet<QString> text{"Text", "Label", "TextEdit", "TextArea"};
    static const QSet<QString> labelled{"AbstractButton", "Button", "ToolButton", "RoundButton", "DelayButton", "TabButton", "CheckBox", "RadioButton",
        "Switch", "ItemDelegate", "CheckDelegate", "RadioDelegate", "SwitchDelegate", "SwipeDelegate", "MenuItem", "MenuBarItem", "ComboBox", "ToolTip"};
    static const QRegularExpression fixedPlaceholder(QStringLiteral("^(?:qsTr\\(\"\"\\)(?:\\.arg\\([\\w.]+\\.length\\))?|\"\")$"));
    static const QRegularExpression loadsIntoCanvas(QStringLiteral("\\bloadImage\\b"));
    QStringList problems;
    const auto report = [&](const Element& e, const QString& what) { problems << QStringLiteral("ui/%1:%2 %3: %4").arg(file).arg(e.line).arg(e.type, what); };
    for (const Element& e : qmlElements(source)) {
        const QString format = e.value("textFormat");
        if (e.type.startsWith('(')) report(e, QStringLiteral("the source could not be read; fix qmlElements() in tests/literal_text_ui_tests.cpp"));
        if (text.contains(e.type) && format.isEmpty())
            report(e, QStringLiteral("add \"textFormat: Text.PlainText\" as its first line"));
        if (!format.isEmpty() && format != QLatin1String("Text.PlainText") && format != QLatin1String("TextEdit.PlainText"))
            report(e, QStringLiteral("textFormat must be Text.PlainText; other formats act on markup inside names and metadata"));
        if (labelled.contains(e.type) && e.value("contentItem").isEmpty() && !fixedTextControls().contains(file + '#' + e.value("id")))
            report(e, QStringLiteral("its built-in label treats markup as formatting. Use UiButton, UiComboBox, UiSwitch or CommandMenuItem, or give it a "
                                     "contentItem with a Label that sets \"textFormat: Text.PlainText\". If its text is fixed in the source, give it an id and add "
                                     "\"%1#<id>\" to fixedTextControls() in tests/literal_text_ui_tests.cpp").arg(file));
        if (e.type == QLatin1String("ComboBox") && e.value("delegate").isEmpty()) report(e, QStringLiteral("give it its own delegate, or use UiComboBox"));
        if (e.type == QLatin1String("Dialog") && e.value("header").isEmpty()) report(e, QStringLiteral("use UiDialog, whose title is literal"));
        if (e.type == QLatin1String("GroupBox") && e.value("label").isEmpty()) report(e, QStringLiteral("give it a label that sets \"textFormat: Text.PlainText\""));
        if (e.type.endsWith(QLatin1String("Menu")) && !e.value("title").isEmpty()) report(e, QStringLiteral("a submenu title uses a built-in label; open it from a CommandMenuItem"));
        if (e.type == QLatin1String("AnimatedImage") || e.type == QLatin1String("ShaderEffect") || loadsIntoCanvas.match(e.own).hasMatch())
            report(e, QStringLiteral("ui/ loads no files this way. Use Image, or ImageCanvas for photos"));
        const QString placeholder = e.value("placeholderText");
        if (!placeholder.isEmpty() && !fixedPlaceholder.match(placeholder).hasMatch())
            report(e, QStringLiteral("placeholderText is always drawn with formatting, so it must be fixed text: \"...\" or qsTr(\"...\")"));
    }
    return problems;
}

// ---- The live check

QList<QObject*> everything(QObject* root) {
    QSet<QObject*> seen;
    QList<QObject*> all{root};
    for (qsizetype i = 0; i < all.size(); ++i) {
        QObject* object = all.at(i);
        QObjectList next = object->children();
        if (auto* item = qobject_cast<QQuickItem*>(object)) for (auto* child : item->childItems()) next << child;
        for (QObject* child : std::as_const(next)) if (!seen.contains(child)) { seen.insert(child); all << child; }
    }
    return all;
}
bool isText(const QObject* object) { return object->inherits("QQuickText") && !object->inherits("QQuickPlaceholderText"); }
constexpr int plainText = 0; // Text.PlainText
// True when the item draws `text` character for character: the tags take up room.
bool drawnLiterally(const QObject* item, const QString& text) {
    const QFontMetricsF metrics(item->property("font").value<QFont>());
    return item->property("text").toString() == text && item->property("textFormat").toInt() == plainText
        && item->property("implicitWidth").toReal() > metrics.horizontalAdvance(text) * 0.95;
}
QList<QObject*> textsShowing(QObject* root, const QString& text) {
    QList<QObject*> found;
    for (QObject* object : everything(root)) if (isText(object) && object->property("text").toString() == text) found << object;
    return found;
}

// A PNG text field written as an uncompressed tEXt chunk after the header; QImage compresses longer values, which the
// inspector does not read.
QByteArray withTextField(const QByteArray& png, const QByteArray& keyword, const QByteArray& value) {
    const auto number = [](quint32 n) { QByteArray b(4, '\0'); qToBigEndian(n, b.data()); return b; };
    const QByteArray body = "tEXt" + keyword + '\0' + value;
    quint32 crc = 0xffffffffu;
    for (const char c : body) {
        crc ^= quint8(c);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    constexpr int afterHeader = 8 + 25; // signature and IHDR
    return png.left(afterHeader) + number(quint32(body.size() - 4)) + body + number(~crc) + png.mid(afterHeader);
}

// A page that asks for one remote resource in each way an element can. (Not a raw string: moc stops finding this file's class after one.)
QByteArray remotePage(quint16 port) {
    return QStringLiteral(
        "import QtQuick\n"
        "Item {\n"
        "    property int refused: 0\n"
        "    Text { text: \"<img src=\\\"http://127.0.0.1:%1/text.png\\\">\" }\n"
        "    Image { source: \"http://127.0.0.1:%1/image.png\" }\n"
        "    Loader { source: \"http://127.0.0.1:%1/Page.qml\" }\n"
        "    FontLoader { source: \"http://127.0.0.1:%1/font.ttf\" }\n"
        "    Component.onCompleted: {\n"
        "        const request = new XMLHttpRequest\n"
        "        request.onreadystatechange = () => { if (request.readyState === XMLHttpRequest.DONE) refused += 1 }\n"
        "        request.open(\"GET\", \"http://127.0.0.1:%1/data\")\n"
        "        request.send()\n"
        "    }\n"
        "}\n").arg(port).toUtf8();
}
} // namespace

class LiteralTextUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
    const QString tagged = QStringLiteral("<b>plain</b> value");
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = new QTemporaryDir; qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    void everyTextElementIsLiteral() {
        QStringList problems;
        int files = 0, texts = 0;
        const QDir ui(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui"));
        QDirIterator it(ui.path(), {"*.qml"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString source = QString::fromUtf8(file.readAll());
            ++files;
            problems << literalTextProblems(ui.relativeFilePath(file.fileName()), source);
            for (const Element& e : qmlElements(source)) texts += e.type == QLatin1String("Text") || e.type == QLatin1String("Label");
        }
        QVERIFY2(files >= 27 && texts >= 150, qPrintable(QStringLiteral("%1 files, %2 text elements").arg(files).arg(texts)));
        QVERIFY2(problems.isEmpty(), qPrintable(QLatin1Char('\n') + problems.join('\n')));
    }
    void sourceCheckFindsOmissions_data() {
        QTest::addColumn<QString>("source");
        QTest::addColumn<int>("problems");
        const auto row = [](const char* name, const char* source, int problems) { QTest::newRow(name) << QString::fromUtf8(source) << problems; };
        row("literal", "Text {\n textFormat: Text.PlainText\n text: name }", 0);
        row("one line", "Label { textFormat: Text.PlainText; text: name }", 0);
        row("missing", "Item { Text { text: name } }", 1);
        row("qualified type", "Item { Controls.Label { text: name } }", 1);
        row("inline component", "component Note: Label { color: red }", 1);
        row("set on a child only", "Label { text: name\n Label { textFormat: Text.PlainText } }", 1);
        row("set in a comment only", "Label { // textFormat: Text.PlainText\n text: name }", 1);
        row("set in a string only", "Label { text: \"; textFormat: Text.PlainText\" }", 1);
        row("rich", "Text { textFormat: Text.RichText; text: name }", 1);
        row("chosen at run time", "Text { textFormat: rich ? Text.RichText : Text.PlainText }", 1);
        row("text editor", "TextArea { text: name }", 1);
        row("built-in label", "Button { id: go; text: name }", 1);
        row("own label", "Button { text: name; contentItem: Label { textFormat: Text.PlainText } }", 0);
        row("listed fixed text", "MenuItem { id: miOpen; text: \"Open folder\" }", 0);
        row("own tooltip", "ToolTip { text: name }", 1);
        row("combo without delegate", "ComboBox { contentItem: Item {} }", 1);
        row("dialog title", "Dialog { title: name }", 1);
        row("group title", "GroupBox { title: name }", 1);
        row("submenu", "Menu { title: name }", 1);
        row("placeholder", "UiTextField { placeholderText: name }", 1);
        row("placeholder with a name", "UiTextField { placeholderText: qsTr(\"In %1\").arg(name) }", 1);
        row("fixed placeholder", "UiTextField { placeholderText: qsTr(\"Search\") }", 0);
        row("animated image", "Item { AnimatedImage { source: file } }", 1);
        row("shader", "ShaderEffect { fragmentShader: file }", 1);
        row("canvas image", "Canvas { Component.onCompleted: loadImage(file) }", 1);
        row("canvas image in a handler", "Canvas { id: c; onPaint: { c.loadImage(file) } }", 1);
        row("canvas without files", "Canvas { onPaint: { getContext(\"2d\").fill() } }", 0);
        row("after a regular expression", "Item { property string a: b.replace(/[\"/{]/g, \"}\")\n Text { text: a } }", 1);
        row("unbalanced", "Item { Item { }", 1);
    }
    void sourceCheckFindsOmissions() {
        QFETCH(QString, source);
        QFETCH(int, problems);
        const QStringList found = literalTextProblems(QStringLiteral("FolderTree.qml"), source);
        QVERIFY2(found.size() == problems, qPrintable(found.join('\n')));
    }

    // File text is shown as plain text in the metadata inspector: values, and the keyword a PNG names its field with.
    void metadataAppearsLiterally() {
        QTemporaryDir folder;
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        const QString keyword = QStringLiteral("<b>key</b>");
        const QString title = QStringLiteral("<b>bold</b> <i>italic</i> <font color=\"red\">red</font>");
        const QString path = folder.filePath(QStringLiteral("photo.png"));
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"));
        png = withTextField(withTextField(png, keyword.toUtf8(), tagged.toUtf8()), "Title", title.toUtf8());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(png) == png.size());
        file.close();
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1400, 900);
        QVERIFY(h.layout.setVisible(QStringLiteral("metadata"), true)); // hidden in a fresh profile
        h.viewer.setMetadataVisible(true);
        h.viewer.open(path);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.metadataModel()->rowCount() >= 2, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!textsShowing(h.window, tagged).isEmpty() && !textsShowing(h.window, keyword).isEmpty()
                                 && !textsShowing(h.window, title).isEmpty(), 15000);
        for (const QString& text : {tagged, keyword, title})
            for (QObject* item : textsShowing(h.window, text)) QVERIFY2(drawnLiterally(item, text), item->metaObject()->className());
    }
    void fileNamesAppearLiterally() {
        Media media(3);
#ifdef Q_OS_WIN
        // Windows allows no < in a file name, so the cells are given one directly.
        const QString name = QStringLiteral("<b>photo</b>.png");
#else
        const QString name = QStringLiteral("p0<b>photo<b>.png");
        QVERIFY(QFile::copy(media.path(0), media.dir.filePath(name)));
        ++media.count;
#endif
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1400, 900);
        QVERIFY(openFolder(h, media));
        h.viewer.setFilmstripVisible(true);
        h.layout.setContentMode(QStringLiteral("combined"));
        QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "photoGridCell"), 15000);
#ifdef Q_OS_WIN
        for (auto* cell : namedAll(h.window, "photoGridCell")) QVERIFY(cell->setProperty("name", name));
#else
        h.viewer.open(media.dir.filePath(name));
#endif
        QTRY_VERIFY_WITH_TIMEOUT(!textsShowing(h.window, name).isEmpty(), 15000);
        for (QObject* item : textsShowing(h.window, name)) QVERIFY2(drawnLiterally(item, name), item->metaObject()->className());
    }
    void tooltipsAppearLiterally() {
        Harness h;
        QVERIFY(h.window);
        QQuickItem* anchor = h.canvas();
        QVERIFY(anchor);
        const auto evaluate = [&](const QString& code) {
            QQmlExpression expression(qmlContext(anchor), anchor, code);
            const QVariant value = expression.evaluate();
            if (expression.hasError()) qWarning().noquote() << expression.error().toString();
            return value;
        };
        h.window->show();
        evaluate(QStringLiteral("ToolTip.show(\"%1\")").arg(tagged));
        auto* label = evaluate(QStringLiteral("ToolTip.toolTip.contentItem")).value<QQuickItem*>();
        QVERIFY(label);
        QTRY_COMPARE_WITH_TIMEOUT(label->property("text").toString(), tagged, 10000);
        QVERIFY(drawnLiterally(label, tagged));
        evaluate(QStringLiteral("ToolTip.hide()"));
    }
    // Everything the window has built, including labels Controls creates itself. Only the fixed favourites rows and
    // placeholders may keep the default.
    void everyLiveLabelIsLiteral() {
        Media media(3);
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1400, 900);
        QVERIFY(openFolder(h, media));
        h.viewer.setFilmstripVisible(true);
        h.viewer.setTreeVisible(true);
        QVERIFY(h.layout.setVisible(QStringLiteral("metadata"), true)); // hidden in a fresh profile
        h.viewer.setMetadataVisible(true);
        h.layout.setContentMode(QStringLiteral("combined"));
        QVERIFY(QMetaObject::invokeMethod(h.window, "openSettings", Q_ARG(QVariant, "appearance"), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "photoGridCell"), 15000);
        const QSet<QString> fixedRows{"Open folder", "Move up (Alt+Up)", "Move down (Alt+Down)", "Set alias…", "Edit alias…", "Remove alias", "Copy path", "Remove from Favorites"};
        int checked = 0;
        QStringList problems;
        for (QObject* object : everything(h.window)) {
            if (!isText(object)) continue;
            ++checked;
            const QString text = object->property("text").toString();
            if (object->property("textFormat").toInt() == plainText) continue;
            if (object->inherits("QQuickMnemonicLabel") && fixedRows.contains(text)) continue;
            const auto* context = qmlContext(object);
            // Controls builds its own title for every Dialog before UiDialog's literal header replaces and hides it.
            if (context && context->baseUrl().fileName() == QLatin1String("Dialog.qml") && !object->property("visible").toBool()) continue;
            problems << QStringLiteral("%1 \"%2\" (%3)").arg(QLatin1String(object->metaObject()->className()), text, context ? context->baseUrl().fileName() : QString());
        }
        QVERIFY2(checked > 100, qPrintable(QString::number(checked)));
        QVERIFY2(problems.isEmpty(), qPrintable(QLatin1Char('\n') + problems.join('\n')));
    }

    void urlDecisions_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("allowed");
        const auto row = [](const char* url, bool allowed) { QTest::newRow(url) << QString::fromLatin1(url) << allowed; };
        row("", true);
        row("Page.qml", true);
        row("qrc:/brand/a.png", true);
        row("image://thumb/1/a", true);
#ifdef Q_OS_WIN
        constexpr bool onWindows = true;
#else
        constexpr bool onWindows = false;
#endif
        row("file:///C:/photos/a.png", true);
        row("file:///c%3A/photos/a.png", true);
        row("file:///C:/photos/../a.png", true);
        row("file:///home/me/a.png", !onWindows);
        // On Windows only a drive letter is local.
        row("file:///C:a.png", !onWindows);
        row("file:///%3F%3F/C:/a.png", !onWindows);
        row("file:///%5C%3F%3F%5CC:/a.png", false);
        row("file:///%3F%3F%5CC:%5Ca.png", !onWindows);
        row("file:///%3F%3F/UNC/server/share/a.png", !onWindows);
        row("file:///%3F%3F/GLOBALROOT/a.png", !onWindows);
        row("file:///x/../%3F%3F/C:/a.png", !onWindows);
        row("file:////%3F/C:/a.png", false);
        row("file:////./C:/a.png", false);
        row("file:////%3F/GLOBALROOT/a.png", false);
        row("file:////%3F/UNC/server/share/a.png", false);
        row("file:///%5C%5C%3F%5CC:%5Ca.png", false);
        row("file:///%5C%5C.%5CC:%5Ca.png", false);
        row("file:///%5C/%3F/C:/a.png", false);
        row("file:///%2F.%5CC:/a.png", false);
        row("file:////C:/a.png", false);
        row("file://server/share/a.png", false);
        row("FILE://server/share/a.png", false);
        row("file:////server/share/a.png", false);
        row("file:///%5C%5Cserver/share/a.png", false);
        row("file://server/apps/Glancelot/qml/QtQuick/qmldir", true); // the app's own folder in this table
        row("file://server/apps/Glancelot/../a.png", false);
        row("file://server/apps/Glancelot2/a.png", false);
        row("//server/a.png", false);
        for (const char* scheme : {"http", "https", "ftp", "ws", "smb", "data"}) QTest::newRow(scheme) << QStringLiteral("%1://127.0.0.1/a").arg(QLatin1String(scheme)) << false;
    }
    void urlDecisions() {
        QFETCH(QString, url);
        QFETCH(bool, allowed);
        QCOMPARE(glancelot::detail::engineMayLoad(QUrl(url), {QStringLiteral("//server/apps/Glancelot")}), allowed);
    }
    // The shipped wiring (installViewerContext), not a copy of it.
    void applicationEngineRefusesRemoteUrls() {
        Harness h;
        QVERIFY(h.window);
        QCOMPARE(h.engine.networkAccessManagerFactory(), &glancelot::detail::offlineAccessFactory());
        const auto resolve = [&](const char* url) { return h.engine.interceptUrl(QUrl(QString::fromLatin1(url)), QQmlAbstractUrlInterceptor::UrlString); };
        QVERIFY(resolve("http://127.0.0.1/a.png").isEmpty());
        QVERIFY(resolve("file://server/share/a.png").isEmpty());
        QCOMPARE(resolve("qrc:/brand/a.png"), QUrl("qrc:/brand/a.png"));
        QCOMPARE(resolve("image://thumb/a"), QUrl("image://thumb/a"));
    }
    void engineOpensNoConnection_data() {
        QTest::addColumn<bool>("barrier");
        QTest::addColumn<bool>("interceptor");
        QTest::newRow("without the barrier the listener is reached") << false << false; // shows the check can fail
        QTest::newRow("network requests alone") << true << false;
        QTest::newRow("as shipped") << true << true;
    }
    void engineOpensNoConnection() {
        QFETCH(bool, barrier);
        QFETCH(bool, interceptor);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QQmlEngine engine;
        auto& factory = glancelot::detail::offlineAccessFactory();
        if (interceptor) glancelot::detail::installOfflineEngine(engine);
        else if (barrier) engine.setNetworkAccessManagerFactory(&factory);
        const int before = factory.refusals();
        QQmlComponent component(&engine);
        component.setData(remotePage(server.serverPort()), QUrl());
        QScopedPointer<QObject> page(component.create());
        QVERIFY2(page, qPrintable(component.errorString()));
        if (!barrier) {
            QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 10000);
            return;
        }
        // Without the interceptor all five requests reach the manager. With it, the marked-up image and the script still do.
        QTRY_VERIFY_WITH_TIMEOUT(factory.refusals() - before >= (interceptor ? 1 : 5), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(page->property("refused").toInt(), 1, 10000);
        QVERIFY(!server.hasPendingConnections());
    }
    void localImagesStillLoad() {
        Media media(1);
        QQmlEngine engine;
        glancelot::detail::installOfflineEngine(engine);
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nImage { }", QUrl());
        QScopedPointer<QObject> image(component.create());
        QVERIFY(image);
        QVERIFY(image->setProperty("source", QUrl::fromLocalFile(media.path(0))));
        QTRY_COMPARE_WITH_TIMEOUT(image->property("status").toInt(), 1, 10000); // Image.Ready
    }
};

QTEST_MAIN(LiteralTextUiTests)
#include "literal_text_ui_tests.moc"
