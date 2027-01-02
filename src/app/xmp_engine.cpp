#include "xmp_engine.hpp"
#include <QCryptographicHash>
#include <QFile>
#include <QXmlStreamReader>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace glancelot::xmp {
namespace {
constexpr QLatin1StringView kRdfUri("http://www.w3.org/1999/02/22-rdf-syntax-ns#");
constexpr QLatin1StringView kMetaUri("adobe:ns:meta/");
constexpr QLatin1StringView kXmpUri("http://ns.adobe.com/xap/1.0/");
constexpr QLatin1StringView kMediaUri("http://ns.adobe.com/xmp/1.0/DynamicMedia/");
constexpr QLatin1StringView kDarktableUri("http://darktable.sf.net/");
// A name only: nothing opens it. It must never change, because files carry it.
constexpr QLatin1StringView kOwnUri("https://github.com/dvortsis/glancelot/xmp/1.0/");
constexpr char kNewDocument[] =
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"Glancelot\">\n"
    " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
    "  <rdf:Description rdf:about=\"\"/>\n"
    " </rdf:RDF>\n"
    "</x:xmpmeta>\n";

// The properties an edit can touch. Nothing else in a document is ever changed.
enum Property : unsigned { Rating, LabelName, Pick, Good, ColorList, Kept, kProperties, NoProperty = kProperties };
struct PropertyName { QLatin1StringView uri, name; };
constexpr std::array<PropertyName, kProperties> kNames{{
    {kXmpUri, QLatin1StringView("Rating")}, {kXmpUri, QLatin1StringView("Label")},
    {kMediaUri, QLatin1StringView("pick")}, {kMediaUri, QLatin1StringView("good")},
    {kDarktableUri, QLatin1StringView("colorlabels")}, // a list of numbers, written by darktable only
    {kOwnUri, QLatin1StringView("RatingBeforeReject")}, // the stars that a rating of -1 replaced
}};
// The namespaces a property may have to be added in, with their usual prefixes.
constexpr int kSpaces = 3;
constexpr QLatin1StringView kSpaceUris[kSpaces] = {kXmpUri, kMediaUri, kOwnUri};
constexpr QLatin1StringView kSpacePrefixes[kSpaces] = {QLatin1StringView("xmp"), QLatin1StringView("xmpDM"), QLatin1StringView("glancelot")};
constexpr unsigned bit(Property property) { return 1u << property; }
Property propertyOf(QStringView uri, QStringView name) {
    for (unsigned i = 0; i < kProperties; ++i)
        if (name == kNames[i].name && uri == kNames[i].uri) return Property(i);
    return NoProperty;
}

constexpr bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
QUtf8StringView utf8(QByteArrayView bytes) { return {bytes.data(), bytes.size()}; }
struct Span { qsizetype begin{}, end{}; };
struct Attribute { qsizetype space{}; Span name, value; }; // `space`: where the white space before the name starts
enum class Piece : std::uint8_t { Text, CData, Comment, Instruction, Declaration, Doctype, Start, Empty, End, Broken, Finished };
struct Token { Piece piece{Piece::Finished}; qsizetype begin{}, end{}; };

// Splits a document into markup and text and knows the exact bytes of each. It judges nothing: QXmlStreamReader does.
class Lexer {
public:
    explicit Lexer(QByteArrayView text) : text_(text) {}
    Token next() {
        const qsizetype begin = at_;
        if (begin == text_.size()) return {Piece::Finished, begin, begin};
        if (text_[begin] != '<') return upTo(Piece::Text, text_.indexOf('<', begin), 0, true);
        const QByteArrayView rest = text_.sliced(begin);
        if (rest.startsWith("<!--")) return upTo(Piece::Comment, text_.indexOf("-->", begin + 4), 3);
        if (rest.startsWith("<![CDATA[")) return upTo(Piece::CData, text_.indexOf("]]>", begin + 9), 3);
        if (rest.startsWith("<!DOCTYPE")) return {Piece::Doctype, begin, begin};
        if (rest.startsWith("<!")) return {Piece::Broken, begin, begin};
        if (rest.startsWith("<?")) {
            const bool declaration = begin == 0 && rest.startsWith("<?xml") && rest.size() > 5 && isSpace(rest[5]);
            return upTo(declaration ? Piece::Declaration : Piece::Instruction, text_.indexOf("?>", begin + 2), 2);
        }
        if (rest.startsWith("</")) return upTo(Piece::End, text_.indexOf('>', begin), 1);
        for (qsizetype i = begin + 1; i < text_.size(); ++i) {
            const char c = text_[i];
            if (c == '>') return upTo(text_[i - 1] == '/' ? Piece::Empty : Piece::Start, i, 1);
            if (c != '"' && c != '\'') continue;
            i = text_.indexOf(c, i + 1);
            if (i < 0) break;
        }
        return {Piece::Broken, begin, begin};
    }
    Span name(const Token& tag) const {
        const qsizetype begin = tag.begin + (tag.piece == Piece::End || tag.piece == Piece::Declaration ? 2 : 1);
        qsizetype end = begin;
        while (end < tag.end && !isSpace(text_[end]) && text_[end] != '>' && text_[end] != '/') ++end;
        return {begin, end};
    }
    // Calls visit(Attribute) for each attribute until it returns false. False: not attributes.
    template <typename Visit> bool attributes(const Token& tag, Visit visit) const {
        const qsizetype stop = tag.end - (tag.piece == Piece::Empty || tag.piece == Piece::Declaration ? 2 : 1);
        for (qsizetype i = name(tag).end; i < stop;) {
            Attribute found{i, {}, {}};
            while (i < stop && isSpace(text_[i])) ++i;
            if (i == stop) return true;
            if (i == found.space) return false; // attributes need white space between them
            found.name.begin = i;
            while (i < stop && !isSpace(text_[i]) && text_[i] != '=') ++i;
            found.name.end = i;
            while (i < stop && isSpace(text_[i])) ++i;
            if (i == stop || text_[i] != '=') return false;
            ++i;
            while (i < stop && isSpace(text_[i])) ++i;
            if (i == stop || (text_[i] != '"' && text_[i] != '\'')) return false;
            found.value = {i + 1, text_.indexOf(text_[i], i + 1)};
            if (found.value.end < 0 || found.value.end >= stop) return false;
            i = found.value.end + 1;
            if (!visit(found)) return true;
        }
        return true;
    }
    // What a token of text counts for kMaxValueBytes: a CDATA section without <![CDATA[ and ]]>.
    static qsizetype textSize(const Token& token) { return token.end - token.begin - (token.piece == Piece::CData ? 12 : 0); }
    QByteArrayView view(Span span) const { return text_.sliced(span.begin, span.end - span.begin); }

private:
    Token upTo(Piece piece, qsizetype found, qsizetype length, bool orEnd = false) {
        const qsizetype begin = at_;
        if (found < 0 && !orEnd) return {Piece::Broken, begin, begin};
        at_ = found < 0 ? text_.size() : found + length;
        return {piece, begin, at_};
    }
    QByteArrayView text_;
    qsizetype at_{};
};

// True for a complete reference to an entity that XML itself doesn't define. Anything else odd is left to the parser.
bool namesAnEntity(QByteArrayView text) {
    for (qsizetype i = text.indexOf('&'); i >= 0; i = text.indexOf('&', i + 1)) {
        qsizetype end = i + 1; // stops at the next markup character, so a run of & is read once
        while (end < text.size() && text[end] != ';' && text[end] != '&' && text[end] != '<' && !isSpace(text[end])) ++end;
        const QByteArrayView name = text.sliced(i + 1, end - i - 1);
        if (end == text.size() || text[end] != ';' || name.isEmpty() || name.startsWith('#')) continue;
        if (name != "amp" && name != "lt" && name != "gt" && name != "quot" && name != "apos") return true;
    }
    return false;
}

constexpr QByteArrayView kBom("\xEF\xBB\xBF");

// What one element costs of kMaxNameWork: see there. Its attributes include the namespaces that it declares.
constexpr qint64 comparisons(qint64 attributes, qint64 inScope) { return (1 + attributes) * inScope + attributes * (attributes - 1) / 2; }

// Whether the element at `begin` keeps two characters apart that mean something else together: a CR and an LF, or ]] and >.
bool separates(QByteArrayView text, qsizetype begin) { return begin > 0 && (text[begin - 1] == '\r' || text[begin - 1] == ']'); }

// The limits and the hard refusals, before the XML parser sees anything. `text` has no byte order mark.
// Whether an attribute declares a namespace. xmlnsa="" is an ordinary attribute, also for the parser.
bool declaresNamespace(QByteArrayView name) { return name == "xmlns" || name.startsWith("xmlns:"); }
// What screen() counted for one element. nearLimit() starts from these numbers, so both mean the same by them.
struct Counted {
    int attributes{}, inScope{};   // what the tag has, and the namespaces that count for it
    int weight{};                  // how many comparisons one more namespace in scope would have added up to here
};
// `names` gets the sum that kMaxNameWork limits, `counted` an entry for each element. The first of them has number 1.
Refusal screen(QByteArrayView text, const std::stop_token& cancel, qint64& work, qint64& names, std::vector<Counted>& counted) {
    if (!text.isValidUtf8()) return Refusal::InvalidText;
    for (const char c : text)
        if (static_cast<unsigned char>(c) < 0x20 && !isSpace(c)) return Refusal::InvalidText;
    if (text.contains("\xEF\xBF\xBE") || text.contains("\xEF\xBF\xBF")) return Refusal::InvalidText;

    Lexer lexer(text);
    std::vector<int> scope{0}; // namespaces declared up to each open element
    names = 0;
    counted.assign(1, {});
    qsizetype run = 0;         // text since the last tag
    int elements = 0;
    for (;;) {
        if (cancel.stop_requested()) return Refusal::Cancelled; // costs next to nothing, and one token is at most the file
        const Token token = lexer.next();
        work += token.end - token.begin;
        const QByteArrayView body = lexer.view({token.begin, token.end});
        switch (token.piece) {
        case Piece::Finished: return Refusal::None;
        case Piece::Broken: return Refusal::Malformed;
        case Piece::Doctype: return Refusal::Doctype;
        case Piece::Comment: break;
        case Piece::Instruction:
            if (scope.size() > 1 || !body.startsWith("<?xpacket") || !isSpace(body[9])) return Refusal::ProcessingInstruction;
            break;
        case Piece::Text:
        case Piece::CData:
            run += lexer.textSize(token);
            if (run > kMaxValueBytes) return Refusal::ValueTooLong;
            if (token.piece == Piece::Text && namesAnEntity(body)) return Refusal::Entity;
            break;
        case Piece::Declaration: {
            bool utf8 = true;
            const bool valid = lexer.attributes(token, [&](const Attribute& a) {
                if (lexer.view(a.name) == "encoding") utf8 = lexer.view(a.value).compare("UTF-8", Qt::CaseInsensitive) == 0;
                return true;
            });
            if (!valid) return Refusal::Malformed;
            if (!utf8) return Refusal::Encoding;
            break;
        }
        case Piece::End:
            run = 0;
            if (scope.size() == 1) return Refusal::Malformed;
            scope.pop_back();
            break;
        case Piece::Start:
        case Piece::Empty: {
            run = 0;
            if (++elements > kMaxElements) return Refusal::TooManyElements;
            if (scope.size() > size_t(kMaxDepth)) return Refusal::TooDeep;
            const Span tag = lexer.name(token);
            if (tag.end - tag.begin > kMaxNameBytes) return Refusal::NameTooLong;
            int attributes = 0, namespaces = 0;
            Refusal refusal = Refusal::None;
            const bool valid = lexer.attributes(token, [&](const Attribute& a) {
                const QByteArrayView name = lexer.view(a.name), value = lexer.view(a.value);
                const bool declares = declaresNamespace(name);
                if (++attributes > kMaxAttributes) refusal = Refusal::TooManyAttributes;
                else if (value.size() > kMaxValueBytes) refusal = Refusal::ValueTooLong;
                else if (name.size() > kMaxNameBytes || (declares && value.size() > kMaxNameBytes)) refusal = Refusal::NameTooLong;
                else if (namesAnEntity(value)) refusal = Refusal::Entity;
                namespaces += declares;
                return refusal == Refusal::None;
            });
            if (refusal != Refusal::None) return refusal;
            if (!valid) return Refusal::Malformed;
            const int inScope = scope.back() + namespaces;
            const qint64 now = comparisons(attributes, inScope);
            names += now;
            work += now;
            if (names > kMaxNameWork) return Refusal::TooComplex;
            counted.push_back({attributes, inScope, counted.back().weight + 1 + attributes});
            if (token.piece == Piece::Start) scope.push_back(inScope);
            break;
        }
        }
    }
}

struct Occurrence {
    Property property{NoProperty};
    bool attribute{};
    bool simple{true};   // false: something in it would be lost by replacing the value
    bool emptyTag{};     // <xmp:Rating/>
    Span whole;          // with the white space before it, for an attribute
    Span value;          // for ColorList, what is inside the rdf:Seq
    QByteArray name;     // as written; for ColorList, the name of the list entries
    QString text;
    QStringList items;   // ColorList only
};
// An rdf:Description that a new property can go into.
struct Place {
    int description{};             // counted from 1
    Counted counted;
    int element{}, inside{};       // its number, and the weight of everything in it
    qsizetype at{};
    QByteArray separator;
    QByteArray prefixes[kSpaces];  // empty if none is in scope
    QByteArray unused[kSpaces];    // a prefix that is free here; for the first description only
};
struct Document {
    Refusal refusal{Refusal::None};
    Refusal editRefusal{Refusal::None};
    std::vector<Occurrence> found;     // in document order
    std::optional<Place> first, withPrefix[kSpaces];
    Place inRdf;                       // for a description of our own, if there is none
    QByteArray rdfName;                // as written
    bool rdfIsEmptyTag{};
    qsizetype size{};                  // of the file
    qint64 names{};                    // the sum that kMaxNameWork limits
    qsizetype joined{};                // the longest text there would be without RatingBeforeReject and good
    qsizetype tail{};                  // where the root element ends
    Span padding;                      // the white space before <?xpacket end?>
    QByteArray digest;                 // of everything but the properties above
    QByteArray digests[kProperties];   // of each of those
    qint64 work{};
};
struct Binding { int depth{}; QString prefix, uri; };

Place placeIn(const Lexer& lexer, const Token& tag) {
    Place place;
    place.at = lexer.name(tag).end;
    place.separator = " ";
    lexer.attributes(tag, [&](const Attribute& a) {
        place.at = a.value.end + 1;
        place.separator = lexer.view({a.space, a.name.begin}).toByteArray();
        return true;
    });
    return place;
}
// The prefixes in scope. Its cost grows with the square of their number, so this is only for the two tags of a document
// that need it: rdf:RDF and the first description. At most three tags' declarations are in scope there.
void findPrefixes(Place& place, const std::vector<Binding>& bindings, qint64& work) {
    const auto uriOf = [&](const QString& prefix) {
        work += qint64(bindings.size());
        const auto last = std::find_if(bindings.rbegin(), bindings.rend(), [&](const Binding& b) { return b.prefix == prefix; });
        return last == bindings.rend() ? QString() : last->uri;
    };
    for (int i = 0; i < kSpaces; ++i) {
        const auto bound = std::find_if(bindings.rbegin(), bindings.rend(),
            [&](const Binding& b) { return !b.prefix.isEmpty() && b.uri == kSpaceUris[i] && uriOf(b.prefix) == kSpaceUris[i]; });
        if (bound != bindings.rend()) place.prefixes[i] = bound->prefix.toUtf8();
        QString name = kSpacePrefixes[i];
        for (int n = 1; !uriOf(name).isEmpty(); ++n) name = kSpacePrefixes[i] + QString::number(n);
        place.unused[i] = name.toUtf8();
    }
}

// Hashes what a document says. White space inside tags and the choice of quotes don't count; text, comments, prefixes,
// CDATA sections, the order of attributes and every byte around the root element do. A name is hashed as written: with the
// declarations hashed too, it can't come to mean another namespace, and a long namespace costs only what it takes in the file.
class Digest {
public:
    void add(char kind, std::initializer_list<QStringView> fields) {
        inText_ = false;
        put(QByteArrayView(&kind, 1));
        for (const QStringView field : fields) {
            const qint64 size = field.size();
            put(QByteArrayView(reinterpret_cast<const char*>(&size), sizeof size));
            put(QByteArrayView(reinterpret_cast<const char*>(field.utf16()), field.size() * 2));
        }
    }
    void text(QStringView text) { // the parser may hand over one text in several parts
        if (!inText_) add('t', {});
        inText_ = true;
        put(QByteArrayView(reinterpret_cast<const char*>(text.utf16()), text.size() * 2));
    }
    void raw(QByteArrayView bytes) { add('r', {}); put(bytes); }
    QByteArray result() { flush(); return hash_.result(); }
    qint64 bytes() const { return bytes_; }

private:
    void put(QByteArrayView bytes) { // many small pieces: hashing each on its own takes several times as long
        bytes_ += bytes.size();
        waiting_ += bytes;
        if (waiting_.size() >= 32 * 1024) flush();
    }
    void flush() {
        hash_.addData(waiting_);
        waiting_.resize(0); // keeps the memory
    }
    QCryptographicHash hash_{QCryptographicHash::Blake2b_256}; // the fastest of the strong ones, and it is never stored
    QByteArray waiting_;
    qint64 bytes_{};
    bool inText_{};
};

// What rewrite() put into a document on purpose, so that the second walk can tell it from everything else.
struct Added {
    bool description{};                  // the first one is new and holds nothing but `properties`
    unsigned properties{};               // that may be in it
    struct Declaration { int description{}, space{}; QString prefix; };
    std::vector<Declaration> declarations;
    struct Tag { const Place* place{}; int attributes{}, namespaces{}; }; // what each description gets
    std::vector<Tag> tags;
    qsizetype longestName{};
};

// Reads a whole document. The parser and the lexer go through it side by side and have to agree on every tag, so a byte
// range always belongs to the name the parser reported.
class Walker {
public:
    // Without `digests` it only reads: that is all read() needs, and takes half the time.
    Walker(QByteArrayView text, bool digests, const Added& added, const std::stop_token& cancel)
        : text_(text), added_(added), addedDescription_(added.description), cancel_(cancel), lexer_(text), xml_(QUtf8StringView(text.data(), text.size())) {
        xml_.setEntityExpansionLimit(0);
        if (digests) digests_.emplace();
    }
    Document run() {
        if (out_.refusal = screen(text_, cancel_, out_.work, out_.names, counted_); out_.refusal != Refusal::None) return std::move(out_);
        Span root;
        while (!xml_.atEnd()) {
            if (cancel_.stop_requested()) return refuse(Refusal::Cancelled);
            const auto type = xml_.readNext();
            if (type == QXmlStreamReader::DTD) return refuse(Refusal::Doctype);
            if (type == QXmlStreamReader::StartElement) {
                if (!advance(true)) return refuse(Refusal::Malformed);
                if (++depth_ == 1) root.begin = tag_.begin;
                start();
            } else if (type == QXmlStreamReader::EndElement) {
                if (!advance(false)) return refuse(Refusal::Malformed);
                end();
                if (--depth_ == 0) root.end = tag_.end;
            } else if (type != QXmlStreamReader::Invalid) {
                content(type);
            }
        }
        if (xml_.hasError()) return refuse(Refusal::Malformed);
        if (!rdf_) return refuse(Refusal::NotXmp);
        findPadding(root);
        if (digests_) {
            Digest& rest = digests_->back();
            rest.raw(text_.first(root.begin));
            // The number of spaces in the padding may change, nothing else.
            const QByteArray padding = text_.sliced(out_.padding.begin, out_.padding.end - out_.padding.begin).toByteArray().replace(' ', QByteArrayView());
            rest.raw(text_.sliced(root.end, out_.padding.begin - root.end).toByteArray() + padding + text_.sliced(out_.padding.end).toByteArray());
            for (unsigned i = 0; i < kProperties; ++i) out_.digests[i] = (*digests_)[i].result();
            out_.digest = rest.result();
            for (const Digest& digest : *digests_) out_.work += digest.bytes();
        }
        return std::move(out_);
    }

private:
    Document refuse(Refusal refusal) const {
        Document none;
        none.refusal = refusal;
        none.work = out_.work;
        return none;
    }
    // The white space before the first <?xpacket end?>. An edit can use up all of it, and then it must not find another one.
    void findPadding(Span root) {
        out_.tail = root.end;
        out_.padding = {root.end, root.end};
        if (!text_.first(root.begin).contains("<?xpacket begin")) return;
        Lexer lexer(text_.sliced(root.end));
        Token last;
        for (Token token = lexer.next(); token.piece != Piece::Finished; last = token, token = lexer.next()) {
            if (token.piece != Piece::Instruction || !text_.sliced(root.end + token.begin).startsWith("<?xpacket end")) continue;
            const bool spaces = last.piece == Piece::Text && last.end > last.begin;
            out_.padding = {root.end + (spaces ? last.begin : token.begin), root.end + token.begin};
            return;
        }
    }
    void blockEdits(Refusal refusal) { if (out_.editRefusal == Refusal::None) out_.editRefusal = refusal; }

