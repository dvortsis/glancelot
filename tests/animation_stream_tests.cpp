// ANIMATION-STREAM and D1B: every picture of a long animation is shown under its own number, forward, over the loop, in steps and
// after a jump, while only a few are kept in memory and none is read on the interface thread. In the pictures here, number
// n has its first n + 1 cells dark. Except in the pages, each picture only draws its own cell over the ones before.
#include <QtTest>
#include <QBuffer>
#include <QColorSpace>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "animation_stream.hpp"
#include "../src/worker/animation_reader.hpp"
#include "glancelot/animation_controller.hpp"

// Looks every 10 ms, where QTRY_VERIFY waits 50 ms each time.
#define UNTIL(...) QVERIFY2(QTest::qWaitFor([&] { return bool(__VA_ARGS__); }, kDeadline), #__VA_ARGS__)

using namespace glancelot;
using detail::AnimationTestHooks;

namespace {
constexpr int kDeadline = 20000, kSlowStep = 60, kPictures = 100, kColumns = 20, kRows = 5;
constexpr qint64 kKept = 40 * 10 * 4 + detail::kPictureCost; // what one of the small pictures takes
constexpr QSize kCell(2, 2), kLargeCell(96, 216); // the canvas has 40 x 10, or 1920 x 1080 pixels

int delayOf(int number) { return 20 + number % 3 * 10; }

QByteArray le(quint32 value, int bytes) {
    QByteArray out(4, '\0');
    qToLittleEndian(value, out.data());
    return out.left(bytes);
}

QPoint cellOf(int number, QSize cell) { return {number % kColumns * cell.width(), number / kColumns * cell.height()}; }

// The number that a picture shows, or -1 if it isn't one of these.
int numberIn(const QImage& image) {
    const QSize cell(image.width() / kColumns, image.height() / kRows);
    if (cell.isEmpty()) return -1;
    int dark = 0;
    for (int n = 0; n < kPictures; ++n) {
        if (qGray(image.pixel(cellOf(n, cell) + QPoint(cell.width() / 2, cell.height() / 2))) > 127) continue;
        if (n != dark) return -1;
        ++dark;
    }
    return dark - 1;
}

QByteArray lzw(const QByteArray& pixels) {
    QByteArray codes;
    quint32 pending = 0;
    int bits = 0, width = 9, next = 258;
    const auto put = [&](int code) {
        pending |= quint32(code) << bits;
        for (bits += width; bits >= 8; bits -= 8, pending >>= 8) codes += char(pending & 0xFF);
    };
    std::vector<quint16> known(4096 * 256);
    put(256);
    int prefix = uchar(pixels[0]);
    for (qsizetype at = 1; at < pixels.size(); ++at) {
        const int value = uchar(pixels[at]);
        quint16& longer = known[size_t(prefix) * 256 + size_t(value)];
        if (longer) {
            prefix = longer;
            continue;
        }
        put(prefix);
        prefix = value;
        if (next < 4096) {
            if (next == 1 << width) ++width;
            longer = quint16(next++);
        } else {
            put(256);
            std::fill(known.begin(), known.end(), quint16(0));
            width = 9;
            next = 258;
        }
    }
    put(prefix);
    if (next == 1 << width && width < 12) ++width;
    put(257);
    if (bits) codes += char(pending & 0xFF);
    QByteArray out = "\x08";
    for (qsizetype at = 0; at < codes.size(); at += 255) out += le(quint32(qMin<qsizetype>(255, codes.size() - at)), 1) + codes.mid(at, 255);
    return out + '\0';
}

// Where each picture's own bytes end is added to ends. Whole: every picture draws the whole canvas, with some texture.
QByteArray gif(int pictures, QSize cell = kCell, bool whole = false, QList<qsizetype>* ends = nullptr) {
    const QSize canvas(cell.width() * kColumns, cell.height() * kRows);
    QByteArray out = "GIF89a" + le(quint32(canvas.width()), 2) + le(quint32(canvas.height()), 2) + QByteArray("\xF7\0\0", 3);
    for (int i = 0; i < 256; ++i) out += QByteArray(3, char(i < 128 ? i / 4 : 180 + i / 4)); // half of them dark
    for (int n = 0; n < pictures; ++n) {
        const bool full = whole || n == 0;
        const QRect place = full ? QRect(QPoint(), canvas) : QRect(cellOf(n, cell), cell);
        QByteArray pixels(qsizetype(place.width()) * place.height(), '\0');
        for (int y = 0; full && y < canvas.height(); ++y)
            for (int x = 0; x < canvas.width(); ++x) {
                const bool dark = y / cell.height() * kColumns + x / cell.width() <= n;
                pixels[qsizetype(y) * canvas.width() + x] = char((dark ? 0 : 128) + (whole ? (x * 7 ^ y * 3) % 61 : 0));
            }
        out += QByteArray("\x21\xF9\x04\0", 4) + le(quint32(delayOf(n) / 10), 2) + QByteArray(2, '\0');
        out += "," + le(quint32(place.x()), 2) + le(quint32(place.y()), 2) + le(quint32(place.width()), 2) + le(quint32(place.height()), 2) + '\0' + lzw(pixels);
        if (ends) *ends << out.size();
    }
    return out + ';';
}

QByteArray chunk(const char* name, const QByteArray& data) { return name + le(quint32(data.size()), 4) + data + QByteArray(data.size() % 2, '\0'); }

QByteArray webp(int pictures, int damaged = -1, QColor light = Qt::white, const QByteArray& profile = {}) {
    const QSize canvas(kCell.width() * kColumns, kCell.height() * kRows);
    QByteArray chunks = chunk("VP8X", le(profile.isEmpty() ? 0x02 : 0x22, 4) + le(quint32(canvas.width() - 1), 3) + le(quint32(canvas.height() - 1), 3));
    if (!profile.isEmpty()) chunks += chunk("ICCP", profile);
    chunks += chunk("ANIM", QByteArray(6, '\0'));
    for (int n = 0; n < pictures; ++n) {
        QImage picture(n ? kCell : canvas, QImage::Format_RGB32);
        picture.fill(n ? QColor(Qt::black) : light);
        if (n == 0)
            for (int y = 0; y < kCell.height(); ++y)
                for (int x = 0; x < kCell.width(); ++x) picture.setPixel(x, y, 0xFF000000);
        QByteArray file;
        QBuffer buffer(&file);
        buffer.open(QIODevice::WriteOnly);
        if (!picture.save(&buffer, "webp", 100)) return {};
        QByteArray image = file.mid(file.indexOf("VP8L"));
        if (n == damaged) image.replace(13, image.size() - 13, QByteArray(image.size() - 13, '\xFF')); // after the size
        const QPoint at = n ? cellOf(n, kCell) : QPoint();
        chunks += chunk("ANMF", le(quint32(at.x() / 2), 3) + le(quint32(at.y() / 2), 3) + le(quint32(picture.width() - 1), 3) + le(quint32(picture.height() - 1), 3) + le(quint32(delayOf(n)), 3) + le(0, 1) + image);
    }
    return "RIFF" + le(quint32(chunks.size() + 4), 4) + "WEBP" + chunks;
}

// The first page can say that it has another size, of so many pixels each way. The large one has twice the width and height.
// The orientation is that of all pages.
QByteArray tiff(int pages, quint32 side = 0, int large = -1, quint32 orientation = 1) {
    constexpr quint32 directory = 2 + 10 * 12 + 4;
    QByteArray out("II*\0\x08\0\0\0", 8);
    for (int page = 0; page < pages; ++page) {
        const QSize cell = page == large ? 2 * kCell : kCell, canvas(cell.width() * kColumns, cell.height() * kRows);
        const quint32 pixels = quint32(canvas.width() * canvas.height());
        const quint32 at = quint32(out.size());
        const bool other = page == 0 && side > 0;
        const quint32 width = other ? side : quint32(canvas.width()), height = other ? side : quint32(canvas.height());
        const auto entry = [](quint16 tag, quint32 value) { return le(tag, 2) + le(4, 2) + le(1, 4) + le(value, 4); };
        out += le(10, 2) + entry(256, width) + entry(257, height) + entry(258, 8) + entry(259, 1) + entry(262, 1) + entry(273, at + directory)
             + entry(274, orientation) + entry(277, 1) + entry(278, height) + entry(279, pixels) + le(page + 1 < pages ? at + directory + pixels : 0, 4);
        for (int y = 0; y < canvas.height(); ++y)
            for (int x = 0; x < canvas.width(); ++x) out += char(y / cell.height() * kColumns + x / cell.width() <= page ? 0 : 255);
    }
    return out;
}

// Pages of 2 x 2 grey pixels, each a little lighter. The offsets of their directories are what each test needs: next() gives
// the one of the page after this one, from the places of all of them.
QByteArray smallPages(int pages, bool big, bool wide, const std::function<quint64(int page, const QList<quint64>& places)>& next) {
    const auto number = [big](quint64 value, int bytes) {
        QByteArray out;
        for (int i = 0; i < bytes; ++i) out += char(value >> 8 * (big ? bytes - 1 - i : i));
        return out;
    };
    const int offset = wide ? 8 : 4, start = wide ? 16 : 8, size = (wide ? 8 + 9 * 20 : 2 + 9 * 12) + offset + 4;
    QList<quint64> places;
    for (int page = 0; page < pages; ++page) places << quint64(start + page * size);
    QByteArray out = (big ? "MM" : "II") + number(wide ? 43 : 42, 2) + (wide ? number(8, 2) + number(0, 2) : QByteArray()) + number(quint64(start), offset);
    for (int page = 0; page < pages; ++page) {
        const quint64 pixels = places[page] + quint64(size) - 4;
        out += number(9, wide ? 8 : 2);
        for (const auto& [tag, value] : std::initializer_list<std::pair<int, quint64>>{{256, 2}, {257, 2}, {258, 8}, {259, 1}, {262, 1}, {273, pixels}, {277, 1}, {278, 2}, {279, 4}})
            out += number(quint64(tag), 2) + number(4, 2) + number(1, offset) + number(value, 4) + QByteArray(offset - 4, '\0');
        out += number(next(page, places), offset) + QByteArray(4, char(40 + 20 * page));
    }
    return out;
}

// Two pictures. Qt has no reader for the second.
QByteArray apng() {
    QImage picture(8, 8, QImage::Format_RGB32);
    picture.fill(Qt::red);
    QByteArray file;
    QBuffer buffer(&file);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "png");
    const auto be = [](quint32 value, int bytes) { QByteArray out(4, '\0'); qToBigEndian(value, out.data()); return out.right(bytes); };
    const auto crc = [](const QByteArray& bytes) {
        quint32 sum = 0xFFFFFFFF;
        for (const char byte : bytes) {
            sum ^= uchar(byte);
            for (int bit = 0; bit < 8; ++bit) sum = sum & 1 ? sum >> 1 ^ 0xEDB88320 : sum >> 1;
        }
        return ~sum;
    };
    const auto part = [&](const QByteArray& name, const QByteArray& data) { return be(quint32(data.size()), 4) + name + data + be(crc(name + data), 4); };
    const auto control = [&](quint32 number) { return part("fcTL", be(number, 4) + be(8, 4) + be(8, 4) + be(0, 4) + be(0, 4) + be(1, 2) + be(10, 2) + be(0, 2)); };
    const qsizetype data = file.indexOf("IDAT") - 4, size = qFromBigEndian<quint32>(file.constData() + data);
    const QByteArray pixels = file.mid(data + 8, size);
    return file.first(33) + part("acTL", be(2, 4) + be(0, 4)) + control(0) + file.mid(33, data + 12 + size - 33) + control(1) + part("fdAT", be(2, 4) + pixels) + part("IEND", {});
}

// The read of this picture doesn't return until it gets back.
struct Stall {
    static inline std::atomic<int> at{-1}, stuck{0};
    static inline QSemaphore back{0};
    explicit Stall(int number) { at = number; }
    static bool before(int number) {
        int expected = number;
        if (number < 0 || !at.compare_exchange_strong(expected, -1)) return false;
        ++stuck;
        back.acquire();
        --stuck;
        return true;
    }
};

