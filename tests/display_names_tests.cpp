// CLEAN-TEXT: how a name is shown. Every name in the interface goes through this one function.
#include "display_names.hpp"
#include <QtTest>

using glancelot::detail::displayName;

class DisplayNamesTests final : public QObject {
    Q_OBJECT
private slots:
    void names_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("shown");
        const auto as = [](const char* row, const char32_t* name, const char32_t* shown) { QTest::newRow(row) << QString::fromUcs4(name) << QString::fromUcs4(shown); };
        const auto same = [](const char* row, const char32_t* name) { QTest::newRow(row) << QString::fromUcs4(name) << QString::fromUcs4(name); };
        same("empty", U""); same("plain", U"IMG_0001 (2).jpg"); same("markup stays as it is typed", U"<b>a</b> & %1.jpg");
        same("accents", U"Gr\u00FC\u00DFe aus K\u00F6ln.jpg"); same("accents of their own", U"Cafe\u0301.jpg"); same("Japanese", U"\u5199\u771F \u30AB\u30E1\u30E9.jpg");
        same("Hebrew", U"\u05EA\u05DE\u05D5\u05E0\u05D4 2026-05.jpg"); same("Arabic", U"\u0635\u0648\u0631\u0629 \u0661\u0662.jpg");
        same("Hebrew with its marks", U"\u05EA\u05DE\u200F (1)\u200E.jpg"); same("Arabic with its mark", U"\u0635\u0648\u0631\u0629\u061C 12.jpg");
        same("Persian", U"\u0645\u06CC\u200C\u062E\u0648\u0627\u0647\u0645.jpg"); same("Hindi", U"\u0915\u094D\u200D\u0937.jpg"); same("Adlam", U"\U0001E900\u200C\U0001E901.jpg");
        same("a family", U"\U0001F468\u200D\U0001F469\u200D\U0001F467.jpg"); same("a skin tone and a heart", U"\U0001F9D1\U0001F3FD\u200D\U0001F680 \u2764\uFE0F\u200D\U0001F525.jpg");
        same("flags", U"\U0001F1E9\U0001F1EA \U0001F3F4\U000E0067\U000E0062\U000E0073\U000E0063\U000E0074\U000E007F.jpg"); same("a key", U"1\uFE0F\u20E3.jpg");
        same("a form of a character", U"\u845B\U000E0100.jpg");
        as("lines and tabs", U"a\nb\r\tc.jpg", U"a\uFFFDb\uFFFD\uFFFDc.jpg");
        as("control characters", U"a\001b\033c\177d\205.jpg", U"a\uFFFDb\uFFFDc\uFFFDd\uFFFD.jpg");
        as("other line ends", U"a\u2028b\u2029.jpg", U"a\uFFFDb\uFFFD.jpg");
        as("marks for direction", U"a\u202Ab\u202Bc\u202Cd\u202De\u202E.jpg", U"a\uFFFDb\uFFFDc\uFFFDd\uFFFDe\uFFFD.jpg");
        as("newer marks for direction", U"a\u2066b\u2067c\u2068d\u2069.jpg", U"a\uFFFDb\uFFFDc\uFFFDd\uFFFD.jpg");
        as("also in Hebrew", U"\u05EA\u202E\u05DE.jpg", U"\u05EA\uFFFD\u05DE.jpg");
        as("marks in a Latin name", U"a\u200Eb\u200Fc\u061C.jpg", U"a\uFFFDb\uFFFDc\uFFFD.jpg");
        as("no width", U"a\u200Bb\u2060c\uFEFFd\u00ADe\u034F\u3164.jpg", U"a\uFFFDb\uFFFDc\uFFFDd\uFFFDe\uFFFD\uFFFD.jpg");
        as("joiners that join nothing", U"\u200Da\u200Cb\u200D\u0431\u200D.jpg", U"\uFFFDa\uFFFDb\uFFFD\u0431\uFFFD.jpg");
        as("two joiners", U"\u0645\u200C\u200C\u062E", U"\u0645\u200C\uFFFD\u062E");
        as("a form of nothing", U"a\uFE0F.jpg", U"a\uFFFD.jpg");
        as("letters of a flag alone", U"a\U000E0061b", U"a\uFFFDb");
        as("at both ends", U"\u200Ba\u200B", U"\uFFFDa\uFFFD");
        QTest::newRow("half of a pair") << QString("a") + QChar(0xD83D) + 'b' + QChar(0xDE00) << QString("a") + QChar(0xFFFD) + 'b' + QChar(0xFFFD);
        QTest::newRow("long") << QString(6000, 'x') + QChar(0x200B) << QString(6000, 'x') + QChar(0xFFFD); // never cut
        QTest::newRow("spaces stay") << QString("  a  b .jpg") << QString("  a  b .jpg");
    }
    void names() {
        QFETCH(QString, name); QFETCH(QString, shown);
        QCOMPARE(displayName(name), shown);
        QCOMPARE(displayName(shown), shown); // and a second time
        QObject owner;
        QCOMPARE(glancelot::DisplayNames(&owner).of(name), shown); // what QML gets
    }
    // Most names have nothing unusual: a list with many of them makes no copies.
    void aUsualNameIsNotCopied() {
        for (const QString& name : {QString("IMG_0001.jpg"), QString::fromUcs4(U"Gr\u00FC\u00DFe.jpg")}) QCOMPARE(displayName(name).constData(), name.constData());
    }
};

QTEST_GUILESS_MAIN(DisplayNamesTests)
#include "display_names_tests.moc"