    // Moves the lexer to the tag the parser is at.
    bool advance(bool start) {
        if (!start && std::exchange(closed_, false)) return true; // the end of <a/>
        textBefore_ = 0;
        while ((tag_ = lexer_.next()).piece < Piece::Start)
            if (tag_.piece == Piece::Text || tag_.piece == Piece::CData) textBefore_ += Lexer::textSize(tag_);
        if (tag_.piece != Piece::End && tag_.piece != Piece::Start && tag_.piece != Piece::Empty) return false;
        closed_ = tag_.piece == Piece::Empty;
        return start == (tag_.piece != Piece::End) && xml_.qualifiedName() == utf8(lexer_.view(lexer_.name(tag_)));
    }
    bool isRdf(QLatin1StringView name) const { return xml_.name() == name && xml_.namespaceUri() == kRdfUri; }

    void start() {
        ++element_;
        if (rdf_ == 0 ? depth_ <= 2 : inRdf_ && depth_ == rdf_ + 1) // what a description can see: x:xmpmeta, rdf:RDF, its own
            for (const auto& d : xml_.namespaceDeclarations()) bindings_.push_back({depth_, d.prefix().toString(), d.namespaceUri().toString()});
        if (open_ != NoProperty) insideProperty();
        else if (inDescription_ && depth_ == rdf_ + 2) {
            startProperty();
            joinText((open_ == Good || open_ == Kept || open_ == Rating) && !separates(text_, tag_.begin));
        } else if (inRdf_ && depth_ == rdf_ + 1 && isRdf(QLatin1StringView("Description"))) startDescription();
        else if (depth_ == 1 && (xml_.name() == QLatin1StringView("xmpmeta") || xml_.name() == QLatin1StringView("xapmeta"))) meta_ = xml_.namespaceUri() == kMetaUri;
        else if ((depth_ == 1 || (depth_ == 2 && meta_)) && isRdf(QLatin1StringView("RDF"))) {
            if (rdf_) blockEdits(Refusal::UnsupportedForm); // a second one: which counts is anybody's guess
            else {
                rdf_ = depth_;
                inRdf_ = true;
                out_.rdfIsEmptyTag = tag_.piece == Piece::Empty;
                out_.rdfName = xml_.qualifiedName().toUtf8();
                out_.inRdf = placeIn(lexer_, tag_);
                findPrefixes(out_.inRdf, bindings_, out_.work);
                out_.inRdf.at = tag_.end;
                out_.inRdf.separator = " ";
            }
        }
        if (!digests_ || hidden_) return;
        const bool described = inDescription_ && depth_ == rdf_ + 1;
        const QString number = described || depth_ == rdf_ + 2 ? QString::number(descriptions_) : QString();
        Digest& digest = digestHere();
        if (open_ != NoProperty && depth_ == rdf_ + 2) digest.add('p', {number}); // which description holds it
        digest.add('<', {xml_.qualifiedName()});
        for (const auto& d : xml_.namespaceDeclarations())
            if (!described || !wasAdded(d)) digest.add('n', {d.prefix(), d.namespaceUri()});
        for (const auto& a : xml_.attributes()) {
            const Property property = described ? propertyOf(a.namespaceUri(), a.name()) : NoProperty;
            if (property == NoProperty) digest.add('a', {a.qualifiedName(), a.value()});
            else (*digests_)[property].add('a', {number, a.qualifiedName(), a.value()});
        }
    }
    void end() {
        if (digests_ && !hidden_) digestHere().add('>', {});
        hidden_ = false; // it has no content
        if (open_ != NoProperty) {
            Occurrence& now = out_.found.back();
            if (depth_ == rdf_ + 2) {
                now.whole.end = tag_.end;
                if (open_ != ColorList) now.value.end = now.emptyTag ? tag_.end : tag_.begin;
                open_ = NoProperty;
            } else if (open_ == ColorList && depth_ == rdf_ + 3 && now.value.begin && tag_.piece == Piece::End) {
                now.value.end = tag_.begin;
            }
        } else if (inDescription_ && depth_ == rdf_ + 1) {
            inDescription_ = false;
            if (!emptyDescription_) joinText(false);
            const auto close = [&](std::optional<Place>& place) {
                if (place && place->element == descriptionElement_) place->inside = counted_[size_t(element_)].weight - place->counted.weight;
            };
            close(out_.first);
            for (auto& place : out_.withPrefix) close(place);
        } else if (inRdf_ && depth_ == rdf_) {
            inRdf_ = false;
        }
        while (!bindings_.empty() && bindings_.back().depth == depth_) bindings_.pop_back();
    }
    void content(QXmlStreamReader::TokenType type) {
        if (open_ != NoProperty) {
            Occurrence& now = out_.found.back();
            const bool text = type == QXmlStreamReader::Characters;
            if (open_ == ColorList) {
                if (text && depth_ == rdf_ + 4) now.items.back() += xml_.text();
                else if (!text || !xml_.text().trimmed().isEmpty()) now.simple = false;
            } else if (text) {
                now.text += xml_.text();
            } else {
                now.simple = false;
            }
        }
        if (!digests_ || hidden_ || depth_ == 0) return; // around the root, run() takes the bytes themselves
        if (type == QXmlStreamReader::Characters && !xml_.isCDATA()) digestHere().text(xml_.text());
        else if (type == QXmlStreamReader::Characters) digestHere().add('c', {xml_.text()});
        else if (type == QXmlStreamReader::Comment) digestHere().add('!', {xml_.text()});
        else digestHere().add('?', {xml_.processingInstructionTarget(), xml_.processingInstructionData(), xml_.text()});
    }
    Digest& digestHere() { return (*digests_)[open_]; } // NoProperty is the last one, for the rest
    bool wasAdded(const QXmlStreamNamespaceDeclaration& d) const {
        return std::any_of(added_.declarations.begin(), added_.declarations.end(), [&](const Added::Declaration& a) {
            return a.description == descriptions_ && a.prefix == d.prefix() && kSpaceUris[a.space] == d.namespaceUri(); });
    }

