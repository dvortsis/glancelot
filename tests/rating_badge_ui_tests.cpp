#include "ui_test_support.hpp"
#include "meta_roles_test_support.hpp"
#include "directory_scan.hpp"
#include <QAccessible>
#include <QQmlProperty>
#include <map>

// RATING-BADGE: the stars on the grid's tiles, in the shipped window. The previews come from the harness.
namespace {
constexpr int kWait = 15000;
// A made-up folder, in the listing's own seam: rows of photos with known ratings, some of them links.
struct Shelf {
    int photos{};
    std::function<int(int)> rating = [](int) { return 0; }; // 0: none
    std::function<bool(int)> link = [](int) { return false; };
    static QString name(int i) { return QString("p%1.jpg").arg(i, 6, 10, QChar('0')); }
    static int number(const QString& path) { return path.section('/', -1).mid(1, 6).toInt(); }
    void install(const QTemporaryDir& dir) const {
        for (int i = 0; i < photos; ++i) {
            glancelot::MetaKeys keys; keys.state = glancelot::MetaState::Ready;
            if (rating(i)) keys.rating = std::int8_t(rating(i));
            glancelot::MetadataKeyCache::instance().store(directory_scan::keyFor(dir.filePath(name(i))), std::uintmax_t(i), i, keys);
        }
        directory_scan::testSeam = {};
        directory_scan::testSeam.enumerator = [self = *this](const std::filesystem::path& folder, bool, std::stop_token cancel, std::size_t, const directory_scan::Sink& sink) {
            directory_scan::Outcome outcome;
            for (int i = 0; i < self.photos && !cancel.stop_requested(); ++i) {
                glancelot::DirectoryEntry entry;
                entry.path = folder / directory_scan::nativePath(name(i));
                entry.kind = glancelot::EntryKind::Image; entry.link = self.link(i);
                entry.meta = {std::int64_t(i), std::uintmax_t(i), true};
                if (!sink(std::move(entry))) break;
            }
            outcome.cancelled = cancel.stop_requested();
            return outcome;
        };
    }
};
QQuickItem* view(Harness& h) { return named(h.window, "photoGridView"); }
bool showGrid(Harness& h, const QString& folder, int rows) {
    if (!h.window) return false;
    h.window->resize(1200, 800); h.window->show();
    h.viewer.navigateDirectory(folder); h.viewer.trigger("grid");
    return QTest::qWaitFor([&] { auto* grid = view(h); return grid && grid->property("count").toInt() == rows && !h.fileGrid.loading() && !h.viewer.navigating() && h.fileGrid.cursorRow() >= 0; }, kWait);
}
QRectF place(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QList<QQuickItem*> tiles(Harness& h) { QList<QQuickItem*> all; for (auto* cell : namedAll(h.window, "photoGridCell")) if (cell->isVisible()) all << cell; return all; }
QQuickItem* within(QQuickItem* parent, const QString& name) {
    for (auto* child : parent->childItems()) { if (child->objectName() == name) return child; if (auto* found = within(child, name)) return found; }
    return nullptr;
}
// Without the row that the view keeps ready outside the window, for which nothing is read yet.
QList<QQuickItem*> onScreen(Harness& h) { QList<QQuickItem*> all; auto* grid = view(h); for (auto* cell : tiles(h)) if (place(grid).intersects(place(cell))) all << cell; return all; }
QQuickItem* tile(Harness& h, const QString& path) { for (auto* cell : tiles(h)) if (cell->property("path").toString() == path) return cell; return nullptr; }
QQuickItem* badge(QQuickItem* cell) { return cell ? within(cell, "gridRatingBadge") : nullptr; }
// What a tile shows: 1 to 5 from the drawn number, -1 for the cross, 0 for no badge, and -99 where the parts disagree or the badge says nothing.
int shown(QQuickItem* cell) {
    auto* mark = badge(cell);
    if (!mark) return 0;
    auto* number = within(mark, "gridRatingNumber");
    if (!mark->isVisible() || !number) return -99;
    const int value = number->isVisible() ? number->property("text").toInt() : -1;
    return value && value == mark->property("rating").toInt() ? value : -99;
}
QString spoken(QObject* item) { auto* face = QAccessible::queryAccessibleInterface(item); return face ? face->text(QAccessible::Name) : QString(); }
QByteArray rated(int rating) { Exif exif; exif.rating = rating; return jpeg(QSize(40, 30), exifSegment(exif)); }
// The view's own timer for the photos on screen (PhotoGrid.qml).
QObject* requestTimer(Harness& h) {
    for (auto* child : h.object("photoGrid")->findChildren<QObject*>()) if (QByteArray(child->metaObject()->className()).startsWith("QQmlTimer") && child->property("interval").toInt() == 100) return child;
    return nullptr;
}
}
class RatingBadgeUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); glancelot::MetadataKeyCache::instance().clear(); QTest::failOnWarning(QRegularExpression("RatingBadge.qml|PhotoGrid.qml")); }
    void cleanup() { directory_scan::testSeam = {}; glancelot::setRatingOverlay({}); qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    void aRatedPhotoShowsItsStars() {
        QTemporaryDir dir;
        const std::map<QString, int> photos{{"r1.jpg", 1}, {"r2.jpg", 2}, {"r3.jpg", 3}, {"r4.jpg", 4}, {"r5.jpg", 5}, {"rejected.jpg", -1}, {"zero.jpg", 0}};
        for (const auto& [name, rating] : photos) QVERIFY(writeFile(dir.filePath(name), rated(rating)));
        QVERIFY(writeFile(dir.filePath("unrated.jpg"), jpeg(QSize(40, 30)))); QVERIFY(writeFile(dir.filePath("notes.txt"), "text")); QVERIFY(QDir(dir.path()).mkdir("folder"));
        Harness h; QVERIFY(showGrid(h, dir.path(), 10));
        for (const char* read : {"r3.jpg", "rejected.jpg", "zero.jpg", "unrated.jpg"})
            QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.data(h.fileGrid.index(h.fileGrid.rowOf(dir.filePath(read))), DirectoryEntryModel::MetaStateRole).toString(), QString("ready"), kWait);
        for (const auto& [name, rating] : photos) {
            auto* cell = tile(h, dir.filePath(name)); QVERIFY(cell);
            QTRY_VERIFY2_WITH_TIMEOUT(shown(cell) == rating, qPrintable(QString("%1 shows %2").arg(name).arg(shown(cell))), kWait);
            const QString words = rating > 0 ? QString("Rated %1 of 5").arg(rating) : rating < 0 ? QString("Rejected") : QString();
            QCOMPARE(spoken(cell).contains("Rated") || spoken(cell).contains("Rejected"), rating != 0);
            QVERIFY2(spoken(cell).startsWith(rating ? name + ", " + words : name), qPrintable(spoken(cell)));
            if (!rating) continue;
            QCOMPARE(badge(cell)->property("description").toString(), words); QCOMPARE(QQmlProperty(badge(cell), "Accessible.name", qmlContext(badge(cell))).read().toString(), words);
            // The tile says it, so a screen reader does not come across it a second time.
            auto* face = QAccessible::queryAccessibleInterface(cell);
            for (int i = 0; i < face->childCount(); ++i) { const auto name = face->child(i)->text(QAccessible::Name); QVERIFY2(name != words && name != QString::number(rating), qPrintable(name)); }
        }
        for (const char* name : {"unrated.jpg", "notes.txt", "folder"}) {
            auto* cell = tile(h, dir.filePath(name)); QVERIFY(cell); QCOMPARE(shown(cell), 0); QVERIFY(!spoken(cell).contains("Rated"));
        }
        // The flag and the star differ without their colours: what is drawn, as light against dark.
        const auto drawn = [&](const char* name) {
            const QImage all = h.window->grabWindow(); const QRect box = place(badge(tile(h, dir.filePath(name)))).toRect().adjusted(2, 2, -2, -2);
            QByteArray ink; const int paper = qGray(all.pixel(box.topLeft()));
            for (int y = 0; y < box.height(); ++y) for (int x = 0; x < 14; ++x) ink += std::abs(qGray(all.pixel(box.x() + x, box.y() + y)) - paper) > 60 ? '#' : '.';
            return ink;
        };
        const auto star = drawn("r3.jpg"), flag = drawn("rejected.jpg");
        QVERIFY2(star.count('#') > 30 && flag.count('#') > 30, qPrintable(QString("%1 and %2 dots").arg(star.count('#')).arg(flag.count('#'))));
        int different = 0; for (int i = 0; i < star.size(); ++i) different += star[i] != flag[i];
        QVERIFY2(different > 30, qPrintable(QString::number(different)));
    }
    void theBadgeFitsEveryTile() {
        QTemporaryDir dir; Shelf shelf; shelf.photos = 60;
        shelf.rating = [](int i) { return i % 3 == 2 ? -1 : i % 3 == 1 ? 4 : 5; }; shelf.link = [](int i) { return i % 2 == 1; };
        shelf.install(dir);
        Harness h; QVERIFY(showGrid(h, dir.path(), 60));
        auto* panel = h.object("photoGrid");
        int checked = 0, word = 0, eye = 0, none = 0; qreal narrowest = 1000, lowest = 1000;
        for (const bool contrast : {false, true}) for (const qreal scale : {1.0, 2.0}) for (const int height : {800, 440}) for (int bucket = 0; bucket < 5; ++bucket) {
            if (contrast && bucket % 2) continue;
            h.viewer.setHighContrast(contrast); h.viewer.setTextScale(scale); h.window->resize(1200, height); panel->setProperty("bucketIndex", bucket);
            QTRY_VERIFY_WITH_TIMEOUT(h.window->height() == height && qFuzzyCompare(h.viewer.textScale(), scale) && h.viewer.highContrast() == contrast, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(panel->property("compact").toBool(), height == 440, kWait);
            for (int current = 0; current < 6; ++current) { // each kind of tile is the photo being viewed once
                view(h)->setProperty("contentY", view(h)->property("originY")); h.fileGrid.setCurrentImage(dir.filePath(Shelf::name(current)));
                QCoreApplication::processEvents(); h.window->grabWindow(); // the layout is done
                auto* cell = tile(h, dir.filePath(Shelf::name(current))); QVERIFY(cell);
                const QString at = QString("tile %1 of size %2, window height %3, text %4 %, high contrast %5: ").arg(current).arg(bucket).arg(height).arg(scale * 100).arg(contrast);
                auto* mark = badge(cell); QVERIFY2(mark, qPrintable(at)); QCOMPARE(shown(cell), shelf.rating(current));
                auto* thumb = within(cell, "gridThumb" + QString::number(current)); QVERIFY(thumb);
                const QRectF photo = place(thumb), box = place(mark);
                narrowest = std::min(narrowest, photo.width()); lowest = std::min(lowest, photo.height());
                const auto text = [](const QRectF& r) { return QString("(%1, %2, %3 x %4) ").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
                QVERIFY2(photo.contains(box), qPrintable(at + "the badge " + text(box) + "leaves the photo " + text(photo)));
                for (auto* part : mark->childItems()) if (part->isVisible()) QVERIFY2(box.contains(place(part)), qPrintable(at + "the badge " + text(box) + "cuts " + text(place(part))));
                for (auto* other : thumb->parentItem()->childItems()) {
                    if (other->objectName().isEmpty() && other->childItems().size() == 1) other = other->childItems().first(); // a Loader's
                    const bool tag = other->objectName() == "gridViewingTag";
                    if (tag) { word += other->isVisible() && within(other, "gridViewingWord")->isVisible(); eye += other->isVisible() && !within(other, "gridViewingWord")->isVisible(); none += !other->isVisible(); }
                    if (!other->isVisible() || (!tag && !QStringList{"gridTypeBadge", "gridLinkBadge", "gridErrorBadge"}.contains(other->objectName()))) continue;
                    ++checked;
                    QVERIFY2(!place(other).intersects(box), qPrintable(at + "the badge " + text(box) + "covers " + other->objectName() + ' ' + text(place(other)) + "in " + text(photo)));
                    if (tag) QVERIFY2(photo.contains(place(other)), qPrintable(at + "the tag " + text(place(other)) + "leaves the photo " + text(photo)));
                    // At normal text size there is room for the word.
                    if (tag && scale == 1) QVERIFY2(within(other, "gridViewingWord")->isVisible(), qPrintable(at + "no word"));
                }
            }
        }
        qInfo("Viewing: %d times the word, %d the eye, %d nothing", word, eye, none);
        QVERIFY(word > 120); QVERIFY(eye > 0); QVERIFY(none < 12);
        qInfo("%d neighbours checked; the smallest photo area was %g x %g", checked, narrowest, lowest);
        QVERIFY(checked > 240); QVERIFY(narrowest < 96); // sizes without and with the file type
    }
    void noTileReadsAFile() {
        QTemporaryDir dir;
        for (int i = 0; i < 400; ++i) QVERIFY(writeFile(dir.filePath(Shelf::name(i)), rated(1 + i % 5)));
        ReadGate gate;
        Harness h; QVERIFY(showGrid(h, dir.path(), 400));
        QTRY_COMPARE_WITH_TIMEOUT(shown(tile(h, dir.filePath(Shelf::name(2)))), 3, kWait);
        // Hold back the view's own request, forget everything, and make every tile of the folder.
        auto* timer = requestTimer(h); QVERIFY(timer);
        QTRY_VERIFY_WITH_TIMEOUT(!timer->property("running").toBool(), kWait);
        timer->setProperty("interval", 3600000);
        const auto unread = [&](int row) { return h.fileGrid.data(h.fileGrid.index(row), DirectoryEntryModel::MetaStateRole) == "unrequested"; };
        QTRY_VERIFY_WITH_TIMEOUT(unread(399), kWait);
        glancelot::MetadataKeyCache::instance().clear(); gate.forget();
        auto* grid = view(h); const qreal bottom = grid->property("contentHeight").toReal() - grid->height();
        QSet<QString> seen;
        for (int step = 0; step <= 100; ++step) {
            grid->setProperty("contentY", grid->property("originY").toReal() + bottom * step / 100); QCoreApplication::processEvents(); h.window->grabWindow();
            for (auto* cell : tiles(h)) seen << cell->property("path").toString();
        }
        QCOMPARE(seen.size(), 400);
        QCOMPARE(gate.reads(), 0); QVERIFY(unread(399)); // nothing read, and nothing asked for
        // The same scrolled place gets its ratings as soon as the view asks.
        timer->setProperty("interval", 1);
        QTRY_COMPARE_WITH_TIMEOUT(shown(tile(h, dir.filePath(Shelf::name(399)))), 5, kWait);
        QVERIFY(gate.reads() > 0);
    }
    void aTileShowsOnlyItsOwnPhotosRating() {
        QTemporaryDir dir; Shelf shelf; shelf.photos = 2000;
        shelf.rating = [](int i) { return i % 7 == 6 ? -1 : i % 7; }; // also photos without one
        shelf.link = [](int i) { return i % 5 == 3; };
        shelf.install(dir);
        Harness h; QVERIFY(showGrid(h, dir.path(), shelf.photos));
        const auto wrong = [&] {
            for (auto* cell : tiles(h)) {
                const auto path = cell->property("path").toString(); const int own = shelf.rating(Shelf::number(path));
                if (path != h.fileGrid.pathAt(cell->property("index").toInt()) || shown(cell) != own) return QString("%1 shows %2, not %3").arg(path.section('/', -1)).arg(shown(cell)).arg(own);
                if (spoken(cell).contains("Rated") != (own > 0) || (own > 0 && !spoken(cell).contains(QString("Rated %1 of 5").arg(own)))) return spoken(cell);
            }
            return tiles(h).size() > 10 ? QString() : QString("no tiles");
        };
        auto* grid = view(h);
        QCOMPARE(wrong(), QString());
        // Qt's software renderer, which draws here, would paint the marks of the row below the view over the bar there.
        const auto stray = [&] {
            int outside = 0; const QRectF seen = place(grid);
            for (auto* cell : tiles(h)) for (auto* mark : {badge(cell), within(cell, "gridLinkBadge")}) if (mark && mark->isVisible()) {
                const auto box = place(mark); auto* ink = mark == badge(cell) ? within(mark, "gridRatingMark") : mark->childItems().first()->childItems().first(); const bool drawn = ink->isVisible();
                outside += !seen.intersects(box); if (seen.contains(box) ? !drawn : !seen.intersects(box) && drawn) return -1; }
            return outside;
        };
        QVERIFY(stray() > 0);
        const qreal bottom = grid->property("contentHeight").toReal() - grid->height();
        for (const int step : {1, 2, 3, 10, 40, 39, 38, 20, 0}) {
            grid->setProperty("contentY", grid->property("originY").toReal() + bottom * step / 40); QCoreApplication::processEvents();
            QCOMPARE(wrong(), QString()); QVERIFY(stray() >= 0);
        }
        // One rating follows another without being unknown in between: the same badge shows the new one.
        const QPointer<QQuickItem> kept = badge(tile(h, dir.filePath(Shelf::name(2)))); QVERIFY(kept);
        for (const int value : {5, -1, 3, 2}) {
            glancelot::MetaKeys keys; keys.state = glancelot::MetaState::Ready; keys.rating = std::int8_t(value);
            glancelot::MetadataKeyCache::instance().store(directory_scan::keyFor(dir.filePath(Shelf::name(2))), 2, 2, keys);
            const auto row = h.fileGrid.index(h.fileGrid.rowOf(dir.filePath(Shelf::name(2)))); emit h.fileGrid.dataChanged(row, row, {DirectoryEntryModel::RatingRole});
            auto* cell = tile(h, dir.filePath(Shelf::name(2)));
            QCOMPARE(shown(cell), value); QCOMPARE(badge(cell), kept.data());
            QVERIFY2(spoken(cell).contains(value < 0 ? QString("Rejected") : QString("Rated %1 of 5").arg(value)), qPrintable(spoken(cell)));
        }
        // A new order, and fewer photos.
        h.viewer.setSortKey("size"); h.viewer.setSortDescending(true);
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.pathAt(0), dir.filePath(Shelf::name(1999)), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(wrong(), QString(), kWait);
        h.fileGrid.setFilter("p0010", false);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 100, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(wrong(), QString(), kWait);
    }
    void aRatingComesAndChangesInPlace() {
        QTemporaryDir dir; constexpr int kPhotos = 200;
        for (int i = 0; i < kPhotos; ++i) QVERIFY(writeFile(dir.filePath(Shelf::name(i)), rated(1 + i % 5)));
        ReadGate gate(false);
        Harness h; QVERIFY(showGrid(h, dir.path(), kPhotos));
        auto* grid = view(h);
        grid->setProperty("contentY", grid->property("originY").toReal() + std::floor(2.5 * grid->property("cellHeight").toReal())); QCoreApplication::processEvents(); h.window->grabWindow();
        const auto places = [&] {
            std::map<QString, QList<QRectF>> all;
            for (auto* cell : onScreen(h)) { auto* thumb = within(cell, "gridThumb" + cell->property("index").toString()); all[cell->property("path").toString()] = {place(cell), place(thumb), place(thumb->parentItem()->parentItem()->childItems().last())}; }
            return all;
        };
        const auto before = places(); const qreal y = grid->property("contentY").toReal();
        const QString path = std::next(before.begin(), 12)->first; const QPointer<QQuickItem> cell = tile(h, path); const int own = 1 + Shelf::number(path) % 5;
        for (auto* any : tiles(h)) QCOMPARE(shown(any), 0); // nothing is known yet
        gate.open();
        for (const auto& [name, ignored] : before) QTRY_COMPARE_WITH_TIMEOUT(shown(tile(h, name)), 1 + Shelf::number(name) % 5, kWait);
        h.window->grabWindow();
        for (const auto& [name, was] : before) {
            const auto now = places().at(name);
            for (int i = 0; i < was.size(); ++i) QVERIFY2(now[i] == was[i], qPrintable(QString("part %1 of %2 went from %3, %4 to %5, %6").arg(i).arg(name.section('/', -1)).arg(was[i].x()).arg(was[i].y()).arg(now[i].x()).arg(now[i].y())));
        }
        QCOMPARE(places().size(), before.size()); QCOMPARE(grid->property("contentY").toReal(), y); QCOMPARE(tile(h, path), cell.data());
        // Another program rates the photo.
        const int other = own == 5 ? 1 : own + 1;
        QVERIFY(writeFile(path, rated(other) + QByteArray(16, '\0'))); h.fileGrid.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(shown(tile(h, path)), other, kWait);
        QCOMPARE(grid->property("contentY").toReal(), y); QCOMPARE(tile(h, path), cell.data());
        // As the rating keys will do it (C1): the sidecar decides, and its photo is asked for again.
        auto sidecar = std::make_shared<std::atomic_int>(-1);
        glancelot::setRatingOverlay([sidecar, name = path.section('/', -1)](const QString& file) { return file.endsWith(name) ? std::optional<std::int8_t>(std::int8_t(sidecar->load())) : std::nullopt; });
        const auto again = [&] { glancelot::MetadataKeyCache::instance().invalidate(directory_scan::keyFor(path)); const int row = h.fileGrid.rowOf(path); h.fileGrid.requestMetadata(row, row); };
        for (const int value : {-1, 2, 0, 4}) {
            sidecar->store(value); again();
            QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.data(h.fileGrid.index(h.fileGrid.rowOf(path)), DirectoryEntryModel::RatingRole).toInt(), value, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(shown(cell), value, kWait);
        }
        QCOMPARE(grid->property("contentY").toReal(), y);
    }
};

QTEST_MAIN(RatingBadgeUiTests)
#include "rating_badge_ui_tests.moc"
