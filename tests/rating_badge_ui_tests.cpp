#include "main_thread_warnings.hpp"
#include "culling_controller.hpp"
#include "ui_test_support.hpp"
#include "meta_roles_test_support.hpp"
#include "directory_scan.hpp"
#include <QAccessible>
#include <QQmlProperty>
#include <QSGRendererInterface>
#include <array>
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
            if (rating(i)) keys.rating = keys.ownRating = std::int8_t(rating(i)); // inside the photos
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
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); glancelot::MetadataKeyCache::instance().clear(); failOnMainThreadWarning(QRegularExpression("RatingBadge.qml|PhotoGrid.qml")); }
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
        // The cross is cut out of the flag: C2's pick is the same flag without it. At 200 % text, where it is 4 px wide.
        h.viewer.setTextScale(2); QCoreApplication::processEvents(); h.window->grabWindow();
        const QImage all = h.window->grabWindow(); auto* mark = badge(tile(h, dir.filePath("rejected.jpg"))); QCOMPARE(shown(tile(h, dir.filePath("rejected.jpg"))), -1);
        const QRectF ink = place(within(mark, "gridRatingMark")); QVERIFY(ink.width() > 18);
        const auto dot = [&](qreal x, qreal y) { return qGray(all.pixel(int(ink.x() + x / 16 * ink.width()), int(ink.y() + y / 16 * ink.height()))); }; // on the mark's 16-unit grid
        const int paper = qGray(all.pixel(place(mark).topLeft().toPoint() + QPoint(3, 3)));
        QVERIFY2(std::abs(dot(9.3, 2.4) - paper) > 60, "the flag's cloth, above the cross"); QVERIFY2(std::abs(dot(13.5, 6) - paper) > 60, "the flag's cloth, beside the cross");
        QVERIFY2(std::abs(dot(9.3, 6) - paper) < 30, "the middle of the cross"); QVERIFY2(std::abs(dot(7.2, 3.9) - paper) < 30, "an arm of the cross");
    }
    void theBadgeFitsEveryTile() {
        QTemporaryDir dir; Shelf shelf; shelf.photos = 80;
        shelf.rating = [](int i) { return std::array{5, 4, -1, 2, 0, -1, 1, 0}[std::size_t(i % 8)]; }; shelf.link = [](int i) { return i % 2 == 1; };
        shelf.install(dir);
        Harness h; QVERIFY(showGrid(h, dir.path(), 80));
        // The photos exist only in the grid, so the viewer can't open one. The test says which is current, and the viewer, which has
        // none, must not take that back when it reports its state (it lists a new folder once more after a few seconds).
        QVERIFY(QObject::disconnect(&h.viewer, &ViewerController::stateChanged, &h.fileGrid, nullptr));
        auto* panel = h.object("photoGrid");
        int checked = 0, word = 0, eye = 0, none = 0, beside = 0, under = 0, underPlain = 0, alone = 0, nowhere = 0, noType = 0, shortened = 0, errorIcons = 0, linkWords = 0, linkIcons = 0; qreal narrowest = 1000, lowest = 1000;
        const auto restore = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        for (const bool mirrored : {false, true}) for (const bool contrast : {false, true}) for (const qreal scale : {1.0, 1.5, 1.75, 2.0}) for (const QSize size : {QSize(1200, 800), QSize(1200, 440), QSize(540, 440), QSize(540, 360)}) for (int bucket = 0; bucket < 5; ++bucket) {
            if (contrast && (bucket % 2 || scale == 1.5 || scale == 1.75 || size.height() == 440)) continue;
            if (mirrored && (contrast || bucket > 2 || size.width() > 540)) continue; // right to left: the narrow windows, where the marks are close
            QGuiApplication::setLayoutDirection(mirrored ? Qt::RightToLeft : Qt::LeftToRight); QTRY_COMPARE_WITH_TIMEOUT(flag(h, "rtl"), mirrored, kWait);
            h.viewer.setHighContrast(contrast); h.viewer.setTextScale(scale); h.window->resize(size); panel->setProperty("bucketIndex", bucket);
            QTRY_VERIFY_WITH_TIMEOUT(h.window->size() == size && qFuzzyCompare(h.viewer.textScale(), scale) && h.viewer.highContrast() == contrast, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(panel->property("compact").toBool(), size.height() < 800, kWait);
            QCoreApplication::processEvents(); h.window->grabWindow(); // the layout is done
            for (int current = 0; current < 8; ++current) { // each kind of tile is the photo being viewed once
                auto* grid = view(h); const int columns = panel->property("columns").toInt(); QVERIFY(columns > 0);
                h.fileGrid.setCurrentImage(dir.filePath(Shelf::name(current))); QCoreApplication::processEvents();
                grid->setProperty("contentY", grid->property("originY").toReal() + current / columns * grid->property("cellHeight").toReal());
                QCoreApplication::processEvents(); h.window->grabWindow();
                const auto ready = [&] { auto* own = tile(h, dir.filePath(Shelf::name(current))); auto* image = own ? within(own, "gridThumb" + QString::number(current)) : nullptr; return image && own->property("isCurrent").toBool() && image->property("status").toInt() == 1; };
                const auto waiting = [&] {
                    auto* own = tile(h, dir.filePath(Shelf::name(current))); auto* image = own ? within(own, "gridThumb" + QString::number(current)) : nullptr;
                    return QString("tile %1 of size %2, window %3 x %4, text %5 %%6%7: %8").arg(current).arg(bucket).arg(size.width()).arg(size.height()).arg(scale * 100).arg(contrast ? ", high contrast" : "", mirrored ? ", right to left" : "",
                        !own ? QString("no tile") : !image ? QString("no preview item") : QString("current %1, preview status %2, failed %3").arg(own->property("isCurrent").toBool()).arg(image->property("status").toInt()).arg(own->property("previewFailed").toBool()));
                };
                QTRY_VERIFY2_WITH_TIMEOUT(ready(), qPrintable(waiting()), kWait); // its preview has come, so none comes during the checks
                auto* cell = tile(h, dir.filePath(Shelf::name(current))); QVERIFY(cell);
                auto* thumb = within(cell, "gridThumb" + QString::number(current)); QVERIFY(thumb);
                const QRectF photo = place(thumb), frame = photo.adjusted(-0.01, -0.01, 0.01, 0.01); narrowest = std::min(narrowest, photo.width()); lowest = std::min(lowest, photo.height());
                const QString at = QString("tile %1 of size %2, window %3 x %4, text %5 %, high contrast %6%7: ").arg(current).arg(bucket).arg(size.width()).arg(size.height()).arg(scale * 100).arg(contrast).arg(mirrored ? ", right to left" : "");
                const auto text = [](const QRectF& r) { return QString("(%1, %2, %3 x %4) ").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
                const int own = shelf.rating(current); auto* mark = badge(cell); QCOMPARE(mark != nullptr, own != 0);
                const bool drawn = mark && mark->isVisible(); QRectF box;
                auto* type = within(cell, "gridTypeBadge"); auto* link = within(cell, "gridLinkBadge"); QVERIFY(type && link); QCOMPARE(link->isVisible(), shelf.link(current));
                const qreal gap = 4, row = panel->property("badgeHeight").toReal(); // the badges grow with their text
                const bool linked = link->isVisible(), low = gap + row + 2 > thumb->height() - gap - row; // low: a mark at the lower edge would touch the upper row
                const bool typed = thumb->width() >= 96 && !low && (!linked || type->width() + 20 + 3 * gap <= thumb->width()); // the photos all have a file type, and the name says it too
                QCOMPARE(type->height(), row); QCOMPARE(link->height(), row);
                noType += mark && low && thumb->width() >= 96;
                if (mark) {
                    // The rule, from the sizes alone: beside the other badges, else under them, else without the file type, else nowhere.
                    const qreal wide = mark->width(), room = thumb->width() - gap - (link->isVisible() ? link->width() + gap : 0);
                    const bool high = gap + mark->height() <= thumb->height();
                    const int spot = high && wide <= room - (typed ? type->width() + 2 * gap : 0) ? 1 : gap + row + 2 + mark->height() <= thumb->height() && wide + gap <= thumb->width() ? 2 : high && wide <= room ? 3 : 0;
                    ++(spot == 1 ? beside : spot == 2 ? under : spot == 3 ? alone : nowhere); underPlain += spot == 2 && !link->isVisible();
                    QVERIFY2(drawn == (spot != 0), qPrintable(at + "the badge is " + (drawn ? "shown" : "hidden"))); QVERIFY2(type->isVisible() == (typed && spot != 3), qPrintable(at + "the file type is " + (type->isVisible() ? "shown" : "hidden")));
                    QVERIFY2(spoken(cell).contains(own < 0 ? QString("Rejected") : QString("Rated %1 of 5").arg(own)), qPrintable(at + spoken(cell)));
                    if (drawn) {
                        box = place(mark); QCOMPARE(shown(cell), own);
                        QVERIFY2(qAbs(box.y() - photo.y() - (spot == 2 ? gap + row + 2 : gap)) < 0.01, qPrintable(at + "the badge " + text(box) + "is in the wrong row of " + text(photo)));
                        QVERIFY2(frame.contains(box), qPrintable(at + "the badge " + text(box) + "leaves the photo " + text(photo)));
                        for (auto* part : mark->childItems()) if (part->isVisible()) QVERIFY2(box.contains(place(part)), qPrintable(at + "the badge " + text(box) + "cuts " + text(place(part))));
                    }
                } else QVERIFY2(type->isVisible() == typed, qPrintable(at + "the file type of an unrated photo"));
                // Whether a mark of this size in the bottom left corner fits the photo and stays off the rating. Right to left it is the
                // bottom right corner, and the rating is at the left.
                const qreal free = mirrored ? photo.right() - box.right() : box.x() - photo.x(); // beside the rating
                const auto fits = [&](qreal width, qreal height) {
                    return width + 8 <= thumb->width() && height + 4 <= thumb->height()
                        && (!linked || 4 + row + 2 <= thumb->height() - 4 - height || 8 + width + 2 <= thumb->width() - link->width()) && (!drawn || 4 + width + 2 <= free + 0.001 || mark->y() + mark->height() + 2 <= thumb->height() - 4 - height);
                };
                const auto clear = [&](QQuickItem* other) {
                    if (!other->isVisible()) return QString();
                    ++checked;
                    if (drawn && place(other).intersects(box)) return at + "the badge " + text(box) + "covers " + other->objectName() + ' ' + text(place(other)) + "in " + text(photo);
                    return frame.contains(place(other)) || other == type || other == link ? QString() : at + other->objectName() + ' ' + text(place(other)) + "leaves the photo " + text(photo);
                };
                if (type->isVisible() && linked) QVERIFY2(!place(type).intersects(place(link)), qPrintable(at + "the file type " + text(place(type)) + "touches the link " + text(place(link))));
                for (auto* part : link->childItems()) if (linked) QVERIFY2(link->width() + 0.01 >= part->width() + 2 * gap, qPrintable(at + "the link's badge cuts its word"));
                linkWords += linked && link->width() > 21; linkIcons += linked && thumb->width() >= 96 && link->width() < 21;
                if (linked && own && !drawn) QVERIFY2(link->width() < 21, qPrintable(at + "the word \"Link\" keeps the rating away")); // R2B-2
                for (auto* other : {type, link}) { const QString wrong = clear(other); QVERIFY2(wrong.isEmpty(), qPrintable(wrong)); }
                auto* tag = within(cell, "gridViewingTag"); QVERIFY2(tag, qPrintable(at)); auto* said = within(tag, "gridViewingWord");
                { const QString wrong = clear(tag); QVERIFY2(wrong.isEmpty(), qPrintable(wrong)); }
                const qreal edge = mirrored ? photo.right() - place(tag).right() : place(tag).x() - photo.x(); // the corner it sits in
                if (tag->isVisible()) QVERIFY2(qAbs(edge - 4) < 0.01, qPrintable(at + "the tag " + text(place(tag)) + "is in the wrong corner of " + text(photo)));
                const bool whole = tag->isVisible() && said->isVisible(); ++(whole ? word : tag->isVisible() ? eye : none);
                QVERIFY2(whole == fits(said->implicitWidth(), said->implicitHeight()), qPrintable(at + "the word \"Viewing\" is " + (whole ? "shown" : "missing")));
                QVERIFY2(tag->isVisible() == (whole || fits(16, 16)), qPrintable(at + "the eye is " + (tag->isVisible() ? "shown" : "missing")));
                if (scale == 1 && size.width() == 1200) QVERIFY2(whole, qPrintable(at + "no word")); // at normal text size there is room for it
                if (tag->isVisible()) for (auto* other : {type, link}) QVERIFY2(!other->isVisible() || !place(tag).intersects(place(other)), qPrintable(at + "the tag " + text(place(tag)) + "covers " + other->objectName()));
                // The same tile with a failed preview: two marks in one corner, and then the sign alone.
                cell->setProperty("previewFailed", true); auto* error = within(cell, "gridErrorBadge"); auto* words = within(cell, "gridErrorWord"); QVERIFY(error && words);
                QCoreApplication::processEvents(); errorIcons += error->isVisible() && tag->isVisible();
                if (error->isVisible() && tag->isVisible()) QVERIFY2(!place(error).intersects(place(tag)) && frame.contains(place(tag)), qPrintable(at + "the tag " + text(place(tag)) + "covers the sign " + text(place(error))));
                cell->setProperty("isCurrent", false);
                const auto settled = [&] { words->parentItem()->ensurePolished(); return qAbs(error->width() - (words->isVisible() ? 12 + 2 + words->implicitWidth() + 8 : 20)) < 1.01; };
                if (error->isVisible()) QTRY_VERIFY2_WITH_TIMEOUT(settled(), qPrintable(at + "the error badge is " + QString::number(error->width()) + " px wide"), kWait);
                { const QString wrong = clear(error); QVERIFY2(wrong.isEmpty(), qPrintable(wrong)); }
                const bool full = thumb->width() >= 96 && fits(14 + words->implicitWidth() + 8, row);
                QVERIFY2((error->isVisible() && words->isVisible()) == full, qPrintable(at + "\"No preview\" is " + (words->isVisible() ? "shown" : "missing")));
                QVERIFY2(error->isVisible() == (full || fits(20, row)), qPrintable(at + "the error icon is " + (error->isVisible() ? "shown" : "missing")));
                shortened += thumb->width() >= 96 && !full;
                if (error->isVisible()) for (auto* other : {type, link}) QVERIFY2(!other->isVisible() || !place(error).intersects(place(other)), qPrintable(at + "the sign " + text(place(error)) + "covers " + other->objectName()));
                cell->setProperty("isCurrent", true); cell->setProperty("previewFailed", false);
            }
        }
        qInfo("Rating: %d times beside the other badges, %d under them (%d without a link), %d without the file type, %d nowhere", beside, under, underPlain, alone, nowhere);
        qInfo("Viewing: %d times the word, %d the eye, %d nothing; \"No preview\" shortened %d times", word, eye, none, shortened);
        qInfo("%d neighbours checked; the smallest photo area was %g x %g", checked, narrowest, lowest);
        QVERIFY(beside > 100); QVERIFY(under > 10); QVERIFY(underPlain > 0); QVERIFY(noType > 0);
        // Here `alone` and `nowhere` stay 0: on a low tile the type goes first and a link keeps only its icon, so every rating has room in the top row.
        QVERIFY(linkWords > 50); QVERIFY(linkIcons > 0); QVERIFY(errorIcons > 50); QVERIFY(word > 200); QVERIFY(eye > 0); QVERIFY(shortened > 0);
        QVERIFY(checked > 800); QVERIFY(narrowest < 96); // sizes without and with the file type
    }
    void noTileReadsAFile() {
        QTemporaryDir dir;
        // The photo that opens has no stars: a folder whose photos count as reviewed has all its headers read, for the progress.
        for (int i = 0; i < 400; ++i) QVERIFY(writeFile(dir.filePath(Shelf::name(i)), rated(i ? 1 + i % 5 : 0)));
        ReadGate gate;
        Harness h; QVERIFY(showGrid(h, dir.path(), 400));
        QTRY_COMPARE_WITH_TIMEOUT(shown(tile(h, dir.filePath(Shelf::name(2)))), 3, kWait);
        // The culling bar's own look at the folder and at the photo that is open, whose rating it then knows.
        const auto* culling = qobject_cast<glancelot::CullingController*>(h.viewer.culling()); QVERIFY(culling);
        QTRY_VERIFY_WITH_TIMEOUT(culling->total() == 400 && culling->marksOf(h.viewer.filePath()).contains("rating"), kWait);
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
        Harness h; glancelot::setRatingOverlay({}); // made-up photos have no sidecars to ask for
        QVERIFY(showGrid(h, dir.path(), shelf.photos));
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
                if (seen.intersected(place(ink)).height() > 2 && !drawn) return -2; // a mark that is partly in view
                outside += !seen.intersects(box); if (seen.contains(box) ? !drawn : !seen.intersects(box) && drawn) return -1; }
            return outside;
        };
        QVERIFY(stray() > 0);
        const qreal bottom = grid->property("contentHeight").toReal() - grid->height();
        for (const int step : {1, 2, 3, 10, 40, 39, 38, 20, 0}) {
            grid->setProperty("contentY", grid->property("originY").toReal() + bottom * step / 40); QCoreApplication::processEvents();
            QCOMPARE(wrong(), QString()); QVERIFY(stray() >= 0);
        }
        // Tiles that are cut by an edge of the view keep the part of their marks that is in view.
        for (int y = 0; y < 280; y += 7) { grid->setProperty("contentY", grid->property("originY").toReal() + 400 + y); QCoreApplication::processEvents(); QVERIFY2(stray() >= 0, qPrintable(QString::number(y))); }
        // Every other renderer clips by itself: there, nothing is hidden and nothing follows the scrolling.
        auto* panel = h.object("photoGrid"); const QVariant renderer = panel->property("renderer"); QCOMPARE(renderer.toInt(), int(QSGRendererInterface::Software)); QVERIFY(panel->setProperty("renderer", int(QSGRendererInterface::Direct3D11)));
        int beyond = 0;
        for (auto* cell : tiles(h)) if (auto* mark = badge(cell)) { beyond += !place(grid).intersects(place(mark)); QVERIFY(within(mark, "gridRatingMark")->isVisible()); }
        QVERIFY(beyond > 0); QVERIFY(panel->setProperty("renderer", renderer)); QVERIFY(stray() >= 0);
        grid->setProperty("contentY", grid->property("originY")); QCoreApplication::processEvents(); h.window->grabWindow();
        // The badge is part of its tile: it takes no mouse of its own, and clicks on it select the photo.
        QList<QQuickItem*> parts{badge(tile(h, dir.filePath(Shelf::name(4))))}; for (qsizetype i = 0; i < parts.size(); ++i) { QVERIFY(!parts[i]->inherits("QQuickMouseArea")); parts << parts[i]->childItems(); }
        QVERIFY(parts.size() >= 4); // the chip, the mark, its shape and the number
        QVERIFY(activate(h));
        QTest::mouseClick(h.window, Qt::LeftButton, {}, sceneCenter(badge(tile(h, dir.filePath(Shelf::name(4)))))); QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.cursorRow(), 4, kWait);
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::ControlModifier, sceneCenter(badge(tile(h, dir.filePath(Shelf::name(6)))))); QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.selectedCount(), 2, kWait);
        // One rating follows another without being unknown in between: the same badge shows the new one.
        const QPointer<QQuickItem> kept = badge(tile(h, dir.filePath(Shelf::name(2)))); QVERIFY(kept);
        for (const int value : {5, -1, 3, 2}) {
            glancelot::MetaKeys keys; keys.state = glancelot::MetaState::Ready; keys.rating = keys.ownRating = std::int8_t(value);
            glancelot::MetadataKeyCache::instance().store(directory_scan::keyFor(dir.filePath(Shelf::name(2))), 2, 2, keys);
            const auto row = h.fileGrid.index(h.fileGrid.rowOf(dir.filePath(Shelf::name(2)))); emit h.fileGrid.dataChanged(row, row, {DirectoryEntryModel::RatingRole, DirectoryEntryModel::OwnRatingRole});
            auto* cell = tile(h, dir.filePath(Shelf::name(2)));
            QCOMPARE(shown(cell), value); QCOMPARE(badge(cell), kept.data());
            QVERIFY2(spoken(cell).contains(value < 0 ? QString("Rejected") : QString("Rated %1 of 5").arg(value)), qPrintable(spoken(cell)));
        }
        // Another program's file can hold any number. One that isn't a rating shows and says nothing.
        for (const int value : {6, 7, -2, 100, 2}) {
            glancelot::MetaKeys keys; keys.state = glancelot::MetaState::Ready; keys.rating = keys.ownRating = std::int8_t(value);
            glancelot::MetadataKeyCache::instance().store(directory_scan::keyFor(dir.filePath(Shelf::name(2))), 2, 2, keys);
            const auto row = h.fileGrid.index(h.fileGrid.rowOf(dir.filePath(Shelf::name(2)))); emit h.fileGrid.dataChanged(row, row, {DirectoryEntryModel::RatingRole, DirectoryEntryModel::OwnRatingRole});
            QCOMPARE(row.data(DirectoryEntryModel::RatingRole).toInt(), value); // it does reach the tile
            auto* cell = tile(h, dir.filePath(Shelf::name(2))); QCOMPARE(shown(cell), value == 2 ? 2 : 0);
            QCOMPARE(spoken(cell).contains("Rated") || spoken(cell).contains("Rejected"), value == 2);
        }
        // The rows of the details list have the badge too (C2A: a key shows there what it did). Their names say the rating.
        panel->setProperty("details", true); QTRY_VERIFY_WITH_TIMEOUT(panel->property("detailsLayout").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!tiles(h).isEmpty() && !within(tiles(h).first(), "gridTypeBadge"), kWait);
        int rejected = 0, starred = 0;
        for (auto* cell : tiles(h)) {
            const int own = shelf.rating(Shelf::number(cell->property("path").toString())); rejected += own < 0; starred += own > 0; QCOMPARE(badge(cell) ? badge(cell)->property("rating").toInt() : 0, own);
            if (own) QVERIFY(QQmlProperty(badge(cell), "Accessible.ignored", qmlContext(badge(cell))).read().toBool()); // the row says it already
            QVERIFY2(spoken(cell).contains("Rejected") == (own < 0) && spoken(cell).contains(QString("Rated %1 of 5").arg(own)) == (own > 0), qPrintable(spoken(cell)));
        }
        QVERIFY(rejected > 0 && starred > 0);
        panel->setProperty("details", false); QTRY_VERIFY_WITH_TIMEOUT(!panel->property("detailsLayout").toBool() && !tiles(h).isEmpty() && within(tiles(h).first(), "gridTypeBadge"), kWait);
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
            // The photo has no real sidecar, and the tile knows that. So it shows what the photo says (C2B): culling_ui and mark_filter_ui have real ones.
            QTRY_COMPARE_WITH_TIMEOUT(shown(cell), other, kWait);
        }
        QCOMPARE(grid->property("contentY").toReal(), y);
    }
};

QTEST_MAIN(RatingBadgeUiTests)
#include "rating_badge_ui_tests.moc"