    // The text between two tags of a description counts as one with the text behind the next tag if an edit may remove that.
    void joinText(bool removable) {
        joined_ += textBefore_;
        out_.joined = std::max(out_.joined, joined_);
        if (!removable) joined_ = 0;
    }
    Place placeHere() const {
        Place place = placeIn(lexer_, tag_);
        place.description = descriptions_;
        place.counted = counted_[size_t(element_)];
        place.element = element_;
        return place;
    }

    void startDescription() {
        inDescription_ = true;
        emptyDescription_ = tag_.piece == Piece::Empty;
        descriptionElement_ = element_;
        joined_ = 0;
        const auto attributes = xml_.attributes();
        if (std::exchange(addedDescription_, false)) { // rewrite() put this one in: it holds nothing but the edit
            hidden_ = true;
            if (tag_.piece != Piece::Empty) blockEdits(Refusal::UnsupportedForm);
            for (const auto& a : attributes) {
                const Property property = propertyOf(a.namespaceUri(), a.name());
                if (property == NoProperty ? !a.value().isEmpty() || a.name() != QLatin1StringView("about") : !(added_.properties & bit(property))) blockEdits(Refusal::UnsupportedForm);
            }
        } else {
            ++descriptions_;
        }
        // Later descriptions see the same prefixes from outside, so only their own declarations can add one.
        if (!out_.first) {
            out_.first = placeHere();
            findPrefixes(*out_.first, bindings_, out_.work);
            for (int i = 0; i < kSpaces; ++i)
                if (!out_.first->prefixes[i].isEmpty()) out_.withPrefix[i] = out_.first;
        } else {
            for (const auto& d : xml_.namespaceDeclarations()) {
                const auto space = std::find(std::begin(kSpaceUris), std::end(kSpaceUris), d.namespaceUri()) - std::begin(kSpaceUris);
                if (space == kSpaces || d.prefix().isEmpty() || out_.withPrefix[space]) continue;
                out_.withPrefix[space] = placeHere();
                out_.withPrefix[space]->prefixes[space] = d.prefix().toUtf8();
            }
        }
        for (const auto& a : attributes) {
            // Older files write `about` without a prefix.
            if (a.name() == QLatin1StringView("about") && (a.namespaceUri() == kRdfUri || a.namespaceUri().isEmpty()) && !a.value().isEmpty()) {
                if (about_.isEmpty()) about_ = a.value().toString();
                else if (about_ != a.value()) blockEdits(Refusal::SeveralSubjects);
            }
            const Property property = propertyOf(a.namespaceUri(), a.name());
            if (property == NoProperty) continue;
            Occurrence found;
            found.property = property;
            found.attribute = true;
            found.simple = property != ColorList; // a list can't be an attribute
            found.text = a.value().toString();
            found.name = a.qualifiedName().toUtf8();
            lexer_.attributes(tag_, [&](const Attribute& raw) {
                if (lexer_.view(raw.name) != found.name) return true;
                found.whole = {raw.space, raw.value.end + 1};
                found.value = raw.value;
                return false;
            });
            out_.found.push_back(std::move(found));
        }
    }
    void startProperty() {
        const Property property = propertyOf(xml_.namespaceUri(), xml_.name());
        if (property == NoProperty) return;
        open_ = property;
        Occurrence found;
        found.property = property;
        found.emptyTag = tag_.piece == Piece::Empty;
        found.whole.begin = tag_.begin;
        found.name = xml_.qualifiedName().toUtf8();
        if (property != ColorList) found.value.begin = found.emptyTag ? tag_.begin : tag_.end;
        const auto attributes = xml_.attributes();
        for (const auto& a : attributes) // a language changes nothing about these values; anything else is a qualifier
            if (a.qualifiedName() != QLatin1StringView("xml:lang")) found.simple = false;
        out_.found.push_back(std::move(found));
    }
    void insideProperty() {
        Occurrence& now = out_.found.back();
        const bool list = open_ == ColorList && depth_ == rdf_ + 3 && now.value.begin == 0 && (isRdf(QLatin1StringView("Seq")) || isRdf(QLatin1StringView("Bag")));
        const bool item = open_ == ColorList && depth_ == rdf_ + 4 && now.value.begin != 0 && isRdf(QLatin1StringView("li"));
        if ((!list && !item) || !xml_.attributes().isEmpty()) now.simple = false;
        if (list) {
            now.value = {tag_.end, tag_.end};
            now.name = (xml_.prefix().isEmpty() ? QString() : xml_.prefix().toString() + QLatin1Char(':')).toUtf8() + "li";
        } else if (open_ == ColorList && depth_ == rdf_ + 4) {
            now.items.append(QString());
        }
    }

