#pragma once
#include "glancelot/asset_group.hpp" // Member, GroupingSnapshot: types only, nothing to link
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <vector>

// The XMP sidecar engine (C1A, META-05): bytes in, bytes out. It opens and writes no file, keeps no global state and needs
// Qt Core only, so a worker process can link it alone. Sidecars arrive with photos and are untrusted; run it in the worker.
//
// An edit replaces only the bytes of the values it changes. QXmlStreamReader decides what is well-formed and what every name
// means, and each result is parsed again and compared with the original before it is returned.
namespace glancelot::xmp {
// DEP-01's limits. A document at a limit is read; one past it is refused.
inline constexpr qsizetype kMaxBytes = 8 * 1024 * 1024;
inline constexpr int kMaxDepth = 64;                       // the root element is at depth 1
inline constexpr int kMaxElements = 200000;
inline constexpr int kMaxAttributes = 256;                 // per element, namespace declarations included
inline constexpr qsizetype kMaxValueBytes = 1024 * 1024;   // one attribute value, or the text between two tags, as written
// Added to DEP-01 with C1A. Without them, a small document could keep the parser and this engine busy for minutes.
inline constexpr qsizetype kMaxNameBytes = 256;            // the name of an element, an attribute or a namespace
// Comparisons of names that a document makes the parser do: for each element, the namespaces in scope times the names to
// look up, and every two of its attributes, which must not have the same name.
inline constexpr qint64 kMaxNameWork = qint64(1) << 23;
inline constexpr qsizetype kMaxLabelLength = 256;          // a label this engine writes

enum class Refusal : std::uint8_t {
    None,
    Cancelled,
    TooLarge, TooDeep, TooManyElements, TooManyAttributes, ValueTooLong, NameTooLong, TooComplex,
    Doctype,                // any DOCTYPE
    Entity,                 // a reference to anything but the five entities XML itself defines
    ProcessingInstruction,  // anything but xpacket outside the root element
    Encoding,               // UTF-16, UTF-32, or a declaration that names anything but UTF-8
    InvalidText,            // not valid UTF-8, or characters XML does not allow
    Malformed,              // not well-formed XML; a file that was cut off ends here
    NotXmp,                 // well-formed, without an rdf:RDF
    SeveralSubjects,        // edit only: the descriptions are about different resources
    UnsupportedForm,        // edit only: a value to change has qualifiers, children or comments that would be lost, or there
                            // are two rdf:RDF
    NearLimit,              // edit only: a rejection here couldn't be ended without going past a limit
    InvalidEdit,            // the request itself is not possible
    VerificationFailed,     // the result was not what was asked for; nothing is returned. A defect in this engine, as far as is
                            // known: a result past a limit is refused with that limit's reason
};
const char* refusalName(Refusal refusal); // a stable name for logs and the worker protocol, never shown to the user

enum class Flag : std::uint8_t { None, Pick, Reject };
// The default English names of Lightroom, Capture One and darktable. Every other text is Custom and is kept as it is.
enum class Label : std::uint8_t { None, Red, Orange, Yellow, Green, Blue, Pink, Purple, Custom };
QString labelText(Label label); // empty for None and Custom
Label labelFromText(const QString& text);

struct Marks {
    int stars{};               // 0 to 5
    Flag flag{Flag::None};
    int starsBeforeReject{};   // while a rejection by rating -1 hides them and the file still knows them, else 0
    Label label{Label::None};
    QString labelText;         // as the file has it, also for the known names
    // Rejected, and yet rated: Lightroom keeps the stars of a rejected photo, and a photo rejected here looks the same after
    // a program that drops our property has rated it. Deleting rejected photos has to leave these out unless the user
    // includes them.
    bool rejectedWithStars() const { return flag == Flag::Reject && stars > 0; }
    bool operator==(const Marks&) const = default;
};
struct ReadResult {
    Refusal refusal{Refusal::None};
    Marks marks;
    // Whether the sidecar says anything about each mark. If not, metadata inside the photo may still apply.
    bool hasStars{}, hasFlag{}, hasLabel{};
    bool starsUnknown{};       // a rejection that doesn't say which stars it hides: another program's rating of -1, or one of ours made
                               // with Edit::starsUnknown. `marks` has none then
    bool conflicting{};        // the file holds one mark twice with different values, of which `marks` has the first,
                               // or marks that contradict each other about a rejection, which then doesn't count, or
                               // a rejection that rewrite() couldn't end, which doesn't count either, or two subjects
    // Known before the user tries: why rewrite() would refuse every edit of this file, or, if it has the marks of a
    // rejection, an edit that ends it. So with Flag::Reject this is always None.
    Refusal editRefusal{Refusal::None};
    qint64 work{};             // bytes looked at and names compared, for tests and logs. It stays in proportion to the size
};
// An empty document is a sidecar without marks.
ReadResult read(const QByteArray& document, std::stop_token cancel = {});

// What the user set. An unset member leaves that mark as it is, apart from these rules:
//  - Reject is written as rating -1, the XMP convention, with the pick value that Lightroom reads. The stars go into a
//    property of our own, RatingBeforeReject, which is always there (0 for none, -1 for not known) and marks the rejection as ours.
//  - Pick or no flag ends any rejection and brings the stars back. Stars end it too, with the new value.
//  - Once another program has changed or removed the rating, our rejection is over. The next write removes what is left of
//    it. If the rating was removed, the stars from before the rejection count again, and that write puts them back.
//  - A photo is not rejected if the file has no room for what ends a rejection: Refusal::NearLimit.
//  - A label replaces all colors in darktable's list, which can have several.
struct Edit {
    // 0 to 5. Together with Reject: the stars to bring back later. Pass them when the sidecar has no stars but the photo
    // itself does (ReadResult::hasStars is false); else unmarking writes 0, which hides the photo's own.
    std::optional<int> stars;
    std::optional<Flag> flag;
    std::optional<QString> label;    // empty clears it
    // With a flag, without stars: the photo may have stars that can't be read now. If the sidecar doesn't say any either, Reject writes
    // that they aren't known, and a pick or no flag ends a rejection by removing the rating, not with a 0.
    bool starsUnknown{};
};
struct RewriteResult {
    Refusal refusal{Refusal::None};
    QByteArray bytes;                // the whole new document; the unchanged input if nothing changed; empty when refused
    bool changed{};                  // false: there is nothing to write
    bool created{};                  // the input was empty
    Marks before, after;
    qint64 work{};                   // as in ReadResult
};
// Pass an empty document for a sidecar that is missing or has no bytes. The input is never modified.
RewriteResult rewrite(const QByteArray& document, const Edit& edit, std::stop_token cancel = {});

namespace detail {
// The comparison every rewrite() ends with, for tests: whether two documents agree on everything but these properties.
bool differOnlyIn(const QStringList& properties, const QByteArray& before, const QByteArray& after);
}

// What was on disk when a sidecar was read. The time alone proves nothing: a rating can change within one clock tick, at
// the same size. So the content decides.
struct Fingerprint {
    bool exists{};
    qint64 size{};
    qint64 modified{};               // ticks of the caller's file clock
    QByteArray sha256;
};
Fingerprint fingerprint(const QByteArray& document, qint64 modified); // of a file that exists
enum class Change : std::uint8_t {
    Same,
    Touched,   // another time, the same content: safe to write
    Changed,
    Appeared,  // there was none when it was read
    Gone,
};
Change compare(const Fingerprint& whenRead, const Fingerprint& now);

// Which sidecar files belong to one photo, by the names in its folder (docs/contracts/ASSET-GROUP.md).
struct SidecarChoice {
    std::vector<std::filesystem::path> existing; // IMG.CR2.xmp before IMG.xmp. An edit belongs in each of them
    std::filesystem::path create;                // the name for a new one; empty when `existing` is not
    bool ambiguous{};   // an IMG.xmp is there that may describe another photo: it is not in `existing`
    bool incomplete{};  // the snapshot can't say whether a sidecar exists, so look for both names before creating one.
                        // Also when the photo's group is full (assets::kMaxMembers), as it may have left some out
};
// `photo` needs its path and role. A role that does not own the plain name (a TIFF or PNG, which may stand beside a RAW)
// gets IMG.tif.xmp as its new sidecar, so that it never describes the RAW. So does IMG.CR2.jpg: IMG.CR2.xmp is the RAW's.
// `truncated` is what groupListing() was given: a snapshot doesn't say it about a photo without companions.
SidecarChoice sidecarsOf(const assets::Member& photo, const assets::GroupingSnapshot& folder, bool truncated);
}
