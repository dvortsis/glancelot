// LOCALE: the same photo's date and size in the system's format, in the grid's details view and in the details of the photo, through the
// shipped Main.qml with the real decoder. One window for each system format, because a program reads it once, when it starts.
#include "ui_test_support.hpp"
#include "locale_format.hpp"
#include "metadata_inspector_test_support.hpp"
#include <memory>

namespace {
constexpr int kWait = 10000;
QString plain(QString text) { return text.replace(QChar(0x202f), u' ').replace(QChar(0xa0), u' '); } // narrow spaces, which differ between versions of Qt
QStringList textsIn(QQuickItem* root) { // what is drawn
    QStringList all; QList<QQuickItem*> pending{root};
    while (!pending.isEmpty()) {
        auto* item = pending.takeFirst(); if (!item || !item->isVisible()) continue;
        if (item->inherits("QQuickText")) all << plain(item->property("text").toString());
        pending << item->childItems();
    }
    return all;
}
} // namespace

class LocaleFormatTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void cleanup() { QLocale::setDefault(QLocale::c()); }

    void theSameFileInTwoFormats_data() {
        QTest::addColumn<QLocale>("locale"); QTest::addColumn<QString>("changed"); QTest::addColumn<QString>("size"); QTest::addColumn<QString>("taken"); QTest::addColumn<QString>("picture");
        QTest::newRow("Germany") << QLocale(QLocale::German, QLocale::Germany) << "30.12.2025 22:58" << "1,5 MB" << "01.05.2026 14:03:22" << QString::fromUtf8("320 × 200 (0,1 MP)");
        QTest::newRow("United States") << QLocale(QLocale::English, QLocale::UnitedStates) << "12/30/2025 10:58 PM" << "1.5 MB" << "5/1/2026 2:03:22 PM" << QString::fromUtf8("320 × 200 (0.1 MP)");
    }
    void theSameFileInTwoFormats() {
        QFETCH(QLocale, locale); QFETCH(QString, changed); QFETCH(QString, size); QFETCH(QString, taken); QFETCH(QString, picture);
        QLocale::setDefault(locale);
        QTemporaryDir config, files; QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        const QString path = files.filePath("photo.jpg");
        QByteArray bytes = metadata_files::fullPhoto(); QVERIFY(bytes.size() < 1536 * 1024); bytes.append(1536 * 1024 - bytes.size(), '\0'); // behind the picture's end
        QVERIFY(metadata_files::write(path, bytes));
        { QFile file(path); QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime(QDate(2025, 12, 30), QTime(22, 58, 7)), QFileDevice::FileModificationTime)); }
        Harness h; QVERIFY(h.window);
        h.window->show(); h.window->resize(1280, 800);
        h.viewer.setTreePinned(false); h.viewer.setTreeVisible(false); h.viewer.setFilmstripVisible(false);
        h.viewer.open(path);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.metadataModel()->hasMetadata(), 20000);
        h.viewer.setMetadataVisible(true);
        auto* details = named(h.window, "metadataHud"); QVERIFY(details);
        QStringList seen;
        const auto shows = [&](QQuickItem* root, const QStringList& wanted) { seen = textsIn(root); return std::all_of(wanted.begin(), wanted.end(), [&](const QString& one) { return seen.contains(one); }); };
        QTRY_VERIFY2_WITH_TIMEOUT(shows(details, {picture}), qPrintable(seen.join(" | ")), kWait);
        const auto valueOf = [&](const QString& key) {
            for (int i = 0; i < h.viewer.metadataModel()->count(); ++i) if (const auto one = h.viewer.metadataModel()->get(i); one["key"] == key) return plain(one["value"].toString());
            return QString("(not there)");
        };
        QCOMPARE(valueOf("File.Size"), size); QCOMPARE(valueOf("Image.Dimensions"), picture); QCOMPARE(valueOf("Exif.Photo.DateTimeOriginal"), taken);
        QMetaObject::invokeMethod(named(h.window, "metadataAll"), "clicked");
        QTRY_VERIFY2_WITH_TIMEOUT(shows(details, {picture, taken + " +02:00"}), qPrintable(seen.join(" | ")), kWait);
        h.viewer.setMetadataVisible(false);
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QStringLiteral("view-grid"))));
        auto* panel = named(h.window, "photoGrid"); QVERIFY(panel);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == 1, kWait);
        panel->setProperty("details", true);
        QTRY_VERIFY2_WITH_TIMEOUT(panel->property("detailsLayout").toBool() && shows(panel, {changed, size}), qPrintable(seen.join(" | ")), kWait);
        for (auto* cell : namedAll(h.window, "photoGridCell")) for (const QString& text : {changed, size}) { // and nothing is cut
            QList<QQuickItem*> pending{cell};
            while (!pending.isEmpty()) { auto* item = pending.takeFirst(); pending << item->childItems(); if (item->inherits("QQuickText") && plain(item->property("text").toString()) == text) QVERIFY2(item->property("contentWidth").toReal() <= item->width() + 0.5, qPrintable(text)); }
        }
    }

    void whatCamerasWrite_data() {
        QTest::addColumn<QString>("written"); QTest::addColumn<QString>("shown");
        QTest::newRow("as in EXIF") << "1998:02:03 04:05:06" << "03.02.1998 04:05:06";
        QTest::newRow("as in XMP") << "1998-02-03T04:05:06+01:00" << "03.02.1998 04:05:06+01:00";
        QTest::newRow("a day that doesn't exist") << "1998:02:31 04:05:06" << "1998:02:31 04:05:06";
        QTest::newRow("a day alone") << "1998:02:03" << "03.02.1998";
        QTest::newRow("a day with a blank time") << "1998:02:03   :  :  " << "03.02.1998";
        QTest::newRow("a day with half a time") << "1998:02:03 04:05" << "03.02.1998 04:05";
        QTest::newRow("words") << "last summer, I think" << "last summer, I think";
        QTest::newRow("nothing") << "" << "";
    }
    void whatCamerasWrite() {
        QFETCH(QString, written); QFETCH(QString, shown);
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        QCOMPARE(glancelot::cameraDateText(written), shown);
    }
};

QTEST_MAIN(LocaleFormatTests)
#include "locale_format_tests.moc"