    QByteArrayView text_;
    const Added& added_;
    bool addedDescription_;  // the next description is the one that rewrite() added
    bool hidden_{};  // the parser is at that one
    const std::stop_token& cancel_;
    Lexer lexer_;
    QXmlStreamReader xml_;
    Document out_;
    std::optional<std::array<Digest, kProperties + 1>> digests_; // one for each property, and one for the rest
    Token tag_;
    std::vector<Binding> bindings_;
    QString about_;
    int depth_{}, rdf_{}, descriptions_{}, element_{}, descriptionElement_{};
    std::vector<Counted> counted_;
    qsizetype textBefore_{}, joined_{}; // the text before the tag, and with that before removable elements in front of it
    bool emptyDescription_{};
    bool closed_{}, meta_{}, inRdf_{}, inDescription_{};
    Property open_{NoProperty};
};

Document walk(const QByteArray& bytes, bool digests, const std::stop_token& cancel, const Added& added = {}) {
    Document refused;
    if (bytes.size() > kMaxBytes) refused.refusal = Refusal::TooLarge;
    else if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF") || bytes.startsWith(QByteArrayView("<\0", 2)) || bytes.startsWith('\0'))
        refused.refusal = Refusal::Encoding; // UTF-16 or UTF-32, with or without a byte order mark
    if (refused.refusal != Refusal::None) return refused;
    Document document = Walker(QByteArrayView(bytes).sliced(bytes.startsWith(kBom) ? kBom.size() : 0), digests, added, cancel).run();
    document.size = bytes.size();
    return document;
}

std::optional<int> wholeNumber(const QString& text, int low, int high) {
    bool ok = false;
    const double value = text.trimmed().toDouble(&ok); // the specification calls a rating a real number, so 3.0 is a 3
    return ok && value >= low && value <= high && value == std::floor(value) ? std::optional<int>(int(value)) : std::nullopt;
}
constexpr std::array<Label, 5> kDarktableColors{Label::Red, Label::Yellow, Label::Green, Label::Blue, Label::Purple};
std::optional<Label> darktableColor(const QString& item) {
    const auto index = wholeNumber(item, 0, int(kDarktableColors.size()) - 1);
    return index ? std::optional(kDarktableColors[size_t(*index)]) : std::nullopt;
}

struct State {
    std::optional<int> rating, pick; // a value of 0 or more beats a -1 beside it: a contradiction never rejects
    bool minusRating{}, minusPick{}; // there is a -1 somewhere
    bool picked{};                   // there is a pick of 1 somewhere
    bool unclear{};                  // a rating or a pick that can't be read
    bool rated{};                    // there is a rating, of whatever kind
    bool ours{};                     // RatingBeforeReject is there, so the rejection was made here
    int kept{};                      // what it says, 0 if that is nothing useful
    bool keptUnknown{};              // it is there and says no number: nobody could tell the stars
    Flag flag{Flag::None};
    int stars{};                     // the photo's stars: also those a rating of -1 hides, or that are left when another
                                     // program has removed the rating
    bool onlyKept() const { return !rated && stars > 0; } // in our property alone, so an edit has to write them
    bool starsUnknown() const { return rating == -1 && (!ours || keptUnknown); }
    bool saysStars() const { return (rating && !starsUnknown()) || onlyKept(); }
    QString label;
    bool listed{}; // darktable's list has a color
    bool conflicting{};
};
// The rules for rejected photos (the handoff has them as a table). Deleting rejects relies on them, so whatever is
// doubtful is not rejected. `stuck`: this engine couldn't end a rejection here, so there must not seem to be one.
void judge(State& state, bool good, bool stuck) {
    const bool minus = state.rating == -1;
    state.stars = minus || !state.rated ? state.kept : state.rating.value_or(0);
    // Two ratings or two picks, one of them -1; a mark nobody can read; or a "good" beside a rejecting pick.
    const bool doubtful = (state.minusRating && !minus) || (state.minusPick && state.pick != -1) || state.unclear || (state.minusPick && good) || stuck;
    bool rejected = false;
    if (minus) rejected = !state.picked;                           // a pick of 0 says nothing: Lightroom writes it by default
    else if (state.pick == -1) rejected = !state.ours;             // ours, and rated since by another program: lifted
    if (doubtful) rejected = false;
    if ((state.minusRating || state.pick == -1) && !rejected && (minus || !state.ours || doubtful)) state.conflicting = true;
    state.flag = rejected ? Flag::Reject : state.pick == 1 ? Flag::Pick : Flag::None;
}
// Whether replacing or removing these properties would lose nothing.
bool simple(const Document& document, unsigned properties) {
    return std::all_of(document.found.begin(), document.found.end(), [&](const Occurrence& o) { return o.simple || !(properties & bit(o.property)); });
}
constexpr unsigned kOfRejection = bit(Rating) | bit(Pick) | bit(Good) | bit(Kept);
State stateOf(const Document& document, bool stuck = false) {
    State state;
    stuck = stuck || document.editRefusal != Refusal::None || !simple(document, kOfRejection);
    state.conflicting = document.editRefusal != Refusal::None; // which part of the file counts?
    std::optional<QString> label;
    std::optional<Label> listed;
    std::optional<int> kept;
    bool good = false;
    const auto keep = [&](auto& first, const auto& value) {
        if (!value) return;
        if (!first) first = value;
        else if (*first != *value) state.conflicting = true;
    };
    const auto number = [&](const Occurrence& o, int high, std::optional<int>& first, bool& minus) {
        const auto value = o.simple ? wholeNumber(o.text, -1, high) : std::nullopt;
        if (!value) state.unclear = true;
        else if (*value == -1) minus = true;
        else keep(first, value);
    };
    for (const Occurrence& o : document.found) {
        if (o.property == ColorList) for (const QString& item : o.items) keep(listed, darktableColor(item));
        state.rated = state.rated || o.property == Rating;
        if (o.property == Rating) number(o, 5, state.rating, state.minusRating);
        if (o.property == Pick) {
            number(o, 1, state.pick, state.minusPick);
            state.picked = state.picked || (o.simple && wholeNumber(o.text, 1, 1));
        }
        if (o.property == Kept) {
            state.ours = state.ours || !o.simple || !o.text.trimmed().isEmpty();
            if (!kept && o.simple) kept = wholeNumber(o.text, 0, 5);
        }
        if (!o.simple) continue;
        if (o.property == Good) good = good || o.text.trimmed().compare(QLatin1StringView("true"), Qt::CaseInsensitive) == 0;
        if (o.property == LabelName) keep(label, std::optional(o.text.trimmed()));
    }
    if (state.minusRating && state.rating) state.conflicting = true;
    if (state.minusPick && state.pick) state.conflicting = true;
    if (state.minusRating && !state.rating) state.rating = -1;
    if (state.minusPick && !state.pick) state.pick = -1;
    state.kept = kept.value_or(0);
    state.keptUnknown = state.ours && !kept;
    judge(state, good, stuck);
    state.listed = listed.has_value();
    state.label = label.value_or(QString());
    // darktable reads xmp:Label first and its own list only if that is missing or empty. So does this.
    if (listed && state.label.isEmpty()) state.label = labelText(*listed);
    else if (listed && labelFromText(state.label) != *listed) state.conflicting = true;
    return state;
}
Marks marksOf(const State& state) {
    Marks marks;
    const bool hidden = state.flag == Flag::Reject && state.rating == -1;
    marks.stars = hidden ? 0 : state.stars;
    marks.flag = state.flag;
    marks.starsBeforeReject = hidden ? state.stars : 0;
    marks.labelText = state.label;
    marks.label = labelFromText(state.label);
    return marks;
}

bool validLabel(const QString& text) {
    return text.size() <= kMaxLabelLength && text.isValidUtf16() && text == text.trimmed()
        && std::none_of(text.begin(), text.end(), [](QChar c) { return c.category() == QChar::Other_Control || c.unicode() >= 0xFFFE; });
}

// The values each property has to end up with: no entry leaves it alone, nullopt removes it.
struct Assignment { Property property; std::optional<QString> text; };
using Plan = std::vector<Assignment>;
Plan planOf(const Edit& edit, const State& now, const Document& document) {
    const auto has = [&](Property p) { return std::any_of(document.found.begin(), document.found.end(), [&](const Occurrence& o) { return o.property == p; }); };
    // The caller couldn't tell the stars, and neither does the document. So no number may say that there are none.
    const bool unknown = edit.starsUnknown && !edit.stars && !now.saysStars();
    Plan plan;
    const auto set = [&](Property p, const QString& text) { plan.push_back({p, text}); };
    const auto remove = [&](Property p) { if (has(p)) plan.push_back({p, std::nullopt}); };
    const auto endPick = [&] { // of a rejection, or of a pick
        const int pick = edit.flag ? 0 : std::max(0, now.pick.value_or(0));
        set(Pick, QString::number(pick));
        if (pick == 0) remove(Good);
    };
    if (edit.flag == Flag::Reject) {
        set(Rating, QStringLiteral("-1"));
        set(Pick, QStringLiteral("-1"));
        set(Good, QStringLiteral("false"));
        // Always, also 0: it says that the rejection is ours. -1 is no number of stars, so it stands for "not known".
        set(Kept, QString::number(unknown ? -1 : edit.stars.value_or(now.stars)));
    } else if (edit.stars || edit.flag) {
        if (unknown && now.minusRating) remove(Rating); // the one inside the photo counts again
        else if (edit.stars || now.minusRating || now.onlyKept()) set(Rating, QString::number(edit.stars.value_or(now.stars)));
        if (edit.flag == Flag::Pick) {
            set(Pick, QStringLiteral("1"));
            set(Good, QStringLiteral("true"));
        } else if (now.minusPick || (edit.flag && has(Pick))) {
            endPick();
        }
        remove(Kept);
    } else if (has(Kept) && !now.minusRating && !now.unclear && simple(document, kOfRejection)) {
        // Another program has rated the photo since we rejected it. Both go together: the pick alone would reject it again.
        if (now.onlyKept()) set(Rating, QString::number(now.stars));
        if (now.minusPick) endPick();
        remove(Kept);
    }
    if (edit.label) {
        if (edit.label->isEmpty()) remove(LabelName);
        else set(LabelName, *edit.label);
        if (now.listed) { // left alone, it would bring the old color back in darktable
            const auto index = std::find(kDarktableColors.begin(), kDarktableColors.end(), labelFromText(*edit.label));
            set(ColorList, index == kDarktableColors.end() ? QString() : QString::number(index - kDarktableColors.begin()));
        }
    }
    return plan;
}
// What the edited document has to say, whatever the plan was.
Marks expectedAfter(const Edit& edit, const State& now) {
    Marks marks = marksOf(now);
    if (edit.flag == Flag::Reject) {
        marks.starsBeforeReject = edit.stars.value_or(now.stars);
        marks.stars = 0;
        marks.flag = Flag::Reject;
    } else if (edit.stars || edit.flag) {
        marks.stars = edit.stars.value_or(now.stars);
        marks.starsBeforeReject = 0;
        marks.flag = edit.flag.value_or(marks.flag == Flag::Reject ? Flag::None : marks.flag);
    }
    if (edit.label) {
        marks.labelText = *edit.label;
        marks.label = labelFromText(*edit.label);
    }
    return marks;
}
bool holds(const Occurrence& o, const QString& text) {
    if (o.property == ColorList) return o.items.isEmpty() || (o.items.size() == 1 && o.items.first().trimmed() == text); // empty says nothing
    if (o.property == Good) return o.text.trimmed().compare(text, Qt::CaseInsensitive) == 0;
    if (o.property == Rating || o.property == Pick || o.property == Kept) return wholeNumber(o.text, -1, 5) == text.toInt();
    return o.text.trimmed() == text;
}
QByteArray escaped(const QString& text) { return text.toHtmlEscaped().replace(QLatin1Char('\''), QLatin1StringView("&#39;")).toUtf8(); }

struct Splice { Span at; QByteArray with; };
void replaceValue(const Occurrence& o, const QString& text, std::vector<Splice>& splices) {
    const QByteArray value = escaped(text);
    if (o.property == ColorList) splices.push_back({o.value, text.isEmpty() ? QByteArray() : "<" + o.name + ">" + value + "</" + o.name + ">"});
    else if (o.emptyTag) splices.push_back({{o.whole.end - 2, o.whole.end}, ">" + value + "</" + o.name + ">"}); // the /> of <a/>
    else splices.push_back({o.value, value});
}
void removeProperty(const Occurrence& o, QByteArrayView text, std::vector<Splice>& splices) {
    // An element that separates two characters stays, without a value, which every reader takes as none.
    const bool stays = !o.attribute && separates(text, o.whole.begin);
    if (!stays) splices.push_back({o.whole, {}});
    else if (!o.text.isEmpty()) splices.push_back({o.value, {}});
}
void addProperties(const Plan& missing, const Document& document, std::vector<Splice>& splices, Added& log) {
    for (int i = 0; i < kSpaces; ++i) {
        const Place& place = document.withPrefix[i] ? *document.withPrefix[i] : *document.first;
        Added::Tag now{&place};
        QByteArray prefix = place.prefixes[i], added;
        for (const Assignment& change : missing) {
            if (kNames[change.property].uri != kSpaceUris[i]) continue;
            if (prefix.isEmpty()) {
                prefix = place.unused[i];
                log.declarations.push_back({place.description, i, QString::fromUtf8(prefix)});
                ++now.attributes;
                ++now.namespaces;
                added += place.separator + "xmlns:" + prefix + "=\"" + QByteArray(kSpaceUris[i].data()) + '"';
            }
            ++now.attributes;
            log.longestName = std::max<qsizetype>(log.longestName, prefix.size() + 1 + kNames[change.property].name.size());
            added += place.separator + prefix + ':' + QByteArray(kNames[change.property].name.data()) + "=\"" + escaped(*change.text) + '"';
        }
        if (added.isEmpty()) continue;
        splices.push_back({{place.at, place.at}, added});
        const auto same = std::find_if(log.tags.begin(), log.tags.end(), [&](const Added::Tag& t) { return t.place->at == place.at; });
        if (same == log.tags.end()) log.tags.push_back(now);
        else {
            same->attributes += now.attributes;
            same->namespaces += now.namespaces;
        }
    }
}
// Whether a and b agree on everything but the values of the properties in `changed`.
bool sameButFor(unsigned changed, const Document& a, const Document& b) {
    for (unsigned i = 0; i < kProperties; ++i)
        if (!(changed & bit(Property(i))) && a.digests[i] != b.digests[i]) return false;
    return a.digest == b.digest;
}
// Puts what addProperties() made for the inside of a tag into a description of its own.
Splice newDescription(const Document& document, const std::vector<Splice>& attributes) {
    const QByteArray prefix = document.rdfName.first(document.rdfName.indexOf(':') + 1);
    QByteArray tag = '<' + prefix + "Description";
    if (!prefix.isEmpty()) tag += ' ' + prefix + "about=\"\""; // without a prefix there is no way to write it
    for (const Splice& splice : attributes) tag += splice.with;
    tag += "/>";
    const qsizetype at = document.inRdf.at;
    if (!document.rdfIsEmptyTag) return {{at, at}, tag};
    return {{at - 2, at}, '>' + tag + "</" + document.rdfName + '>'}; // the /> of <rdf:RDF/>
}
// Takes the bytes an edit adds out of an xpacket's padding, or gives them back, so that the packet keeps its size.
// Only spaces count. Without any, there is no padding to keep.
void adjustPadding(QByteArrayView text, const Document& document, std::vector<Splice>& splices) {
    const Span padding = document.padding;
    qsizetype growth = 0;
    for (const Splice& splice : splices) growth += splice.with.size() - (splice.at.end - splice.at.begin);
    QByteArray spaces = text.sliced(padding.begin, padding.end - padding.begin).toByteArray();
    const qsizetype last = spaces.lastIndexOf(' ');
    if (growth == 0 || last < 0) return;
    if (growth < 0) {
        // Text behind the root element has a limit, too. Past it, the file just gets shorter.
        const qsizetype room = kMaxValueBytes - (text.size() - document.tail);
        if (room <= 0) return;
        spaces.insert(last + 1, std::min(-growth, room), ' ');
    } else {
        QByteArray kept(spaces.size(), Qt::Uninitialized);
        qsizetype to = kept.size();
        for (qsizetype i = spaces.size() - 1; i >= 0; --i) {
            if (spaces[i] == ' ' && growth > 0) --growth;
            else kept[--to] = spaces[i];
        }
        spaces = kept.sliced(to);
    }
    splices.push_back({padding, spaces});
}
}

