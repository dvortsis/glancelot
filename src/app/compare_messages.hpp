#pragma once
// What a pane of the comparison says when its photo can't be shown (docs/contracts/COMPARE-PANES.md). What happened comes first,
// then what helps.
#include <QCoreApplication>
#include <QString>

namespace glancelot::compare_messages {
// N5 of E1B: a photo that opens alone can be one too many beside three others.
inline QString memory(int panes) {
    return panes > 2
        ? QCoreApplication::translate("Compare", "There isn't enough free memory for this photo beside the others. Remove another photo or close other programs, then try again. Two photos need less than four.")
        : QCoreApplication::translate("Compare", "There isn't enough free memory for this photo beside the other one. Close other programs, then try again.");
}
inline QString gone() {
    return QCoreApplication::translate("Compare", "This photo is no longer available. Check that it still exists, that its drive is connected and that you have permission to open it.");
}
inline QString noAnswer() {
    return QCoreApplication::translate("Compare", "Glancelot is still waiting for a drive that isn't answering. Check that the drive is connected, then try again.");
}
inline QString tooLarge(int panes) {
    return panes > 2
        ? QCoreApplication::translate("Compare", "This photo is too large to compare with three others, where each can have 16 megapixels. Compare two photos, which can have 32 each, or open it on its own.")
        : QCoreApplication::translate("Compare", "This photo is too large to compare, as each of two photos can have 32 megapixels. Open it on its own.");
}
}
