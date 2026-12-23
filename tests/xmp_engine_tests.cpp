#include "xmp_engine.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QXmlStreamReader>
#include <QtTest>
#include <functional>
#include <numeric>

// C1A: the XMP sidecar engine. The samples in tests/fuzz/corpus/xmp are written by hand to the published schema; see the
// README there. Everything else is built here. Nothing in this file writes a file.
// No raw strings: moc loses the class behind them.
using namespace glancelot;
using namespace glancelot::xmp;
namespace fs = std::filesystem;
Q_DECLARE_METATYPE(glancelot::xmp::Refusal)
Q_DECLARE_METATYPE(glancelot::xmp::Edit)

namespace {
const QByteArray kRdf = "xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"";
const QByteArray kXmp = "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"";
const QByteArray kMedia = "xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\"";
const QByteArray kOwn = "xmlns:glancelot=\"https://github.com/dvortsis/glancelot/xmp/1.0/\"";
const QByteArray kDarktable = "xmlns:darktable=\"http://darktable.sf.net/\"";

QByteArray sample(const QString& name) {
    QFile file(QDir(QStringLiteral(GLANCELOT_XMP_SAMPLES)).filePath(name + QStringLiteral("-handwritten.xmp")));
    if (!file.open(QIODevice::ReadOnly)) qFatal("missing sample %s", qPrintable(name));
    return file.readAll();
}
QStringList sampleNames() { return {"lightroom-attributes", "capture-one-elements", "darktable-list", "awkward-packet"}; }
// A document with one description: its attributes, then its content.
QByteArray described(const QByteArray& attributes, const QByteArray& content = {}) {
    return "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\" " + attributes + ">" + content + "</rdf:Description></rdf:RDF>";
}
// What a document says, by an implementation of its own: the tests don't trust the engine's digest.
QStringList infoset(const QByteArray& document) {
    QStringList out;
    QXmlStreamReader xml(document);
    bool text = false;
    while (!xml.atEnd()) {
        const auto type = xml.readNext();
        if (type == QXmlStreamReader::Characters && !xml.isCDATA()) {
            if (text) out.last() += xml.text();
            else out << QStringLiteral("text ") + xml.text().toString();
            text = true;
            continue;
        }
        text = false;
        QStringList token{xml.tokenString(), xml.isCDATA() ? QStringLiteral("cdata") : QString(), xml.namespaceUri().toString(), xml.qualifiedName().toString(),
                          xml.text().toString(), xml.processingInstructionTarget().toString(), xml.processingInstructionData().toString()};
        for (const auto& d : xml.namespaceDeclarations()) token << QStringLiteral("ns ") + d.prefix().toString() + u'=' + d.namespaceUri().toString();
        for (const auto& a : xml.attributes()) token << a.namespaceUri().toString() + u' ' + a.qualifiedName().toString() + u'=' + a.value().toString();
        out << token.join(u'|');
    }
    if (xml.hasError()) out << QStringLiteral("ERROR ") + xml.errorString();
    return out;
}
int occurrences(const QByteArray& document, const QByteArray& text) { return int(document.count(text)); }
Edit stars(int n) { return {n, {}, {}}; }
Edit flag(Flag f) { return {{}, f, {}}; }
Edit label(const QString& text) { return {{}, {}, text}; }

assets::GroupingSnapshot folder(const QStringList& names, bool caseSensitive = false, bool truncated = false) {
    std::vector<assets::ListingInput> listing;
    for (const QString& name : names) listing.push_back({fs::path("/photos") / name.toStdString(), true});
    return assets::groupListing("/photos", listing, caseSensitive, 1, truncated);
}
assets::Member photo(const char* name, assets::Role role) {
    assets::Member member;
    member.path = fs::path("/photos") / name;
    member.role = role;
    return member;
}
QStringList names(const SidecarChoice& choice) {
    QStringList out;
    for (const auto& path : choice.existing) out << QString::fromStdString(path.filename().string());
    return out;
}
}

class XmpEngineTests final : public QObject {
    Q_OBJECT
private slots:
    // ---- the round trip
    void editChangesOnlyTheValue_data() {
        QTest::addColumn<QString>("name");
        for (const QString& name : sampleNames()) QTest::newRow(qPrintable(name)) << name;
    }
    void editChangesOnlyTheValue() {
        QFETCH(QString, name);
        const QByteArray source = sample(name);
        const auto hash = QCryptographicHash::hash(source, QCryptographicHash::Sha256);
        QVERIFY(!infoset(source).last().startsWith(QStringLiteral("ERROR")));
        const RewriteResult once = rewrite(source, stars(5));
        QCOMPARE(once.refusal, Refusal::None);
        QVERIFY(once.changed && !once.created);
        // Exactly one token differs, by the rating, and the rest of the bytes are the same.
        const QStringList was = infoset(source), now = infoset(once.bytes);
        QCOMPARE(now.size(), was.size());
        QCOMPARE(std::inner_product(was.begin(), was.end(), now.begin(), 0, std::plus<>(), std::not_equal_to<>()), 1);
        const auto differs = std::mismatch(source.begin(), source.end(), once.bytes.begin(), once.bytes.end());
        const auto behind = std::mismatch(source.rbegin(), source.rend(), once.bytes.rbegin(), once.bytes.rend());
        QCOMPARE(QByteArray(differs.second, behind.second.base() - differs.second), QByteArray("5"));
        // A second rewrite is byte-identical, and so is the way back.
        const RewriteResult twice = rewrite(once.bytes, stars(5));
        QCOMPARE(twice.refusal, Refusal::None);
        QVERIFY(!twice.changed);
        QCOMPARE(twice.bytes, once.bytes);
        if (once.before.flag != Flag::Reject) QCOMPARE(rewrite(once.bytes, stars(once.before.stars)).bytes, source);
        QCOMPARE(QCryptographicHash::hash(source, QCryptographicHash::Sha256), hash);
    }
    void awkwardPacketSurvives() {
        const QByteArray source = sample("awkward-packet");
        const QByteArray out = rewrite(source, {2, Flag::Pick, QStringLiteral("Blue")}).bytes;
        for (const QByteArray& kept : {QByteArray("\xEF\xBB\xBF<?xpacket begin='\xEF\xBB\xBF' id='W5M0MpCehiHzreSzNTczkc9d'?>\r\n<!-- before -->"),
                 QByteArray(QByteArray(99, ' ') + "\r\n"), QByteArray("\r\n<?xpacket end='w'?>\r\n<!-- after -->"), QByteArray("tab&#9;nl&#10;cr&#13;end &quot;x&quot; >'"),
                 QByteArray("cr&#13;ref &amp; &#x41;<![CDATA[<raw> & ]]><!-- in -->"), QByteArray("<def xmlns='urn:default'><inner/></def>")})
            QVERIFY2(out.contains(kept), kept);
        // The file's own prefix for the namespace is used, and no second one is declared.
        QVERIFY(out.contains("xap:Rating = '2'") && out.contains("xap:Label=\"Blue\""));
        QVERIFY(!out.contains("xmlns:xmp="));
        QCOMPARE(occurrences(out, "xmlns:xmpDM="), 1);
    }