const char* refusalName(Refusal refusal) {
    switch (refusal) {
    case Refusal::None: return "none";
    case Refusal::Cancelled: return "cancelled";
    case Refusal::TooLarge: return "too-large";
    case Refusal::TooDeep: return "too-deep";
    case Refusal::TooManyElements: return "too-many-elements";
    case Refusal::TooManyAttributes: return "too-many-attributes";
    case Refusal::ValueTooLong: return "value-too-long";
    case Refusal::NameTooLong: return "name-too-long";
    case Refusal::TooComplex: return "too-complex";
    case Refusal::Doctype: return "doctype";
    case Refusal::Entity: return "entity";
    case Refusal::ProcessingInstruction: return "processing-instruction";
    case Refusal::Encoding: return "encoding";
    case Refusal::InvalidText: return "invalid-text";
    case Refusal::Malformed: return "malformed";
    case Refusal::NotXmp: return "not-xmp";
    case Refusal::SeveralSubjects: return "several-subjects";
    case Refusal::UnsupportedForm: return "unsupported-form";
    case Refusal::NearLimit: return "near-limit";
    case Refusal::InvalidEdit: return "invalid-edit";
    case Refusal::VerificationFailed: return "verification-failed";
    }
    return "unknown";
}

QString labelText(Label label) {
    switch (label) {
    case Label::Red: return QStringLiteral("Red");
    case Label::Orange: return QStringLiteral("Orange");
    case Label::Yellow: return QStringLiteral("Yellow");
    case Label::Green: return QStringLiteral("Green");
    case Label::Blue: return QStringLiteral("Blue");
    case Label::Pink: return QStringLiteral("Pink");
    case Label::Purple: return QStringLiteral("Purple");
    case Label::None:
    case Label::Custom: break;
    }
    return {};
}
Label labelFromText(const QString& text) {
    if (text.isEmpty()) return Label::None;
    for (const Label label : {Label::Red, Label::Orange, Label::Yellow, Label::Green, Label::Blue, Label::Pink, Label::Purple})
        if (text == labelText(label)) return label;
    return Label::Custom;
}