// What the worker does. While it is held, each picture needs a permit, and so does counting them if that is held too. A
// read that was stuck needs none.
struct Reads {
    static inline std::atomic<bool> held{false}, countHeld{false};
    static inline QSemaphore permits{0};
    static inline std::atomic<int> all{0}, now{0}, together{0}, onInterface{0}, last{-1};
    static void before(int number) {
        if (number < -1) return;
        if (++now > 1) ++together;
        if (QThread::currentThread() == QCoreApplication::instance()->thread()) ++onInterface;
        const bool wasStuck = Stall::before(number);
        while (!wasStuck && (number < 0 ? countHeld : held) && !permits.tryAcquire(1, 20)) {}
        if (number >= 0) ++all;
        if (number >= 0) last = number;
        --now;
    }
    static void hold() {
        permits.tryAcquire(permits.available());
        held = true;
    }
};
// The controller's end waits for the reader, so declare this after it.
struct Held {
    Held() { Reads::hold(); }
    ~Held() { Reads::held = Reads::countHeld = false; }
};

// In place of the decoder process: an animation of 100 pictures as large as the small ones here. The scenario says what goes
// wrong at the fourth.
int fakeDecoder(const QByteArray& scenario) {
    constexpr int wrongAt = 3;
    const QSize canvas(kCell.width() * kColumns, kCell.height() * kRows);
    constexpr int tooWide = detail::kMaxPictureSide + 1;
    const qint64 bytes = scenario == "too wide" ? qint64(tooWide) * 4 : qint64(canvas.width()) * canvas.height() * 4; // there is room for that one
    std::unique_ptr<detail::TransferSegment> segment;
    int waiting = -1; // the picture that waits for a segment
    char line[4096]{};
    const auto endless = [&line] { while (std::fgets(line, sizeof(line), stdin)) {} return 0; };
    while (std::fgets(line, sizeof(line), stdin)) {
        const QJsonObject request = QJsonDocument::fromJson(QByteArray(line)).object();
        const QString what = request.value("do").toString();
        const bool room = what == "room", read = what == "read", keep = room || request.value("keep").toBool();
        const int number = room ? waiting : request.value("number").toInt();
        const bool wrong = (room || (read && (segment || !keep))) && number == wrongAt;
        if ((what == "open" && scenario == "stops when it is opened") || (wrong && scenario == "stops")) std::_Exit(9);
        if (wrong && scenario == "says nothing") return endless();
        if (what == "release" && scenario == "ends when nothing is read") return 0;
        const bool writesOn = what == "release" && scenario == "writes when nothing is read";
        const bool saysMore = what == "release" && scenario == "says one thing more";
        QJsonObject answer{{"phase", "failed"}};
        if (what == "open" && scenario != "can't read the file") {
            answer = {{"phase", "opened"}, {"kind", "animation"}, {"count", kPictures}, {"size", 1}, {"changed", 1}};
        } else if (what == "release") {
            answer = {{"phase", "released"}};
        } else if (read && keep && !segment) {
            waiting = number;
            answer = {{"phase", "room"}, {"bytes", scenario == "wants too much memory" ? 2 * detail::kMaxPictureBytes : bytes}};
        } else if (read || room) {
            if (room) {
                segment = std::make_unique<detail::TransferSegment>(request.value("key").toString());
                if (!segment->attach()) return 3;
            }
            if (keep) {
                QImage picture(static_cast<uchar*>(segment->data()), canvas.width(), canvas.height(), canvas.width() * 4, QImage::Format_RGBA8888);
                for (int y = 0; y < canvas.height(); ++y)
                    for (int x = 0; x < canvas.width(); ++x) picture.setPixel(x, y, y / kCell.height() * kColumns + x / kCell.width() <= number ? 0xFF000000 : 0xFFFFFFFF);
            }
            answer = {{"phase", "picture"}, {"number", number}, {"delay", delayOf(number)}, {"width", canvas.width()}, {"height", canvas.height()}};
        }
        answer["protocol"] = detail::kDecodeProtocolVersion;
        answer["id"] = request.value("id");
        QByteArray out;
        if (wrong) {
            if (scenario == "another version") answer["protocol"] = detail::kDecodeProtocolVersion - 1;
            if (scenario == "answers something else") answer["id"] = 1;
            if (scenario == "another picture") answer["number"] = number + 1;
            if (scenario == "looks for a page and finds no more") answer = {{"phase", "wait"}, {"count", 1}, {"protocol", detail::kDecodeProtocolVersion}, {"id", request.value("id")}};
            if (scenario == "ends behind the picture") answer = {{"phase", "end"}, {"count", number + 1}, {"protocol", detail::kDecodeProtocolVersion}, {"id", request.value("id")}};
            if (scenario == "more pixels than there is room") answer["height"] = 4000; // more than whole pages of memory give, too
            if (scenario == "too wide") {
                answer["width"] = tooWide;
                answer["height"] = 1;
            }
            if (scenario == "no size") answer["width"] = 0;
            if (scenario == "no JSON") out = "pictures\n";
            if (scenario == "a line without end") out = QByteArray(detail::kMaxControlBytes + 1, ' ');
        }
        if (out.isEmpty()) out = QJsonDocument(answer).toJson(QJsonDocument::Compact) + '\n';
        if (saysMore) out += out;
        std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
        std::fflush(stdout);
        while (writesOn && std::fwrite(out.constData(), 1, size_t(out.size()), stdout) > 0) {}
    }
    return 0;
}

// The real reader, on a drive that takes a while for each page.
int slowDecoder(const QString& path) {
    detail::AnimationReader::countAtOnce = 0;
    detail::AnimationReader::beforeStep = [](int) { QThread::msleep(kSlowStep); }; // sleep-ok: this process is the slow one
    detail::AnimationReader reader(path);
    char line[4096]{};
    while (std::fgets(line, sizeof(line), stdin)) {
        const QJsonObject request = QJsonDocument::fromJson(QByteArray(line)).object();
        QJsonObject answer = reader.answer(request);
        answer["id"] = request.value("id");
        answer["protocol"] = detail::kDecodeProtocolVersion;
        const QByteArray out = QJsonDocument(answer).toJson(QJsonDocument::Compact) + '\n';
        std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
        std::fflush(stdout);
    }
    return 0;
}

// Each picture as the viewer gets it.
struct Shown {
    struct Entry { int counter, number, delay; qint64 time; };
    QList<Entry> entries;
    QElapsedTimer clock;
    QMetaObject::Connection connection;
    ~Shown() { QObject::disconnect(connection); }
    explicit Shown(AnimationController& controller) {
        clock.start();
        connection = QObject::connect(&controller, &AnimationController::frameImageChanged, &controller, [this, &controller] {
            if (controller.isActive()) entries << Entry{controller.currentFrame(), numberIn(controller.frameImage()), controller.currentDelayMs(), clock.elapsed()};
        });
    }
    // Empty if each picture is the one that the counter names, with its delay, and follows on the one before.
    QString problem(int count) const {
        for (qsizetype i = 0; i < entries.size(); ++i) {
            const Entry& entry = entries[i];
            if (entry.number != entry.counter) return QStringLiteral("counter %1 shows picture %2").arg(entry.counter).arg(entry.number);
            if (entry.delay != delayOf(entry.number)) return QStringLiteral("picture %1 has a delay of %2").arg(entry.number).arg(entry.delay);
            if (i && entry.number != (entries[i - 1].number + 1) % count) return QStringLiteral("picture %1 follows on %2").arg(entry.number).arg(entries[i - 1].number);
        }
        return {};
    }
};
} // namespace

class AnimationStreamTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void cleanup();
    void playsEveryPicture_data();
    void playsEveryPicture();
    void stepsAndJumps_data();
    void stepsAndJumps();
    void readsAgainOnlyWhatDoesNotFit_data();
    void readsAgainOnlyWhatDoesNotFit();
    void neverTwoAtOnce();
    void readsAheadAfterEachMove_data();
    void readsAheadAfterEachMove();
    void readsAheadAfterStepsBack();
    void largePageAmongSmallOnes();
    void largePictures_data();
    void largePictures();
    void manyTinyPictures();
    void longestDelays();
    void standsStillUnseen();
    void keepsTheRestOfTheTime();
    void opensUnseen();
    void hiddenDuringTheLastPicture();
    void countsWhatAReaderHolds_data();
    void countsWhatAReaderHolds();
    void stalledReadIsLeftBehind();
    void stalledReadWhileStepping();
    void secondStalledRead();
    void movedFileIsReadOnce();
    void closedPicturesAreFreed_data();
    void closedPicturesAreFreed();
    void stalledReadsHaveALimit_data();
    void stalledReadsHaveALimit();
    void endsDuringAStalledRead();
    void heldByAReader_data();
    void heldByAReader();
    void heldByAPage_data();
    void heldByAPage();
    void memoryByPc_data();
    void memoryByPc();
    void memoryOfAContainer();
    void quickStepsAreNotLost();
    void firstPictureComesFirst();
    void slowReaderIsWaitedFor();
    void otherPhotoInTheMiddle();
    void closedWithAMessageUnderWay();
    void closedWebpIsReadNoFurther();
    void endsWhileReading();
    void endWaitsForARead();
    void stopsAtTheEndWithoutLoop();
    void cutOff();
    void cutOffAfterTheFirst();
    void damagedPictureIsPassedOver();
    void stills_data();
    void stills();
    void fileCanBeReplaced_data();
    void fileCanBeReplaced();
    void errorInTheMiddle();
    void shorterWhileOpen();
    void errorWhileCounting();
    void errorWhileCountingPages();
    void findsPages_data();
    void findsPages();
    void looksForPagesInSteps();
    void longDocumentOnASlowDrive();
    void pagesFollowTheirOrientation_data();
    void pagesFollowTheirOrientation();
    void unreadablePlaceIsTriedOnce();
    void playsOnAfterAnError();
    void closingEndsTheProcess();
    void closingDuringAHang();
    void decoderFails_data();
    void decoderFails();
    void processThatEndsWhileIdle();
    void processThatWritesWhileIdle_data();
    void processThatWritesWhileIdle();
    void waitingProcessIsLookedAt();
    void noMemoryForAPicture_data();
    void noMemoryForAPicture();
    void noDecoder();
    void ownProfile_data();
    void ownProfile();
    void countsLikeTheReader();
    void largeAnimation();
    void largestPictures();

private:
    QString write(const QString& name, const QByteArray& bytes);
    static bool writeAgain(const QString& path, const QByteArray& bytes, const QDateTime& time);
    static void formats(const QList<int>& rooms);
    static bool shows(const AnimationController& controller, int number) { return controller.currentFrame() == number && numberIn(controller.frameImage()) == number; }

    QTemporaryDir m_folder;
    QHash<QString, QString> m_files;
};

void AnimationStreamTests::initTestCase() {
    QVERIFY(m_folder.isValid());
    m_files = {{"gif", write("long.gif", gif(kPictures))}, {"webp", write("long.webp", webp(kPictures))}, {"tiff", write("long.tif", tiff(kPictures))},
               {"wrong size", write("size.tif", tiff(2, 0x7FFFFFFF))}};
    AnimationTestHooks::beforeRead = &Reads::before;
}

void AnimationStreamTests::init() {
    AnimationTestHooks::mostBytes = 0;
    AnimationTestHooks::patience = kDeadline; // no read is taken for a stuck one just because the PC is busy
    AnimationTestHooks::mostHeld = 0;
    AnimationTestHooks::memoryLimit = AnimationTestHooks::wholeLimit = 0;
    AnimationTestHooks::program.clear();
    AnimationTestHooks::arguments.clear();
    AnimationTestHooks::deadline = 15000;
    AnimationTestHooks::started = 0;
    AnimationTestHooks::noRoom = AnimationTestHooks::noCopy = false;
    AnimationTestHooks::checks = 0;
    Reads::last = -1;
    Reads::all = Reads::together = Reads::onInterface = 0;
}

void AnimationStreamTests::cleanup() {
    // First what a failed test has left behind, so that the next ones don't fail as well.
    Stall::at = -1;
    Stall::back.release(Stall::stuck);
    UNTIL(detail::AnimationThread::left() == 0 && int(Reads::now) == 0);
    Stall::back.tryAcquire(Stall::back.available());
    QCOMPARE(int(Reads::onInterface), 0);
    QCOMPARE(int(Reads::together), 0);
    UNTIL(int(AnimationTestHooks::processes) == 0); // each ends with its animation
}

QString AnimationStreamTests::write(const QString& name, const QByteArray& bytes) {
    QFile out(m_folder.filePath(name));
    return !bytes.isEmpty() && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? out.fileName() : QString();
}

// The same file as before, for all that its size and time say.
bool AnimationStreamTests::writeAgain(const QString& path, const QByteArray& bytes, const QDateTime& time) {
    {
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size()) return false;
    }
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime);
}

