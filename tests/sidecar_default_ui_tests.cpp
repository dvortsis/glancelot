// SIDECARS through the shipped Main.qml: the .xmp files aren't tiles, so a delete, a move, a copy and a rename take those of the selected photos along
// unless the person says otherwise, with as many steps as without them. Generated files in a temporary folder, a real journal, a fake trash.
// One window for all cases.
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "ui_test_support.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include <QQmlExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <algorithm>
#include <memory>

using namespace glancelot;
using cstest::entriesIn;
using cstest::writeBytes;
using journal::OperationJournal;
namespace {
constexpr int kWait = 15000;
const QString kOnly = QStringLiteral("Only the selected files"), kWithRatings = QStringLiteral("Only the selected files, with their ratings");
struct BinTrash final : TrashBackend { // keeps the files in a folder of the test
    std::shared_ptr<QString> bin;
    explicit BinTrash(std::shared_ptr<QString> folder) : bin(std::move(folder)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QFileInfo file(assets::detail::displayPath(target.path));
        return {target.path, QFile::rename(file.filePath(), *bin + '/' + file.fileName()) ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}};
    }
};
struct Case {
    QString how;                // "delete", "move", "copy", or "double": a copy into the folder that the files are in
    QStringList files, picked;
    QString label{};            // of the first choice. Empty: there is no choice
    bool second{};              // whether the second choice is the one that is made
    QString title{}, counted{}; // what the question says
    QString choose{};           // the choice that the person makes instead
    QStringList left, there;    // what is in the two folders afterwards
    QString said{};             // the notice begins with this. Empty: there is none
};
}
Q_DECLARE_METATYPE(Case)

class SidecarDefaultUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config, root;
    std::shared_ptr<QString> bin = std::make_shared<QString>();
    std::unique_ptr<Harness> h;
    int cases = 0;

    QQuickItem* seen(const char* name) const { // each flow holds its own copy of the shared parts
        for (QQuickItem* one : namedAll(h->window, name)) if (one->isVisible()) return one;
        return nullptr;
    }
    void press(const char* name) const {
        QQuickItem* button = seen(name);
        QVERIFY2(button && button->isEnabled(), name);
        button->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Space);
    }