namespace {
// The edit itself. `was` and `is` get what the document said before it and, if it changed, after it.
RewriteResult apply(const QByteArray& document, const Edit& edit, const std::stop_token& cancel, Document* was = nullptr, Document* is = nullptr) {
    RewriteResult result;
    const auto refuse = [](Refusal refusal) { RewriteResult none; none.refusal = refusal; return none; };
    if (edit.stars && (*edit.stars < 0 || *edit.stars > 5)) return refuse(Refusal::InvalidEdit);
    if (edit.label && !validLabel(*edit.label)) return refuse(Refusal::InvalidEdit);

    result.created = document.isEmpty();
    const QByteArray source = result.created ? QByteArray(kNewDocument) : document;
    unsigned needed = 0; // what has to be in a form this engine can edit
    if (edit.stars || edit.flag) needed |= kOfRejection;
    if (edit.label) needed |= bit(LabelName) | bit(ColorList);
    Document before = walk(source, true, cancel);
    if (before.refusal != Refusal::None) return refuse(before.refusal);
    if (before.editRefusal != Refusal::None) return refuse(before.editRefusal);
    if (!simple(before, needed)) return refuse(Refusal::UnsupportedForm);
    const State state = stateOf(before);
    result.before = result.after = marksOf(state);
    result.work = before.work;

    // Every place that holds a property gets the new value, so no program finds an old one.
    const Plan plan = planOf(edit, state, before);
    unsigned changes = 0;
    for (const Assignment& change : plan) changes |= bit(change.property);
    std::vector<Splice> splices;
    Plan missing;
    Added added;
    added.properties = changes;
    const qsizetype bom = source.startsWith(kBom) ? kBom.size() : 0;
    for (const Assignment& change : plan) {
        bool present = false;
        for (const Occurrence& o : before.found) {
            if (o.property != change.property) continue;
            present = true;
            if (!change.text) removeProperty(o, QByteArrayView(source).sliced(bom), splices);
            else if (!holds(o, *change.text)) replaceValue(o, *change.text, splices);
        }
        if (!present && change.text) missing.push_back(change);
    }
    if (!before.first && !missing.empty()) {
        added.description = true;
        before.first = before.inRdf;
        std::vector<Splice> attributes;
        addProperties(missing, before, attributes, added);
        splices.push_back(newDescription(before, attributes));
    } else {
        addProperties(missing, before, splices, added);
    }
    if (splices.empty()) {
        result.created = false;
        result.bytes = document;
        if (was) *was = std::move(before);
        return result;
    }

    adjustPadding(QByteArrayView(source).sliced(bom), before, splices);
    if (cancel.stop_requested()) return refuse(Refusal::Cancelled);
    std::stable_sort(splices.begin(), splices.end(), [](const Splice& a, const Splice& b) { return a.at.begin < b.at.begin; });
    qsizetype copied = 0;
    for (const Splice& splice : splices) {
        if (splice.at.begin + bom < copied || splice.at.end < splice.at.begin) return refuse(Refusal::VerificationFailed);
        result.bytes += QByteArrayView(source).sliced(copied, splice.at.begin + bom - copied);
        result.bytes += splice.with;
        copied = splice.at.end + bom;
    }
    result.bytes += QByteArrayView(source).sliced(copied);

    // Nothing is returned that this engine could not read back, that lacks the edit, or that lost anything else.
    Document after = walk(result.bytes, true, cancel, added);
    result.work += after.work;
    switch (after.refusal) {
    case Refusal::None: break;
    case Refusal::Cancelled: case Refusal::TooLarge: case Refusal::TooManyElements: case Refusal::TooManyAttributes: case Refusal::TooComplex:
    case Refusal::ValueTooLong: case Refusal::NameTooLong: return refuse(after.refusal);
    default: return refuse(Refusal::VerificationFailed);
    }
    if (!sameButFor(changes, before, after) || after.editRefusal != Refusal::None) return refuse(Refusal::VerificationFailed);
    for (const Assignment& change : plan) {
        const auto count = std::count_if(after.found.begin(), after.found.end(), [&](const Occurrence& o) { return o.property == change.property; });
        const bool right = std::all_of(after.found.begin(), after.found.end(), [&](const Occurrence& o) {
            return o.property != change.property || (o.simple && (change.text ? holds(o, *change.text) : !o.attribute && o.text.isEmpty())); });
        if (!right || (change.text && count == 0)) return refuse(Refusal::VerificationFailed);
    }
    result.after = marksOf(stateOf(after));
    if (result.after != expectedAfter(edit, state)) return refuse(Refusal::VerificationFailed);
    result.changed = true;
    if (was) *was = std::move(before);
    if (is) *is = std::move(after);
    return result;
}
// Whether an edit that ends a rejection could take this document past a limit. Nothing is tried out: the pass that read the
// document has counted everything needed. Why no such edit can exceed what is reserved here:
//  1. Such an edit sets stars, no flag or a pick, or stars with either. It writes no more than a rating of one digit, a pick of
//     one digit and good="true". Every other change removes RatingBeforeReject or `good`. So the first loop has all growth.
//  2. What is missing goes in as attributes, by the same addProperties() and in the same places. This counts its bytes, its
//     names (a new prefix is always short), and for each tag its attributes and namespaces; an edit that adds fewer of them costs less in every sum.
//  3. A namespace more in a tag costs `inside` comparisons below it, and nothing elsewhere.
//  4. Removing elements joins the texts around them. `joined` is the longest there can be if all of them go.
//  5. No element is added, because a rejected photo has a description, so elements and depth stay as they are.
// What this doesn't deduct is what the same edit removes or takes from the padding: at most that far from a limit, a rejection
// is hidden without need. The same goes for texts around a `good` that would stay, because there is no pick.
bool nearLimit(const Document& document) {
    qsizetype size = document.size;
    Plan missing;
    for (const Assignment& change : Plan{{Rating, QStringLiteral("5")}, {Pick, QStringLiteral("1")}, {Good, QStringLiteral("true")}}) {
        bool present = false;
        for (const Occurrence& o : document.found) {
            if (o.property != change.property) continue;
            present = true;
            const qsizetype grows = o.emptyTag ? change.text->size() + o.name.size() + 2 : change.text->size() - (o.value.end - o.value.begin);
            size += std::max<qsizetype>(grows, 0); // as replaceValue() writes it
        }
        if (!present) missing.push_back(change);
    }
    std::vector<Splice> splices;
    Added added;
    addProperties(missing, document, splices, added);
    for (const Splice& splice : splices) size += splice.with.size();
    qint64 names = document.names;
    for (const Added::Tag& tag : added.tags) {
        const Counted& p = tag.place->counted;
        if (p.attributes + tag.attributes > kMaxAttributes) return true;
        names += comparisons(p.attributes + tag.attributes, p.inScope + tag.namespaces) - comparisons(p.attributes, p.inScope) + qint64(tag.namespaces) * tag.place->inside;
    }
    return size > kMaxBytes || names > kMaxNameWork || added.longestName > kMaxNameBytes || document.joined > kMaxValueBytes;
}
// The marks as every caller gets them. A photo is reported as rejected only if that can be ended: whoever deletes rejected
// photos relies on it. `stuck` gets the reason why not.
State settled(const Document& document, Refusal& stuck) {
    const State state = stateOf(document);
    stuck = document.editRefusal;
    if (stuck == Refusal::None && (state.minusRating || state.minusPick) && !simple(document, kOfRejection)) stuck = Refusal::UnsupportedForm;
    if (state.flag != Flag::Reject || !nearLimit(document)) return state;
    stuck = Refusal::NearLimit;
    return stateOf(document, true);
}
}