void AnimationStreamTests::formats(const QList<int>& rooms) {
    QTest::addColumn<QString>("format");
    QTest::addColumn<int>("room"); // how many pictures may be kept; 0: as in the viewer, all of these
    for (const char* format : {"gif", "webp", "tiff"})
        for (const int room : rooms) QTest::addRow("%s, room for %d", format, room) << format << room;
}

void AnimationStreamTests::playsEveryPicture_data() { formats({0, 10, 1}); }

// Over the loop, or every page.
void AnimationStreamTests::playsEveryPicture() {
    QFETCH(QString, format);
    QFETCH(int, room);
    const qint64 limit = room * kKept;
    AnimationTestHooks::memoryLimit = limit;
    AnimationController controller;
    Shown shown(controller);
    controller.setSpeed(4);
    controller.load(m_files[format], 1);
    if (format == "tiff") {
        UNTIL(controller.frameCount() == kPictures);
        QVERIFY(!controller.isAnimated() && !controller.isPlaying());
        for (int n = 1; n <= kPictures; ++n) {
            controller.nextFrame();
            UNTIL(shows(controller, n % kPictures));
            QCOMPARE(controller.frameImage().colorSpace(), QColorSpace(QColorSpace::SRgb));
        }
    } else {
        UNTIL(shown.entries.size() > (format == "webp" && room == 10 ? 2 : 1) * kPictures + 5); // the second loop of a GIF: readsAgainOnlyWhatDoesNotFit
        QVERIFY(controller.isPlaying());
        QCOMPARE(controller.frameCount(), kPictures);
        QCOMPARE(controller.frameImage().colorSpace(), QColorSpace(QColorSpace::SRgb));
        QCOMPARE(shown.problem(kPictures), QString());
    }
    const qint64 most = AnimationTestHooks::mostBytes;
    if (room) QVERIFY2(most > 0 && most <= qMax(limit, 2 * kKept), qPrintable(QStringLiteral("%1 pictures kept").arg(double(most) / kKept)));
    else QCOMPARE(int(Reads::all), kPictures); // once each
}

void AnimationStreamTests::stepsAndJumps_data() { formats({0, 40, 10, 1}); }

void AnimationStreamTests::stepsAndJumps() {
    QFETCH(QString, format);
    QFETCH(int, room);
    AnimationTestHooks::memoryLimit = room * kKept;
    AnimationController controller;
    controller.load(m_files[format], 1);
    UNTIL(controller.frameCount() == kPictures);
    controller.pause();
    QSignalSpy counter(&controller, &AnimationController::currentFrameChanged);
    const auto check = [&](int number) { // the counter never runs ahead of the picture
        const bool arrived = QTest::qWaitFor([&] { return controller.currentFrame() == number || numberIn(controller.frameImage()) != controller.currentFrame(); }, kDeadline);
        return arrived && shows(controller, number) && (format == "tiff" ? controller.currentDelayMs() == 100 : controller.currentDelayMs() == delayOf(number));
    };
    controller.jumpToFrame(0);
    QVERIFY(check(0));
    for (int n = kPictures - 1; n >= 0; --n) {
        counter.clear();
        controller.previousFrame();
        QVERIFY2(check(n), qPrintable(QStringLiteral("back to %1: counter %2, picture %3").arg(n).arg(controller.currentFrame()).arg(numberIn(controller.frameImage()))));
        QCOMPARE(counter.count(), 1);
    }
    for (const int n : {70, 3, 99, 50, 51, 49, 98, 0, 65}) {
        controller.jumpToFrame(n);
        QVERIFY2(check(n), qPrintable(QStringLiteral("jump to %1: counter %2, picture %3").arg(n).arg(controller.currentFrame()).arg(numberIn(controller.frameImage()))));
    }
    for (int n = 66; n < 72; ++n) {
        controller.nextFrame();
        QVERIFY(check(n));
    }
    controller.jumpToFrame(1000);
    QVERIFY(check(kPictures - 1));
    // Steps back after a jump have what they need: at most one more start from the beginning.
    if (room == 40) {
        controller.jumpToFrame(80);
        QVERIFY(check(80));
        const int before = Reads::all;
        for (int n = 79; n > 65; --n) {
            controller.previousFrame();
            QVERIFY(check(n));
        }
        QVERIFY(Reads::all - before <= 2 * kPictures);
    }
}

void AnimationStreamTests::readsAgainOnlyWhatDoesNotFit_data() {
    QTest::addColumn<int>("whole"); // how many pictures an animation may have that is kept as a whole
    QTest::newRow("fits exactly") << kPictures;
    QTest::newRow("one too many") << kPictures - 1;
}

// The window has room for 10. An animation that fits as a whole grows in memory as it plays and is read once.
void AnimationStreamTests::readsAgainOnlyWhatDoesNotFit() {
    QFETCH(int, whole);
    AnimationTestHooks::memoryLimit = 10 * kKept;
    AnimationTestHooks::wholeLimit = whole * kKept;
    AnimationController controller;
    Shown shown(controller);
    controller.setSpeed(4);
    controller.load(m_files["gif"], 1);
    UNTIL(shown.entries.size() >= 20);
    QVERIFY(Reads::all <= shown.entries.size() + 11); // no more ahead than otherwise
    UNTIL(shown.entries.size() > (whole < kPictures ? 2 * kPictures : kPictures + 15));
    QCOMPARE(shown.problem(kPictures), QString());
    if (whole < kPictures) {
        QVERIFY(Reads::all > 2 * kPictures);
        QCOMPARE(qint64(AnimationTestHooks::mostBytes), 10 * kKept);
        return;
    }
    QCOMPARE(int(Reads::all), kPictures);
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), kPictures * kKept);
    for (const int n : {70, 3, 99, 50, 0}) { // each is there at once
        controller.jumpToFrame(n);
        QVERIFY(shows(controller, n));
    }
    QCOMPARE(int(Reads::all), kPictures);
}

// The old pictures are freed before the first new one is read, also if the new file was opened while the old one was read.
void AnimationStreamTests::neverTwoAtOnce() {
    AnimationTestHooks::memoryLimit = kPictures * kKept;
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    for (int round = 0; round < 13; ++round) {
        loaded.clear();
        const int reads = Reads::all;
        controller.load(m_files[round % 2 ? "gif" : "webp"], 1);
        if (round % 3) UNTIL(loaded.count() == 1);
        else UNTIL(Reads::all >= reads + 60);
    }
    UNTIL(loaded.count() == 1);
    QCOMPARE(qint64(AnimationTestHooks::keptBytes), kPictures * kKept);
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), kPictures * kKept);
    controller.clear();
    UNTIL(AnimationTestHooks::keptBytes == 0);
}

void AnimationStreamTests::readsAheadAfterEachMove_data() {
    QTest::addColumn<QString>("format");
    QTest::addColumn<int>("lastBack"); // which one is read last after a step back
    QTest::newRow("gif, the farthest first") << "gif" << 96;
    QTest::newRow("tiff, the nearest first") << "tiff" << 92;
}

// Room for 10: the shown one, two before it and seven behind it. These are ready for the next steps, over the loop too.
void AnimationStreamTests::readsAheadAfterEachMove() {
    QFETCH(QString, format);
    QFETCH(int, lastBack);
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files[format], 1);
    UNTIL(loaded.count() == 1);
    AnimationTestHooks::memoryLimit = 10 * (controller.frameImage().sizeInBytes() + detail::kPictureCost);
    controller.clear();
    controller.load(m_files[format], 1);
    UNTIL(loaded.count() == 2);
    controller.pause();
    for (const int from : {60, 20, 99}) {
        controller.jumpToFrame(from);
        UNTIL(shows(controller, from));
        UNTIL(int(Reads::last) == (from + 7) % kPictures);
        if (from == 99) break;
        for (int n = from + 1; n < from + 7; ++n) {
            controller.nextFrame();
            QCOMPARE(controller.currentFrame(), n);
        }
        controller.nextFrame(); // the reading of this one has only begun
        UNTIL(shows(controller, from + 7));
    }
    // Without the loop, the first ones make room for earlier ones. With it, they are read again.
    controller.setLoop(false);
    controller.previousFrame();
    UNTIL(shows(controller, 98));
    UNTIL(int(Reads::last) == lastBack);
    controller.setLoop(true);
    UNTIL(int(Reads::last) == 5);
    controller.nextFrame();
    controller.nextFrame();
    QVERIFY(shows(controller, 0));
}

// What was dropped for a step back, or was never there, is read as soon as it is among the next ones again.
void AnimationStreamTests::readsAheadAfterStepsBack() {
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["tiff"], 1);
    UNTIL(loaded.count() == 1);
    AnimationTestHooks::memoryLimit = 10 * (controller.frameImage().sizeInBytes() + detail::kPictureCost);
    controller.clear();
    controller.load(m_files["tiff"], 1);
    UNTIL(loaded.count() == 2);
    controller.pause();
    controller.jumpToFrame(50);
    UNTIL(shows(controller, 50) && int(Reads::last) == 57);
    controller.previousFrame(); // now 53 to 57 make room
    UNTIL(shows(controller, 49) && int(Reads::last) == 43);
    controller.nextFrame();
    UNTIL(int(Reads::last) == 57);
    Stall stall(80);
    controller.jumpToFrame(80);
    UNTIL(int(Stall::stuck) == 1);
    for (int i = 0; i < 5; ++i) controller.previousFrame(); // past pictures that nobody has read
    Stall::back.release();
    UNTIL(shows(controller, 75));
    UNTIL(int(Reads::last) == 78);
}

// The last page is larger than the others, so there is no longer room for all that are here.
void AnimationStreamTests::largePageAmongSmallOnes() {
    constexpr int pages = 10;
    const QString path = write("uneven.tif", tiff(pages, 0, pages - 1));
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(path, 1);
    UNTIL(loaded.count() == 1);
    QCOMPARE(controller.frameCount(), pages);
    const qint64 limit = pages * (controller.frameImage().sizeInBytes() + detail::kPictureCost);
    QVERIFY(AnimationTestHooks::keptBytes > limit); // all of them, while there is no such limit
    AnimationTestHooks::memoryLimit = limit;
    controller.clear();
    controller.load(path, 2);
    UNTIL(loaded.count() == 2);
    QCOMPARE(int(Reads::last), pages - 1);
    QVERIFY2(AnimationTestHooks::keptBytes <= limit, qPrintable(QString::number(qint64(AnimationTestHooks::keptBytes))));
}

void AnimationStreamTests::largePictures_data() {
    QTest::addColumn<qint64>("limit");
    QTest::addColumn<int>("kept");
    QTest::newRow("two fit") << 2 * kKept << 3;
    QTest::newRow("one fits") << kKept << 2;
    QTest::newRow("not even one fits") << kKept - 1 << 1;
}

// Fewer of them are kept, and all are still played.
void AnimationStreamTests::largePictures() {
    QFETCH(qint64, limit);
    QFETCH(int, kept);
    AnimationTestHooks::memoryLimit = limit;
    AnimationController controller;
    Shown shown(controller);
    controller.setSpeed(4);
    controller.load(m_files["gif"], 1);
    UNTIL(shown.entries.size() > kPictures + 5);
    QCOMPARE(shown.problem(kPictures), QString());
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), kept * kKept);
}

// 100000 pictures of 1 x 1 pixels: only so many are kept, and one more shown costs no more than in a short animation.
void AnimationStreamTests::manyTinyPictures() {
    constexpr int count = 100000, first = 50, last = 250;
    constexpr int most = 1024;
    QByteArray bytes("GIF89a\1\0\1\0\x80\0\0\0\0\0\xFF\xFF\xFF", 19);
    const QByteArray picture("\x21\xF9\x04\0\2\0\0\0,\0\0\0\0\1\0\1\0\0\2\2\x44\1\0", 23);
    bytes += picture.repeated(count) + ';';
    AnimationTestHooks::wholeLimit = AnimationTestHooks::memoryLimit = qint64(1) << 28;
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    int shown = 0, reads = 0;
    qint64 looked = 0;
    connect(&controller, &AnimationController::frameImageChanged, &controller, [&] {
        if (controller.isActive() && ++shown == first) {
            reads = Reads::all;
            looked = AnimationTestHooks::looked;
        }
    });
    controller.setSpeed(4);
    controller.load(write("tiny.gif", bytes), 1);
    UNTIL(controller.frameCount() == count);
    UNTIL(shown >= last && loaded.count() == 1); // as many as may be kept
    controller.pause();
    QCOMPARE(controller.currentFrame(), shown - 1);
    const qint64 steps = Reads::all - reads + shown - first;
    QVERIFY2(AnimationTestHooks::looked - looked < 60 * steps, qPrintable(QString::number(double(AnimationTestHooks::looked - looked) / steps)));
    QVERIFY(Reads::all <= shown + most);
    QVERIFY(AnimationTestHooks::mostBytes <= most * (4 + detail::kPictureCost));
    controller.jumpToFrame(5000);
    UNTIL(controller.currentFrame() == 5000);
    QVERIFY(AnimationTestHooks::mostBytes <= most * (4 + detail::kPictureCost)); // nor those on the way
}