private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && root.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        h = std::make_unique<Harness>(std::make_unique<BinTrash>(bin));
        QVERIFY(h->window);
        h->window->resize(1280, 800);
        h->window->show();
        QVERIFY(activate(*h));
        h->object("transferFlow")->setProperty("progressDelay", 3600000); // "no dialog" can't depend on how busy the machine is
    }
    void cleanup() {
        mutation_journal::install(nullptr);
        if (!h) return;
        for (const char* name : {"deleteConfirmation", "deleteResults", "transferConfirmation", "transferResults", "renameDialog"}) { // after a failure
            QMetaObject::invokeMethod(h->object(name), "close");
            QTRY_VERIFY_WITH_TIMEOUT(!h->object(name)->property("visible").toBool(), kWait);
        }
        h->viewer.copyMoveService()->clearClipboard();
        QMetaObject::invokeMethod(h->object("deleteFlow"), "closeNotice");
    }
    void cleanupTestCase() { h.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void whatGoesAlong_data() {
        QTest::addColumn<Case>("one");
        const QStringList rated{"a.jpg", "a.xmp"}, pair{"a.CR2", "a.CR2.xmp", "a.jpg"}, shared{"a.jpg", "a.psd", "a.xmp"};
        const QStringList three{"a.jpg", "a.xmp", "b.jpg", "b.jpg.xmp", "c.jpg"}, photos{"a.jpg", "b.jpg", "c.jpg"};
        const QString file = "Move this file to the ", one = "Moved 1 item to the ";
        const auto add = [](const char* name, const Case& row) { QTest::newRow(name) << row; };
        // A question each time, which counts what the person selected.
        add("delete, no .xmp file", {.how = "delete", .files = {"a.jpg"}, .picked = {"a.jpg"}, .title = file, .counted = "1 file", .left = {}, .there = {"a.jpg"}, .said = one});
        add("delete", {.how = "delete", .files = rated, .picked = {"a.jpg"}, .label = kOnly, .second = true, .title = file, .counted = "1 file and 1 .xmp file",
                       .left = {}, .there = rated, .said = one});
        add("delete, three photos", {.how = "delete", .files = three, .picked = photos, .label = kOnly, .second = true, .title = "Move 3 items to the ", .counted = "3 files and 2 .xmp files",
                                     .left = {}, .there = three, .said = "Moved 3 items to the "});
        add("delete, without them", {.how = "delete", .files = rated, .picked = {"a.jpg"}, .label = kOnly, .second = true, .title = file, .counted = "1 file and 1 .xmp file",
                                     .choose = "assetScopeFile", .left = {"a.xmp"}, .there = {"a.jpg"}, .said = one});
        add("delete, a RAW file with its JPEG", {.how = "delete", .files = pair, .picked = {"a.CR2"}, .label = kWithRatings, .title = file, .counted = "1 file and 1 .xmp file",
                                                 .left = {"a.jpg"}, .there = {"a.CR2", "a.CR2.xmp"}, .said = one});
        add("delete, all of a RAW file", {.how = "delete", .files = pair, .picked = {"a.CR2"}, .label = kWithRatings, .title = file, .counted = "1 file and 1 .xmp file",
                                          .choose = "assetScopeAsset", .left = {}, .there = pair, .said = "Moved 3 items to the "});
        add("delete, a photo with a video", {.how = "delete", .files = {"a.jpg", "a.jpg.xmp", "a.mov", "a.xmp"}, .picked = {"a.jpg"}, .label = kWithRatings, .title = file,
                                             .counted = "1 file and 2 .xmp files", .left = {"a.mov"}, .there = {"a.jpg", "a.jpg.xmp", "a.xmp"}, .said = one});
        add("delete, another file needs it", {.how = "delete", .files = shared, .picked = {"a.jpg"}, .label = kOnly, .second = true, .title = file, .counted = "1 file",
                                              .left = {"a.psd", "a.xmp"}, .there = {"a.jpg"}, .said = one});
        // Files that are in no set.
        add("delete, a .psd file", {.how = "delete", .files = {"a.psd", "a.psd.xmp", "a.xmp"}, .picked = {"a.psd"}, .label = kOnly, .second = true, .title = file,
                                    .counted = "1 file and 2 .xmp files", .left = {}, .there = {"a.psd", "a.psd.xmp", "a.xmp"}, .said = one});
        add("delete, a .psd file beside its photo", {.how = "delete", .files = shared, .picked = {"a.psd"}, .label = kOnly, .second = true, .title = file, .counted = "1 file",
                                                     .left = rated, .there = {"a.psd"}, .said = one});
        add("delete, a video alone, without it", {.how = "delete", .files = {"a.mov", "a.xmp"}, .picked = {"a.mov"}, .label = kOnly, .second = true, .title = file,
                                                  .counted = "1 file and 1 .xmp file", .choose = "assetScopeFile", .left = {"a.xmp"}, .there = {"a.mov"}, .said = one});
        // With "Show hidden files" on, an .xmp file can be selected as well. Then it is taken as what it is.
        add("delete, the .xmp file by itself", {.how = "delete", .files = rated, .picked = {"a.xmp"}, .label = kOnly, .title = file, .counted = "1 file",
                                                .left = {"a.jpg"}, .there = {"a.xmp"}, .said = one});
        add("delete, both selected, another file needs it", {.how = "delete", .files = shared, .picked = rated, .title = "Move 2 items to the ", .counted = "2 files",
                                                             .left = {"a.psd"}, .there = rated, .said = "Moved 2 items to the "});
        // No question where nothing else belongs to the files.
        add("move", {.how = "move", .files = rated, .picked = {"a.jpg"}, .left = {}, .there = rated});
        add("move, three photos", {.how = "move", .files = three, .picked = photos, .left = {}, .there = three});
        add("move, another file needs it", {.how = "move", .files = shared, .picked = {"a.jpg"}, .left = {"a.psd", "a.xmp"}, .there = rated,
                                            .said = QStringLiteral("“a.xmp” was copied and also stays, because another file may need it.")});
        add("move, a video alone", {.how = "move", .files = {"a.mov", "a.xmp"}, .picked = {"a.mov"}, .left = {}, .there = {"a.mov", "a.xmp"}});
        add("move, a .psd file beside its photo", {.how = "move", .files = shared, .picked = {"a.psd"}, .left = rated, .there = {"a.psd", "a.xmp"},
                                                   .said = QStringLiteral("“a.xmp” was copied and also stays, because another file may need it.")});
        add("move, both selected, another file needs it", {.how = "move", .files = shared, .picked = rated, .left = {"a.psd"}, .there = rated});
        add("move, a RAW file with its JPEG", {.how = "move", .files = pair, .picked = {"a.CR2"}, .label = kWithRatings, .title = "Move this item here?",
                                               .left = {"a.jpg"}, .there = {"a.CR2", "a.CR2.xmp"}});
        add("move, the .xmp file by itself", {.how = "move", .files = rated, .picked = {"a.xmp"}, .label = kOnly, .title = "Move this item here?", .left = {"a.jpg"}, .there = {"a.xmp"}});
        add("move, a RAW file and its JPEG share it", {.how = "move", .files = {"a.CR2", "a.jpg", "a.xmp"}, .picked = {"a.CR2"}, .label = kWithRatings, .title = "Move this item here?",
                                                       .left = {"a.jpg", "a.xmp"}, .there = {"a.CR2", "a.xmp"}});
        {   // More than the plan lists by name, and the last one is the one that stays.
            Case many{.how = "move", .left = {"z.psd", "z.xmp"}, .said = QStringLiteral("“z.xmp” was copied and also stays, because another file may need it.")};
            for (int i = 0; i < 300; ++i) {
                const QString photo = i < 299 ? QString("p%1").arg(i, 3, 10, QLatin1Char('0')) : QString("z");
                many.picked << photo + ".jpg";
                many.there << photo + ".jpg" << photo + ".xmp";
            }
            many.files = many.there + QStringList{"z.psd"};
            add("move, 300 photos, another file needs the last one", many);
        }
        add("copy", {.how = "copy", .files = rated, .picked = {"a.jpg"}, .left = rated, .there = rated});
        add("copy, three photos", {.how = "copy", .files = three, .picked = photos, .left = three, .there = three});
        add("copy, a RAW file with its JPEG", {.how = "copy", .files = pair, .picked = {"a.CR2"}, .label = kWithRatings, .title = "Copy this item here?",
                                               .left = pair, .there = {"a.CR2", "a.CR2.xmp"}});
        add("copy, only the JPEG has one", {.how = "copy", .files = {"a.CR2", "a.jpg", "a.jpg.xmp"}, .picked = {"a.CR2"}, .label = kOnly, .title = "Copy this item here?",
                                            .left = {"a.CR2", "a.jpg", "a.jpg.xmp"}, .there = {"a.CR2"}});
        add("copy, a video alone", {.how = "copy", .files = {"a.mov", "a.mov.xmp"}, .picked = {"a.mov"}, .left = {"a.mov", "a.mov.xmp"}, .there = {"a.mov", "a.mov.xmp"}});
        add("copy a .psd file into its own folder", {.how = "double", .files = {"a.psd", "a.psd.xmp"}, .picked = {"a.psd"},
                                                     .left = {"a (2).psd", "a (2).psd.xmp", "a.psd", "a.psd.xmp"}, .there = {}});
        add("copy into its own folder", {.how = "double", .files = rated, .picked = {"a.jpg"}, .left = {"a (2).jpg", "a (2).xmp", "a.jpg", "a.xmp"}, .there = {}});
    }
    void whatGoesAlong() {
        QFETCH(Case, one);
        const QString work = root.filePath(QString("case%1").arg(++cases)), from = work + "/from", to = work + "/to";
        QVERIFY(QDir().mkpath(from) && QDir().mkpath(to));
        *bin = to;
        for (const QString& name : one.files) QVERIFY(writeBytes(from + '/' + name, name.toUtf8()));
        const std::shared_ptr<OperationJournal> journal = OperationJournal::open(work + "/journal", nullptr);
        QVERIFY(journal);
        mutation_journal::install(mutation_journal::adapt(journal, work + "/journal"));
        QStringList paths;
        for (const QString& name : one.picked) paths << from + '/' + name;

        const bool trash = one.how == "delete", move = one.how == "move";
        QObject* flow = h->object(trash ? "deleteFlow" : "transferFlow");
        QObject* dialog = h->object(trash ? "deleteConfirmation" : "transferConfirmation");
        QSignalSpy shown(dialog, SIGNAL(visibleChanged()));
        QSignalSpy trashed(&h->fileOperations, &FileOperationService::finished), pasted(h->viewer.copyMoveService(), &CopyMoveService::batchFinished);
        if (trash) QVERIFY(QMetaObject::invokeMethod(flow, "request", Q_ARG(QVariant, paths), Q_ARG(QVariant, QString("grid")), Q_ARG(QVariant, from)));
        else {
            QVERIFY(QMetaObject::invokeMethod(flow, move ? "markCut" : "markCopy", Q_ARG(QVariant, paths)));
            QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, one.how == "double" ? from : to)));
        }
        const bool asks = !one.title.isEmpty();
        if (asks) {
            QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm", kWait);
            QQuickItem* first = seen("assetScopeFile");
            QCOMPARE(first ? first->property("text").toString() : QString(), one.label);
            if (first) {
                QCOMPARE(first->property("checked").toBool(), !one.second);
                QCOMPARE(seen("assetScopeAsset")->property("checked").toBool(), one.second);
            }
            QVERIFY2(dialog->property("title").toString().startsWith(one.title), qPrintable(dialog->property("title").toString()));
            if (trash) QCOMPARE(seen("deleteScope")->property("text").toString(), one.counted);
            if (!one.choose.isEmpty()) {
                press(qPrintable(one.choose)); if (QTest::currentTestFailed()) return;
                QTRY_VERIFY_WITH_TIMEOUT(flow->property("summary").toMap()["scope"].toString() == (one.second ? "file" : "asset") && !flow->property("replanning").toBool(), kWait);
                QCOMPARE(seen("assetScopeFile")->property("checked").toBool(), one.second);
            }
            press(trash ? "deleteConfirm" : "transferConfirm"); if (QTest::currentTestFailed()) return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(trashed.size() + pasted.size() == 1 && copy_safety::sweepsPendingForTesting == 0, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        QCOMPARE(shown.size(), asks ? 2 : 0);          // opened and closed once, or never
        QVERIFY(!h->object("deleteResults")->property("visible").toBool() && !h->object("transferResults")->property("visible").toBool());
        const QString notice = h->object("deleteFlow")->property("shownNotice").toString();
        QVERIFY2(one.said.isEmpty() ? notice.isEmpty() : notice.startsWith(one.said), qPrintable(notice));
        QCOMPARE(entriesIn(from), one.left);
        QCOMPARE(entriesIn(to), one.there);
        for (const QString& folder : {from, to}) for (const QString& name : entriesIn(folder)) {
            QFile file(folder + '/' + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(file.readAll()), QString(name).remove(" (2)"));
        }

        // The journal has one operation with each file that went, and says of each what was done with it.
        const auto operations = journal->list(10);
        QCOMPARE(operations.size(), std::size_t(1));
        QCOMPARE(operations[0].state, journal::State::Completed);
        QCOMPARE(operations[0].header.kind, trash ? journal::Kind::Trash : move ? journal::Kind::Move : journal::Kind::Copy);
        QCOMPARE(operations[0].header.scope, QString(one.choose.isEmpty() ? "sidecars" : one.second ? "file" : "asset"));
        QStringList recorded;
        for (quint32 first = 0;;) {                    // a page has at most kMaxIntentBatch items
            const auto page = journal->items(operations[0].id, first, journal::kMaxIntentBatch, nullptr);
            if (page.empty()) break;
            for (const auto& item : page) {
                QVERIFY(item.outcome);
                if (item.outcome->outcome != journal::Outcome::Done) continue;
                const QString name = QFileInfo(item.intent.source.path).fileName();
                recorded << name;
                if (move) QCOMPARE(item.intent.kind, one.left.contains(name) ? journal::Kind::Copy : journal::Kind::Move);
            }
            first = page.back().intent.index + 1;
        }
        recorded.sort();
        QCOMPARE(recorded, one.how == "double" ? one.files : one.there);
    }
    // The .xmp file would also be read for a photo that is there. Nothing is chosen at first, so no key decides it.
    void aPhotoOfTheSameNameIsThere_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<QString>("choose");
        QTest::addColumn<QString>("late");         // comes right before the button is pressed
        QTest::addColumn<QString>("becomes");      // the new name that is shown
        QTest::addColumn<QStringList>("left");
        QTest::addColumn<QStringList>("there");
        const QStringList rated{"a.jpg", "a.xmp"}, together{"a.CR2", "a.jpg", "a.xmp"}, numbered{"a (2).jpg", "a (2).xmp", "a.CR2"}, none{};
        QTest::newRow("the same photo, moved") << true << "transferShare" << "" << "" << none << together;
        QTest::newRow("the same photo, copied") << false << "transferShare" << "" << "" << rated << together;
        QTest::newRow("different photos, moved") << true << "transferKeepBoth" << "" << "as a (2).jpg" << none << numbered;
        QTest::newRow("different photos, copied") << false << "transferKeepBoth" << "" << "as a (2).jpg" << rated << numbered;
        QTest::newRow("skip") << true << "transferSkip" << "" << "" << rated << QStringList{"a.CR2"};
        QTest::newRow("another one comes later") << true << "transferShare" << "a.psd" << "" << rated << QStringList{"a.CR2", "a.psd"};
    }
    void aPhotoOfTheSameNameIsThere() {
        QFETCH(bool, move); QFETCH(QString, choose); QFETCH(QString, late); QFETCH(QString, becomes); QFETCH(QStringList, left); QFETCH(QStringList, there);
        const QString work = root.filePath(QString("case%1").arg(++cases)), from = work + "/from", to = work + "/to";
        QVERIFY(QDir().mkpath(from) && QDir().mkpath(to));
        for (const char* name : {"/from/a.jpg", "/from/a.xmp", "/to/a.CR2"}) QVERIFY(writeBytes(work + name, name));
        const std::shared_ptr<OperationJournal> journal = OperationJournal::open(work + "/journal", nullptr);
        QVERIFY(journal);
        mutation_journal::install(mutation_journal::adapt(journal, work + "/journal"));
        QObject* flow = h->object("transferFlow");
        QObject* dialog = h->object("transferConfirmation");
        QSignalSpy pasted(h->viewer.copyMoveService(), &CopyMoveService::batchFinished);
        QVERIFY(QMetaObject::invokeMethod(flow, move ? "markCut" : "markCopy", Q_ARG(QVariant, QStringList{from + "/a.jpg"})));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, to)));
        QTRY_VERIFY_WITH_TIMEOUT((dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm") || !pasted.isEmpty(), kWait);
        QVERIFY2(pasted.isEmpty(), "it didn't ask");
        QCOMPARE(seen("transferCollisionText")->property("text").toString(), QStringLiteral("“a.CR2” is already in this folder."));
        const QMap<QString, QString> choices{{"transferShare", "Same photo: share the ratings"}, {"transferKeepBoth", "Different photos: give new names"}, {"transferSkip", "Skip"}};
        for (auto one = choices.begin(); one != choices.end(); ++one) {
            QQuickItem* choice = seen(qPrintable(one.key()));
            QVERIFY(choice);
            QCOMPARE(choice->property("text").toString(), one.value());
            QVERIFY(!choice->property("checked").toBool());
        }
        QVERIFY(!seen("transferConfirm")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(seen("transferCancel")->hasActiveFocus(), kWait);
        for (int i = 0; i < 16 && !seen("transferShare")->hasActiveFocus(); ++i) QTest::keyClick(h->window, Qt::Key_Tab);
        QVERIFY(seen("transferShare")->hasActiveFocus()); // the keyboard reaches the choices
        QTest::keyClick(h->window, Qt::Key_Return);
        QVERIFY(!seen("transferShare")->property("checked").toBool() && dialog->property("visible").toBool() && !seen("transferConfirm")->isEnabled());
        press(qPrintable(choose)); if (QTest::currentTestFailed()) return;
        QVERIFY(seen("transferConfirm")->isEnabled());
        for (auto one = choices.begin(); one != choices.end(); ++one) QCOMPARE(seen(qPrintable(one.key()))->property("checked").toBool(), one.key() == choose);
        QCOMPARE(seen("transferRenamedTo") ? seen("transferRenamedTo")->property("text").toString() : QString(), becomes);
        if (!late.isEmpty()) QVERIFY(writeBytes(to + '/' + late, "late"));
        press("transferConfirm"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(pasted.size() == 1 && copy_safety::sweepsPendingForTesting == 0, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        QCOMPARE(entriesIn(from), left);
        QCOMPARE(entriesIn(to), there);
        QCOMPARE(h->object("transferResults")->property("visible").toBool(), !late.isEmpty());
        if (late.isEmpty()) return;
        QVariant said;
        QVERIFY(QMetaObject::invokeMethod(flow, "failureText", Q_RETURN_ARG(QVariant, said), Q_ARG(QVariant, QString("DestinationShares: " + late)), Q_ARG(QVariant, QString())));
        bool isSaid = false;
        QList<QQuickItem*> all = namedAll(h->window, "transferFailures");
        while (!all.isEmpty() && !isSaid) {
            QQuickItem* one = all.takeFirst();
            isSaid = one->isVisible() && one->property("text").toString() == said.toString();
            all << one->childItems();
        }
        QVERIFY2(isSaid && said.toString().startsWith(QStringLiteral("Skipped, because “a.psd” came into the folder after you confirmed")), qPrintable(said.toString()));
    }
    // One question at most, which says what is there. "Same photo" keeps every name.
    void theQuestionSaysWhatIsThere_data() {
        QTest::addColumn<QStringList>("files");    // below the folder of the test; "to" is where they go
        QTest::addColumn<QStringList>("before");   // pasted first, which asks nothing
        QTest::addColumn<QStringList>("rated");    // .xmp files that come to "to" after that
        QTest::addColumn<QStringList>("picked");
        QTest::addColumn<QString>("says");         // empty: no question
        QTest::addColumn<QStringList>("there");
        const QStringList none{}, together{"a.CR2", "a.jpg", "a.xmp"}, both{"a.CR2", "a.jpg", "a.xmp", "b.CR2", "b.jpg", "b.xmp"};
        QTest::newRow("the ratings of a photo") << QStringList{"from/a.jpg", "to/a.CR2", "to/a.xmp"} << none << none << QStringList{"from/a.jpg"}
            << QStringLiteral("“a.xmp”, the ratings of “a.CR2”, is already in this folder.") << together;
        QTest::newRow("ratings that no photo uses") << QStringList{"from/a.jpg", "to/a.xmp"} << none << none << QStringList{"from/a.jpg"}
            << QStringLiteral("“a.xmp” is already in this folder.") << QStringList{"a.jpg", "a.xmp"};
        QTest::newRow("it brings its own of the other kind") << QStringList{"from/a.jpg", "from/a.jpg.xmp", "to/a.CR2", "to/a.xmp"} << none << none << QStringList{"from/a.jpg"}
            << QStringLiteral("“a.xmp”, the ratings of “a.CR2”, is already in this folder.") << QStringList{"a.CR2", "a.jpg", "a.jpg.xmp", "a.xmp"};
        QTest::newRow("the ratings of two photos") << QStringList{"from/a.jpg", "from/b.jpg", "to/a.CR2", "to/a.xmp", "to/b.CR2", "to/b.xmp"} << none << none << QStringList{"from/a.jpg", "from/b.jpg"}
            << QStringLiteral("Files with the same name are already in this folder, such as “a.CR2”.") << both;
        QTest::newRow("two folders") << QStringList{"from/a.jpg", "from/a.xmp", "card/a.CR2"} << none << none << QStringList{"from/a.jpg", "card/a.CR2"}
            << QStringLiteral("“a.jpg” and “a.CR2” are from different folders and have the same name.") << together;
        QTest::newRow("two folders, two photos") << QStringList{"from/a.jpg", "from/a.xmp", "from/b.jpg", "from/b.xmp", "card/a.CR2", "card/b.CR2"} << none << none
            << QStringList{"from/a.jpg", "from/b.jpg", "card/a.CR2", "card/b.CR2"}
            << QStringLiteral("Files from different folders have the same name, such as “a.jpg” and “a.CR2”.") << both;
        QTest::newRow("a RAW file, and its JPEG later") << QStringList{"from/a.CR2", "from/a.jpg"} << QStringList{"from/a.CR2"} << QStringList{"a.xmp"} << QStringList{"from/a.jpg"}
            << QStringLiteral("“a.xmp”, the ratings of “a.CR2”, is already in this folder.") << together;
        QTest::newRow("all of a card") << QStringList{"from/a.jpg", "from/a.xmp", "from/b.jpg", "from/b.jpg.xmp", "from/c.mov", "from/d.jpg"} << none << none
            << QStringList{"from/a.jpg", "from/b.jpg", "from/c.mov", "from/d.jpg"} << "" << QStringList{"a.jpg", "a.xmp", "b.jpg", "b.jpg.xmp", "c.mov", "d.jpg"};
    }
    void theQuestionSaysWhatIsThere() {
        QFETCH(QStringList, files); QFETCH(QStringList, before); QFETCH(QStringList, rated); QFETCH(QStringList, picked); QFETCH(QString, says); QFETCH(QStringList, there);
        const QString work = root.filePath(QString("case%1").arg(++cases));
        QVERIFY(QDir().mkpath(work + "/to"));
        for (const QString& name : files) QVERIFY(QDir().mkpath(QFileInfo(work + '/' + name).path()) && writeBytes(work + '/' + name, name.toUtf8()));
        const std::shared_ptr<OperationJournal> journal = OperationJournal::open(work + "/journal", nullptr);
        QVERIFY(journal);
        mutation_journal::install(mutation_journal::adapt(journal, work + "/journal"));
        QObject* flow = h->object("transferFlow");
        QObject* dialog = h->object("transferConfirmation");
        QSignalSpy shown(dialog, SIGNAL(visibleChanged())), pasted(h->viewer.copyMoveService(), &CopyMoveService::batchFinished);
        const auto paste = [&](const QStringList& names) {
            QStringList paths;
            for (const QString& name : names) paths << work + '/' + name;
            return QMetaObject::invokeMethod(flow, "markCopy", Q_ARG(QVariant, paths)) && QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, QString(work + "/to")));
        };
        // A JPEG that isn't taken along is a choice of its own, so the first step takes it as it is offered: the files that were picked.
        int batches = 0;
        if (!before.isEmpty()) {
            QVERIFY(paste(before));
            QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm", kWait);
            QVERIFY(!seen("transferCollisionText"));
            press("transferConfirm"); if (QTest::currentTestFailed()) return;
            QTRY_VERIFY_WITH_TIMEOUT(pasted.size() == 1 && !dialog->property("visible").toBool() && copy_safety::sweepsPendingForTesting == 0, 30000);
            batches = 1;
            shown.clear();
        }
        for (const QString& name : rated) QVERIFY(writeBytes(work + "/to/" + name, "rated"));
        QVERIFY(paste(picked));
        QTRY_VERIFY_WITH_TIMEOUT((dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm") || pasted.size() > batches, kWait);
        QCOMPARE(pasted.size() > batches, says.isEmpty());
        if (!says.isEmpty()) {
            QQuickItem* text = seen("transferCollisionText"); // the JPEG of a RAW file is a question of its own
            QVERIFY2(text, "it didn't ask");
            QCOMPARE(text->property("text").toString(), says);
            QVERIFY(!seen("transferConfirm")->isEnabled());
            press("transferShare"); if (QTest::currentTestFailed()) return;
            press("transferConfirm"); if (QTest::currentTestFailed()) return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(pasted.size() == batches + 1 && copy_safety::sweepsPendingForTesting == 0, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        if (!says.isEmpty()) QCOMPARE(shown.size(), 2); // opened and closed once
        QVERIFY(!h->object("transferResults")->property("visible").toBool());
        QCOMPARE(entriesIn(work + "/to"), there);
    }
    // The results say of a file that stayed what came while the question was open.
    void whatCameLaterIsNamed() {
        const QMap<QString, QString> said{
            {"DestinationShares: a.xmp", QStringLiteral("Skipped, because “a.xmp” came into the folder after you confirmed, and the file would show those ratings. Paste again to choose.")},
            {"DestinationShares: a.CR2", QStringLiteral("Skipped, because “a.CR2” came into the folder after you confirmed, and the two would share their ratings. Paste again to choose.")}};
        QObject* flow = h->object("transferFlow");
        const auto back = qScopeGuard([flow] { flow->setProperty("resultIsMove", false); });
        for (const bool move : {false, true}) for (auto one = said.begin(); one != said.end(); ++one) { // a cut is used up, so it takes another one
            flow->setProperty("resultIsMove", move);
            QVariant text;
            QVERIFY(QMetaObject::invokeMethod(flow, "failureText", Q_RETURN_ARG(QVariant, text), Q_ARG(QVariant, one.key()), Q_ARG(QVariant, QString())));
            QCOMPARE(text.toString(), move ? QString(one.value()).replace("Paste again", "Cut it and paste again") : one.value());
        }
    }
    // One line says who shares ratings under the new name. One that came after that line isn't shared without a word, and the next press is the answer.
    void aRenameSaysWhoSharesTheRatings_data() {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QString>("late");
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("failure");
        QTest::newRow("another photo") << QStringList{"a.jpg", "a.xmp", "b.CR2"} << "" << QStringLiteral("“b.CR2” will share these ratings.") << "";
        QTest::newRow("another photo's ratings") << QStringList{"a.jpg", "b.CR2", "b.xmp"} << "" << QStringLiteral("“b.jpg” will show the ratings of “b.xmp”.") << "";
        QTest::newRow("another photo's ratings, beside its own") << QStringList{"a.jpg", "a.xmp", "b.jpg.xmp"} << "" << QStringLiteral("“b.jpg” will show the ratings of “b.jpg.xmp”.") << "";
        QTest::newRow("nobody") << QStringList{"a.jpg", "a.xmp", "c.CR2"} << "" << "" << "";
        QTest::newRow("one that comes later") << QStringList{"a.jpg", "a.xmp"} << "b.CR2" << "" << QStringLiteral("It wasn't renamed, because “b.CR2” has come into this folder");
    }
    void aRenameSaysWhoSharesTheRatings() {
        QFETCH(QStringList, files); QFETCH(QString, late); QFETCH(QString, line); QFETCH(QString, failure);
        const QString work = root.filePath(QString("case%1").arg(++cases));
        QVERIFY(QDir().mkpath(work));
        for (const QString& name : files) QVERIFY(writeBytes(work + '/' + name, name.toUtf8()));
        QObject* flow = h->object("renameFlow");
        QObject* dialog = h->object("renameDialog");
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, work + "/a.jpg")));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && seen("renameField"), kWait);
        seen("renameField")->setProperty("text", "b.jpg");
        QTRY_VERIFY_WITH_TIMEOUT(flow->property("renamePlanCurrent").toBool() && flow->property("renamePlan").toMap()["newName"].toString() == "b.jpg", kWait);
        QCOMPARE(seen("renameSharing") ? seen("renameSharing")->property("text").toString() : QString(), line);
        QVERIFY(seen("renameConfirm")->isEnabled());  // nothing is asked
        if (!late.isEmpty()) {
            QVERIFY(writeBytes(work + '/' + late, "late"));
            press("renameConfirm"); if (QTest::currentTestFailed()) return;
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("renameFailure").toString().startsWith(failure), kWait);
            QCOMPARE(entriesIn(work), files + QStringList{late});
            QTRY_VERIFY_WITH_TIMEOUT(seen("renameConfirm")->isEnabled(), kWait);
        }
        press("renameConfirm"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        QVERIFY(QFile::exists(work + "/b.jpg") && !QFile::exists(work + "/a.jpg"));
    }
    // One dialog, as without .xmp files. "a.jpg" and so on is also what is in the file of that name.
    void aRenameTakesThem_data() {
        QTest::addColumn<QStringList>("files");    // the first one is renamed
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QStringList>("labels");   // the two choices. Empty: there are none
        QTest::addColumn<bool>("second");          // which of them is the one that is made
        QTest::addColumn<QString>("shows");        // below the names of the files
        QTest::addColumn<QString>("says");         // why it can't be renamed with them
        QTest::addColumn<bool>("without");         // the person chooses the file alone
        QTest::addColumn<QStringList>("after");    // "new name: old name"
        const QStringList rated{"a.jpg", "a.xmp"}, none{};
        const QStringList only{"Rename only this file", "Rename this file, with its ratings"}, more{"Rename only this file, with its ratings", "Rename every file in the set"};
        const QString taken = QStringLiteral("The .xmp file with the ratings would be called “b.xmp”, and that name is taken. Choose another name.");
        QTest::newRow("no .xmp file") << QStringList{"a.jpg"} << "b.jpg" << none << false << "" << "" << false << QStringList{"b.jpg: a.jpg"};
        QTest::newRow("its .xmp file") << rated << "b.jpg" << only << true << "Would become b.xmp" << "" << false << QStringList{"b.jpg: a.jpg", "b.xmp: a.xmp"};
        QTest::newRow("both styles") << QStringList{"a.CR2", "a.CR2.xmp", "a.xmp"} << "b.CR2" << only << true << "Would become b.CR2.xmp" << "" << false
            << QStringList{"b.CR2: a.CR2", "b.CR2.xmp: a.CR2.xmp", "b.xmp: a.xmp"};
        QTest::newRow("without it") << rated << "b.jpg" << only << true << "Would become b.xmp" << "" << true << QStringList{"a.xmp: a.xmp", "b.jpg: a.jpg"};
        QTest::newRow("only other letters") << rated << "A.jpg" << only << true << "Would become A.xmp" << "" << false << QStringList{"A.jpg: a.jpg", "A.xmp: a.xmp"};
        QTest::newRow("a .psd file") << QStringList{"a.psd", "a.psd.xmp"} << "b.psd" << only << true << "Would become b.psd.xmp" << "" << false << QStringList{"b.psd: a.psd", "b.psd.xmp: a.psd.xmp"};
        QTest::newRow("another file needs it") << QStringList{"a.jpg", "a.psd", "a.xmp"} << "b.jpg" << only << true
            << QStringLiteral("Would become b.xmp\nA copy of it goes along. It also stays, because “a.psd” may need it.") << "" << false
            << QStringList{"a.psd: a.psd", "a.xmp: a.xmp", "b.jpg: a.jpg", "b.xmp: a.xmp"};
        QTest::newRow("a RAW file with its JPEG") << QStringList{"a.CR2", "a.CR2.xmp", "a.jpg"} << "b.CR2" << more << false << "Would become b.CR2.xmp" << "" << false
            << QStringList{"a.jpg: a.jpg", "b.CR2: a.CR2", "b.CR2.xmp: a.CR2.xmp"};
        QTest::newRow("a RAW file with its JPEG, no .xmp file") << QStringList{"a.CR2", "a.jpg"} << "b.CR2" << QStringList{"Rename only this file", "Rename every file in the set"} << false
            << "Keeps its name" << "" << false << QStringList{"a.jpg: a.jpg", "b.CR2: a.CR2"};
        QTest::newRow("the name is taken") << QStringList{"a.jpg", "a.xmp", "b.xmp"} << "b.jpg" << only << true << "" << taken << false
            << QStringList{"a.jpg: a.jpg", "a.xmp: a.xmp", "b.xmp: b.xmp"};
        QTest::newRow("the name is taken, and it stays") << QStringList{"a.jpg", "a.xmp", "b.xmp"} << "b.jpg" << only << true << "" << taken << true
            << QStringList{"a.xmp: a.xmp", "b.jpg: a.jpg", "b.xmp: b.xmp"};
    }
    void aRenameTakesThem() {
        QFETCH(QStringList, files); QFETCH(QString, typed); QFETCH(QStringList, labels); QFETCH(bool, second);
        QFETCH(QString, shows); QFETCH(QString, says); QFETCH(bool, without); QFETCH(QStringList, after);
        const QString work = root.filePath(QString("case%1").arg(++cases));
        QVERIFY(QDir().mkpath(work));
        for (const QString& name : files) QVERIFY(writeBytes(work + '/' + name, name.toUtf8()));
        QObject* flow = h->object("renameFlow");
        QObject* dialog = h->object("renameDialog");
        QSignalSpy shown(dialog, SIGNAL(visibleChanged())), named(h->viewer.mutationService(), &MutationService::pathRenamed);
        const auto plan = [&] { return flow->property("renamePlan").toMap(); };
        const auto planned = [&] { return flow->property("renamePlanCurrent").toBool() && plan()["newName"].toString() == typed; }; // for what is in the field
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, work + '/' + files[0])));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && seen("renameField"), kWait);
        seen("renameField")->setProperty("text", typed);
        QTRY_VERIFY_WITH_TIMEOUT(planned(), kWait);
        QCOMPARE(plan()["scope"].toString(), QString("sidecars"));
        QCOMPARE(seen("assetScopeFile") != nullptr, !labels.isEmpty());
        if (!labels.isEmpty()) {
            QCOMPARE(seen("assetScopeFile")->property("text").toString(), labels[0]);
            QCOMPARE(seen("assetScopeAsset")->property("text").toString(), labels[1]);
            QCOMPARE(seen("assetScopeFile")->property("checked").toBool(), !second);
            QCOMPARE(seen("assetScopeAsset")->property("checked").toBool(), second);
        }
        if (!shows.isEmpty()) {
            const auto isThere = [&] {
                QList<QQuickItem*> all{seen("assetCompanionList")};
                while (!all.isEmpty()) {
                    QQuickItem* one = all.takeFirst();
                    if (!one) continue;
                    if (one->isVisible() && one->property("text").toString() == shows) return true;
                    all << one->childItems();
                }
                return false;
            };
            QTRY_VERIFY_WITH_TIMEOUT(isThere(), kWait);
        }
        QTRY_COMPARE_WITH_TIMEOUT(seen("renameConfirm")->isEnabled(), says.isEmpty(), kWait);
        QCOMPARE(seen("renameError") ? seen("renameError")->property("text").toString() : QString(), says);
        if (!says.isEmpty()) {
            seen("renameField")->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(h->window, Qt::Key_Return);   // does nothing either
            QVERIFY(!flow->property("renameBusy").toBool() && flow->property("renameFailure").toString().isEmpty());
        }
        if (without) {
            press(second ? "assetScopeFile" : "assetScopeAsset"); if (QTest::currentTestFailed()) return;
            QTRY_VERIFY_WITH_TIMEOUT(planned(), kWait);
            QCOMPARE(plan()["scope"].toString(), QString("file"));
            QTRY_VERIFY_WITH_TIMEOUT(seen("renameConfirm")->isEnabled() && !seen("renameError"), kWait);
        }
        const bool renames = says.isEmpty() || without;
        press(renames ? "renameConfirm" : "renameCancel"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        QCOMPARE(shown.size(), 2);                     // opened and closed once
        QCOMPARE(named.size(), renames ? 1 : 0);
        QVERIFY(h->object("deleteFlow")->property("shownNotice").toString().isEmpty());
        QStringList now;
        for (const QString& name : entriesIn(work)) {
            QFile file(work + '/' + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            now << name + ": " + QString::fromUtf8(file.readAll());
        }
        QCOMPARE(now, after);
    }
    // Stopped right after a photo went, so its .xmp file is still where it was. The service says nothing of what it didn't begin.
    void aStopBetweenTheTwoIsSaid_data() {
        QTest::addColumn<bool>("photoWent");
        QTest::addColumn<bool>("shared");
        QTest::newRow("after the photo") << true << false;
        QTest::newRow("after the photo, and another file needs the other") << true << true;
        QTest::newRow("before the photo") << false << false;
    }
    void aStopBetweenTheTwoIsSaid() {
        QFETCH(bool, photoWent);
        QFETCH(bool, shared);
        const QString work = root.filePath(QString("case%1").arg(++cases)), photo = work + "/a.jpg", ratings = work + "/a.xmp";
        QVariantMap along{{"path", ratings}, {"name", "a.xmp"}, {"alongside", true}, {"requestedBy", photo}, {"copied", shared}};
        if (shared) along.insert("neededBy", "a.psd");
        QObject* flow = h->object("transferFlow");
        QObject* results = h->object("transferResults");
        QQmlExpression(qmlContext(flow), flow, "failures = []; warnings = []").evaluate(); // as when a batch starts
        flow->setProperty("batchRows", QVariantList{QVariantMap{{"path", photo}, {"name", "a.jpg"}}, along});
        flow->setProperty("batchItems", QVariantMap{{photo, true}});
        flow->setProperty("batchTotal", 1);
        flow->setProperty("transferredCount", 0);
        flow->setProperty("resultIsMove", true);
        flow->setProperty("noQuestion", true);
        flow->setProperty("awaitingBatch", true);
        auto* service = h->viewer.copyMoveService();
        if (photoWent) emit service->itemFinished(photo, work + "/to/a.jpg", true, QString());
        emit service->batchFinished(1, photoWent ? 1 : 0, 0);
        QVERIFY(!flow->property("awaitingBatch").toBool());
        QVERIFY(h->object("deleteFlow")->property("shownNotice").toString().isEmpty()); // no word of a copy
        QCOMPARE(results->property("visible").toBool(), photoWent);
        const QVariantList rows = flow->property("results").toList();
        QCOMPARE(rows.size(), photoWent ? 1 : 0);
        if (!photoWent) return;
        QCOMPARE(rows[0].toMap()["name"].toString(), QString("a.xmp"));
        QTRY_VERIFY_WITH_TIMEOUT(seen("transferResultState") && seen("transferResultState")->isVisible(), kWait);
        QVariant text;
        QVERIFY(QMetaObject::invokeMethod(flow, "failureText", Q_RETURN_ARG(QVariant, text), Q_ARG(QVariant, rows[0].toMap()["error"]), Q_ARG(QVariant, QVariant(QString()))));
        QCOMPARE(text.toString(), QString("Stopped before it finished. The original is unchanged."));
    }
};

QTEST_MAIN(SidecarDefaultUiTests)
#include "sidecar_default_ui_tests.moc"