ReadResult read(const QByteArray& document, std::stop_token cancel) {
    ReadResult result;
    if (document.isEmpty()) return result;
    const Document parsed = walk(document, false, cancel);
    result.refusal = result.editRefusal = parsed.refusal;
    result.work = parsed.work;
    if (parsed.refusal != Refusal::None) return result;
    const State state = settled(parsed, result.editRefusal);
    result.marks = marksOf(state);
    result.hasStars = state.rating.has_value() || state.onlyKept();
    result.hasFlag = state.pick.has_value() || state.minusRating;
    result.hasLabel = !state.label.isEmpty();
    result.starsUnknown = state.starsUnknown();
    result.conflicting = state.conflicting;
    return result;
}

RewriteResult rewrite(const QByteArray& document, const Edit& edit, std::stop_token cancel) {
    Document before, after;
    RewriteResult result = apply(document, edit, cancel, &before, &after);
    if (result.refusal != Refusal::None) return result;
    const auto refuse = [](Refusal refusal) { RewriteResult none; none.refusal = refusal; return none; };
    Refusal stuck = Refusal::None;
    result.before = result.after = marksOf(settled(before, stuck));
    if (result.changed) result.after = marksOf(settled(after, stuck));
    if (edit.flag == Flag::Reject && result.after.flag != Flag::Reject) return refuse(stuck); // never one that couldn't be ended
    return result;
}