    // ---- reading
    void readsEachApplicationsForm_data() {
        QTest::addColumn<QByteArray>("document");
        QTest::addColumn<int>("stars");
        QTest::addColumn<int>("flag");
        QTest::addColumn<int>("label");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* name, const QByteArray& d, int s, Flag f, Label l, const char* text) {
            QTest::newRow(name) << d << s << int(f) << int(l) << QString::fromUtf8(text); };
        row("Lightroom attributes, not the rating in the history", sample("lightroom-attributes"), 4, Flag::Pick, Label::Red, "Red");
        row("Capture One elements in one of two descriptions", sample("capture-one-elements"), 2, Flag::None, Label::Orange, "Orange");
        row("darktable: rejected, a color by number", sample("darktable-list"), 0, Flag::Reject, Label::Blue, "Blue");
        row("Lightroom rejected with stars", described(kXmp + " " + kMedia + " xmp:Rating=\"4\" xmpDM:pick=\"-1\" xmpDM:good=\"false\""), 4, Flag::Reject, Label::None, "");
        row("Lightroom unflagged", described(kMedia + " xmpDM:pick=\"0\""), 0, Flag::None, Label::None, "");
        row("a video's good take is no flag", described(kMedia + " xmpDM:good=\"false\""), 0, Flag::None, Label::None, "");
        row("another language", described(kXmp + " xmp:Label=\"Gr\xC3\xBCn\""), 0, Flag::None, Label::Custom, "Gr\xC3\xBCn");
        row("another case is another text", described(kXmp + " xmp:Label=\"red\""), 0, Flag::None, Label::Custom, "red");
        row("a real number", described(kXmp + " xmp:Rating=\"3.0\""), 3, Flag::None, Label::None, "");
        row("a fraction is no rating", described(kXmp + " xmp:Rating=\"3.5\""), 0, Flag::None, Label::None, "");
        row("too many stars are no rating", described(kXmp + " xmp:Rating=\"6\""), 0, Flag::None, Label::None, "");
        row("white space around an element's value", described(kXmp, "<xmp:Rating>\n 3 \n</xmp:Rating>"), 3, Flag::None, Label::None, "");
        row("another namespace's Rating", described("xmlns:xmp=\"urn:other\" xmp:Rating=\"3\""), 0, Flag::None, Label::None, "");
        row("a rating of something inside a list", described(kXmp, "<h><rdf:Bag><rdf:li rdf:parseType=\"Resource\"><xmp:Rating>1</xmp:Rating></rdf:li></rdf:Bag></h>"), 0, Flag::None, Label::None, "");
        row("no marks", described({}), 0, Flag::None, Label::None, "");
        row("an empty file", {}, 0, Flag::None, Label::None, "");
    }
    void readsEachApplicationsForm() {
        QFETCH(QByteArray, document);
        const ReadResult result = read(document);
        QCOMPARE(result.refusal, Refusal::None);
        QCOMPARE(result.editRefusal, Refusal::None);
        QTEST(result.marks.stars, "stars");
        QTEST(int(result.marks.flag), "flag");
        QTEST(int(result.marks.label), "label");
        QTEST(result.marks.labelText, "text");
        QVERIFY(!result.conflicting);
    }
    void saysWhichMarksTheFileHas() {
        const ReadResult none = read(described({}));
        QVERIFY(!none.hasStars && !none.hasFlag && !none.hasLabel);
        const ReadResult zero = read(described(kXmp + " xmp:Rating=\"0\""));
        QVERIFY(zero.hasStars && !zero.hasFlag && !zero.hasLabel);
        const ReadResult rejected = read(sample("darktable-list"));
        QVERIFY(rejected.hasStars && rejected.hasFlag && rejected.hasLabel);
    }
    void labelNamesRoundTrip() {
        for (int i = int(Label::Red); i <= int(Label::Purple); ++i) QCOMPARE(int(labelFromText(labelText(Label(i)))), i);
        QCOMPARE(labelFromText({}), Label::None);
        QVERIFY(labelText(Label::Custom).isEmpty() && labelText(Label::None).isEmpty());
    }

    // ---- refusals
    void refuses_data() {
        QTest::addColumn<QByteArray>("document");
        QTest::addColumn<Refusal>("reason");
        const auto row = [](const char* name, const QByteArray& d, Refusal r) { QTest::newRow(name) << d << r; };
        const QByteArray good = described(kXmp + " xmp:Rating=\"3\"");
        row("doctype", "<!DOCTYPE x>" + good, Refusal::Doctype);
        row("doctype with an entity", "<?xml version=\"1.0\"?><!DOCTYPE x [<!ENTITY a \"b\">]>" + good, Refusal::Doctype);
        row("entity in text", described({}, "<a>&nbsp;</a>"), Refusal::Entity);
        row("entity in an attribute", described(kXmp + " xmp:Label=\"&nbsp;\""), Refusal::Entity);
        row("processing instruction before the root", "<?xml-stylesheet href='x'?>" + good, Refusal::ProcessingInstruction);
        row("a name that starts like xpacket", "<?xpacket2 x?>" + good, Refusal::ProcessingInstruction);
        row("xpacket inside the root", described({}, "<?xpacket end='w'?>"), Refusal::ProcessingInstruction);
        row("declared Latin-1", "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>" + good, Refusal::Encoding);
        row("declared UTF-16", "<?xml version=\"1.0\" encoding=\"UTF-16\"?>" + good, Refusal::Encoding);
        const auto utf16 = [&](QStringConverter::Encoding e, QStringConverter::Flag f) { QStringEncoder encode(e, f); return QByteArray(encode(QString::fromUtf8(good))); };
        row("UTF-16 little endian", utf16(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom), Refusal::Encoding);
        row("UTF-16 big endian", utf16(QStringConverter::Utf16BE, QStringConverter::Flag::WriteBom), Refusal::Encoding);
        row("UTF-16 without a mark", utf16(QStringConverter::Utf16LE, QStringConverter::Flag::Default), Refusal::Encoding);
        row("UTF-32", utf16(QStringConverter::Utf32BE, QStringConverter::Flag::WriteBom), Refusal::Encoding);
        row("not UTF-8", described(kXmp + " xmp:Label=\"Gr\xFCn\""), Refusal::InvalidText);
        row("a control character", described({}, "<a>\x01</a>"), Refusal::InvalidText);
        row("zeros behind the end", good + QByteArray(16, '\0'), Refusal::InvalidText);
        row("U+FFFF", described({}, "<a>\xEF\xBF\xBF</a>"), Refusal::InvalidText);
        row("cut off", good.chopped(5), Refusal::Malformed);
        row("cut off in a tag", good.first(60), Refusal::Malformed);
        row("two roots", good + good, Refusal::Malformed);
        row("text behind the root", good + "x", Refusal::Malformed);
        row("crossed tags", described({}, "<a><b></a></b>"), Refusal::Malformed);
        row("an unknown prefix", described("xmp:Rating=\"3\""), Refusal::Malformed);
        row("a rating twice in one tag", described(kXmp + " xmp:Rating=\"3\" xmp:Rating=\"4\""), Refusal::Malformed);
        row("white space only", "  \n", Refusal::Malformed);
        row("other XML", "<svg/>", Refusal::NotXmp);
        row("no rdf:RDF", "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"/>", Refusal::NotXmp);
        row("RDF too deep", "<a><b>" + good + "</b></a>", Refusal::NotXmp);
    }
    void refuses() {
        QFETCH(QByteArray, document);
        QFETCH(Refusal, reason);
        const QByteArray copy(document.constData(), document.size());
        const ReadResult result = read(document);
        QCOMPARE(refusalName(result.refusal), refusalName(reason));
        QCOMPARE(result.editRefusal, reason);
        QCOMPARE(result.marks, Marks{});
        const RewriteResult edited = rewrite(document, stars(1));
        QCOMPARE(edited.refusal, reason);
        QVERIFY(edited.bytes.isEmpty() && !edited.changed);
        QCOMPARE(document, copy);
    }
    void everyReasonHasItsOwnName() {
        QSet<QByteArray> all;
        for (int i = 0; i <= int(Refusal::VerificationFailed); ++i) all.insert(refusalName(Refusal(i)));
        QCOMPARE(all.size(), int(Refusal::VerificationFailed) + 1);
        QVERIFY(!all.contains("unknown"));
    }
    // Each limit just below, at it and just above.
    void limits_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("limit");
        QTest::addColumn<Refusal>("reason");
        QTest::newRow("file size") << 0 << int(kMaxBytes) << Refusal::TooLarge;
        QTest::newRow("depth") << 1 << kMaxDepth << Refusal::TooDeep;
        QTest::newRow("elements") << 2 << kMaxElements << Refusal::TooManyElements;
        QTest::newRow("attributes") << 3 << kMaxAttributes << Refusal::TooManyAttributes;
        QTest::newRow("attribute value") << 4 << int(kMaxValueBytes) << Refusal::ValueTooLong;
        QTest::newRow("text") << 5 << int(kMaxValueBytes) << Refusal::ValueTooLong;
        QTest::newRow("text in several parts") << 6 << int(kMaxValueBytes) << Refusal::ValueTooLong;
    }
    void limits() {
        QFETCH(int, kind);
        QFETCH(int, limit);
        QFETCH(Refusal, reason);
        const auto build = [&](int n) -> QByteArray {
            const QByteArray rating = kXmp + " xmp:Rating=\"3\"";
            switch (kind) {
            case 0: { // comments, because no other limit applies to them
                const QByteArray base = described(rating);
                return base + "<!--" + QByteArray(n - base.size() - 7, 'x') + "-->";
            }
            case 1: return described(rating, QByteArray("<a>").repeated(n - 2) + QByteArray("</a>").repeated(n - 2));
            case 2: return described(rating, QByteArray("<a/>").repeated(n - 2));
            case 3: { // three are there: about, xmlns:xmp and the rating
                QByteArray more;
                for (int i = 3; i < n; ++i) more += " a" + QByteArray::number(i) + "=''";
                return described(rating + more);
            }
            case 4: return described(rating + " a='" + QByteArray(n, 'x') + "'");
            case 5: return described(rating, "<a>" + QByteArray(n, 'x') + "</a>");
            default: return described(rating, "<a>" + QByteArray(n - 11, 'x') + "<!-- -->&amp;<![CDATA[123456]]></a>");
            }
        };
        for (const int n : {limit - 1, limit}) {
            const ReadResult result = read(build(n));
            QCOMPARE(refusalName(result.refusal), "none");
            QCOMPARE(result.marks.stars, 3);
        }
        QCOMPARE(read(build(limit + 1)).refusal, reason);
    }
    void namespaceWorkIsLimited() {
        // Within every DEP-01 limit, and quadratic for a parser that looks each name up in a list.
        QByteArray declarations;
        for (int i = 0; i < 250; ++i) declarations += " xmlns:n" + QByteArray::number(i) + "='u'";
        const QByteArray hostile = "<x" + declarations + "><x" + declarations + "><x" + declarations + ">"
            + QByteArray("<a b='' c=''/>").repeated(150000) + "</x></x></x>";
        QVERIFY(hostile.size() < kMaxBytes);
        QCOMPARE(read(hostile).refusal, Refusal::TooManyNamespaces);
    }
    void hostileTextIsReadOnce() {
        const QByteArray hostile = described({}, "<a>" + QByteArray(kMaxValueBytes - 1, '&') + ";</a>");
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(read(hostile).refusal, Refusal::Malformed);
        QVERIFY2(timer.elapsed() < 20000, "quadratic: this takes minutes if every & is searched to the end");
    }
    void cancels() {
        std::stop_source stop;
        stop.request_stop();
        QCOMPARE(read(sample("lightroom-attributes"), stop.get_token()).refusal, Refusal::Cancelled);
        const RewriteResult result = rewrite(sample("lightroom-attributes"), stars(1), stop.get_token());
        QCOMPARE(result.refusal, Refusal::Cancelled);
        QVERIFY(result.bytes.isEmpty());
        QCOMPARE(rewrite({}, stars(1), stop.get_token()).refusal, Refusal::Cancelled);
    }

    // ---- editing
    void editTable_data() {
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<QByteArray>("after");
        const auto row = [](const char* name, const QByteArray& b, const Edit& e, const QByteArray& a) { QTest::newRow(name) << b << e << a; };
        const QByteArray both = kXmp + " " + kMedia;
        const auto list = [](const QByteArray& items) { return "<darktable:colorlabels><rdf:Seq>" + items + "</rdf:Seq></darktable:colorlabels>"; };
        // Stars
        row("attribute", described(kXmp + " xmp:Rating=\"1\""), stars(4), described(kXmp + " xmp:Rating=\"4\""));
        row("element", described(kXmp, "<xmp:Rating>1</xmp:Rating>"), stars(4), described(kXmp, "<xmp:Rating>4</xmp:Rating>"));
        row("element with a language", described(kXmp, "<xmp:Rating xml:lang=\"en\">1</xmp:Rating>"), stars(4), described(kXmp, "<xmp:Rating xml:lang=\"en\">4</xmp:Rating>"));
        row("empty element", described(kXmp, "<xmp:Rating />"), stars(4), described(kXmp, "<xmp:Rating >4</xmp:Rating>"));
        row("CDATA", described(kXmp, "<xmp:Rating><![CDATA[1]]></xmp:Rating>"), stars(4), described(kXmp, "<xmp:Rating>4</xmp:Rating>"));
        row("both forms at once", described(kXmp + " xmp:Rating=\"1\"", "<xmp:Rating>2</xmp:Rating>"), stars(4), described(kXmp + " xmp:Rating=\"4\"", "<xmp:Rating>4</xmp:Rating>"));
        row("stars are cleared as 0", described(kXmp + " xmp:Rating=\"1\""), stars(0), described(kXmp + " xmp:Rating=\"0\""));
        row("a value that is no rating", described(kXmp + " xmp:Rating=\"x\""), stars(4), described(kXmp + " xmp:Rating=\"4\""));
        row("no namespace yet", described("a=\"1\""), stars(4), described("a=\"1\" " + kXmp + " xmp:Rating=\"4\""));
        row("the namespace under another prefix", described("xmlns:xap=\"http://ns.adobe.com/xap/1.0/\""), stars(4), described("xmlns:xap=\"http://ns.adobe.com/xap/1.0/\" xap:Rating=\"4\""));
        row("the usual prefix is taken", described("xmlns:xmp=\"urn:other\" xmp:Rating=\"9\""), stars(4), described("xmlns:xmp=\"urn:other\" xmp:Rating=\"9\" xmlns:xmp1=\"http://ns.adobe.com/xap/1.0/\" xmp1:Rating=\"4\""));
        row("a default namespace is no prefix", described("xmlns=\"http://ns.adobe.com/xap/1.0/\""), stars(4), described("xmlns=\"http://ns.adobe.com/xap/1.0/\" " + kXmp + " xmp:Rating=\"4\""));
        row("a default namespace beside a prefix", described("xmlns:xap=\"http://ns.adobe.com/xap/1.0/\" xmlns=\"http://ns.adobe.com/xap/1.0/\""), stars(4), described("xmlns:xap=\"http://ns.adobe.com/xap/1.0/\" xmlns=\"http://ns.adobe.com/xap/1.0/\" xap:Rating=\"4\""));
        row("a description that is an empty tag", "<rdf:RDF " + kRdf + "><rdf:Description/></rdf:RDF>", stars(4), "<rdf:RDF " + kRdf + "><rdf:Description " + kXmp + " xmp:Rating=\"4\"/></rdf:RDF>");
        const auto two = [](const QByteArray& a, const QByteArray& b) { return "<rdf:RDF " + kRdf + "><rdf:Description " + a + "/><rdf:Description " + b + "/></rdf:RDF>"; };
        row("the description that has the namespace", two("a=\"\"", kXmp), stars(4), two("a=\"\"", kXmp + " xmp:Rating=\"4\""));
        row("the second description has it", two(kXmp, kXmp + " xmp:Rating=\"1\""), stars(4), two(kXmp, kXmp + " xmp:Rating=\"4\""));
        row("no description", "<rdf:RDF " + kRdf + ">\r\n</rdf:RDF>", stars(4), "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\" " + kXmp + " xmp:Rating=\"4\"/>\r\n</rdf:RDF>");
        row("an rdf:RDF that is an empty tag", "<r:RDF " + QByteArray(kRdf).replace("xmlns:rdf", "xmlns:r") + "/>", stars(4), "<r:RDF " + QByteArray(kRdf).replace("xmlns:rdf", "xmlns:r") + "><r:Description r:about=\"\" " + kXmp + " xmp:Rating=\"4\"/></r:RDF>");
        row("an rdf:RDF without a prefix", "<RDF " + QByteArray(kRdf).replace("xmlns:rdf", "xmlns") + "/>", stars(4), "<RDF " + QByteArray(kRdf).replace("xmlns:rdf", "xmlns") + "><Description " + kXmp + " xmp:Rating=\"4\"/></RDF>");
        row("the file's own line endings", described("a=''\r\n\tb=''"), stars(4), described("a=''\r\n\tb=''\r\n\t" + kXmp + "\r\n\txmp:Rating=\"4\""));
        // Flags
        row("reject replaces the stars", described(both + " xmp:Rating=\"4\""), flag(Flag::Reject), described(both + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"false\" " + kOwn + " glancelot:RatingBeforeReject=\"4\""));
        row("pick keeps the stars", described(both + " xmp:Rating=\"4\" xmpDM:pick=\"0\""), flag(Flag::Pick), described(both + " xmp:Rating=\"4\" xmpDM:pick=\"1\" xmpDM:good=\"true\""));
        row("pick ends a rejection", described(both + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"False\""), flag(Flag::Pick), described(both + " xmp:Rating=\"0\" xmpDM:pick=\"1\" xmpDM:good=\"true\""));
        row("no flag, as Lightroom writes it", described(both + " xmp:Rating=\"4\" xmpDM:pick=\"1\" xmpDM:good=\"true\""), flag(Flag::None), described(both + " xmp:Rating=\"4\" xmpDM:pick=\"0\""));
        row("no flag ends darktable's rejection", described(kXmp + " xmp:Rating=\"-1\""), flag(Flag::None), described(kXmp + " xmp:Rating=\"0\""));
        row("no flag, and there was none", described(kXmp + " xmp:Rating=\"2\""), flag(Flag::None), described(kXmp + " xmp:Rating=\"2\""));
        row("no flag leaves a video's good take", described(kMedia + " xmpDM:good=\"true\""), flag(Flag::None), described(kMedia + " xmpDM:good=\"true\""));
        row("stars end a rejection", described(both + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"false\""), stars(3), described(both + " xmp:Rating=\"3\" xmpDM:pick=\"0\""));
        row("stars keep Lightroom's rejection", described(both + " xmp:Rating=\"4\" xmpDM:pick=\"-1\""), stars(3), described(both + " xmp:Rating=\"3\" xmpDM:pick=\"-1\""));
        // Labels
        row("label with quotes in single quotes", described(kXmp + " xmp:Label='Red'"), label("a'b\"c<d&e>"), described(kXmp + " xmp:Label='a&#39;b&quot;c&lt;d&amp;e&gt;'"));
        row("a removed attribute", described(kXmp + "\n  xmp:Label=\"Red\"\n  a=\"\""), label({}), described(kXmp + "\n  a=\"\""));
        row("a removed element", described(kXmp, "<b/>\n<xmp:Label>Red</xmp:Label>\n<c/>"), label({}), described(kXmp, "<b/>\n\n<c/>"));
        row("darktable's list follows", described(kDarktable, list("<rdf:li>0</rdf:li>")), label("Green"), described(kDarktable + " " + kXmp + " xmp:Label=\"Green\"", list("<rdf:li>2</rdf:li>")));
        row("darktable has no orange", described(kDarktable, list("<rdf:li>0</rdf:li>")), label("Orange"), described(kDarktable + " " + kXmp + " xmp:Label=\"Orange\"", list("")));
        row("a cleared label doesn't come back from the list", described(kDarktable + " " + kXmp + " xmp:Label=\"Red\"", list("<rdf:li>0</rdf:li>")), label({}), described(kDarktable + " " + kXmp, list("")));
        row("darktable's empty list stays", described(kDarktable + " " + kXmp + " xmp:Label=\"Red\"", list("")), label("Blue"), described(kDarktable + " " + kXmp + " xmp:Label=\"Blue\"", list("")));
        row("all three", described({}), {5, Flag::Pick, QStringLiteral("Red")}, described(" " + kXmp + " xmp:Rating=\"5\" xmp:Label=\"Red\" " + kMedia + " xmpDM:pick=\"1\" xmpDM:good=\"true\"").replace("\"\"  xmlns", "\"\" xmlns"));
    }
    void editTable() {
        QFETCH(QByteArray, before);
        QFETCH(Edit, edit);
        QFETCH(QByteArray, after);
        const RewriteResult result = rewrite(before, edit);
        QCOMPARE(refusalName(result.refusal), "none");
        // White space between the last attribute and the end of the tag stays where it was.
        QCOMPARE(QString::fromUtf8(result.bytes).replace(" >", ">"), QString::fromUtf8(after).replace(" >", ">"));
        QCOMPARE(result.changed, result.bytes != before);
        QCOMPARE(result.before, read(before).marks);
        const ReadResult now = read(result.bytes);
        QCOMPARE(result.after, now.marks);
        QVERIFY(!now.conflicting);
        if (edit.stars) QCOMPARE(now.marks.stars, *edit.stars);
        if (edit.flag) QCOMPARE(now.marks.flag, *edit.flag);
        if (edit.label) QCOMPARE(now.marks.labelText, *edit.label);
        const RewriteResult again = rewrite(result.bytes, edit);
        QVERIFY(!again.changed);
        QCOMPARE(again.bytes, result.bytes);
    }
    // ---- the stars of a rejected photo
    void rejectedStarsComeBack() {
        for (const QByteArray& source : {described(kXmp + " xmp:Rating=\"4\""), described(kXmp, "<xmp:Rating>4</xmp:Rating>"), sample("lightroom-attributes")}) {
            const RewriteResult rejected = rewrite(source, flag(Flag::Reject));
            QCOMPARE(rejected.before.stars, 4);
            QCOMPARE(rejected.after.stars, 0);
            QCOMPARE(rejected.after.starsBeforeReject, 4);
            // Only the bytes carry it, as after a restart. A label in between changes nothing.
            const QByteArray labelled = rewrite(rejected.bytes, label("Blue")).bytes;
            QCOMPARE(read(labelled).marks.starsBeforeReject, 4);
            QCOMPARE(rewrite(labelled, flag(Flag::Reject)).changed, false);
            for (const Flag f : {Flag::None, Flag::Pick}) {
                const RewriteResult back = rewrite(labelled, flag(f));
                QCOMPARE(back.after.stars, 4);
                QCOMPARE(back.after.flag, f);
                QVERIFY(!back.bytes.contains("RatingBeforeReject"));
            }
        }
    }
    void keptStars_data() {
        QTest::addColumn<QByteArray>("marks");
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<int>("before"); // starsBeforeReject as read
        QTest::addColumn<int>("stars");  // after the edit
        QTest::addColumn<bool>("kept");  // the property is there after the edit
        const auto row = [](const char* name, const QByteArray& m, const Edit& e, int b, int s, bool k) { QTest::newRow(name) << m << e << b << s << k; };
        const auto kept = [](const char* value) { return " glancelot:RatingBeforeReject=\"" + QByteArray(value) + '"'; };
        const QByteArray rejected = " xmp:Rating=\"-1\"";
        row("another program's rating wins", " xmp:Rating=\"2\"" + kept("4"), flag(Flag::None), 0, 2, false);
        row("and is what a new rejection keeps", " xmp:Rating=\"2\"" + kept("4"), flag(Flag::Reject), 0, 0, true);
        row("removed by a write of something else", " xmp:Rating=\"2\"" + kept("4"), label("Red"), 0, 2, false);
        row("another program removed the rating", kept("4"), flag(Flag::None), 0, 0, false);
        row("no stars, nothing kept", " xmp:Rating=\"0\"", flag(Flag::Reject), 0, 0, false);
        row("no rating, nothing kept", {}, flag(Flag::Reject), 0, 0, false);
        row("0 stars and a rejection in one edit", " xmp:Rating=\"4\"", {0, Flag::Reject, {}}, 0, 0, false);
        for (const char* bad : {"0", "6", "-1", "3.5", "x", ""}) QTest::addRow("'%s' is ignored", bad) << QByteArray(rejected + kept(bad)) << flag(Flag::None) << 0 << 0 << false;
        row("new stars end the rejection", rejected + kept("4"), stars(2), 4, 2, false);
        row("so does clearing them", rejected + kept("4"), stars(0), 4, 0, false);
        row("another program dropped our property", rejected, flag(Flag::None), 0, 0, false);
        row("rejected again by another program's rating", rejected, flag(Flag::Reject), 0, 0, false);
    }
    void keptStars() {
        QFETCH(QByteArray, marks);
        QFETCH(Edit, edit);
        const QByteArray document = described(kXmp + " " + kOwn + marks);
        QTEST(read(document).marks.starsBeforeReject, "before");
        const RewriteResult result = rewrite(document, edit);
        QCOMPARE(refusalName(result.refusal), "none");
        QTEST(result.after.stars, "stars");
        QTEST(result.bytes.contains("RatingBeforeReject"), "kept");
        if (edit.flag == Flag::Reject && read(document).marks.stars == 2) QCOMPARE(result.after.starsBeforeReject, 2);
        QVERIFY(!rewrite(result.bytes, edit).changed);
    }
    void paddingAbsorbsTheEdit() {
        const QByteArray source = sample("awkward-packet");
        const RewriteResult longer = rewrite(source, label("Green"));
        QCOMPARE(longer.bytes.size(), source.size());
        QVERIFY(longer.bytes.contains("Green") && longer.bytes.endsWith("\r\n<?xpacket end='w'?>\r\n<!-- after -->"));
        QCOMPARE(rewrite(longer.bytes, label({})).bytes.size(), source.size());
        // More than the padding has: it is used up, and the file grows.
        const RewriteResult all = rewrite(source, label(QString(kMaxLabelLength, QChar(0x20AC))));
        QCOMPARE(all.refusal, Refusal::None);
        QVERIFY(all.bytes.size() > source.size());
        QVERIFY(all.bytes.contains("</x:xapmeta>\r\n\r\n\r\n\r\n\r\n<?xpacket end='w'?>"));
        // White space behind a document without a whole wrapper is no padding.
        for (const QByteArray& end : {QByteArray(100, ' ') + "\n", QByteArray(100, ' ') + "\n<?xpacket end='w'?>"})
            QVERIFY(rewrite(described(kXmp) + end, stars(1)).bytes.endsWith("</rdf:RDF>" + end));
    }
    void refusesAnEditThatWouldLoseSomething_data() {
        QTest::addColumn<QByteArray>("document");
        QTest::addColumn<Edit>("edit");
        QTest::addColumn<Refusal>("reason");
        const auto row = [](const char* name, const QByteArray& d, const Edit& e, Refusal r = Refusal::UnsupportedForm) { QTest::newRow(name) << d << e << r; };
        row("a qualifier", described(kXmp, "<xmp:Rating rdf:parseType=\"Resource\"><rdf:value>3</rdf:value></xmp:Rating>"), stars(1));
        row("a qualifier as an attribute", described(kXmp, "<xmp:Rating xmlns:q=\"q\" q:by=\"me\">3</xmp:Rating>"), stars(1));
        row("a child element", described(kXmp, "<xmp:Label>Red<b/></xmp:Label>"), label("Blue"));
        row("a comment in the value", described(kXmp, "<xmp:Label>Red<!-- mine --></xmp:Label>"), label("Blue"));
        row("a comment in a value to remove", described(kXmp, "<xmp:Label>Red<!-- mine --></xmp:Label>"), label({}));
        row("a comment in darktable's list", described(kDarktable, "<darktable:colorlabels><rdf:Seq><!-- mine --><rdf:li>0</rdf:li></rdf:Seq></darktable:colorlabels>"), label("Blue"));
        row("darktable's list in an unknown form", described(kDarktable, "<darktable:colorlabels>0</darktable:colorlabels>"), label("Blue"));
        row("two resources", "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"a\"/><rdf:Description rdf:about=\"b\"/></rdf:RDF>", stars(1), Refusal::SeveralSubjects);
        row("two rdf:RDF", "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF " + kRdf + "><rdf:Description/></rdf:RDF><rdf:RDF " + kRdf + "><rdf:Description/></rdf:RDF></x:xmpmeta>", stars(1));
        QByteArray full = kXmp;
        for (int i = 2; i < kMaxAttributes; ++i) full += " a" + QByteArray::number(i) + "=''";
        row("no room for another attribute", described(full), stars(1), Refusal::TooManyAttributes);
        const QByteArray base = described(kXmp);
        row("no room in the file", base + "<!--" + QByteArray(kMaxBytes - base.size() - 7, 'x') + "-->", stars(1), Refusal::TooLarge);
        row("six stars", described({}), stars(6), Refusal::InvalidEdit);
        row("minus one star", described({}), stars(-1), Refusal::InvalidEdit);
        row("stars and a rejection", described({}), {3, Flag::Reject, {}}, Refusal::InvalidEdit);
        row("a label with a line break", described({}), label("a\nb"), Refusal::InvalidEdit);
        row("a label with half a character", described({}), label(QString(QChar(0xD800))), Refusal::InvalidEdit);
        row("a label with outer spaces", described({}), label(" Red"), Refusal::InvalidEdit);
        row("a label that is too long", described({}), label(QString(kMaxLabelLength + 1, 'x')), Refusal::InvalidEdit);
    }
    void refusesAnEditThatWouldLoseSomething() {
        QFETCH(QByteArray, document);
        QFETCH(Edit, edit);
        QFETCH(Refusal, reason);
        QCOMPARE(read(document).refusal, Refusal::None); // it can still be shown
        const QByteArray copy(document.constData(), document.size());
        const RewriteResult result = rewrite(document, edit);
        QCOMPARE(refusalName(result.refusal), refusalName(reason));
        QVERIFY(result.bytes.isEmpty() && !result.changed);
        QCOMPARE(document, copy);
        if (reason == Refusal::SeveralSubjects) QCOMPARE(read(document).editRefusal, reason); // known before the user tries
    }
    void anotherMarkCanStillBeEdited() {
        const QByteArray document = described(kXmp + " xmp:Rating=\"1\"", "<xmp:Label>Red<!-- mine --></xmp:Label>");
        QCOMPARE(rewrite(document, stars(2)).bytes, QByteArray(document).replace("\"1\"", "\"2\""));
    }
    void reportsConflicts() {
        QVERIFY(read(described(kXmp + " xmp:Rating=\"1\"", "<xmp:Rating>2</xmp:Rating>")).conflicting);
        QCOMPARE(read(described(kXmp + " xmp:Rating=\"1\"", "<xmp:Rating>2</xmp:Rating>")).marks.stars, 1);
        QVERIFY(!read(described(kXmp + " xmp:Rating=\"1\"", "<xmp:Rating>1</xmp:Rating>")).conflicting);
        QVERIFY(read(described(kXmp + " " + kMedia + " xmp:Rating=\"-1\" xmpDM:pick=\"1\"")).conflicting);
        const QByteArray lists = "<darktable:colorlabels><rdf:Seq><rdf:li>0</rdf:li></rdf:Seq></darktable:colorlabels>";
        const ReadResult labels = read(described(kXmp + " " + kDarktable + " xmp:Label=\"Blue\"", lists));
        QVERIFY(labels.conflicting); // darktable itself prefers xmp:Label
        QCOMPARE(labels.marks.label, Label::Blue);
    }
    void createsASidecar() {
        const RewriteResult result = rewrite({}, {3, Flag::Pick, QStringLiteral("Green")});
        QCOMPARE(result.refusal, Refusal::None);
        QVERIFY(result.created && result.changed);
        QCOMPARE(result.before, Marks{});
        const ReadResult made = read(result.bytes);
        QCOMPARE(made.marks, (Marks{3, Flag::Pick, 0, Label::Green, QStringLiteral("Green")}));
        QVERIFY(!infoset(result.bytes).last().startsWith(QStringLiteral("ERROR")));
        const RewriteResult nothing = rewrite({}, label({}));
        QCOMPARE(nothing.refusal, Refusal::None);
        QVERIFY(!nothing.created && !nothing.changed && nothing.bytes.isEmpty());
    }

    // ---- files that changed
    void comparesFingerprints() {
        const QByteArray three = described(kXmp + " xmp:Rating=\"3\""), four = described(kXmp + " xmp:Rating=\"4\"");
        QCOMPARE(three.size(), four.size());
        QCOMPARE(compare(fingerprint(three, 7), fingerprint(three, 7)), Change::Same);
        QCOMPARE(compare(fingerprint(three, 7), fingerprint(three, 8)), Change::Touched);
        QCOMPARE(compare(fingerprint(three, 7), fingerprint(four, 7)), Change::Changed); // the same size within one tick
        QCOMPARE(compare({}, fingerprint(three, 7)), Change::Appeared);
        QCOMPARE(compare(fingerprint(three, 7), {}), Change::Gone);
        QCOMPARE(compare({}, {}), Change::Same);
    }

    // ---- names
    void choosesSidecars_data() {
        QTest::addColumn<QStringList>("listing");
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<int>("role");
        QTest::addColumn<QStringList>("existing");
        QTest::addColumn<QByteArray>("create");
        QTest::addColumn<bool>("ambiguous");
        using assets::Role;
        const auto row = [](const char* title, const QStringList& l, const char* n, Role r, const QStringList& e, const char* c, bool a = false) {
            QTest::newRow(title) << l << QByteArray(n) << int(r) << e << QByteArray(c) << a; };
        row("a RAW alone", {"IMG.CR2"}, "IMG.CR2", Role::Raw, {}, "IMG.xmp");
        row("a name with dots", {"a.b.CR2"}, "a.b.CR2", Role::Raw, {}, "a.b.xmp");
        row("Lightroom's name", {"IMG.CR2", "IMG.xmp"}, "IMG.CR2", Role::Raw, {"IMG.xmp"}, "");
        row("darktable's name", {"IMG.CR2", "IMG.CR2.xmp"}, "IMG.CR2", Role::Raw, {"IMG.CR2.xmp"}, "");
        row("both names", {"IMG.CR2", "IMG.xmp", "IMG.CR2.xmp"}, "IMG.CR2", Role::Raw, {"IMG.CR2.xmp", "IMG.xmp"}, "");
        row("another case", {"IMG.CR2", "img.XMP"}, "IMG.CR2", Role::Raw, {"img.XMP"}, "");
        row("RAW and JPEG share one", {"IMG.CR2", "IMG.JPG", "IMG.xmp"}, "IMG.JPG", Role::Rendered, {"IMG.xmp"}, "");
        row("the RAW's own is not the JPEG's", {"IMG.CR2", "IMG.JPG", "IMG.CR2.xmp"}, "IMG.JPG", Role::Rendered, {}, "IMG.xmp");
        row("two RAW files, one IMG.xmp", {"IMG.CR2", "IMG.NEF", "IMG.xmp"}, "IMG.NEF", Role::Raw, {}, "IMG.NEF.xmp", true);
        row("two RAW files", {"IMG.CR2", "IMG.NEF"}, "IMG.NEF", Role::Raw, {}, "IMG.NEF.xmp");
        row("two RAW files, its own", {"IMG.CR2", "IMG.NEF", "IMG.xmp", "IMG.NEF.xmp"}, "IMG.NEF", Role::Raw, {"IMG.NEF.xmp"}, "", true);
        row("a TIFF beside a RAW", {"IMG.CR2", "IMG.tif", "IMG.xmp"}, "IMG.tif", Role::Derived, {}, "IMG.tif.xmp", true);
        row("the RAW beside a TIFF", {"IMG.CR2", "IMG.tif", "IMG.xmp"}, "IMG.CR2", Role::Raw, {"IMG.xmp"}, "");
        row("a TIFF beside a RAW, no sidecar", {"IMG.CR2", "IMG.tif"}, "IMG.tif", Role::Derived, {}, "IMG.tif.xmp");
        row("a TIFF beside a RAW, its own", {"IMG.CR2", "IMG.tif", "IMG.tif.xmp"}, "IMG.tif", Role::Derived, {"IMG.tif.xmp"}, "");
        row("a PNG with a sidecar", {"IMG.png", "IMG.xmp"}, "IMG.png", Role::Derived, {"IMG.xmp"}, "");
        row("another photo's sidecar", {"IMG.CR2", "OTHER.xmp", "OTHER.CR2"}, "IMG.CR2", Role::Raw, {}, "IMG.xmp");
    }
    void choosesSidecars() {
        QFETCH(QStringList, listing);
        QFETCH(QByteArray, name);
        QFETCH(int, role);
        const SidecarChoice choice = sidecarsOf(photo(name.constData(), assets::Role(role)), folder(listing));
        QTEST(names(choice), "existing");
        QTEST(QByteArray::fromStdString(choice.create.filename().string()), "create");
        QTEST(choice.ambiguous, "ambiguous");
        QVERIFY(!choice.incomplete);
    }
    void sidecarNamesFollowTheVolume() {
        const auto raw = photo("IMG.CR2", assets::Role::Raw);
        QCOMPARE(names(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG", "img.xmp"}, true))), QStringList());
        QCOMPARE(names(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG", "img.xmp"}, false))), QStringList("img.xmp"));
        QVERIFY(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG"}, true, true)).incomplete);
    }
};
QTEST_GUILESS_MAIN(XmpEngineTests)
#include "xmp_engine_tests.moc"
