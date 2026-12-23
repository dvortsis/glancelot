#pragma once
#include "glancelot/asset_group.hpp" // Member, GroupingSnapshot: types only, nothing to link
#include <QByteArray>
#include <QString>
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
// Not in DEP-01. For each element: the namespaces in scope, times the names to look up. Without it, a document within the
// limits above could still make the parser do work that grows with the square of its size.
inline constexpr qint64 kMaxNamespaceLookups = qint64(1) << 26;
inline constexpr qsizetype kMaxLabelLength = 256;          // a label this engine writes

enum class Refusal : std::uint8_t {
    None,
    Cancelled,
    TooLarge, TooDeep, TooManyElements, TooManyAttributes, ValueTooLong, TooManyNamespaces,
    Doctype,                // any DOCTYPE
    Entity,                 // a reference to anything but the five entities XML itself defines
    ProcessingInstruction,  // anything but xpacket outside the root element
    Encoding,               // UTF-16, UTF-32, or a declaration that names anything but UTF-8
    InvalidText,            // not valid UTF-8, or characters XML does not allow
    Malformed,              // not well-formed XML; a file that was cut off ends here
    NotXmp,                 // well-formed, without an rdf:RDF
    SeveralSubjects,        // edit only: the descriptions are about different resources
    UnsupportedForm,        // edit only: a value to change has qualifiers, children or comments that would be lost
    InvalidEdit,            // the request itself is not possible
    VerificationFailed,     // the result was not what was asked for. Always a defect in this engine; nothing is returned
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
    int starsBeforeReject{};   // 1 to 5 while a rejection by rating -1 hides them and the file still knows them, else 0
    Label label{Label::None};
    QString labelText;         // as the file has it, also for the known names
    bool operator==(const Marks&) const = default;
};
struct ReadResult {
    Refusal refusal{Refusal::None};
    Marks marks;
    // Whether the sidecar says anything about each mark. If not, metadata inside the photo may still apply.
    bool hasStars{}, hasFlag{}, hasLabel{};
    bool conflicting{};        // the file holds one mark twice with different values; `marks` has the first
    Refusal editRefusal{Refusal::None}; // why rewrite() would refuse every edit of this file, known before the user tries
};
// An empty document is a sidecar without marks.
ReadResult read(const QByteArray& document, std::stop_token cancel = {});

// What the user set. An unset member leaves that mark as it is, apart from the two rules below.
//  - Reject is written as rating -1, the XMP convention, which replaces the stars. The file keeps them in a property of our
//    own, RatingBeforeReject. It counts only while the rating is -1, and any write removes it when it no longer does.
//  - Pick or no flag ends such a rejection and brings the stars back. Stars end it too, with the new value.
struct Edit {
    std::optional<int> stars;        // 0 to 5; more than 0 together with Reject is an InvalidEdit
    std::optional<Flag> flag;
    std::optional<QString> label;    // empty clears it
};
struct RewriteResult {
    Refusal refusal{Refusal::None};
    QByteArray bytes;                // the whole new document; the unchanged input if nothing changed; empty when refused
    bool changed{};                  // false: there is nothing to write
    bool created{};                  // the input was empty
    Marks before, after;
};
// Pass an empty document for a sidecar that is missing or has no bytes. The input is never modified.
RewriteResult rewrite(const QByteArray& document, const Edit& edit, std::stop_token cancel = {});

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
    bool ambiguous{};   // an IMG.xmp is there that may describe another photo of that name: it is not in `existing`
    bool incomplete{};  // the listing was cut off, so look for both names before creating one
};
// `photo` needs its path and role. A role that does not own the plain name (a TIFF or PNG, which may stand beside a RAW)
// gets IMG.tif.xmp as its new sidecar, so that it never describes the RAW.
SidecarChoice sidecarsOf(const assets::Member& photo, const assets::GroupingSnapshot& folder);
}