bool detail::differOnlyIn(const QStringList& properties, const QByteArray& before, const QByteArray& after) {
    unsigned changed = 0;
    for (unsigned i = 0; i < kProperties; ++i)
        if (properties.contains(kNames[i].name)) changed |= bit(Property(i));
    const Document a = walk(before, true, {}), b = walk(after, true, {});
    return a.refusal == Refusal::None && b.refusal == Refusal::None && sameButFor(changed, a, b);
}

Fingerprint fingerprint(const QByteArray& document, qint64 modified) {
    return {true, document.size(), modified, QCryptographicHash::hash(document, QCryptographicHash::Sha256)};
}
Change compare(const Fingerprint& whenRead, const Fingerprint& now) {
    if (!whenRead.exists || !now.exists) return whenRead.exists == now.exists ? Change::Same : now.exists ? Change::Appeared : Change::Gone;
    if (whenRead.sha256 != now.sha256 || whenRead.size != now.size) return Change::Changed;
    return whenRead.modified == now.modified ? Change::Same : Change::Touched;
}

namespace {
QString nameOf(const std::filesystem::path& path) {
#ifdef Q_OS_WIN
    return QString::fromStdWString(path.filename().native());
#else
    return QFile::decodeName(path.filename().c_str());
#endif
}
QString stemOf(const QString& name) { // as ASSET-GROUP splits it: up to the last dot, and .hidden has no extension
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.first(dot) : name;
}
// Whether a file of this name may have a sidecar of its own: what ASSET-GROUP puts in a group, what the viewer
// opens, and other formats.
// A list of its own, because this library links nothing of the viewer; everyPhotoFormatOwnsItsFullName compares them.
bool namesAPhoto(const QString& name) {
    static constexpr QLatin1StringView kExtensions[] = {
        QLatin1StringView("jpg"), QLatin1StringView("jpeg"), QLatin1StringView("heic"), QLatin1StringView("heif"), QLatin1StringView("avif"),
        QLatin1StringView("jxl"), QLatin1StringView("tif"), QLatin1StringView("tiff"), QLatin1StringView("png"), QLatin1StringView("apng"),
        QLatin1StringView("webp"), QLatin1StringView("gif"), QLatin1StringView("bmp"), QLatin1StringView("tga"), QLatin1StringView("ico"), QLatin1StringView("mov"),
        QLatin1StringView("mp4"), QLatin1StringView("dng"), QLatin1StringView("cr2"), QLatin1StringView("cr3"), QLatin1StringView("nef"),
        QLatin1StringView("nrw"), QLatin1StringView("arw"), QLatin1StringView("sr2"), QLatin1StringView("raf"), QLatin1StringView("orf"),
        QLatin1StringView("rw2"), QLatin1StringView("pef"), QLatin1StringView("iiq")};
    // Nothing here opens or groups these, but darktable and others write IMG.SRW.xmp for them: raw formats, PSD and HIF.
    static constexpr QLatin1StringView kOthers[] = {
        QLatin1StringView("3fr"), QLatin1StringView("ari"), QLatin1StringView("arq"), QLatin1StringView("bay"), QLatin1StringView("cap"),
        QLatin1StringView("crw"), QLatin1StringView("dcr"), QLatin1StringView("dcs"), QLatin1StringView("drf"), QLatin1StringView("eip"),
        QLatin1StringView("erf"), QLatin1StringView("fff"), QLatin1StringView("gpr"), QLatin1StringView("hif"), QLatin1StringView("k25"),
        QLatin1StringView("kdc"), QLatin1StringView("mdc"), QLatin1StringView("mef"), QLatin1StringView("mos"), QLatin1StringView("mrw"),
        QLatin1StringView("psd"), QLatin1StringView("ptx"), QLatin1StringView("raw"), QLatin1StringView("rwl"), QLatin1StringView("rwz"),
        QLatin1StringView("srf"), QLatin1StringView("srw"), QLatin1StringView("x3f")};
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0) return false;
    const auto matches = [&](QLatin1StringView e) { return QStringView(name).sliced(dot + 1).compare(e, Qt::CaseInsensitive) == 0; };
    return std::any_of(std::begin(kExtensions), std::end(kExtensions), matches) || std::any_of(std::begin(kOthers), std::end(kOthers), matches);
}
}

SidecarChoice sidecarsOf(const assets::Member& photo, const assets::GroupingSnapshot& folder, bool truncated) {
    const auto key = [&](const QString& name) { return folder.caseSensitive ? name : name.toCaseFolded(); };
    const QString name = key(nameOf(photo.path)), stem = key(stemOf(nameOf(photo.path)));
    SidecarChoice choice;
    std::vector<std::filesystem::path> plain;
    // IMG.CR2.xmp describes IMG.CR2, so IMG.CR2.jpg can neither read nor create it, whether or not the RAW is there.
    const bool stemIsAPhoto = namesAPhoto(stem);
    bool ownsStem = !stemIsAPhoto && (photo.role == assets::Role::Raw || photo.role == assets::Role::Rendered);
    // A snapshot leaves out files that stand alone and formats it doesn't group, so it can't always say.
    choice.incomplete = truncated || photo.role == assets::Role::Other;
    for (const assets::Group& group : folder.groups) {
        const auto has = [&](assets::GroupFlag flag) { return (group.flags & std::uint32_t(flag)) != 0; };
        choice.incomplete = choice.incomplete || has(assets::GroupFlag::Incomplete);
        const bool member = std::any_of(group.members.begin(), group.members.end(),
            [&](const assets::Member& m) { return m.role != assets::Role::Sidecar && key(nameOf(m.path)) == name; });
        const bool usable = member && !stemIsAPhoto && !has(assets::GroupFlag::Collision) && !has(assets::GroupFlag::AmbiguousSidecar);
        for (const assets::Member& m : group.members) {
            if (m.role != assets::Role::Sidecar) continue;
            const QString described = key(stemOf(nameOf(m.path)));
            if (m.sidecar == assets::SidecarStyle::FullName && described == name) choice.existing.push_back(m.path);
            else if (m.sidecar == assets::SidecarStyle::Stem && described == stem) {
                if (usable) plain.push_back(m.path);
                else choice.ambiguous = true;
            }
        }
        const bool sameStem = group.stemKey == stem.toStdString();
        if ((member || sameStem) && group.members.size() >= assets::kMaxMembers) choice.incomplete = true; // it may have lost some
        if (sameStem && !usable) ownsStem = false;
    }
    choice.existing.insert(choice.existing.end(), plain.begin(), plain.end());
    if (choice.existing.empty()) {
        choice.create = photo.path;
        if (ownsStem) choice.create.replace_extension(".xmp");
        else choice.create += ".xmp";
    }
    return choice;
}
}