// Delays of a WebP file can be hours. Together they are more than an int holds.
void AnimationStreamTests::longestDelays() {
    QByteArray bytes = webp(5);
    for (qsizetype at = 0; (at = bytes.indexOf("ANMF", at)) >= 0; at += 4) bytes.replace(at + 8 + 12, 3, QByteArray(3, '\xFF'));
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(write("hours.webp", bytes), 1);
    UNTIL(loaded.count() == 1);
    QCOMPARE(controller.currentDelayMs(), 655350); // they ask for hours; no GIF can ask for more than this
    QVERIFY(controller.isPlaying() && shows(controller, 0));
    controller.nextFrame();
    QVERIFY(shows(controller, 1));
}

// Nobody sees the animation: nothing is read or shown, and then it goes on with the next picture.
void AnimationStreamTests::standsStillUnseen() {
    AnimationTestHooks::memoryLimit = 10 * kKept; // never done with reading
    AnimationController controller;
    Shown shown(controller);
    QSignalSpy changed(&controller, &AnimationController::visibleChanged), playing(&controller, &AnimationController::playingChanged);
    controller.setSpeed(4);
    controller.load(m_files["gif"], 1);
    for (int round = 1; round <= 3; ++round) {
        UNTIL(shown.entries.size() > round * 45);
        controller.setVisible(false);
        const int reads = Reads::all;
        const qsizetype entries = shown.entries.size();
        QVERIFY(!QTest::qWaitFor([&] { return Reads::all > reads + 1 || shown.entries.size() > entries; }, 300)); // sleep-ok: nothing may happen
        UNTIL(int(Reads::now) == 0);
        QVERIFY(controller.isPlaying());
        controller.setVisible(true);
    }
    UNTIL(shown.entries.size() > kPictures + 60);
    QCOMPARE(shown.problem(kPictures), QString());
    QCOMPARE(changed.count(), 6);
    QCOMPARE(playing.count(), 1);
}

// The time that a picture is unseen doesn't count, also when that happens again. A late picture counts from when it was
// due, so only the time from the start is certain, and a busy PC can only make it longer.
void AnimationStreamTests::keepsTheRestOfTheTime() {
    AnimationController controller;
    controller.setSpeed(0.1); // 200, 300 and 400 ms
    QElapsedTimer seen;
    qint64 before = 0;
    connect(&controller, &AnimationController::currentFrameChanged, &controller, [&] {
        if (controller.currentFrame() != 1 && controller.currentFrame() != 2) return;
        controller.setVisible(false);
        before += seen.elapsed();
    });
    seen.start();
    controller.load(m_files["gif"], 1);
    for (const int n : {1, 2}) {
        UNTIL(!controller.isVisible());
        QCOMPARE(controller.currentFrame(), n);
        QVERIFY(!QTest::qWaitFor([&] { return controller.currentFrame() != n; }, 500)); // sleep-ok: nothing may happen
        seen.start();
        controller.setVisible(true);
    }
    UNTIL(controller.currentFrame() >= 3);
    const qint64 all = before + seen.elapsed();
    QVERIFY2(all >= 890, qPrintable(QString::number(all)));
}

void AnimationStreamTests::opensUnseen() {
    AnimationController controller;
    Shown shown(controller);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.setVisible(false);
    controller.setSpeed(4);
    controller.load(m_files["gif"], 1);
    QVERIFY(!QTest::qWaitFor([&] { return Reads::all > 0 || controller.isActive() || loaded.count() > 0; }, 300)); // sleep-ok: nothing may happen
    controller.setVisible(true);
    UNTIL(shown.entries.size() > 5);
    // Hidden while the worker still reads: that isn't the end of reading.
    controller.setVisible(false);
    {
        Held held;
        controller.load(m_files["webp"], 1);
        controller.setVisible(true);
        Reads::permits.release(2);
        UNTIL(int(Reads::now) == 1 && controller.isActive());
        loaded.clear();
        controller.setVisible(false);
        Reads::permits.release(1);
        UNTIL(int(Reads::now) == 0);
        QVERIFY(!QTest::qWaitFor([&] { return loaded.count() > 0 || controller.currentFrame() > 0; }, 300)); // sleep-ok: nothing may happen
        shown.entries.clear();
        controller.setVisible(true);
        // Three pictures of 20, 30 and 40 ms aren't enough to start with.
        QVERIFY(!QTest::qWaitFor([&] { return loaded.count() > 0 || controller.currentFrame() > 0; }, 300)); // sleep-ok: nothing may happen
    }
    UNTIL(loaded.count() == 1);
    UNTIL(shown.entries.size() > kPictures);
    QCOMPARE(shown.problem(kPictures), QString());
}

// Nothing is left to read when the animation is seen again.
void AnimationStreamTests::hiddenDuringTheLastPicture() {
    const QString path = write("three.gif", gif(3));
    AnimationController controller;
    controller.setSpeed(0.1);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    Held held;
    controller.load(path, 1);
    Reads::permits.release(2);
    UNTIL(AnimationTestHooks::keptBytes == 2 * kKept && int(Reads::now) == 1); // it has come to the third
    controller.setVisible(false);
    Reads::permits.release(1);
    UNTIL(AnimationTestHooks::keptBytes == 3 * kKept);
    QVERIFY(!QTest::qWaitFor([&] { return loaded.count() > 0; }, 300)); // sleep-ok: nothing may happen
    controller.setVisible(true);
    UNTIL(loaded.count() == 1);
}

void AnimationStreamTests::countsWhatAReaderHolds_data() {
    constexpr qint64 picture = 40 * 10 * 4;
    QTest::addColumn<QString>("format");
    QTest::addColumn<qint64>("held");
    QTest::newRow("gif") << "gif" << 2 * picture;
    QTest::newRow("webp") << "webp" << 2 * picture + 2 * QFileInfo(m_files["webp"]).size();
    QTest::newRow("tiff") << "tiff" << 3 * picture;
}

// What the reader holds counts for its thread, until the file is closed. A file that was begun stays with its thread.
void AnimationStreamTests::countsWhatAReaderHolds() {
    QFETCH(QString, format);
    QFETCH(qint64, held);
    AnimationTestHooks::memoryLimit = 10 * kKept; // too little for all, so the file stays open
    detail::AnimationThread thread, other;
    const auto stream = std::make_shared<detail::AnimationStream>(thread.pool(), std::make_shared<detail::AnimationLeftovers>(), m_files[format], true, true, [] {});
    stream->start();
    UNTIL(stream->state().settled);
    QCOMPARE(qint64(thread.pool().held), held);
    const bool moved = stream->moveTo(other.pool());
    const auto closed = stream->cancel();
    UNTIL(*closed);
    QVERIFY(!moved);
    QCOMPARE(qint64(thread.pool().held), 0);
}

// A read that doesn't return keeps its thread, but not the next file, nor the memory of its own.
void AnimationStreamTests::stalledReadIsLeftBehind() {
    AnimationTestHooks::memoryLimit = kPictures * kKept;
    AnimationTestHooks::patience = 100;
    AnimationController controller;
    controller.setSpeed(4);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    Stall stall(60);
    controller.load(m_files["gif"], 1);
    UNTIL(int(Stall::stuck) == 1);
    controller.load(m_files["webp"], 2);
    controller.load(m_files["tiff"], 3);
    controller.load(m_files["webp"], 4);
    UNTIL(loaded.count() == 1);
    QCOMPARE(loaded[0][0].toULongLong(), 4ULL);
    QCOMPARE(detail::AnimationThread::left(), 1);
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), kPictures * kKept);
    AnimationTestHooks::patience = kDeadline; // no other read is stuck
    Shown shown(controller);
    controller.load(m_files["gif"], 5); // now without a wait: there is a new thread
    UNTIL(loaded.count() == 2);
    QCOMPARE(int(Stall::stuck), 1);
    Stall::back.release(); // its picture comes too late
    UNTIL(detail::AnimationThread::left() == 0);
    UNTIL(shown.entries.size() > kPictures);
    QCOMPARE(shown.problem(kPictures), QString());
    QCOMPARE(qint64(AnimationTestHooks::keptBytes), kPictures * kKept);
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), kPictures * kKept);
    QCOMPARE(loaded.count(), 2);
    Reads::together = 0; // these were two threads
}

// Also while one file after the other is opened: none of them starts the wait again.
void AnimationStreamTests::stalledReadWhileStepping() {
    AnimationTestHooks::patience = 500;
    AnimationController controller;
    Stall stall(3);
    controller.load(m_files["gif"], 1);
    UNTIL(int(Stall::stuck) == 1);
    int files = 0;
    UNTIL([&] {
        if (detail::AnimationThread::left() == 1) return true;
        controller.load(m_files[++files % 2 ? "webp" : "gif"], 1);
        return false;
    }());
    AnimationTestHooks::patience = kDeadline;
    UNTIL(controller.isActive());
    Stall::back.release();
    UNTIL(detail::AnimationThread::left() == 0);
    Reads::together = 0;
}

// The first one returns in time, and then the next file's gets stuck.
void AnimationStreamTests::secondStalledRead() {
    AnimationTestHooks::patience = 2000;
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    Stall stall(3);
    controller.load(m_files["gif"], 1);
    UNTIL(int(Stall::stuck) == 1);
    Stall::at = 0;
    controller.load(m_files["gif"], 2);
    Stall::back.release();
    UNTIL(int(Stall::at) == -1 && int(Stall::stuck) == 1);
    AnimationTestHooks::patience = 100;
    controller.load(m_files["webp"], 3);
    UNTIL(loaded.count() == 1);
    QCOMPARE(loaded[0][0].toULongLong(), 3ULL);
    QCOMPARE(detail::AnimationThread::left(), 1);
    AnimationTestHooks::patience = kDeadline;
    Stall::back.release();
    UNTIL(detail::AnimationThread::left() == 0);
    Reads::together = 0;
}

// When the stuck read returns, its thread leaves alone the file that was given to the new one.
void AnimationStreamTests::movedFileIsReadOnce() {
    AnimationTestHooks::memoryLimit = 10 * kKept;
    AnimationTestHooks::patience = 100;
    AnimationController controller;
    controller.setSpeed(4);
    Stall stall(3);
    controller.load(m_files["gif"], 1);
    UNTIL(int(Stall::stuck) == 1);
    Held held;
    controller.load(m_files["webp"], 2);
    UNTIL(detail::AnimationThread::left() == 1 && int(Reads::now) == 2); // the new thread has come to its first picture
    AnimationTestHooks::patience = kDeadline;
    Stall::back.release();
    UNTIL(detail::AnimationThread::left() == 0);
    QCOMPARE(int(Reads::now), 1);
    Reads::together = 0;
    Shown shown(controller);
    Reads::held = false;
    UNTIL(shown.entries.size() > kPictures);
    QCOMPARE(shown.problem(kPictures), QString());
}

void AnimationStreamTests::closedPicturesAreFreed_data() {
    QTest::addColumn<qint64>("mostHeld");
    QTest::addColumn<int>("left");
    QTest::newRow("by a new thread") << qint64(0) << 1;
    QTest::newRow("when there may be no new thread") << qint64(1) << 0;
}

// Also if the thread that read them is stuck and no other file is opened.
void AnimationStreamTests::closedPicturesAreFreed() {
    QFETCH(qint64, mostHeld);
    QFETCH(int, left);
    AnimationTestHooks::memoryLimit = kPictures * kKept;
    AnimationTestHooks::mostHeld = mostHeld;
    AnimationTestHooks::patience = 100;
    AnimationController controller;
    Stall stall(60);
    controller.load(m_files["gif"], 1);
    UNTIL(int(Stall::stuck) == 1);
    QCOMPARE(qint64(AnimationTestHooks::keptBytes), 60 * kKept);
    controller.clear();
    UNTIL(AnimationTestHooks::keptBytes == 0);
    QCOMPARE(detail::AnimationThread::left(), left);
    AnimationTestHooks::patience = kDeadline;
    Stall::back.release();
    UNTIL(detail::AnimationThread::left() == 0);
    controller.load(m_files["gif"], 2);
    UNTIL(controller.isActive());
}

