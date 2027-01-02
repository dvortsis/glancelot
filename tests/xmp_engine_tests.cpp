#include "xmp_engine.hpp"
#include "glancelot/navigation.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QXmlStreamReader>
#include <QRegularExpression>
#include <QtTest>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <numeric>
#include <thread>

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
        // Another program's rejection doesn't say which stars it hides. Ours does, also that there were none.
        const QByteArray theirs = described(kXmp + " xmp:Rating=\"-1\"");
        QVERIFY(read(theirs).starsUnknown && !none.starsUnknown && !zero.starsUnknown);
        Edit reject;
        reject.flag = Flag::Reject;
        QVERIFY(!read(rewrite(theirs, reject).bytes).starsUnknown && !read(rewrite({}, reject).bytes).starsUnknown);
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
        row("RDF in another document", "<a>" + good + "</a>", Refusal::NotXmp);
        row("an xmpmeta that isn't Adobe's", "<x:xmpmeta xmlns:x=\"other\">" + good + "</x:xmpmeta>", Refusal::NotXmp);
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
        QTest::newRow("name of an element") << 7 << int(kMaxNameBytes) << Refusal::NameTooLong;
        QTest::newRow("name of an attribute") << 8 << int(kMaxNameBytes) << Refusal::NameTooLong;
        QTest::newRow("name of a namespace") << 9 << int(kMaxNameBytes) << Refusal::NameTooLong;
        QTest::newRow("default namespace") << 10 << int(kMaxNameBytes) << Refusal::NameTooLong;
        QTest::newRow("comparisons of names") << 11 << int(kMaxNameWork) << Refusal::TooComplex;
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
            case 7: return described(rating, "<" + QByteArray(n, 'x') + "/>");
            case 8: return described(rating + " " + QByteArray(n, 'x') + "=''");
            case 9: return described(rating + " xmlns:n='" + QByteArray(n, 'x') + "'");
            case 10: return described(rating, "<a xmlns='" + QByteArray(n, 'x') + "'/>");
            case 11: { // <e/> costs as many as there are namespaces in scope, here 252; then one at a time
                QByteArray declarations = rating;
                for (int i = 0; i < 250; ++i) declarations += " xmlns:n" + QByteArray::number(i) + "='u'";
                int left = n - 2 - 254 * 252 - 253 * 252 / 2; // rdf:RDF, then its description
                const int whole = left / 252;
                left -= whole * 252;
                QByteArray fill = QByteArray("<e/>").repeated(whole); // the rest goes in front, with one namespace in scope
                return "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\" " + declarations + ">" + fill + "</rdf:Description>" + QByteArray("<e/>").repeated(left) + "</rdf:RDF>";
            }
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
    // Documents inside every limit that are as slow as their kind can get. Counted, because time depends on the machine.
    void workStaysInProportion_data() {
        QTest::addColumn<QByteArray>("document");
        const auto declare = [](int count, const QByteArray& uri) {
            QByteArray out;
            for (int i = 0; i < count; ++i) out += " xmlns:n" + QByteArray::number(i) + "='" + uri + "'";
            return out;
        };
        const auto fill = [](const QByteArray& head, const QByteArray& piece, int most, const QByteArray& tail) {
            const qsizetype room = (kMaxBytes - head.size() - tail.size()) / piece.size();
            return head + piece.repeated(std::min<qsizetype>(room, most)) + tail;
        };
        const QByteArray start = "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\" " + kXmp + " xmp:Rating=\"3\"", stop = "</rdf:Description></rdf:RDF>";
        const QByteArray longest(kMaxNameBytes, 'u');
        QTest::newRow("many elements") << fill(start + ">", "<a b='1234567890123456'>text text</a>", kMaxElements - 2, stop);
        QTest::newRow("one long text after another") << fill(start + ">", "<a>" + QByteArray(kMaxValueBytes - 100, 'x') + "</a>", kMaxElements, stop);
        QTest::newRow("a long namespace on every name") << fill(start + " xmlns:n='" + longest + "'>", "<n:a n:b='' n:c=''/>", kMaxElements - 2, stop);
        QTest::newRow("many namespaces") << fill(start + declare(250, longest) + ">", "<n0:a/>", 32000, stop);
        QByteArray attributes, same;
        for (int i = 0; i < 250; ++i) attributes += " a" + QByteArray::number(1000 + i) + "=''";
        QTest::newRow("many attributes") << fill(start + ">", "<a" + attributes + "/>", 264, stop);
        for (int i = 0; i < 120; ++i) same += " xmlns:n" + QByteArray::number(i) + "='" + QByteArray(kMaxNameBytes - 3, 'u') + QByteArray::number(100 + i) + "' n" + QByteArray::number(i) + ":a=''";
        QTest::newRow("the same name in many namespaces") << fill(start + ">", "<a" + same + "/>", 140, stop);
        // Every prefix means XMP outside and something else inside, and every description declares one of its own.
        QTest::newRow("descriptions with a namespace each") << fill("<x:xmpmeta xmlns:x='adobe:ns:meta/'" + declare(250, kXmp.sliced(11).chopped(1)) + "><rdf:RDF " + kRdf + declare(250, "u") + ">",
            "<rdf:Description xmlns:z='z'/>", 8000, "</rdf:RDF></x:xmpmeta>");
        QTest::newRow("spaces for padding") << fill("<?xpacket begin='' id=''?>" + start + ">" + stop, " \n", 500000, "<?xpacket end='w'?>");
    }
    void workStaysInProportion() {
        QFETCH(QByteArray, document);
        QVERIFY(document.size() <= kMaxBytes);
        QElapsedTimer timer;
        timer.start();
        const ReadResult result = read(document);
        const qint64 reading = timer.restart();
        QCOMPARE(refusalName(result.refusal), "none");
        QVERIFY2(result.work <= 2 * document.size() + kMaxNameWork, qPrintable(QStringLiteral("%1 for %2 bytes").arg(result.work).arg(document.size())));
        const RewriteResult edited = rewrite(document, stars(4));
        QVERIFY(edited.refusal == Refusal::None || edited.refusal == Refusal::TooLarge || edited.refusal == Refusal::TooComplex);
        QVERIFY2(edited.work <= 2 * (16 * document.size() + kMaxNameWork), qPrintable(QStringLiteral("%1 for %2 bytes").arg(edited.work).arg(document.size())));
        // Far more than either needs: a safety net for work that nothing counts.
        QVERIFY2(reading < 10000 && timer.elapsed() < 20000, qPrintable(QStringLiteral("read %1 ms, edit %2 ms").arg(reading).arg(timer.elapsed())));
        qInfo("%lld bytes: read %lld ms, edit %lld ms, work %lld and %lld", qint64(document.size()), reading, timer.elapsed(), result.work, edited.work);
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
    // Stopped while it runs: a second thread asks once the first is somewhere in the document.
    void cancelsInTheMiddle() {
        const QByteArray content = QByteArray("<a b='1234567890'>text</a>").repeated(kMaxElements - 2), large = described(kXmp + " xmp:Rating=\"3\"", content);
        for (const bool edit : {false, true}) {
            int early = 0, late = 0;
            QElapsedTimer whole;
            whole.start();
            QCOMPARE(edit ? rewrite(large, stars(1)).refusal : read(large).refusal, Refusal::None);
            const auto time = std::chrono::nanoseconds(whole.nsecsElapsed());
            // A stop after a tenth comes early in the first pass, one after half of the time in a later one. Neither shows
            // which check saw it. The time varies on a busy machine, so each gets several tries.
            for (const int part : {10, 2, 2, 2, 2, 2, 10, 10, 10, 10}) {
                int& cancelled = part == 2 ? late : early;
                if (cancelled > 0) continue;
                std::stop_source stop;
                std::promise<void> started;
                std::atomic<qint64> asked{0};
                QElapsedTimer clock;
                clock.start();
                std::jthread other([&] {
                    started.get_future().wait();
                    std::this_thread::sleep_for(time / part); // sleep-ok: the stop has to come while the document is read
                    asked = clock.nsecsElapsed();
                    stop.request_stop();
                });
                started.set_value();
                const Refusal refusal = edit ? rewrite(large, stars(1), stop.get_token()).refusal : read(large, stop.get_token()).refusal;
                const qint64 done = clock.nsecsElapsed();
                other.join();
                if (refusal != Refusal::Cancelled) continue;
                ++cancelled;
                QVERIFY2(done - asked < 2'000'000'000, "far more than it should take, for a busy machine: a hostile document was measured at 432 ms");
            }
            QVERIFY(early > 0);
            QVERIFY(late > 0);
        }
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
        row("stars end Lightroom's rejection", described(both + " xmp:Rating=\"4\" xmpDM:pick=\"-1\""), stars(3), described(both + " xmp:Rating=\"3\" xmpDM:pick=\"0\""));
        row("a rejection says that it is ours, also without stars", described(both + " xmp:Rating=\"0\""), flag(Flag::Reject), described(both + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"false\" " + kOwn + " glancelot:RatingBeforeReject=\"0\""));
        row("a prefix that means something else in this description", "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" " + kXmp + "><rdf:RDF " + kRdf + "><rdf:Description xmlns:xmp=\"urn:other\"/></rdf:RDF></x:xmpmeta>", stars(4),
            "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" " + kXmp + "><rdf:RDF " + kRdf + "><rdf:Description xmlns:xmp=\"urn:other\" xmlns:xmp1=\"http://ns.adobe.com/xap/1.0/\" xmp1:Rating=\"4\"/></rdf:RDF></x:xmpmeta>");
        row("a read-only packet is edited like any other", "<?xpacket begin='' id=''?>" + described(kXmp + " xmp:Rating=\"1\"") + "<?xpacket end='r'?>", stars(4), "<?xpacket begin='' id=''?>" + described(kXmp + " xmp:Rating=\"4\"") + "<?xpacket end='r'?>");
        // Labels
        row("an element between CR and LF is emptied", described(kXmp, "a\r<xmp:Label>Red</xmp:Label>\nb"), label({}), described(kXmp, "a\r<xmp:Label></xmp:Label>\nb"));
        row("and one between ]] and >", described(kXmp, "]]<xmp:Label>Red</xmp:Label>>"), label({}), described(kXmp, "]]<xmp:Label></xmp:Label>>"));
        row("darktable's list in a bag", described(kDarktable + " " + kXmp + " xmp:Label=\"Red\"", "<darktable:colorlabels><rdf:Bag><rdf:li>0</rdf:li></rdf:Bag></darktable:colorlabels>"), label("Green"),
            described(kDarktable + " " + kXmp + " xmp:Label=\"Green\"", "<darktable:colorlabels><rdf:Bag><rdf:li>2</rdf:li></rdf:Bag></darktable:colorlabels>"));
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
        row("another program removed the rating", kept("4"), flag(Flag::None), 0, 4, false);
        row("and a label is set", kept("4"), label("Red"), 0, 4, false);
        row("and the photo is picked", kept("4"), flag(Flag::Pick), 0, 4, false);
        row("but a rating that can't be read is one", " xmp:Rating=\"3.5\"" + kept("4"), label("Red"), 0, 0, true);
        row("no stars", " xmp:Rating=\"0\"", flag(Flag::Reject), 0, 0, true);
        row("no rating", {}, flag(Flag::Reject), 0, 0, true);
        for (const char* bad : {"0", "6", "-1", "3.5", "x", ""}) QTest::addRow("'%s' is ignored", bad) << QByteArray(rejected + kept(bad)) << flag(Flag::None) << 0 << 0 << false;
        row("new stars end the rejection", rejected + kept("4"), stars(2), 4, 2, false);
        row("so does clearing them", rejected + kept("4"), stars(0), 4, 0, false);
        row("another program dropped our property", rejected, flag(Flag::None), 0, 0, false);
        row("rejected again by another program's rating", rejected, flag(Flag::Reject), 0, 0, true);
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
    // Every combination of the three marks that make a rejection, then every action on each. The rules are written out
    // here once more, in the words of the handoff's table, and not taken from the engine.
    void rejectionTable_data() {
        QTest::addColumn<QString>("rating"); // "" is none
        QTest::addColumn<QString>("pick");
        QTest::addColumn<QString>("ours");
        for (const char* r : {"", "0", "1", "2", "3", "4", "5", "-1"}) for (const char* p : {"", "0", "1", "-1"})
            for (const char* o : {"", "0", "1", "2", "3", "4", "5", "9"}) QTest::addRow("rating '%s', pick '%s', ours '%s'", r, p, o) << r << p << o;
    }
    void rejectionTable() {
        QFETCH(QString, rating);
        QFETCH(QString, pick);
        QFETCH(QString, ours);
        QByteArray marks = kXmp + " " + kMedia + " " + kOwn;
        if (!rating.isEmpty()) marks += " xmp:Rating=\"" + rating.toLatin1() + '"';
        if (!pick.isEmpty()) marks += " xmpDM:pick=\"" + pick.toLatin1() + '"';
        if (!ours.isEmpty()) marks += " glancelot:RatingBeforeReject=\"" + ours.toLatin1() + '"';
        const QByteArray document = described(marks);
        const int kept = ours == "9" ? 0 : ours.toInt();
        const bool minus = rating == "-1";
        const bool lifted = pick == "1"; // 0 only says that no flag is set
        const bool rejected = minus ? !lifted : pick == "-1" && ours.isEmpty();
        const int known = minus || rating.isEmpty() ? kept : rating.toInt(); // the photo's stars, shown or not
        const Flag shown = rejected ? Flag::Reject : pick == "1" ? Flag::Pick : Flag::None;

        const ReadResult result = read(document);
        QCOMPARE(result.refusal, Refusal::None);
        QCOMPARE(result.marks.flag, shown);
        QCOMPARE(result.marks.stars, rejected && minus ? 0 : known);
        QCOMPARE(result.marks.starsBeforeReject, rejected && minus ? kept : 0);
        QCOMPARE(result.conflicting, minus && lifted);
        QCOMPARE(result.editRefusal, Refusal::None);
        QCOMPARE(result.hasStars, !rating.isEmpty() || kept > 0);
        QCOMPARE(result.marks.rejectedWithStars(), rejected && !minus && known > 0);

        const auto after = [&](const Edit& edit, int stars, Flag flag, int before) {
            const RewriteResult r = rewrite(document, edit);
            QCOMPARE(refusalName(r.refusal), "none");
            const ReadResult now = read(r.bytes);
            QCOMPARE(now.marks.stars, stars);
            QCOMPARE(now.marks.flag, flag);
            QCOMPARE(now.marks.starsBeforeReject, before);
            if (edit.stars || edit.flag) {
                QVERIFY(!now.conflicting);
                // What is left says the same to a program that knows only one of the marks.
                QCOMPARE(r.bytes.contains("Rating=\"-1\""), flag == Flag::Reject);
                QCOMPARE(r.bytes.contains("pick=\"-1\""), flag == Flag::Reject);
                QCOMPARE(r.bytes.contains("RatingBeforeReject"), flag == Flag::Reject);
            }
            QVERIFY(!rewrite(r.bytes, edit).changed);
        };
        const Flag unrejected = rejected ? Flag::None : shown;
        for (const int n : {0, 3}) after(stars(n), n, unrejected, 0);
        after(flag(Flag::Reject), 0, Flag::Reject, known);
        after({2, Flag::Reject, {}}, 0, Flag::Reject, 2);
        after(flag(Flag::Pick), known, Flag::Pick, 0);
        after(flag(Flag::None), known, Flag::None, 0);
        after({5, Flag::Pick, {}}, 5, Flag::Pick, 0);
        // A label changes no other mark, but removes what is left of a rejection that is over.
        after(label("Red"), result.marks.stars, shown, result.marks.starsBeforeReject);
        const QByteArray labelled = rewrite(document, label("Red")).bytes;
        QCOMPARE(labelled.contains("RatingBeforeReject"), minus && !ours.isEmpty());
        QCOMPARE(labelled.contains("pick=\"-1\""), pick == "-1" && (minus || ours.isEmpty()));
        if (rating.isEmpty()) QCOMPARE(labelled.contains("xmp:Rating"), kept > 0); // the stars move there
    }
    // A rejection whose stars nobody could tell. Its end takes the rating out of the file, so what is inside the photo counts again.
    void starsThatNobodyCouldTell_data() {
        QTest::addColumn<QByteArray>("document");
        const QByteArray all = kXmp + " " + kMedia + " " + kOwn, more = " xmp:CreatorTool=\"Other\" xmp:Label=\"Red\"";
        Edit reject = flag(Flag::Reject);
        reject.starsUnknown = true;
        QTest::newRow("ours, in a new file") << rewrite({}, reject).bytes;
        QTest::newRow("ours, in another program's file") << rewrite(described(all + more), reject).bytes;
        QTest::newRow("another program's") << described(all + more + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"false\"");
        QTest::newRow("only its rating") << described(all + more + " xmp:Rating=\"-1\"");
        QTest::newRow("as an element") << described(all + more, "\n <xmp:Rating>-1</xmp:Rating>\n <xmpDM:pick>-1</xmpDM:pick>\n");
        QTest::newRow("twice") << described(all + more + " xmp:Rating=\"-1\"", "<xmp:Rating>-1</xmp:Rating>");
        QTest::newRow("darktable's") << sample("darktable-list");
    }
    void starsThatNobodyCouldTell() {
        QFETCH(QByteArray, document);
        const QStringList rejection{"Rating", "pick", "good", "RatingBeforeReject"};
        const ReadResult before = read(document);
        QVERIFY(before.marks.flag == Flag::Reject && before.starsUnknown && !before.conflicting);
        for (const Flag value : {Flag::None, Flag::Pick}) {
            Edit edit = flag(value);
            edit.starsUnknown = true;
            const RewriteResult result = rewrite(document, edit);
            QCOMPARE(refusalName(result.refusal), "none");
            const ReadResult now = read(result.bytes);
            QCOMPARE(now.marks.flag, value);
            QVERIFY(!now.hasStars && !now.starsUnknown && !now.conflicting);
            QCOMPARE(now.marks.labelText, before.marks.labelText);
            // Where the document has no namespace for a pick, its declaration comes in with it, and that counts as a difference. Without
            // these three, which are all that was added, there is none but the rating.
            if (value == Flag::None || document.contains(kMedia)) QVERIFY(detail::differOnlyIn(rejection, document, result.bytes));
            else {
                const QRegularExpression added("(?<!\\s)\\s+" + QRegularExpression::escape(QString::fromLatin1(kMedia)) + "\\s+xmpDM:pick=\"1\"\\s+xmpDM:good=\"true\"");
                QString rest = QString::fromUtf8(result.bytes);
                QCOMPARE(rest.count(added), 1);
                QVERIFY(detail::differOnlyIn({"Rating"}, document, rest.remove(added).toUtf8()));
            }
            // No other program finds a rejection either.
            QVERIFY(!result.bytes.contains("Rating=\"") && !result.bytes.contains("<xmp:Rating>") && !result.bytes.contains("pick=\"-1\"") && !result.bytes.contains("RatingBeforeReject"));
            QVERIFY(!rewrite(result.bytes, edit).changed);
        }
        QCOMPARE(read(rewrite(document, flag(Flag::None)).bytes).hasStars, true); // without that word it is a 0, as before
    }
    void aRejectionWithoutKnownStars() {
        Edit reject = flag(Flag::Reject), pick = flag(Flag::Pick);
        reject.starsUnknown = pick.starsUnknown = true;
        const QByteArray ours = rewrite({}, reject).bytes;
        QVERIFY(ours.contains("RatingBeforeReject=\"-1\""));
        QVERIFY(!rewrite(ours, reject).changed);
        // It is still ours: when another program rates the photo, it is over.
        const QByteArray rated = QByteArray(ours).replace("xmp:Rating=\"-1\"", "xmp:Rating=\"3\"");
        QVERIFY(rated != ours);
        QCOMPARE(read(rated).marks, (Marks{3, Flag::None, 0, Label::None, {}}));
        QVERIFY(!read(rated).conflicting && !read(rated).starsUnknown);
        // Once the stars are known, they go in, and so does a 0.
        for (const int known : {4, 0}) QCOMPARE(read(rewrite(rewrite(ours, {known, Flag::Reject, {}}).bytes, flag(Flag::None)).bytes).marks.stars, known);
        // A document that says its stars keeps them, and a rating that can't be read stays.
        QCOMPARE(rewrite(described(kXmp + " xmp:Rating=\"4\""), reject).after.starsBeforeReject, 4);
        QCOMPARE(rewrite(rewrite(described(kXmp + " xmp:Rating=\"4\""), reject).bytes, pick).after.stars, 4);
        QVERIFY(rewrite(described(kXmp + " xmp:Rating=\"x\""), pick).bytes.contains("xmp:Rating=\"x\""));
    }
    void anotherProgramRatesARejectedPhoto() {
        for (const QByteArray& was : {QByteArray(" xmp:Rating=\"4\""), QByteArray()}) {
            const QByteArray rejected = rewrite(described(kXmp + was), flag(Flag::Reject)).bytes;
            QCOMPARE(read(rejected).marks.flag, Flag::Reject);
            const QByteArray rated = QByteArray(rejected).replace("Rating=\"-1\"", "Rating=\"3\"");
            QCOMPARE(read(rated).marks, (Marks{3, Flag::None, 0, Label::None, {}}));
            QVERIFY(!read(rated).conflicting);
            const RewriteResult again = rewrite(rated, flag(Flag::Reject));
            QCOMPARE(again.after.starsBeforeReject, 3);
            // Known limit: rejected once more by another program's -1, the file looks as if our rejection had never ended.
            QCOMPARE(read(QByteArray(rated).replace("Rating=\"3\"", "Rating=\"-1\"")).marks, read(rejected).marks);
        }
    }
    void aPickOfZeroLiftsNothing() {
        // Lightroom left the photo without a flag, then darktable rejected it.
        const ReadResult theirs = read(described(kXmp + " " + kMedia + " xmp:Rating=\"-1\" xmpDM:pick=\"0\""));
        QCOMPARE(theirs.marks.flag, Flag::Reject);
        QVERIFY(!theirs.conflicting);
        // Our own rejection, and another program resets the pick.
        const QByteArray ours = rewrite(described(kXmp + " xmp:Rating=\"4\""), flag(Flag::Reject)).bytes;
        const QByteArray reset = QByteArray(ours).replace("pick=\"-1\"", "pick=\"0\"");
        QVERIFY(reset != ours);
        QCOMPARE(read(reset).marks, (Marks{0, Flag::Reject, 4, Label::None, {}}));
        QCOMPARE(rewrite(reset, flag(Flag::None)).after, (Marks{4, Flag::None, 0, Label::None, {}}));
    }
    void doubtfulFilesAreNotRejected_data() {
        QTest::addColumn<QByteArray>("document");
        const QByteArray all = kXmp + " " + kMedia + " " + kOwn;
        QTest::newRow("two ratings") << described(all + " xmp:Rating=\"-1\"", "<xmp:Rating>3</xmp:Rating>");
        QTest::newRow("two ratings, the other way round") << described(all + " xmp:Rating=\"3\"", "<xmp:Rating>-1</xmp:Rating>");
        QTest::newRow("two ratings and a pick") << described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\"", "<xmp:Rating>3</xmp:Rating>");
        QTest::newRow("two picks") << described(all + " xmpDM:pick=\"-1\"", "<xmpDM:pick>1</xmpDM:pick>");
        QTest::newRow("two picks beside a rating of -1") << described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\"", "<xmpDM:pick>0</xmpDM:pick>");
        QTest::newRow("a pick of 1 behind one of 0") << described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"0\"", "<xmpDM:pick>1</xmpDM:pick>");
        QTest::newRow("a pick that can't be read") << described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"x\"");
        QTest::newRow("a rating that can't be read") << described(all + " xmp:Rating=\"x\" xmpDM:pick=\"-1\"");
        QTest::newRow("a rating with a qualifier") << described(all + " xmpDM:pick=\"-1\"", "<xmp:Rating rdf:parseType=\"Resource\"><rdf:value>-1</rdf:value></xmp:Rating>");
        const QByteArray minus = described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\""), five = described(all + " xmp:Rating=\"5\"");
        const auto both = [](const QByteArray& a, const QByteArray& b) { return "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">" + a + b + "</x:xmpmeta>"; };
        const auto subjects = [&](const QByteArray& a, const QByteArray& b) {
            return "<rdf:RDF " + kRdf + " " + all + "><rdf:Description rdf:about=\"a\" " + a + "/><rdf:Description rdf:about=\"b\" " + b + "/></rdf:RDF>"; };
        QTest::newRow("two subjects, the first rejected") << subjects("xmp:Rating=\"-1\"", "xmp:Label=\"Red\"");
        QTest::newRow("two subjects, the second rejected") << subjects("xmp:Rating=\"5\"", "xmpDM:pick=\"-1\"");
        QTest::newRow("two rdf:RDF, the first rejected") << both(minus, five);
        QTest::newRow("two rdf:RDF, the second rejected") << both(five, minus);
        QTest::newRow("a good take") << described(all + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmpDM:good=\"True\"");
    }
    void doubtfulFilesAreNotRejected() {
        QFETCH(QByteArray, document);
        const ReadResult result = read(document);
        QCOMPARE(result.refusal, Refusal::None);
        QVERIFY(result.marks.flag != Flag::Reject);
        QVERIFY(result.conflicting);
        for (const Edit& edit : {stars(2), flag(Flag::Reject), flag(Flag::None), label("Red")}) {
            const RewriteResult r = rewrite(document, edit);
            QVERIFY(r.refusal == Refusal::None || r.refusal == Refusal::UnsupportedForm || r.refusal == Refusal::SeveralSubjects);
            if (r.refusal != Refusal::None) continue;
            QCOMPARE(read(r.bytes).marks.flag == Flag::Reject, edit.flag == Flag::Reject);
        }
    }
    // Whatever keeps an edit from ending a rejection: then the photo doesn't read as rejected.
    void everyRejectionCanBeLifted_data() {
        QTest::addColumn<QByteArray>("document");
        QTest::addColumn<Refusal>("reason"); // None: it is rejected, and can be lifted
        QTest::addColumn<Refusal>("limit");  // that an edit would pass, if that is the reason
        const auto row = [](const char* name, const QByteArray& d, Refusal r) {
            const bool form = r == Refusal::None || r == Refusal::SeveralSubjects || r == Refusal::UnsupportedForm;
            QTest::newRow(name) << d << (form ? r : Refusal::NearLimit) << r;
        };
        const QByteArray all = kXmp + " " + kMedia + " " + kOwn, pick = kMedia + " xmpDM:pick=\"-1\"", both = all + " xmp:Rating=\"-1\" xmpDM:pick=\"-1\"";
        const auto more = [](int count) { QByteArray out; for (int i = 0; i < count; ++i) out += " a" + QByteArray::number(i) + "=''"; return out; };
        const auto commented = [](const char* name, const char* value) { return "<" + QByteArray(name) + ">" + value + "<!-- mine --></" + name + ">"; };
        row("ours", described(both + " xmpDM:good=\"false\" glancelot:RatingBeforeReject=\"4\""), Refusal::None);
        row("by the rating", described(kXmp + " xmp:Rating=\"-1\""), Refusal::None);
        row("by the pick", described(pick), Refusal::None);
        row("two subjects", "<rdf:RDF " + kRdf + " " + all + "><rdf:Description rdf:about=\"a\" xmp:Rating=\"-1\"/><rdf:Description rdf:about=\"b\"/></rdf:RDF>", Refusal::SeveralSubjects);
        row("two rdf:RDF", "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">" + described(both) + described({}) + "</x:xmpmeta>", Refusal::UnsupportedForm);
        row("a comment in the rating", described(all + " xmpDM:pick=\"-1\"", commented("xmp:Rating", "3")), Refusal::UnsupportedForm);
        row("a comment in the pick", described(all + " xmp:Rating=\"-1\"", commented("xmpDM:pick", "-1")), Refusal::UnsupportedForm);
        row("a comment in good", described(both, commented("xmpDM:good", "false")), Refusal::UnsupportedForm);
        row("a comment in our property", described(both, commented("glancelot:RatingBeforeReject", "4")), Refusal::UnsupportedForm);
        row("a qualifier on good", described(both, "<xmpDM:good xmlns:q=\"q\" q:by=\"me\">false</xmpDM:good>"), Refusal::UnsupportedForm);
        // Lightroom's pick alone: stars need an attribute more, and here a namespace.
        row("attributes, room for all", described(pick + more(kMaxAttributes - 3 - 3)), Refusal::None);
        row("attributes, room for the stars only", described(pick + more(kMaxAttributes - 3 - 2)), Refusal::TooManyAttributes);
        row("attributes, no room", described(pick + more(kMaxAttributes - 3)), Refusal::TooManyAttributes);
        row("attributes, nothing to add but good", described(kXmp + " xmp:Rating=\"-1\" " + pick + more(kMaxAttributes - 5 - 1)), Refusal::None);
        const QByteArray base = described(pick);
        const auto sized = [&](qsizetype size) { return base + "<!--" + QByteArray(size - base.size() - 7, 'x') + "-->"; };
        row("size, some room", sized(kMaxBytes - 200), Refusal::None);
        row("size, 20 bytes of room", sized(kMaxBytes - 20), Refusal::TooLarge);
        row("size, no room", sized(kMaxBytes), Refusal::TooLarge);
        const QByteArray wide = "xmlns:xmpDM" + QByteArray("=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\"") + QByteArray(kMaxBytes / 3, ' ') + "xmpDM:pick=\"-1\"";
        row("size, copied white space", described(wide), Refusal::TooLarge);
        const QByteArray text(600 * 1024, ' ');
        row("texts that would join", described(both, text + "<xmpDM:good>false</xmpDM:good>" + text), Refusal::ValueTooLong);
        const QByteArray part(400 * 1024, ' '), good = "<xmpDM:good>false</xmpDM:good>";
        row("three texts that would join", described(both, part + good + part + "<glancelot:RatingBeforeReject>4</glancelot:RatingBeforeReject>" + part), Refusal::ValueTooLong);
        row("texts that would join where the rating is", described(all + " xmpDM:pick=\"-1\"", text + "<xmp:Rating>-1</xmp:Rating>" + text), Refusal::ValueTooLong);
        row("texts with an element between them", described(both, text + good + "<a/>" + text), Refusal::None);
        row("texts with an element that stays", described(both, text + "\r" + good + text), Refusal::None);
        row("shorter ones", described(both, text + "<xmpDM:good>false</xmpDM:good>"), Refusal::None);
        const auto prefix = [&](int size) { return described(kMedia + " xmpDM:pick=\"-1\" xmlns:" + QByteArray(size, 'p') + kXmp.sliced(9)); };
        row("a long prefix", prefix(kMaxNameBytes - 7), Refusal::None);
        row("a longer prefix", prefix(kMaxNameBytes - 6), Refusal::NameTooLong);
        row("many elements", described(pick, QByteArray("<a/>").repeated(kMaxElements - 2)), Refusal::None);
        row("many elements with content", described(kXmp + " xmp:Rating=\"-1\"", QByteArray("<a b='1234567890'>text</a>").repeated(kMaxElements - 2)), Refusal::None);
        const QByteArray longName(180, 'p'), media = "xmlns:" + longName + kMedia.sliced(11);
        row("many elements that would grow", described(kXmp + " xmp:Rating=\"-1\" " + media, ("<" + longName + ":good/>").repeated(23000)), Refusal::TooLarge);
        // The shape of a file with many masks: far more comparisons than usual, and still far from the limit.
        QByteArray masks = " xmlns:crs='c'";
        for (int i = 0; i < 40; ++i) masks += " xmlns:s" + QByteArray::number(i) + "='u'";
        const auto settings = [](int count) { QByteArray out; for (int i = 0; i < count; ++i) out += " crs:Setting" + QByteArray::number(100 + i) + "=\"0.500000\""; return out; };
        row("a file with 1000 masks", described(both + masks + settings(200), "<crs:Masks><rdf:Seq>" + ("<rdf:li><rdf:Description" + settings(45) + "/></rdf:li>\n").repeated(1000) + "</rdf:Seq></crs:Masks>"), Refusal::None);
        QByteArray declarations;
        for (int i = 0; i < 60; ++i) declarations += " xmlns:n" + QByteArray::number(i) + "='u'";
        row("comparisons of names", described(pick + declarations, QByteArray("<a/>").repeated((kMaxNameWork - 10000) / 62)), Refusal::TooComplex);
        // 60,000 below the limit: enough for the elements, which see one namespace more, but not for their attributes as well.
        row("comparisons of names, of attributes", described(pick + declarations, QByteArray("<a b='' c='' d=''/>").repeated((kMaxNameWork - 66000) / 251)), Refusal::TooComplex);
        // Names that only look like namespaces. Counted as such, they brought both files near the limit, and only in one of two counts.
        QByteArray lookalikes;
        for (int i = 0; i < 250; ++i) lookalikes += " xmlnsa" + QByteArray::number(i) + "=''";
        const auto below = [&](const QByteArray& content) {
            return "<rdf:RDF " + kRdf + lookalikes + "><rdf:Description rdf:about=\"\" " + pick + ">" + content + "</rdf:Description></rdf:RDF>"; };
        row("no namespaces, many elements", below(QByteArray("<a/>").repeated(32777)), Refusal::None);
        row("no namespaces, a small file", below(("<a" + lookalikes + ">").repeated(14) + QByteArray("</a>").repeated(14) + QByteArray("<a/>").repeated(1499)), Refusal::None);
        // The pick declares its own namespace, so `good` needs a second one in the description's tag, or the only one.
        for (const bool declared : {false, true}) {
            QByteArray scope = declared ? kXmp : QByteArray();
            for (int i = 0; i < 200; ++i) scope += " xmlns:n" + QByteArray::number(i) + "='u'";
            const qint64 tag = 201 + declared, left = kMaxNameWork - 2 - ((1 + tag) * tag + tag * (tag - 1) / 2) - 2 * (tag + 1);
            row(declared ? "comparisons of names, one namespace more" : "comparisons of names, two namespaces more",
                described(scope, "<m:pick xmlns:m=" + kMedia.sliced(12) + ">-1</m:pick>" + QByteArray("<a/>").repeated((left - (declared ? 20000 : 60000)) / tag)), Refusal::TooComplex);
        }
        // Just below the limit, which only the description itself exceeds: another one has all the elements.
        for (const bool scoped : {false, true}) {
            QByteArray many, namespaces;
            for (int i = 0; i < 250; ++i) many += " xmlns:n" + QByteArray::number(i) + "='u'";
            for (int i = 0; i < 200; ++i) namespaces += " xmlns:s" + QByteArray::number(i) + "='u'";
            const qint64 left = kMaxNameWork - (scoped ? 1000 : 100) - 2 - (204 * (scoped ? 202 : 2) + 203 * 202 / 2) - (252 * 251 + 251 * 250 / 2);
            row(scoped ? "comparisons of names, in one tag with namespaces" : "comparisons of names, in one tag", "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\" " + pick + (scoped ? namespaces : more(200)) + "/><rdf:Description rdf:about=\"\"" + many + ">"
                + QByteArray("<e/>").repeated(left / 251) + "</rdf:Description>" + QByteArray("<e/>").repeated(left % 251) + "</rdf:RDF>", Refusal::TooComplex);
        }
    }
    void everyRejectionCanBeLifted() {
        QFETCH(QByteArray, document);
        QFETCH(Refusal, reason);
        QFETCH(Refusal, limit);
        const ReadResult result = read(document);
        QCOMPARE(refusalName(result.refusal), "none");
        QCOMPARE(refusalName(result.editRefusal), refusalName(reason));
        QCOMPARE(result.marks.flag, reason == Refusal::None ? Flag::Reject : Flag::None);
        QCOMPARE(result.conflicting, reason != Refusal::None);
        int refused = 0;
        // Between them, the first three write and remove whatever any of these does. The others only cost time with a large file.
        Edit unknown = flag(Flag::None);
        unknown.starsUnknown = true;
        QList<Edit> edits{Edit{3, Flag::Pick, {}}, flag(Flag::None), unknown};
        if (document.size() < 200000) edits << stars(0) << flag(Flag::Pick);
        for (const Edit& edit : edits) {
            const RewriteResult lifted = rewrite(document, edit);
            if (lifted.refusal != Refusal::None) { ++refused; QCOMPARE(refusalName(lifted.refusal), refusalName(limit)); continue; }
            QCOMPARE(lifted.before, result.marks);
            QCOMPARE(read(lifted.bytes).marks, lifted.after);
            QVERIFY(lifted.after.flag != Flag::Reject);
        }
        QCOMPARE(refused > 0, reason != Refusal::None);
    }
    // Random documents just below, at and above each limit, in every form the marks can have.
    void nothingRejectedIsStuck_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("documents");
        QTest::newRow("attributes") << 0 << 400;
        QTest::newRow("prefix") << 1 << 400;
        QTest::newRow("texts") << 2 << 30;
        QTest::newRow("size") << 3 << 12;
        QTest::newRow("comparisons") << 4 << 14;
    }
    void nothingRejectedIsStuck() {
        QFETCH(int, kind);
        QFETCH(int, documents);
        QRandomGenerator random(20261223 + kind);
        const auto upTo = [&](int n) { return int(random.bounded(n + 1)); };
        int rejected = 0, hidden = 0, made = 0, notMade = 0, tooFar = 0;
        for (int n = 0; n < documents; ++n) {
            QByteArray xmp = "xmp", media = "xmpDM";
            if (kind == 1) (upTo(1) ? xmp : media) = QByteArray(kMaxNameBytes - 14 + upTo(9), 'p');
            // The first description may lack a namespace, and the second one then has it.
            const bool split = upTo(3) == 0;
            const QByteArray spaces = " xmlns:" + media + kMedia.sliced(11) + " " + kOwn, own = " xmlns:" + xmp + kXmp.sliced(9);
            const bool declared = kind == 1 || split || upTo(1);
            QByteArray attributes, elements[3];
            int count = 3;
            const auto put = [&](const QByteArray& name, const QByteArray& value, bool element) {
                if (element) elements[upTo(2)] += "<" + name + ">" + value + "</" + name + ">";
                else { attributes += " " + name + "=\"" + value + "\""; ++count; }
            };
            const int how = upTo(3); // by the rating, by the pick, by both, not at all
            if (declared && !split && how != 1) put(xmp + ":Rating", how == 3 ? "3" : "-1", upTo(1));
            if (how == 1 || how == 2) put(media + ":pick", "-1", upTo(1));
            else if (upTo(1)) put(media + ":pick", "0", upTo(1));
            for (int i = upTo(kind == 2 ? 3 : 1); i > 0; --i) elements[upTo(2)] += upTo(1) ? "<" + media + ":good>false</" + media + ":good>" : "<" + media + ":good/>";
            if (how != 1 && (how != 2 || (declared && !split)) && upTo(1)) put("glancelot:RatingBeforeReject", "4", upTo(1));
            if (declared && !split) { attributes += own; ++count; }
            const QByteArray second = split ? "<rdf:Description rdf:about=\"\"" + own + (how == 0 ? " " + xmp + ":Rating=\"-1\"" : QByteArray()) + "/>" : QByteArray();
            int namespaces = 0;
            if (upTo(1)) { // names that look like something else
                attributes += " xml:lang='x' XMLNS:a='' xmlns:XMLNS='u'";
                count += 3;
                ++namespaces;
                for (int i = upTo(4); i > 0; --i, ++count) attributes += (upTo(1) ? " xmlnsa" : " xmlns-x") + QByteArray::number(i) + "=''";
            }
            if (kind == 0) for (const int most = kMaxAttributes + 1 - upTo(8); count < most; ++count) attributes += " a" + QByteArray::number(count) + "=''";
            if (kind == 4) for (int i = 0; i < 200; ++i, ++count) attributes += " xmlns:n" + QByteArray::number(i) + "='u'";
            QByteArray text[4];
            if (kind == 2) for (int i = 0, left = int(kMaxValueBytes) + 40 - upTo(80); i < 4; ++i) { const int now = i == 3 ? left : upTo(left / 2); text[i] = QByteArray(now, ' '); left -= now; }
            QByteArray content = text[0] + elements[0] + text[1] + elements[1] + text[2] + elements[2] + text[3];
            if (kind == 4) { // one <a/> costs as many comparisons as there are namespaces in scope
                const int inScope = 200 + 1 + 2 + namespaces + (attributes.contains(own) ? 1 : 0);
                content += QByteArray("<a/>").repeated(int((kMaxNameWork - 65000) / inScope) - upTo(400) + 100);
            }
            const auto whole = [&](const QByteArray& behind) {
                return "<rdf:RDF " + kRdf + "><rdf:Description rdf:about=\"\"" + spaces + attributes + ">" + content + "</rdf:Description>" + second + "</rdf:RDF>" + behind; };
            QByteArray document = whole({});
            if (kind == 3) document = whole("<!--" + QByteArray(kMaxBytes - document.size() - 7 + 5 - upTo(130), 'x') + "-->");

            const ReadResult result = read(document);
            if (result.refusal != Refusal::None) { ++tooFar; continue; }
            const bool marked = document.contains("-1");
            Edit unknown = flag(Flag::None);             // it takes the rating out as well
            unknown.starsUnknown = true;
            const auto both = [&](const QByteArray& d) {
                return rewrite(d, stars(5)).refusal == Refusal::None && rewrite(d, flag(Flag::None)).refusal == Refusal::None && rewrite(d, unknown).refusal == Refusal::None; };
            if (result.marks.flag == Flag::Reject) {
                ++rejected;
                QCOMPARE(result.editRefusal, Refusal::None);
                QVERIFY2(both(document), document.left(600).constData());
                QVERIFY2(rewrite(document, {5, Flag::Pick, {}}).refusal == Refusal::None, document.left(600).constData());
            } else if (marked) { // hidden: only if one of them really fails, apart from what the same edit would free
                ++hidden;
                QCOMPARE(refusalName(result.editRefusal), "near-limit");
                QVERIFY(result.conflicting);
                const bool goodStays = document.contains(":good") && !document.contains(":pick"); // the reserve counts it as removed
                if (!document.contains("RatingBeforeReject") && !goodStays) QVERIFY2(!both(document) || rewrite(document, {5, Flag::Pick, {}}).refusal != Refusal::None, document.left(600).constData());
            }
            const RewriteResult reject = rewrite(document, flag(Flag::Reject));
            if (reject.refusal != Refusal::None) { ++notMade; continue; }
            ++made;
            QCOMPARE(read(reject.bytes).marks.flag, Flag::Reject);
            QVERIFY2(both(reject.bytes), document.left(600).constData());
        }
        qInfo("rejected %d, hidden %d, refused %d; rejections made %d, refused %d", rejected, hidden, tooFar, made, notMade);
        QVERIFY(rejected > 0 && hidden > 0 && made > 0 && notMade > 0);
    }
    void aRejectionTakesNoSecondPass() { // counted: bytes looked at and names compared
        const QByteArray filled = QByteArray("<a b=''>text</a>").repeated(1000);
        QByteArray wide;
        for (int i = 4; i < kMaxAttributes; ++i) wide += " a" + QByteArray::number(i) + "=''";
        for (const QByteArray& more : {QByteArray(), wide}) {
            const auto document = [&](const char* rating) { return described(kXmp + more + " xmp:Rating=\"" + rating + "\"", filled); };
            QCOMPARE(read(document("03")).marks.stars, 3);
            QCOMPARE(read(document("-1")).work, read(document("03")).work);
            QCOMPARE(rewrite(document("-1"), stars(5)).work, rewrite(document("03"), stars(5)).work);
        }
    }
    void rejectsOnlyWhatCanBeLifted() {
        const QByteArray text(600 * 1024, ' ');
        const QByteArray document = described(kXmp + " " + kMedia + " xmp:Rating=\"3\"", text + "<xmpDM:good>true</xmpDM:good>" + text);
        QCOMPARE(refusalName(rewrite(document, flag(Flag::Reject)).refusal), "near-limit");
        QCOMPARE(rewrite(document, stars(1)).after.stars, 1);
        const QByteArray part(400 * 1024, ' '), good = "<xmpDM:good>false</xmpDM:good>";
        const QByteArray twice = described(kXmp + " " + kMedia + " xmp:Rating=\"3\"", part + good + part + good + part);
        QCOMPARE(refusalName(rewrite(twice, flag(Flag::Reject)).refusal), "near-limit");
    }
    void aLabelKeepsWhatItCantRemove() { // a rejection that is over, and something in it that would be lost
        const QByteArray over = kXmp + " " + kMedia + " " + kOwn + " xmp:Rating=\"2\" xmpDM:pick=\"-1\" glancelot:RatingBeforeReject=\"4\"";
        for (const QByteArray& good : {QByteArray("<xmpDM:good xmlns:q=\"q\" q:by=\"me\">false</xmpDM:good>"), QByteArray("<xmpDM:good>false<!-- mine --></xmpDM:good>")}) {
            const RewriteResult result = rewrite(described(over, good), label("Red"));
            QCOMPARE(refusalName(result.refusal), "none");
            QVERIFY(result.bytes.contains(good));
            QCOMPARE(result.after, (Marks{2, Flag::None, 0, Label::Red, "Red"}));
        }
    }
    void aLabelLeavesARejectionItCantRead() {
        const QByteArray document = described(kXmp + " " + kOwn + " glancelot:RatingBeforeReject=\"4\"", "<xmp:Rating>-1<!-- mine --></xmp:Rating>");
        const RewriteResult result = rewrite(document, label("Red"));
        QCOMPARE(result.refusal, Refusal::None);
        QVERIFY(result.bytes.contains("RatingBeforeReject=\"4\""));
        // Without the marks of a rejection, a value in such a form is no reason to refuse every edit.
        QCOMPARE(refusalName(read(described(kXmp, "<xmp:Rating>3<!-- mine --></xmp:Rating>")).editRefusal), "none");
    }
    void anEmptiedPropertyIsNone() { // what an edit leaves behind a CR
        const QByteArray document = described(kXmp + " " + kMedia + " " + kOwn + " xmp:Rating=\"2\"", "\r<glancelot:RatingBeforeReject>4</glancelot:RatingBeforeReject>\n");
        const QByteArray left = rewrite(document, flag(Flag::None)).bytes;
        QVERIFY(left.contains("\r<glancelot:RatingBeforeReject></glancelot:RatingBeforeReject>\n"));
        QVERIFY(!rewrite(left, flag(Flag::None)).changed);
        // So a later rejection by Lightroom counts.
        const QByteArray rejected = QByteArray(left).replace("xmp:Rating=\"2\"", "xmp:Rating=\"2\" xmpDM:pick=\"-1\"");
        QCOMPARE(read(rejected).marks, (Marks{2, Flag::Reject, 0, Label::None, {}}));
    }
    void aRejectionTakesTheStarsOfThePhotoItself() {
        const RewriteResult rejected = rewrite({}, {4, Flag::Reject, {}});
        QCOMPARE(rejected.refusal, Refusal::None);
        QCOMPARE(rejected.after, (Marks{0, Flag::Reject, 4, Label::None, {}}));
        QCOMPARE(rewrite(rejected.bytes, flag(Flag::None)).after.stars, 4);
    }
    // ---- the last check of every edit
    void comparisonSeesEveryDifference() {
        const QByteArray a = described(kXmp + " " + kMedia + " xmp:Rating=\"1\" xmpDM:pick=\"1\" b=\"\"", "<c xmlns:d=\"d\"/>");
        const auto changed = [&](const char* from, const char* to) { const QByteArray b = QByteArray(a).replace(from, to); return b == a ? QByteArray("nothing changed") : b; };
        const QStringList rating{"Rating"};
        QVERIFY(detail::differOnlyIn({}, a, a));
        QVERIFY(detail::differOnlyIn(rating, a, changed("Rating=\"1\"", "Rating=\"2\"")));
        QVERIFY(detail::differOnlyIn(rating, a, changed(" xmp:Rating=\"1\"", "")));
        QVERIFY(!detail::differOnlyIn({}, a, changed("Rating=\"1\"", "Rating=\"2\"")));
        QVERIFY(!detail::differOnlyIn(rating, a, changed(" xmpDM:pick=\"1\"", ""))); // a mark that was not to change
        QVERIFY(!detail::differOnlyIn(rating, a, changed("pick=\"1\"", "pick=\"0\"")));
        QVERIFY(!detail::differOnlyIn(rating, a, changed("b=\"\"", "b=\"1\"")));
        QVERIFY(!detail::differOnlyIn(rating, a, changed("xmlns:d=\"d\"", "xmlns:d=\"e\""))); // declarations count, also of our namespaces
        QVERIFY(!detail::differOnlyIn(rating, a, changed("b=\"\"", ("b=\"\" " + kOwn).constData())));
        const QByteArray two = described(kXmp + " xmp:Rating=\"1\"").replace("</rdf:RDF>", "<rdf:Description " + kXmp + "/></rdf:RDF>");
        const QByteArray moved = described(kXmp).replace("</rdf:RDF>", "<rdf:Description " + kXmp + " xmp:Rating=\"1\"/></rdf:RDF>");
        QVERIFY(!detail::differOnlyIn({}, two, moved));
    }
    void aCommentBeforeThePaddingSurvives() {
        const QByteArray source = "<?xpacket begin='' id=''?>" + described(kXmp) + "<!-- c -->" + QByteArray(5, ' ') + "<?xpacket end='w'?>";
        const RewriteResult result = rewrite(source, stars(1)); // takes every space there is
        QCOMPARE(refusalName(result.refusal), "none");
        QVERIFY(result.bytes.endsWith("<!-- c --><?xpacket end='w'?>"));
    }
    void theFirstEndOfThePacketCounts() { // an edit uses up its last space, and then another padding is there
        const QByteArray end = "<?xpacket end='w'?>", source = "<?xpacket begin='' id=''?>" + described(kXmp) + " " + end + " " + end;
        const RewriteResult result = rewrite(source, stars(1));
        QCOMPARE(refusalName(result.refusal), "none");
        QVERIFY(result.bytes.endsWith("</rdf:RDF>" + end + " " + end));
        QCOMPARE(refusalName(rewrite(result.bytes, stars(2)).refusal), "none");
    }
    void aLimitIsNoDefect() { // results past a limit, of edits that are fine
        const QByteArray label_ = "<xmp:Label>Red</xmp:Label>", text(600 * 1024, ' ');
        QCOMPARE(refusalName(rewrite(described(kXmp, text + label_ + text), label({})).refusal), "value-too-long");
        QCOMPARE(refusalName(rewrite(described("xmlns:" + QByteArray(kMaxNameBytes - 6, 'p') + kXmp.sliced(9)), stars(1)).refusal), "name-too-long");
        // Padding as long as a text may be: the file gets shorter instead. A comment there doesn't start a new text.
        const QByteArray packet = "<?xpacket begin='' id=''?>" + described(kXmp, label_) + "\n<!-- c -->";
        const RewriteResult shorter = rewrite(packet + QByteArray(kMaxValueBytes - 1, ' ') + "<?xpacket end='w'?>", label({}));
        QCOMPARE(refusalName(shorter.refusal), "none");
        QCOMPARE(shorter.bytes.size(), packet.size() - label_.size() + kMaxValueBytes - 1 + 19);
        const qsizetype spaces = kMaxValueBytes - 11 - 19 - 5; // room for five more
        const RewriteResult some = rewrite(packet + QByteArray(spaces, ' ') + "<?xpacket end='w'?>", label({}));
        QCOMPARE(refusalName(some.refusal), "none");
        QCOMPARE(some.bytes.size(), packet.size() - label_.size() + spaces + 5 + 19);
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
        row("two resources in the older form", "<rdf:RDF " + kRdf + "><rdf:Description about=\"a\"/><rdf:Description about=\"b\"/></rdf:RDF>", stars(1), Refusal::SeveralSubjects);
        row("two rdf:RDF", "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF " + kRdf + "><rdf:Description/></rdf:RDF><rdf:RDF " + kRdf + "><rdf:Description/></rdf:RDF></x:xmpmeta>", stars(1));
        QByteArray full = kXmp;
        for (int i = 2; i < kMaxAttributes; ++i) full += " a" + QByteArray::number(i) + "=''";
        row("no room for another attribute", described(full), stars(1), Refusal::TooManyAttributes);
        row("no room for another element", "<rdf:RDF " + kRdf + ">" + QByteArray("<a/>").repeated(kMaxElements - 1) + "</rdf:RDF>", stars(1), Refusal::TooManyElements);
        const QByteArray base = described(kXmp);
        row("no room in the file", base + "<!--" + QByteArray(kMaxBytes - base.size() - 7, 'x') + "-->", stars(1), Refusal::TooLarge);
        row("six stars", described({}), stars(6), Refusal::InvalidEdit);
        row("minus one star", described({}), stars(-1), Refusal::InvalidEdit);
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
        row("a JPEG named after its RAW", {"IMG.CR2", "IMG.CR2.jpg"}, "IMG.CR2.jpg", Role::Rendered, {}, "IMG.CR2.jpg.xmp");
        row("and the RAW has a sidecar", {"IMG.CR2", "IMG.CR2.jpg", "IMG.CR2.xmp"}, "IMG.CR2.jpg", Role::Rendered, {}, "IMG.CR2.jpg.xmp");
        row("which the RAW reads", {"IMG.CR2", "IMG.CR2.jpg", "IMG.CR2.xmp", "IMG.CR2.jpg.xmp"}, "IMG.CR2", Role::Raw, {"IMG.CR2.xmp"}, "");
        row("each has its own", {"IMG.CR2", "IMG.CR2.jpg", "IMG.CR2.xmp", "IMG.CR2.jpg.xmp"}, "IMG.CR2.jpg", Role::Rendered, {"IMG.CR2.jpg.xmp"}, "");
        row("the RAW is gone, its sidecar isn't", {"IMG.CR2.jpg", "IMG.CR2.xmp"}, "IMG.CR2.jpg", Role::Rendered, {}, "IMG.CR2.jpg.xmp", true);
        row("another case of the RAW's extension", {"IMG.cr2.JPG", "IMG.CR2.xmp"}, "IMG.cr2.JPG", Role::Rendered, {}, "IMG.cr2.JPG.xmp", true);
        row("another photo's sidecar", {"IMG.CR2", "OTHER.xmp", "OTHER.CR2"}, "IMG.CR2", Role::Raw, {}, "IMG.xmp");
    }
    void choosesSidecars() {
        QFETCH(QStringList, listing);
        QFETCH(QByteArray, name);
        QFETCH(int, role);
        const SidecarChoice choice = sidecarsOf(photo(name.constData(), assets::Role(role)), folder(listing), false);
        QTEST(names(choice), "existing");
        QTEST(QByteArray::fromStdString(choice.create.filename().string()), "create");
        QTEST(choice.ambiguous, "ambiguous");
        QVERIFY(!choice.incomplete);
    }
    void sidecarNamesFollowTheVolume() {
        const auto raw = photo("IMG.CR2", assets::Role::Raw);
        QCOMPARE(names(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG", "img.xmp"}, true), false)), QStringList());
        QCOMPARE(names(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG", "img.xmp"}, false), false)), QStringList("img.xmp"));
    }
    void saysWhenAListingCantTell() {
        const auto raw = photo("IMG.CR2", assets::Role::Raw);
        QVERIFY(sidecarsOf(raw, folder({"IMG.CR2", "IMG.JPG"}, true, true), true).incomplete);
        QVERIFY(sidecarsOf(raw, folder({"IMG.CR2"}, true, true), true).incomplete); // alone, so it is in no group
        QVERIFY(!sidecarsOf(raw, folder({"IMG.CR2"}), false).incomplete);
        QStringList same{"IMG.CR2"};
        for (const char* e : {"CR3", "NEF", "NRW", "ARW", "SR2", "RAF", "ORF", "RW2", "PEF", "IIQ", "DNG", "JPG", "JPEG", "HEIC", "HEIF", "AVIF", "CR2.xmp"}) same << QString("IMG.") + e;
        QCOMPARE(folder(same.first(int(assets::kMaxMembers))).groups.front().members.size(), assets::kMaxMembers);
        QVERIFY(sidecarsOf(raw, folder(same), false).incomplete); // more than a group holds
        QVERIFY(sidecarsOf(raw, folder(same.first(int(assets::kMaxMembers))), false).incomplete);
        QVERIFY(!sidecarsOf(raw, folder(same.first(int(assets::kMaxMembers) - 1)), false).incomplete);
        // A TIFF beside a RAW is in no group, but its sidecar may be among those left out.
        QVERIFY(sidecarsOf(photo("IMG.tif", assets::Role::Derived), folder(same + QStringList{"IMG.tif"}), false).incomplete);
        QVERIFY(!sidecarsOf(photo("OTHER.CR2", assets::Role::Raw), folder(same + QStringList{"OTHER.CR2", "OTHER.xmp"}), false).incomplete);
        QVERIFY(sidecarsOf(photo("IMG.gif", assets::Role::Other), folder({"IMG.gif", "IMG.gif.xmp"}), false).incomplete); // never grouped
    }
    // The engine has its own list of photo formats. It must know every format that the grouping and the viewer know,
    // and the others named here.
    void everyPhotoFormatOwnsItsFullName() {
        QStringList extensions{"jpeg", "tiff", "webp", "apng", "heic", "heif", "avif"};
        const QString letters = QStringLiteral("abcdefghijklmnopqrstuvwxyz0123456789");
        for (const QChar a : letters) for (const QChar b : letters) for (const QChar c : letters) extensions << QString(a) + b + c;
        // Formats that neither opens, but other programs write sidecars for.
        const QSet<QString> others{"3fr", "ari", "arq", "bay", "cap", "crw", "dcr", "dcs", "drf", "eip", "erf", "fff", "gpr", "hif", "k25", "kdc", "mdc", "mef",
                                   "mos", "mrw", "psd", "ptx", "raw", "rwl", "rwz", "srf", "srw", "x3f"};
        int photos = 0, more = 0;
        const assets::GroupingSnapshot nothing = folder({});
        for (const QString& e : extensions) {
            const std::string name = "IMG." + e.toUpper().toStdString();
            // The grouping has a role for it if a file IMG.ext takes IMG.ext.xmp as its full-name sidecar.
            const auto grouped = folder({QString::fromStdString(name), QString::fromStdString(name) + ".xmp"}).groups;
            const bool known = e != "xmp" && (!grouped.empty() || isSupportedImage(fs::path(name)) || e == "mov" || e == "mp4");
            const bool other = others.contains(e);
            QVERIFY2(!known || !other, qPrintable(e + " is no longer one of the others"));
            more += other;
            const auto choice = sidecarsOf(photo((name + ".jpg").c_str(), assets::Role::Rendered), nothing, false);
            QCOMPARE(QByteArray::fromStdString(choice.create.filename().string()), QByteArray::fromStdString(name + (known || other ? ".jpg.xmp" : ".xmp")));
            photos += known;
        }
        QVERIFY2(photos >= 25, "the grouping or the viewer reported too little, so this compares nothing");
        QCOMPARE(more, int(others.size()));
    }
};
QTEST_GUILESS_MAIN(XmpEngineTests)
#include "xmp_engine_tests.moc"
