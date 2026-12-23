// C1A: libFuzzer target for the XMP sidecar engine: read, then rewrite with several edits. Built only with
// -DGLANCELOT_FUZZ=ON and clang, never part of ctest. Run, for example:
//   xmp_fuzz -max_len=16384 -max_total_time=60 corpus/ tests/fuzz/corpus/xmp
// It stops not only on a crash but also when an edit breaks a promise of the engine.
#include "xmp_engine.hpp"
#include <cstdlib>

using namespace glancelot::xmp;

static void require(bool kept) { if (!kept) std::abort(); }

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // A deep copy keeps the buffer exactly `size` bytes long, so ASan sees any read past it.
    const QByteArray bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    const QByteArray original(bytes.constData(), bytes.size());
    const ReadResult before = read(bytes);
    // Work in proportion to the size, whatever the document looks like.
    // Near a limit, a rejection is tried out with two edits.
    const bool tried = before.marks.flag == Flag::Reject || before.editRefusal != Refusal::None;
    require(before.work <= (tried ? 66 : 2) * qint64(bytes.size()) + (tried ? 5 : 1) * kMaxNameWork);
    require(before.marks.flag != Flag::Reject || before.editRefusal == Refusal::None);
    require((before.refusal == Refusal::None) || before.marks == Marks{});

    const Edit edits[] = {{4, {}, {}}, {{}, Flag::Reject, {}}, {{}, Flag::Pick, {}}, {0, Flag::None, QString()},
                          {{}, {}, QStringLiteral("Green")}, {{}, {}, QString()}, {5, {}, QStringLiteral("<\"&'>")}};
    for (const Edit& edit : edits) {
        const RewriteResult result = rewrite(bytes, edit);
        // The engine caught its own mistake: a result past a limit has another reason.
        require(result.refusal != Refusal::VerificationFailed);
        // What is reported as rejected can be lifted.
        if (before.marks.flag == Flag::Reject && !edit.label && edit.flag != Flag::Reject) require(result.refusal == Refusal::None);
        if (result.refusal != Refusal::None) {
            require(result.bytes.isEmpty() && !result.changed);
            continue;
        }
        require(before.refusal == Refusal::None && result.before == before.marks);
        if (!result.changed) { require(result.bytes == bytes); continue; }
        const ReadResult after = read(result.bytes);
        require(after.refusal == Refusal::None && after.marks == result.after);
        if (edit.stars) require(after.marks.flag != Flag::Reject && after.marks.stars == *edit.stars);
        if (edit.flag) require(after.marks.flag == *edit.flag);
        if (edit.label) require(after.marks.labelText == *edit.label);
        const RewriteResult again = rewrite(result.bytes, edit);
        require(again.refusal == Refusal::None && !again.changed && again.bytes == result.bytes);
    }
    const RewriteResult rejected = rewrite(bytes, {{}, Flag::Reject, {}});
    if (rejected.refusal == Refusal::None) { // the stars come back
        const RewriteResult restored = rewrite(rejected.bytes, {{}, Flag::None, {}});
        require(restored.refusal == Refusal::None && restored.after.stars == (before.marks.stars ? before.marks.stars : before.marks.starsBeforeReject));
    }
    require(bytes == original);
    return 0;
}