void AnimationStreamTests::stalledReadsHaveALimit_data() {
    constexpr qint64 picture = 40 * 10 * 4;
    QTest::addColumn<QString>("format");
    QTest::addColumn<int>("most");
    QTest::addColumn<qint64>("mostHeld");
    QTest::newRow("in number") << "gif" << detail::AnimationThread::kMostLeft << qint64(0);
    QTest::newRow("in bytes, gif") << "gif" << 2 << 2 * (2 * picture);
    QTest::newRow("in bytes, webp") << "webp" << 2 << 2 * (2 * picture + 2 * QFileInfo(m_files["webp"]).size());
    QTest::newRow("in bytes, tiff") << "tiff" << 2 << 2 * (3 * picture);
    QTest::newRow("in bytes, a page of a wrong size") << "wrong size" << 0 << qint64(0); // larger than any that is read
}

// If too many are left behind, the next file waits until one of them returns.
void AnimationStreamTests::stalledReadsHaveALimit() {
    QFETCH(QString, format);
    QFETCH(int, most);
    QFETCH(qint64, mostHeld);
    AnimationTestHooks::patience = 100;
    AnimationTestHooks::mostHeld = mostHeld;
    AnimationController controller;
    controller.setSpeed(4);
    for (int n = 0; n <= most; ++n) {
        QCOMPARE(detail::AnimationThread::left(), qMax(0, n - 1));
        Stall::at = 0;
        controller.load(m_files[format], 1);
        UNTIL(int(Stall::stuck) == n + 1);
    }
    controller.load(m_files["webp"], 1);
    const auto more = [&] { return controller.isActive() || detail::AnimationThread::left() > most; };
    QVERIFY(!QTest::qWaitFor(more, 700)); // sleep-ok: nothing may happen
    QCOMPARE(detail::AnimationThread::left(), most);
    Shown shown(controller);
    Stall::back.release();
    UNTIL(shown.entries.size() > 5);
    AnimationTestHooks::patience = kDeadline;
    QCOMPARE(shown.problem(kPictures), QString());
    Stall::back.release(most);
    UNTIL(detail::AnimationThread::left() == 0);
    Reads::together = 0;
}

// The controller ends while the read goes on, and hears nothing more of it.
void AnimationStreamTests::endsDuringAStalledRead() {
    AnimationTestHooks::patience = 100;
    Stall stall(3);
    {
        AnimationController controller;
        controller.load(m_files["gif"], 1);
        UNTIL(int(Stall::stuck) == 1);
    }
    QCOMPARE(int(Stall::stuck), 1);
    QCOMPARE(detail::AnimationThread::left(), 1);
    Stall::back.release();
    UNTIL(detail::AnimationThread::left() == 0);
    QCOMPARE(qint64(AnimationTestHooks::keptBytes), 0);
}

void AnimationStreamTests::heldByAReader_data() {
    QTest::addColumn<QByteArray>("file");
    QTest::addColumn<qint64>("held");
    const qint64 limit = detail::kMaxPictureBytes;
    const auto canvas = [](int width, int height) -> QByteArray { return "GIF89a" + le(quint32(width), 2) + le(quint32(height), 2) + QByteArray(22, '\0'); };
    const QByteArray moving = webp(2);
    QByteArray still = moving;
    still[20] = 0; // no animation
    QTest::newRow("gif") << gif(2) << qint64(2 * 40 * 10 * 4);
    QTest::newRow("gif, 8000 x 8000") << canvas(8000, 8000) << qint64(2) * 8000 * 8000 * 4;
    QTest::newRow("gif, larger than the reader takes") << canvas(65535, 65535) << 2 * limit;
    QTest::newRow("gif, no size") << canvas(0, 0) << 2 * limit;
    QTest::newRow("gif, cut off") << QByteArray("GIF89a") << qint64(0);
    QTest::newRow("webp") << moving << 2 * qint64(moving.size()) + 2 * 40 * 10 * 4;
    QTest::newRow("webp, still") << still << qint64(still.size());
    QTest::newRow("webp, cut off") << moving.first(20) << qint64(20);
    QTest::newRow("tiff, not before a page is read") << tiff(2) << qint64(0);
    QTest::newRow("nothing") << QByteArray() << qint64(0);
}

void AnimationStreamTests::heldByAReader() {
    QFETCH(QByteArray, file);
    QFETCH(qint64, held);
    QCOMPARE(detail::mostHeldFor(file.left(32), file.size()), held);
}

void AnimationStreamTests::heldByAPage_data() {
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("perPixel");
    QTest::addColumn<qint64>("fileSize");
    QTest::addColumn<qint64>("held");
    constexpr int side = (std::numeric_limits<int>::max)();
    const qint64 limit = qint64(QImageReader::allocationLimit()) << 20;
    QTest::newRow("in a large file") << QSize(40, 10) << 4 << qint64(100000) << qint64(3 * 40 * 10 * 4);
    QTest::newRow("in a small file") << QSize(40, 10) << 4 << qint64(100) << qint64(2 * 40 * 10 * 4 + 100);
    QTest::newRow("16 bytes per pixel") << QSize(40, 10) << 16 << qint64(100) << qint64(2 * 40 * 10 * 16 + 100);
    QTest::newRow("just as large as allowed") << QSize(8192, 8192) << 4 << qint64(100) << 2 * limit + 100;
    QTest::newRow("larger than the reader takes") << QSize(side, side) << 4 << qint64(100) << 2 * limit + 100;
    QTest::newRow("the same with 16 bytes per pixel") << QSize(side, side) << 16 << qint64(100) << 2 * limit + 100;
    QTest::newRow("no size") << QSize() << 4 << qint64(100) << 2 * limit + 100;
}

void AnimationStreamTests::heldByAPage() {
    QFETCH(QSize, size);
    QFETCH(int, perPixel);
    QFETCH(qint64, fileSize);
    QFETCH(qint64, held);
    QCOMPARE(detail::mostHeldForPage(size, perPixel, fileSize), held);
}

void AnimationStreamTests::memoryByPc_data() {
    QTest::addColumn<double>("physical"); // GB
    QTest::addColumn<double>("available"); // 0: not known
    QTest::addColumn<int>("window"); // MB
    QTest::addColumn<int>("whole");
    QTest::newRow("1 GB") << 1.0 << 0.5 << 64 << 64;
    QTest::newRow("4 GB") << 4.0 << 2.0 << 128 << 128;
    QTest::newRow("8 GB") << 8.0 << 4.0 << 256 << 256;
    QTest::newRow("12 GB") << 12.0 << 9.0 << 256 << 256;
    QTest::newRow("16 GB, as reported") << 15.8 << 6.0 << 256 << 512;
    QTest::newRow("16 GB, just enough free") << 16.0 << 2.0 << 256 << 512;
    QTest::newRow("16 GB, less free") << 16.0 << 1.5 << 256 << 256;
    QTest::newRow("16 GB, hardly any free") << 16.0 << 0.1 << 64 << 64;
    QTest::newRow("64 GB") << 64.0 << 40.0 << 256 << 512;
    QTest::newRow("4 GB, free memory not known") << 4.0 << 0.0 << 128 << 128;
    QTest::newRow("16 GB, free memory not known") << 16.0 << 0.0 << 256 << 512;
    QTest::newRow("nothing known") << 0.0 << 0.0 << 64 << 64;
}

void AnimationStreamTests::memoryByPc() {
    QFETCH(double, physical);
    QFETCH(double, available);
    QFETCH(int, window);
    QFETCH(int, whole);
    const auto bytes = [](double gb) { return quint64(gb * 1024) << 20; };
    const detail::AnimationMemory memory = detail::animationMemory(bytes(physical), bytes(available));
    QCOMPARE(memory.window, qint64(window) << 20);
    QCOMPARE(memory.whole, qint64(whole) << 20);
}

void AnimationStreamTests::memoryOfAContainer() {
    QCOMPARE(detail::memoryLimitIn(write("memory", "536870912\n")), quint64(536870912));
    QCOMPARE(detail::memoryLimitIn(write("memory", "max\n")), quint64(0));
    QCOMPARE(detail::memoryLimitIn(m_folder.filePath("none")), quint64(0));
}

void AnimationStreamTests::quickStepsAreNotLost() {
    AnimationTestHooks::memoryLimit = 10 * kKept;
    AnimationController controller;
    controller.load(m_files["gif"], 1);
    UNTIL(controller.frameCount() == kPictures);
    controller.pause();
    controller.jumpToFrame(60);
    UNTIL(shows(controller, 60));
    for (int i = 0; i < 25; ++i) controller.previousFrame();
    UNTIL(shows(controller, 35));
    for (int i = 0; i < 50; ++i) controller.nextFrame();
    UNTIL(shows(controller, 85));
    for (int i = 0; i < 20; ++i) controller.nextFrame(); // over the end
    UNTIL(shows(controller, 5));
}

// The first picture is there before the second is read and before the number of pictures is known.
void AnimationStreamTests::firstPictureComesFirst() {
    AnimationController controller;
    Held held;
    Reads::countHeld = true;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 1);
    Reads::permits.release(1);
    UNTIL(controller.isActive());
    QVERIFY(shows(controller, 0));
    QVERIFY(controller.isAnimated() && controller.isPlaying());
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(controller.frameLabel(), QString());
    QCOMPARE(loaded.count(), 0);
    // One step back is the last picture, whose number isn't known yet. The first stays until then.
    controller.previousFrame();
    QVERIFY(shows(controller, 0));
    Reads::permits.release(1); // for the counting
    UNTIL(controller.frameCount() == kPictures);
    QCOMPARE(controller.frameLabel(), QStringLiteral("Frame 1 / 100"));
    QVERIFY(shows(controller, 0));
    Reads::held = false;
    UNTIL(shows(controller, kPictures - 1));
    UNTIL(loaded.count() == 1);
}

// Playback starts with some pictures ready. Then it goes exactly as far as there are pictures, and on with each new one.
void AnimationStreamTests::slowReaderIsWaitedFor() {
    AnimationController controller;
    Held held;
    Shown shown(controller);
    controller.load(m_files["gif"], 1);
    Reads::permits.release(4);
    UNTIL(int(Reads::now) == 1);
    UNTIL(int(Reads::all) == 4);
    QCOMPARE(controller.currentFrame(), 0);
    QVERIFY(!QTest::qWaitFor([&] { return controller.currentFrame() != 0; }, 300)); // sleep-ok: four pictures of 110 ms aren't enough to start with
    int ready = 20;
    Reads::permits.release(ready - 4);
    for (; ready < 40; ++ready) {
        UNTIL(shows(controller, ready - 1));
        QVERIFY(controller.isPlaying());
        Reads::permits.release(1);
    }
    controller.pause(); // while it waits or not, the counter stays with the picture
    QVERIFY(shows(controller, controller.currentFrame()));
    controller.setSpeed(4);
    controller.play();
    Reads::held = false;
    UNTIL(shown.entries.size() > kPictures + 5);
    QCOMPARE(shown.problem(kPictures), QString());
}

void AnimationStreamTests::otherPhotoInTheMiddle() {
    AnimationTestHooks::memoryLimit = 10 * kKept;
    const QString other = write("other.gif", gif(7));
    AnimationController controller;
    controller.setSpeed(4);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    for (int round = 0; round < 12; ++round) {
        Held held;
        controller.clear();
        controller.load(m_files[round % 2 ? "gif" : "webp"], 5);
        Reads::permits.release(round);
        if (round > 0) UNTIL(controller.isActive());
        controller.jumpToFrame(50);
        if (round > 0) { // one more picture, whose message waits here when the other photo is opened
            const int before = Reads::all;
            Reads::permits.release(1);
            QDeadlineTimer deadline(kDeadline);
            while ((Reads::all == before || Reads::now == 0) && !deadline.hasExpired()) QThread::yieldCurrentThread();
            QVERIFY(Reads::all > before);
        }
        if (round % 3) controller.clear();
        loaded.clear();
        controller.load(other, 5); // the same generation says nothing
        if (round % 3) QVERIFY(!controller.isActive() && controller.frameImage().isNull());
        Shown shown(controller);
        Reads::held = false;
        UNTIL(loaded.count() == 1);
        QCOMPARE(controller.frameCount(), 7);
        UNTIL(shown.entries.size() > 3);
        QCOMPARE(loaded.count(), 1);
        QCOMPARE(shown.entries.first().number, 0);
        QCOMPARE(shown.problem(7), QString());
    }
}

// The message about the first picture arrives when no file is open any more.
void AnimationStreamTests::closedWithAMessageUnderWay() {
    AnimationController controller;
    Held held;
    controller.load(m_files["gif"], 1);
    Reads::permits.release(1);
    QDeadlineTimer deadline(kDeadline); // without the event loop, so that the message waits
    // The worker sends it before it comes to the next picture or to the counting.
    while ((AnimationTestHooks::keptBytes == 0 || Reads::now == 0) && !deadline.hasExpired()) QThread::yieldCurrentThread();
    QVERIFY(!deadline.hasExpired());
    controller.clear();
    QSignalSpy loaded(&controller, &AnimationController::loaded), active(&controller, &AnimationController::activeChanged);
    QCoreApplication::processEvents();
    QVERIFY(!controller.isActive() && loaded.isEmpty() && active.isEmpty());
}

// Its reader has the whole file in memory, so no failed read stops it on the way to a later picture.
void AnimationStreamTests::closedWebpIsReadNoFurther() {
    AnimationTestHooks::memoryLimit = 10 * kKept;
    Stall stall(10);
    {
        AnimationController controller;
        controller.load(m_files["webp"], 1);
        UNTIL(controller.isActive());
        controller.pause();
        controller.jumpToFrame(90);
        UNTIL(int(Stall::stuck) == 1);
        controller.clear();
        Stall::back.release();
    } // waits for the reader
    QCOMPARE(int(Reads::now), 0);
    QCOMPARE(int(Reads::last), 10);
}

void AnimationStreamTests::endsWhileReading() {
    for (int round = 0; round < 30; ++round) {
        AnimationController controller;
        controller.load(m_files[round % 2 ? "gif" : "tiff"], 1);
        const int reads = Reads::all;
        if (round % 3) UNTIL(controller.isActive() || Reads::all > reads);
        if (round % 5 == 0) controller.clear();
    }
    QCOMPARE(int(Reads::now), 0); // none after its controller
}

// A read that returns in time isn't left behind.
void AnimationStreamTests::endWaitsForARead() {
    struct Job {
        QSemaphore begun{0};
        std::atomic<bool> done{false};
    };
    const auto job = std::make_shared<Job>();
    {
        detail::AnimationThread thread;
        thread.pool().start([job] {
            job->begun.release();
            QThread::msleep(100); // sleep-ok: the thread's end has to wait for this
            job->done = true;
        });
        QVERIFY(job->begun.tryAcquire(1, kDeadline));
    }
    QVERIFY(job->done.load());
}

void AnimationStreamTests::stopsAtTheEndWithoutLoop() {
    AnimationTestHooks::memoryLimit = 10 * kKept;
    AnimationController controller;
    controller.setLoop(false);
    controller.setSpeed(4);
    Shown shown(controller);
    controller.load(m_files["gif"], 1);
    UNTIL(controller.isActive() && !controller.isPlaying());
    QVERIFY(shows(controller, kPictures - 1));
    QCOMPARE(shown.entries.size(), kPictures);
    QCOMPARE(shown.problem(kPictures), QString());
    controller.nextFrame();
    QVERIFY(shows(controller, kPictures - 1));
    controller.setLoop(true);
    controller.nextFrame();
    UNTIL(shows(controller, 0));
}

// A file that ends in the middle of a picture, or behind one, loops over what it has, with the delays that they have.
void AnimationStreamTests::cutOff() {
    QList<qsizetype> ends;
    const QByteArray whole = gif(20, kCell, false, &ends);
    for (const qsizetype size : {ends[8], ends[8] - 1, ends[8] + 20}) {
        const QString path = write("cut.gif", whole.first(size));
        AnimationController controller;
        Shown shown(controller);
        controller.setSpeed(2);
        controller.load(path, 1);
        UNTIL(shown.entries.size() >= 25);
        const int count = controller.frameCount();
        QVERIFY2(count == 9 || count == 10, qPrintable(QString::number(count)));
        int last = 0, time = 0;
        for (qsizetype i = 0; i < 25; ++i) {
            QCOMPARE(shown.entries[i].counter, i ? (last + 1) % count : 0);
            last = shown.entries[i].counter;
            if (last < 9) QCOMPARE(shown.entries[i].number, last);
            if (i < 24) time += shown.entries[i].delay;
        }
        QVERIFY(shown.entries[24].time - shown.entries[0].time > time / 3); // at twice the speed
    }
}

void AnimationStreamTests::cutOffAfterTheFirst() {
    QList<qsizetype> ends;
    const QByteArray whole = gif(3, kCell, false, &ends);
    for (qsizetype size = 0; size < ends[0] + 18; size += size < ends[0] - 10 ? 40 : 1) { // up to the header of the second
        const QString path = write("one.gif", whole.first(qMax<qsizetype>(1, size)));
        AnimationController controller;
        QSignalSpy loaded(&controller, &AnimationController::loaded);
        controller.load(path, 1);
        UNTIL(loaded.count() == 1);
        QVERIFY(!controller.isActive() && !controller.isPlaying() && controller.frameImage().isNull());
        QCOMPARE(controller.frameCount(), 0);
    }
}

// The reader goes on behind a damaged picture of a WebP file. The counter doesn't name it, for it isn't shown.
void AnimationStreamTests::damagedPictureIsPassedOver() {
    const QString path = write("damaged.webp", webp(12, 5));
    for (const int room : {0, 1}) {
        AnimationTestHooks::memoryLimit = room;
        AnimationController controller;
        QList<int> counters;
        connect(&controller, &AnimationController::frameImageChanged, &controller, [&] { counters << controller.currentFrame(); });
        controller.load(path, 1);
        UNTIL(counters.size() >= 14);
        QCOMPARE(counters.first(14), (QList<int>{0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 0, 1, 2}));
        QCOMPARE(controller.frameCount(), 12);
        controller.pause();
        controller.jumpToFrame(4);
        UNTIL(controller.currentFrame() == 4);
        controller.nextFrame();
        UNTIL(controller.currentFrame() == 6);
        controller.previousFrame();
        UNTIL(controller.currentFrame() == 4);
        QCOMPARE(numberIn(controller.frameImage()), 4);
    }
}

void AnimationStreamTests::stills_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("GIF with one picture") << gif(1);
    QTest::newRow("WebP with one picture") << webp(1);
    QTest::newRow("TIFF with one page") << tiff(1);
    QTest::newRow("APNG, which Qt reads as a still picture") << apng();
    QTest::newRow("GIF header only") << gif(1).first(13);
    QTest::newRow("something else") << QByteArray(5000, 'x');
}

// Not one picture is read for them here: the decoder shows them.
void AnimationStreamTests::stills() {
    QFETCH(QByteArray, bytes);
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(write("still", bytes), 3);
    UNTIL(loaded.count() == 1);
    QCOMPARE(loaded[0][0].toULongLong(), 3ULL);
    QVERIFY(!controller.isActive() && controller.frameCount() == 0 && controller.frameImage().isNull());
    QCOMPARE(int(Reads::all), 0);
}

void AnimationStreamTests::fileCanBeReplaced_data() {
    QTest::addColumn<bool>("sameSize");
    QTest::newRow("larger") << false;
    QTest::newRow("same size, another time") << true;
}

// While nothing is read, other programs can replace the file. The pictures of the new one never mix with the old ones.
void AnimationStreamTests::fileCanBeReplaced() {
    QFETCH(bool, sameSize);
    AnimationTestHooks::memoryLimit = 10 * kKept;
    const QByteArray old = gif(kPictures);
    const QString path = write("replaced.gif", old);
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(path, 1);
    UNTIL(loaded.count() == 1);
    controller.pause();
    controller.jumpToFrame(30);
    UNTIL(shows(controller, 30));
    UNTIL([&] {
        QSaveFile file(path);
        const QByteArray bytes = sameSize ? old : gif(kPictures, {4, 2});
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    }());
    if (sameSize) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(100), QFileDevice::FileModificationTime));
    }
    controller.jumpToFrame(5); // not kept any more
    QVERIFY(shows(controller, 30));
    controller.play(); // as far as there are pictures of the old file
    UNTIL(!controller.isPlaying());
    UNTIL(int(AnimationTestHooks::processes) == 0); // nothing keeps a file open that can't be read
    QVERIFY2(controller.currentFrame() >= 30 && controller.currentFrame() < 50 && shows(controller, controller.currentFrame()), qPrintable(QString::number(controller.currentFrame())));
    QCOMPARE(controller.frameImage().size(), QSize(40, 10));
    QCOMPARE(controller.frameCount(), kPictures); // the end of reading isn't the end of the animation
    controller.load(path, 2);
    UNTIL(loaded.count() == 2);
    QCOMPARE(controller.frameImage().size(), QSize(sameSize ? 40 : 80, 10));
    // It can be deleted while it plays, too.
    QVERIFY(QFile::remove(path));
}

// A read error isn't the end of the file: the reader gets no more either way, but the animation isn't shorter now.
void AnimationStreamTests::errorInTheMiddle() {
    const QByteArray bytes = gif(18, kLargeCell / 4, true); // more than is buffered
    const QString path = write("error.gif", bytes);
    detail::AnimationFile file(path);
    std::optional<detail::AnimationFile::Identity> identity;
    QVERIFY(file.start(identity));
    QVERIFY(file.seek(bytes.size() - 5));
    QCOMPARE(file.read(5).size(), 5);
    QVERIFY(file.read(5).isEmpty());
    QVERIFY(!file.failed()); // the end
    QVERIFY(file.seek(0));
    QCOMPARE(file.read(10), bytes.first(10));
    file.release();
    QVERIFY(QFile::resize(path, bytes.size() / 2));
    QVERIFY(file.seek(bytes.size() / 4));
    QVERIFY(file.read(bytes.size() / 8).isEmpty());
    QVERIFY(file.failed());
}

// A read that gets only a part of what the file had is an error, too. At the end, it is right to get less than was asked for.
void AnimationStreamTests::shorterWhileOpen() {
    const QByteArray bytes = gif(18, kLargeCell / 4, true);
    const QString path = write("shorter.gif", bytes);
    const qsizetype half = bytes.size() / 2;
    detail::AnimationFile file(path);
    std::optional<detail::AnimationFile::Identity> identity;
    QVERIFY(file.start(identity));
    QVERIFY(file.seek(half));
    QCOMPARE(file.read(2 * half), bytes.sliced(half));
    QVERIFY(!file.failed());
    QVERIFY(QFile::resize(path, half));
    QVERIFY(file.seek(half - 1000));
    QVERIFY(file.read(half).isEmpty());
    QVERIFY(file.failed());
}

// The file is short for a moment, while the second picture is passed over in parts. The number is right all the same.
void AnimationStreamTests::errorWhileCounting() {
    constexpr int count = 6;
    QList<qsizetype> ends;
    const QByteArray bytes = gif(count, kLargeCell, true, &ends);
    QVERIFY(ends[1] - ends[0] > 1000000); // some parts of 256 KB
    const QString path = write("short.gif", bytes);
    const QDateTime time = QFileInfo(path).fileTime(QFileDevice::FileModificationTime);
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    Held held;
    Reads::countHeld = true;
    controller.load(path, 1);
    Reads::permits.release(1);
    UNTIL(controller.isActive());
    controller.pause();
    UNTIL(int(Reads::all) == 1 && int(Reads::now) == 1); // it goes on with the counting
    QVERIFY(QFile::resize(path, ends[0] + 600000));
    Reads::held = Reads::countHeld = false;
    UNTIL(loaded.count() == 1); // nothing more can be read
    QCOMPARE(controller.frameCount(), 0);
    QVERIFY(writeAgain(path, bytes, time));
    controller.nextFrame(); // tries it again
    UNTIL(controller.frameCount() > 0);
    QCOMPARE(controller.frameCount(), count);
    UNTIL(shows(controller, 1));
}

// Fewer pages than the file has would be wrong for as long as it is open. So the decoder process says that it can't be read,
// and it stays the photo that is shown.
void AnimationStreamTests::errorWhileCountingPages() {
    using detail::AnimationReader;
    const int atOnce = AnimationReader::countAtOnce;
    const auto restore = qScopeGuard([atOnce] {
        AnimationReader::beforeStep = nullptr;
        AnimationReader::countAtOnce = atOnce;
    });
    AnimationReader::countAtOnce = kDeadline; // all of them
    const QByteArray bytes = tiff(kPictures);
    const QString path = write("short.tif", bytes);
    const QJsonObject open{{"do", "open"}};
    QCOMPARE(AnimationReader(path).answer(open).value("count").toInt(), kPictures);
    bool cut = false;
    AnimationReader::beforeStep = [&](int found) { if (found == 0) cut = QFile::resize(path, 100); }; // in the first directory
    QCOMPARE(AnimationReader(path).answer(open).value("phase").toString(), QString("failed"));
    QVERIFY(cut);

    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--fake-decoder", "can't read the file"};
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(path, 1);
    UNTIL(loaded.count() == 1);
    QVERIFY(!controller.isActive() && controller.frameCount() == 0);
    QCOMPARE(controller.problem(), QString("file"));
}

void AnimationStreamTests::findsPages_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<int>("count");
    using Places = QList<quint64>;
    const auto plain = [](int page, const Places& places) { return page + 1 < places.size() ? places[page + 1] : quint64(0); };
    for (const bool wide : {false, true})
        for (const bool big : {false, true}) QTest::addRow("%s, %s", wide ? "BigTIFF" : "TIFF", big ? "MM" : "II") << smallPages(5, big, wide, plain) << 5;
    QTest::newRow("in another order") << smallPages(5, false, false, [](int page, const Places& places) { return QList<quint64>{places[3], 0, places[1], places[4], places[2]}[page]; }) << 5;
    QTest::newRow("back to the first") << smallPages(5, false, false, [](int page, const Places& places) { return places[(page + 1) % 5]; }) << 5;
    QTest::newRow("behind the end") << smallPages(5, false, false, [plain](int page, const Places& places) { return page == 2 ? quint64(1000000) : plain(page, places); }) << 3;
    QTest::newRow("BigTIFF, far behind the end") << smallPages(5, false, true, [plain](int page, const Places& places) { return page == 2 ? ~quint64(0) : plain(page, places); }) << 3;
    QByteArray cut = smallPages(5, false, false, plain);
    cut[8 + 118 * 3 + 1] = '\x7F'; // the fourth has more entries than any directory
    QTest::newRow("no directory") << cut << 3;
}

// As many as libtiff finds, and each with its own pixels.
void AnimationStreamTests::findsPages() {
    QFETCH(QByteArray, bytes);
    QFETCH(int, count);
    QBuffer source(&bytes);
    QVERIFY(source.open(QIODevice::ReadOnly));
    QVERIFY(source.seek(3));
    detail::TiffPages pages;
    for (int steps = 0; !pages.done(); ++steps) {
        QVERIFY(steps <= count);
        pages.step(source);
    }
    QCOMPARE(source.pos(), 3);
    QCOMPARE(pages.count(), count);
    QList<int> shades;
    for (int page = 0; page < count; ++page) {
        detail::PatchedSource one(source, pages.offsetSize(), pages.headerFor(page));
        QImageReader reader(&one, "tiff");
        const QImage image = reader.read();
        QCOMPARE(image.size(), QSize(2, 2));
        QCOMPARE(qGray(image.pixel(1, 1)), 40 + 20 * int((pages.at(page) - pages.at(0)) / ((source.size() - pages.at(0)) / 5)));
        QVERIFY(!shades.contains(qGray(image.pixel(1, 1))));
        shades << qGray(image.pixel(1, 1));
    }
}

// However many there are, opening looks for two pages, and no request takes much longer than half a second.
void AnimationStreamTests::looksForPagesInSteps() {
    using detail::AnimationReader;
    const int atOnce = AnimationReader::countAtOnce;
    const auto restore = qScopeGuard([atOnce] {
        AnimationReader::beforeStep = nullptr;
        AnimationReader::countAtOnce = atOnce;
    });
    int steps = 0;
    AnimationReader::countAtOnce = 0;
    AnimationReader::beforeStep = [&](int) {
        ++steps;
        QThread::msleep(200); // sleep-ok: a slow drive
    };
    const QString path = write("steps.tif", tiff(7));
    AnimationReader reader(path);
    QJsonObject answer = reader.answer({{"do", "open"}});
    QCOMPARE(answer.value("kind").toString(), QString("pages"));
    QCOMPARE(answer.value("count").toInt(-1), 0);
    QCOMPARE(steps, 2);
    answer = reader.answer({{"do", "count"}});
    QCOMPARE(answer.value("count").toInt(), 3);
    QVERIFY(!answer.value("done").toBool(true));
    QCOMPARE(steps, 3);
    answer = reader.answer({{"do", "read"}, {"number", 2}, {"keep", false}}); // that one was found
    QCOMPARE(answer.value("phase").toString(), QString("picture"));
    QCOMPARE(steps, 3);
    int found = 3, waits = 0;
    for (;; ++waits) {
        const int before = steps;
        answer = reader.answer({{"do", "read"}, {"number", 6}, {"keep", false}});
        QVERIFY(steps - before <= 3);
        if (answer.value("phase").toString() != "wait") break;
        QVERIFY(answer.value("count").toInt() > found);
        found = answer.value("count").toInt();
    }
    QVERIFY(waits > 0);
    QCOMPARE(answer.value("phase").toString(), QString("picture"));
    answer = reader.answer({{"do", "read"}, {"number", 9}, {"keep", false}});
    QCOMPARE(answer.value("phase").toString(), QString("end"));
    QCOMPARE(answer.value("count").toInt(), 7);
}

// Finding all of its pages takes longer than one answer may take. The first ones are shown at once, and the number comes.
void AnimationStreamTests::longDocumentOnASlowDrive() {
    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--slow-decoder"};
    AnimationTestHooks::deadline = 10000;
    AnimationTestHooks::memoryLimit = 10 * kKept;
    QVERIFY(kPictures * kSlowStep > AnimationTestHooks::deadline);
    AnimationController controller;
    controller.load(m_files["tiff"], 1);
    UNTIL(controller.isActive());
    QVERIFY(!controller.isAnimated() && shows(controller, 0));
    for (const int number : {1, 2}) {
        controller.nextFrame();
        UNTIL(shows(controller, number));
        QCOMPARE(controller.frameCount(), 0); // most of them aren't found yet
    }
    controller.jumpToFrame(1000);
    UNTIL(int(Reads::last) == 1000);
    controller.jumpToFrame(1); // the user doesn't want to wait for that one. This page isn't kept any more
    UNTIL(shows(controller, 1));
    QCOMPARE(controller.frameCount(), 0); // it didn't come after all the others
    controller.jumpToFrame(1000); // the last one
    QVERIFY(QTest::qWaitFor([&] { return shows(controller, kPictures - 1); }, 60000));
    QCOMPARE(controller.frameCount(), kPictures);
    QCOMPARE(int(AnimationTestHooks::started), 1);
    QCOMPARE(controller.problem(), QString());
}

void AnimationStreamTests::pagesFollowTheirOrientation_data() {
    QTest::addColumn<int>("orientation");
    for (int orientation = 1; orientation <= 8; ++orientation) QTest::addRow("%d", orientation) << orientation;
}

// The first page is the photo that was on screen before.
void AnimationStreamTests::pagesFollowTheirOrientation() {
    QFETCH(int, orientation);
    const QByteArray bytes = tiff(2, 0, -1, quint32(orientation));
    const QString path = write("turned.tif", bytes);
    QFile source(path);
    QVERIFY(source.open(QIODevice::ReadOnly));
    QImageReader reader;
    reader.setAutoTransform(true);
    QVERIFY(detail::selectFormat(reader, source));
    const QImage photo = detail::readImage(reader).convertToFormat(QImage::Format_RGBA8888);
    source.close();
    QCOMPARE(photo.size(), orientation > 4 ? QSize(10, 40) : QSize(40, 10));
    AnimationController controller;
    controller.load(path, 1);
    UNTIL(controller.frameCount() == 2);
    const QImage page = controller.frameImage();
    QCOMPARE(page.size(), photo.size());
    for (int y = 0; y < page.height(); ++y)
        for (int x = 0; x < page.width(); ++x) QCOMPARE(page.pixel(x, y), photo.pixel(x, y));
    controller.nextFrame();
    UNTIL(controller.currentFrame() == 1);
    QCOMPARE(controller.frameImage().size(), photo.size());
    QVERIFY(controller.frameImage() != page);
}

// The file can be opened as before, but one place in it can't be read. The counting comes to it once, and not again and
// again until somebody wants another picture.
void AnimationStreamTests::unreadablePlaceIsTriedOnce() {
    QList<qsizetype> ends;
    const QByteArray bytes = gif(6, kLargeCell, true, &ends);
    const QString path = write("place.gif", bytes);
    const QDateTime time = QFileInfo(path).fileTime(QFileDevice::FileModificationTime);
    std::atomic<int> counted{0}, problems{0};
    const auto restore = qScopeGuard([] { AnimationTestHooks::beforeRead = &Reads::before; });
    AnimationTestHooks::beforeRead = [&, half = ends[0] + 1000](int number) {
        Reads::before(number);
        if (number == -1 && !QFile::resize(path, half)) ++problems;
        if (number != -4) return;
        if (!writeAgain(path, bytes, time)) ++problems;
        ++counted;
    };
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    Held held;
    Reads::countHeld = true;
    controller.load(path, 1);
    Reads::permits.release(1);
    UNTIL(controller.isActive());
    controller.pause(); // playback would want the next picture
    Reads::held = Reads::countHeld = false;
    UNTIL(loaded.count() == 1 || counted > 1);
    QCOMPARE(int(counted), 1);
    QCOMPARE(int(problems), 0);
    QCOMPARE(controller.frameCount(), 0);
}

// The file is away for a moment. Playback stops, and then goes on with the next picture.
void AnimationStreamTests::playsOnAfterAnError() {
    AnimationTestHooks::memoryLimit = 10 * kKept; // so it is read again and again
    const QString path = write("back.gif", gif(kPictures)), away = m_folder.filePath("away.gif");
    AnimationController controller;
    controller.setSpeed(4);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(path, 1);
    UNTIL(loaded.count() == 1);
    QVERIFY(QFile::rename(path, away));
    UNTIL(!controller.isPlaying());
    const int at = controller.currentFrame();
    QVERIFY(QFile::rename(away, path));
    Shown shown(controller);
    controller.play();
    UNTIL(shown.entries.size() > kPictures);
    QCOMPARE(shown.entries.first().number, (at + 1) % kPictures);
    QCOMPARE(shown.problem(kPictures), QString());
}

// Another photo was opened: at most the picture that is being read is still finished, and nobody waits for the process.
void AnimationStreamTests::closingEndsTheProcess() {
    AnimationTestHooks::memoryLimit = 10 * kKept; // never done with reading
    for (const char* format : {"gif", "webp", "tiff"}) {
        AnimationController controller;
        controller.setSpeed(4);
        const int before = Reads::all;
        controller.load(m_files[format], 1);
        UNTIL(Reads::all > before + 5);
        QCOMPARE(int(AnimationTestHooks::processes), 1);
        controller.clear();
        const int reads = Reads::all;
        UNTIL(int(AnimationTestHooks::processes) == 0);
        QVERIFY(Reads::all <= reads + 1);
    }
}

void AnimationStreamTests::closingDuringAHang() {
    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--fake-decoder", "says nothing"};
    AnimationController controller;
    controller.load(m_files["gif"], 1);
    UNTIL(int(Reads::last) == 3 && int(Reads::now) == 0);
    QElapsedTimer time;
    time.start();
    controller.clear();
    UNTIL(int(AnimationTestHooks::processes) == 0);
    QVERIFY2(time.elapsed() < AnimationTestHooks::deadline / 2, qPrintable(QString::number(time.elapsed())));
}

void AnimationStreamTests::decoderFails_data() {
    QTest::addColumn<int>("shown"); // so many pictures
    QTest::addColumn<int>("limit"); // for one answer, with the start of the process. Shorter for those that wait for it, three times
    QTest::newRow("stops") << 3 << 10000;
    QTest::newRow("says nothing") << 3 << 6000;
    QTest::newRow("another version") << 3 << 10000;
    QTest::newRow("answers something else") << 3 << 6000;
    QTest::newRow("another picture") << 3 << 10000;
    QTest::newRow("looks for a page and finds no more") << 3 << 10000;
    QTest::newRow("ends behind the picture") << 3 << 10000;
    QTest::newRow("more pixels than there is room") << 3 << 10000;
    QTest::newRow("too wide") << 3 << 10000;
    QTest::newRow("no size") << 3 << 10000;
    QTest::newRow("no JSON") << 3 << 10000;
    QTest::newRow("a line without end") << 3 << 10000;
    QTest::newRow("wants too much memory") << 0 << 10000;
    QTest::newRow("stops when it is opened") << 0 << 10000;
}

// The pictures before it are played. When playback comes to the missing one, it is tried once more. Then playback stops, and
// the controller says why. After that only the user starts another try.
void AnimationStreamTests::decoderFails() {
    QFETCH(int, shown);
    QFETCH(int, limit);
    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--fake-decoder", QTest::currentDataTag()};
    AnimationTestHooks::deadline = limit;
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    const auto problem = [&] { return controller.problem(); };
    controller.load(m_files["gif"], 1);
    QVERIFY(QTest::qWaitFor([&] { return problem() == "decoder"; }, 60000));
    UNTIL(loaded.count() == 1);
    QCOMPARE(int(AnimationTestHooks::started), shown ? 2 : 1);
    QCOMPARE(int(AnimationTestHooks::processes), 0);
    QCOMPARE(controller.isActive(), shown > 0);
    QVERIFY(!controller.isPlaying());
    if (shown) {
        QVERIFY(shows(controller, shown - 1));
        controller.play();
        UNTIL(!controller.isPlaying() && int(AnimationTestHooks::started) == 3);
        UNTIL(int(AnimationTestHooks::processes) == 0);
        QVERIFY(shows(controller, shown - 1));
        QCOMPARE(problem(), QString("decoder"));
    }
    AnimationTestHooks::program.clear();
    AnimationTestHooks::arguments.clear();
    AnimationTestHooks::deadline = 15000;
    controller.load(m_files["webp"], 2); // the next file has nothing to do with it
    UNTIL(controller.isActive() && loaded.count() == 2);
    QCOMPARE(problem(), QString());
}

// It had nothing to do when it ended, so nothing went wrong for the user. Another one goes on.
void AnimationStreamTests::processThatEndsWhileIdle() {
    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--fake-decoder", "ends when nothing is read"};
    AnimationTestHooks::memoryLimit = 10 * kKept;
    AnimationController controller;
    Shown shown(controller);
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 1);
    UNTIL(loaded.count() == 1);
    UNTIL(shown.entries.size() > 25);
    QCOMPARE(shown.problem(kPictures), QString());
    QVERIFY(controller.isPlaying() && controller.problem().isEmpty());
    QVERIFY(int(AnimationTestHooks::started) > 1);
}

void AnimationStreamTests::processThatWritesWhileIdle_data() {
    QTest::addColumn<QString>("scenario");
    for (const char* scenario : {"writes when nothing is read", "says one thing more"}) QTest::newRow(scenario) << scenario;
}

// Nobody asked for it. The process ends, and another one goes on when the next picture is wanted.
void AnimationStreamTests::processThatWritesWhileIdle() {
    QFETCH(QString, scenario);
    AnimationTestHooks::program = QCoreApplication::applicationFilePath();
    AnimationTestHooks::arguments = {"--fake-decoder", scenario};
    AnimationTestHooks::memoryLimit = 10 * kKept; // so the process is kept
    AnimationController controller;
    controller.setSpeed(0.1); // nothing more is read before the pause
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 1);
    UNTIL(controller.isActive());
    controller.pause();
    UNTIL(loaded.count() == 1);
    UNTIL(int(AnimationTestHooks::processes) == 0);
    const int at = controller.currentFrame(), started = AnimationTestHooks::started;
    QVERIFY(shows(controller, at) && controller.problem().isEmpty());
    controller.jumpToFrame(50);
    UNTIL(shows(controller, 50));
    QVERIFY(int(AnimationTestHooks::started) > started);
    QCOMPARE(controller.problem(), QString());
}

// Ten times a second, also while nobody sees the animation. But not while it reads, and not once the process has ended.
void AnimationStreamTests::waitingProcessIsLookedAt() {
    AnimationTestHooks::memoryLimit = 10 * kKept; // so the process is kept
    AnimationController controller;
    controller.setSpeed(0.1); // nothing more is read before the pause
    const auto checks = [] { return int(AnimationTestHooks::checks); };
    {
        Held held;
        controller.load(m_files["gif"], 1);
        Reads::permits.release(1);
        UNTIL(controller.isActive() && int(Reads::now) == 1); // it has come to the second
        controller.pause();
        QVERIFY(!QTest::qWaitFor([&] { return checks() > 0; }, 500)); // sleep-ok: nothing may happen
    }
    UNTIL(checks() >= 25);
    controller.setVisible(false);
    const int seen = checks();
    UNTIL(checks() >= seen + 25);
    controller.setVisible(true);
    QCOMPARE(int(AnimationTestHooks::started), 1);
    controller.clear();
    UNTIL(int(AnimationTestHooks::processes) == 0);
    AnimationTestHooks::memoryLimit = 0; // now all pictures are kept, so the process ends
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 2);
    UNTIL(loaded.count() == 1 && int(AnimationTestHooks::processes) == 0);
    const int last = checks();
    QVERIFY(!QTest::qWaitFor([&] { return checks() > last; }, 500)); // sleep-ok: nothing may happen
}

void AnimationStreamTests::noMemoryForAPicture_data() {
    QTest::addColumn<bool>("handed");
    QTest::newRow("to hand it over") << false;
    QTest::newRow("for the viewer's own copy") << true;
}

// That says nothing about the file or the decoder.
void AnimationStreamTests::noMemoryForAPicture() {
    QFETCH(bool, handed);
    (handed ? AnimationTestHooks::noCopy : AnimationTestHooks::noRoom) = true;
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 1);
    UNTIL(loaded.count() == 1);
    QVERIFY(!controller.isActive());
    QCOMPARE(controller.problem(), QString("memory"));
    AnimationTestHooks::noRoom = AnimationTestHooks::noCopy = false;
    controller.load(m_files["gif"], 2);
    UNTIL(controller.isActive());
    QCOMPARE(controller.problem(), QString());
}

void AnimationStreamTests::noDecoder() {
    AnimationTestHooks::program = m_folder.filePath("missing");
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(m_files["gif"], 1);
    UNTIL(loaded.count() == 1);
    QVERIFY(!controller.isActive());
    QCOMPARE(controller.problem(), QString("decoder"));
}

void AnimationStreamTests::ownProfile_data() {
    QTest::addColumn<QColorSpace>("space");
    QTest::newRow("none") << QColorSpace();
    QTest::newRow("sRGB") << QColorSpace(QColorSpace::SRgb);
    QTest::newRow("Display P3") << QColorSpace(QColorSpace::DisplayP3);
    QTest::newRow("Adobe RGB") << QColorSpace(QColorSpace::AdobeRgb);
}

// Each picture has the colours that the same photo would have.
void AnimationStreamTests::ownProfile() {
    QFETCH(QColorSpace, space);
    const QColor colour(200, 120, 90);
    QImage expected(1, 1, QImage::Format_RGB32);
    expected.fill(colour);
    if (space.isValid()) {
        expected.setColorSpace(space);
        expected.convertToColorSpace(QColorSpace::SRgb);
    }
    const QRgb wanted = expected.pixel(0, 0);
    if (space.isValid() && space != QColorSpace(QColorSpace::SRgb)) QVERIFY(qAbs(qRed(wanted) - colour.red()) > 5); // else this shows nothing
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(write("profile.webp", webp(3, -1, colour, space.iccProfile())), 1);
    UNTIL(loaded.count() == 1);
    controller.pause();
    for (const int number : {0, 2}) {
        controller.jumpToFrame(number);
        UNTIL(controller.currentFrame() == number);
        const QImage shown = controller.frameImage();
        QCOMPARE(shown.format(), QImage::Format_RGBA8888);
        QCOMPARE(shown.colorSpace(), QColorSpace(QColorSpace::SRgb));
        const QRgb is = shown.pixel(30, 9); // no cell is dark here
        const bool same = qAbs(qRed(is) - qRed(wanted)) <= 2 && qAbs(qGreen(is) - qGreen(wanted)) <= 2 && qAbs(qBlue(is) - qBlue(wanted)) <= 2 && qAlpha(is) == 255;
        QVERIFY2(same, qPrintable(QStringLiteral("%1, not %2").arg(is, 8, 16).arg(wanted, 8, 16)));
        QCOMPARE(shown.pixel(0, 0), 0xFF000000);
    }
}

// The count from the block headers is the reader's own, for whole, cut and damaged files.
void AnimationStreamTests::countsLikeTheReader() {
    QList<qsizetype> ends;
    const QByteArray whole = gif(6, kCell, false, &ends);
    QList<QByteArray> files;
    for (qsizetype size = 13; size <= whole.size(); ++size) files << whole.first(size);
    for (qsizetype at = 10; at < whole.size(); ++at)
        for (const char value : {'\0', '\1', '\x80', '\xFF', ',', '!', ';'}) {
            if (at >= 13 && at < 13 + 768) break; // colours
            files << whole;
            files.last()[at] = value;
        }
    int same = 0;
    for (QByteArray& bytes : files) {
        QBuffer source(&bytes);
        QVERIFY(source.open(QIODevice::ReadOnly));
        const int expected = QImageReader(&source, "gif").imageCount();
        source.seek(3);
        detail::GifPictureCount count, two;
        while (!count.done()) count.step(source);
        while (!two.done() && two.count() < 2) two.step(source, 2);
        QCOMPARE(source.pos(), 3);
        QCOMPARE(two.count(), qMin(2, count.count()));
        same += count.count() == expected;
    }
    QCOMPARE(same, int(files.size()));
}

// 100 MB of pictures: at most 64 MB of them are kept, and the first doesn't wait for the others.
void AnimationStreamTests::largeAnimation() {
    AnimationTestHooks::memoryLimit = 64 << 20;
    const QString path = write("large.gif", gif(12, kLargeCell, true));
    AnimationController controller;
    Shown shown(controller);
    controller.setSpeed(4);
    {
        Held held;
        controller.load(path, 1);
        Reads::permits.release(1);
        UNTIL(controller.isActive());
        QCOMPARE(int(Reads::all), 1);
    }
    UNTIL(shown.entries.size() > 15);
    QCOMPARE(shown.problem(12), QString());
    const qint64 most = AnimationTestHooks::mostBytes;
    QVERIFY2(most > 0 && most <= 64 << 20, qPrintable(QString::number(most)));
    controller.clear();
    QVERIFY(QFile::remove(path));
}

// 64 pictures of 256 MiB each, the largest that there are. One is kept at a time.
void AnimationStreamTests::largestPictures() {
    constexpr int count = 64, side = 8192;
    AnimationTestHooks::memoryLimit = qint64(256) << 20;
    AnimationTestHooks::deadline = 60000;
    QByteArray bytes = "GIF89a" + le(side, 2) + le(side, 2) + QByteArray("\x80\0\0\0\0\0\xFF\xFF\xFF", 9);
    for (int n = 0; n < count; ++n) // one pixel each
        bytes += QByteArray("\x21\xF9\x04\0\2\0\0\0,", 9) + le(quint32(n), 2) + le(0, 2) + QByteArray("\1\0\1\0\0\2\2\x4C\1\0", 10);
    AnimationController controller;
    controller.load(write("largest.gif", bytes + ';'), 1);
    const auto comesTo = [&](int number) { return QTest::qWaitFor([&] { return controller.isActive() && controller.currentFrame() >= number; }, 90000); };
    QVERIFY(comesTo(2));
    UNTIL(controller.frameCount() == count);
    controller.pause();
    controller.jumpToFrame(count - 1);
    QVERIFY(comesTo(count - 1));
    QCOMPARE(controller.frameImage().size(), QSize(side, side));
    QCOMPARE(controller.frameCount(), count);
    QCOMPARE(controller.frameImage().pixel(count - 1, 0), 0xFFFFFFFF);
    QCOMPARE(qint64(AnimationTestHooks::mostBytes), qint64(side) * side * 4 + detail::kPictureCost);
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc >= 3 && std::strcmp(argv[1], "--fake-decoder") == 0) return fakeDecoder(argv[2]);
    if (argc >= 4 && std::strcmp(argv[1], "--slow-decoder") == 0) return slowDecoder(app.arguments().at(3));
    AnimationStreamTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "animation_stream_tests.moc"
