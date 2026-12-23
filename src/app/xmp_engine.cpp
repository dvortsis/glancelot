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
bool isSpaceUri(QStringView uri) { return std::find(std::begin(kSpaceUris), std::end(kSpaceUris), uri) != std::end(kSpaceUris); }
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

// The limits and the hard refusals, before the XML parser sees anything. `text` has no byte order mark.
Refusal screen(QByteArrayView text, const std::stop_token& cancel) {
    if (!text.isValidUtf8()) return Refusal::InvalidText;
    for (const char c : text)
        if (static_cast<unsigned char>(c) < 0x20 && !isSpace(c)) return Refusal::InvalidText;
    if (text.contains("\xEF\xBF\xBE") || text.contains("\xEF\xBF\xBF")) return Refusal::InvalidText;

    Lexer lexer(text);
    std::vector<int> scope{0}; // namespaces declared up to each open element
    qint64 lookups = 0;
    qsizetype run = 0;         // text since the last tag
    int elements = 0;
    for (unsigned count = 0;; ++count) {
        if (count % 256 == 0 && cancel.stop_requested()) return Refusal::Cancelled;
        const Token token = lexer.next();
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
            run += token.piece == Piece::Text ? body.size() : body.size() - 12; // without <![CDATA[ and ]]>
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
            int attributes = 0, namespaces = 0;
            Refusal refusal = Refusal::None;
            const bool valid = lexer.attributes(token, [&](const Attribute& a) {
                const QByteArrayView value = lexer.view(a.value);
                if (++attributes > kMaxAttributes) refusal = Refusal::TooManyAttributes;
                else if (value.size() > kMaxValueBytes) refusal = Refusal::ValueTooLong;
                else if (namesAnEntity(value)) refusal = Refusal::Entity;
                namespaces += lexer.view(a.name).startsWith("xmlns");
                return refusal == Refusal::None;
            });
            if (refusal != Refusal::None) return refusal;
            if (!valid) return Refusal::Malformed;
            const int inScope = scope.back() + namespaces;
            lookups += qint64(1 + attributes) * inScope;
            if (lookups > kMaxNamespaceLookups) return Refusal::TooManyNamespaces;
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
    Span padding;                      // the white space before <?xpacket end?>
    QByteArray digest;                 // of everything but the ignored properties
};
struct Binding { int depth{}; QString prefix, uri; };

Place placeIn(const Lexer& lexer, const Token& tag, const std::vector<Binding>& bindings, bool findUnused) {
    Place place{lexer.name(tag).end, " ", {}, {}};
    lexer.attributes(tag, [&](const Attribute& a) {
        place.at = a.value.end + 1;
        place.separator = lexer.view({a.space, a.name.begin}).toByteArray();
        return true;
    });
    const auto uriOf = [&](const QString& prefix) {
        const auto last = std::find_if(bindings.rbegin(), bindings.rend(), [&](const Binding& b) { return b.prefix == prefix; });
        return last == bindings.rend() ? QString() : last->uri;
    };
    for (int i = 0; i < kSpaces; ++i) {
        const auto bound = std::find_if(bindings.rbegin(), bindings.rend(),
            [&](const Binding& b) { return !b.prefix.isEmpty() && b.uri == kSpaceUris[i] && uriOf(b.prefix) == kSpaceUris[i]; });
        if (bound != bindings.rend()) place.prefixes[i] = bound->prefix.toUtf8();
        if (!findUnused) continue;
        QString name = kSpacePrefixes[i];
        for (int n = 1; !uriOf(name).isEmpty(); ++n) name = kSpacePrefixes[i] + QString::number(n);
        place.unused[i] = name.toUtf8();
    }
    return place;
}

// Hashes what a document says. White space inside tags and the choice of quotes don't count; text, comments, prefixes,
// CDATA sections, the order of attributes and every byte around the root element do.
class Digest {
public:
    void add(char kind, std::initializer_list<QStringView> fields) {
        inText_ = false;
        hash_.addData(QByteArrayView(&kind, 1));
        for (const QStringView field : fields) put(field);
    }
    void text(QStringView text) { // the parser may hand over one text in several parts
        if (!inText_) add('t', {});
        inText_ = true;
        hash_.addData(QByteArrayView(reinterpret_cast<const char*>(text.utf16()), text.size() * 2));
    }
    void raw(QByteArrayView bytes) { add('r', {}); hash_.addData(bytes); }
    QByteArray result() const { return hash_.result(); }

private:
    void put(QStringView field) {
        const qint64 size = field.size();
        hash_.addData(QByteArrayView(reinterpret_cast<const char*>(&size), sizeof size));
        hash_.addData(QByteArrayView(reinterpret_cast<const char*>(field.utf16()), field.size() * 2));
    }
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    bool inText_{};
};

// Reads a whole document. The parser and the lexer go through it side by side and have to agree on every tag, so a byte
// range always belongs to the name the parser reported.
class Walker {
public:
    Walker(QByteArrayView text, unsigned ignored, bool added, const std::stop_token& cancel)
        : text_(text), ignored_(ignored), added_(added), cancel_(cancel), lexer_(text), xml_(QUtf8StringView(text.data(), text.size())) {
        xml_.setEntityExpansionLimit(0);
    }
    Document run() {
        if (out_.refusal = screen(text_, cancel_); out_.refusal != Refusal::None) return std::move(out_);
        Span root;
        for (unsigned count = 0; !xml_.atEnd(); ++count) {
            if (count % 256 == 0 && cancel_.stop_requested()) return refuse(Refusal::Cancelled);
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
        digest_.raw(text_.first(root.begin));
        digest_.raw(text_.sliced(root.end, out_.padding.begin - root.end));
        for (qsizetype i = out_.padding.begin; i < out_.padding.end; ++i) // the number of spaces may change, nothing else
            if (text_[i] != ' ') digest_.raw(text_.sliced(i, 1));
        digest_.raw(text_.sliced(out_.padding.end));
        out_.digest = digest_.result();
        return std::move(out_);
    }

private:
    static Document refuse(Refusal refusal) {
        Document none;
        none.refusal = refusal;
        return none;
    }
    void findPadding(Span root) {
        out_.padding = {root.end, root.end};
        if (!text_.first(root.begin).contains("<?xpacket begin")) return;
        Lexer lexer(text_.sliced(root.end));
        Token last;
        for (Token token = lexer.next(); token.piece != Piece::Finished; last = token, token = lexer.next())
            if (last.piece == Piece::Text && last.end > last.begin && token.piece == Piece::Instruction && text_.sliced(root.end + token.begin).startsWith("<?xpacket end"))
                out_.padding = {root.end + last.begin, root.end + last.end};
    }
    void blockEdits(Refusal refusal) { if (out_.editRefusal == Refusal::None) out_.editRefusal = refusal; }

    // Moves the lexer to the tag the parser is at.
    bool advance(bool start) {
        if (!start && std::exchange(closed_, false)) return true; // the end of <a/>
        do tag_ = lexer_.next();
        while (tag_.piece < Piece::Start);
        if (tag_.piece != Piece::End && tag_.piece != Piece::Start && tag_.piece != Piece::Empty) return false;
        closed_ = tag_.piece == Piece::Empty;
        return start == (tag_.piece != Piece::End) && xml_.qualifiedName() == utf8(lexer_.view(lexer_.name(tag_)));
    }
    bool isRdf(QLatin1StringView name) const { return xml_.name() == name && xml_.namespaceUri() == kRdfUri; }

    void start() {
        if (depth_ <= 3) // the deepest rdf:Description of interest: x:xmpmeta, rdf:RDF, rdf:Description
            for (const auto& d : xml_.namespaceDeclarations()) bindings_.push_back({depth_, d.prefix().toString(), d.namespaceUri().toString()});
        if (open_ != NoProperty) insideProperty();
        else if (inDescription_ && depth_ == rdf_ + 2) startProperty();
        else if (inRdf_ && depth_ == rdf_ + 1 && isRdf(QLatin1StringView("Description"))) startDescription();
        else if (depth_ == 1 && (xml_.name() == QLatin1StringView("xmpmeta") || xml_.name() == QLatin1StringView("xapmeta"))) meta_ = xml_.namespaceUri() == kMetaUri;
        else if ((depth_ == 1 || (depth_ == 2 && meta_)) && isRdf(QLatin1StringView("RDF"))) {
            if (rdf_) blockEdits(Refusal::UnsupportedForm); // a second one: which counts is anybody's guess
            else {
                rdf_ = depth_;
                inRdf_ = true;
                out_.rdfIsEmptyTag = tag_.piece == Piece::Empty;
                out_.rdfName = xml_.qualifiedName().toUtf8();
                out_.inRdf = placeIn(lexer_, tag_, bindings_, true);
                out_.inRdf.at = tag_.end;
                out_.inRdf.separator = " ";
            }
        }
        if (skipping()) return;
        const bool described = inDescription_ && depth_ == rdf_ + 1;
        digest_.add('<', {xml_.namespaceUri(), xml_.qualifiedName()});
        for (const auto& d : xml_.namespaceDeclarations())
            if (!isSpaceUri(d.namespaceUri())) digest_.add('n', {d.prefix(), d.namespaceUri()});
        for (const auto& a : xml_.attributes()) {
            const Property property = described ? propertyOf(a.namespaceUri(), a.name()) : NoProperty;
            if (property == NoProperty || !(ignored_ & bit(property))) digest_.add('a', {a.namespaceUri(), a.qualifiedName(), a.value()});
        }
    }
    void end() {
        if (!skipping()) digest_.add('>', {});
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
        if (skipping() || depth_ == 0) return; // around the root, run() takes the bytes themselves
        if (type == QXmlStreamReader::Characters && !xml_.isCDATA()) digest_.text(xml_.text());
        else if (type == QXmlStreamReader::Characters) digest_.add('c', {xml_.text()});
        else if (type == QXmlStreamReader::Comment) digest_.add('!', {xml_.text()});
        else digest_.add('?', {xml_.processingInstructionTarget(), xml_.processingInstructionData(), xml_.text()});
    }
    bool skipping() const { return hidden_ || (open_ != NoProperty && (ignored_ & bit(open_))); }

    void startDescription() {
        inDescription_ = true;
        const auto attributes = xml_.attributes();
        if (std::exchange(added_, false)) { // rewrite() put this one in: it holds nothing but the edit
            hidden_ = true;
            if (tag_.piece != Piece::Empty) blockEdits(Refusal::UnsupportedForm);
            for (const auto& a : attributes) {
                const Property property = propertyOf(a.namespaceUri(), a.name());
                if (property == NoProperty ? !a.value().isEmpty() || a.name() != QLatin1StringView("about") : !(ignored_ & bit(property))) blockEdits(Refusal::UnsupportedForm);
            }
        }
        // A later description sees other prefixes than the first only if it declares some.
        if (!out_.first || (!(out_.withPrefix[0] && out_.withPrefix[1] && out_.withPrefix[2]) && !xml_.namespaceDeclarations().isEmpty())) {
            const Place place = placeIn(lexer_, tag_, bindings_, !out_.first);
            if (!out_.first) out_.first = place;
            for (int i = 0; i < kSpaces; ++i)
                if (!out_.withPrefix[i] && !place.prefixes[i].isEmpty()) out_.withPrefix[i] = place;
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
        for (const auto& a : xml_.attributes()) // a language changes nothing about these values; anything else is a qualifier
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
    unsigned ignored_;
    bool added_;     // the first description is one that rewrite() added
    bool hidden_{};  // the parser is at that one
    const std::stop_token& cancel_;
    Lexer lexer_;
    QXmlStreamReader xml_;
    Document out_;
    Digest digest_;
    Token tag_;
    std::vector<Binding> bindings_;
    QString about_;
    int depth_{}, rdf_{};
    bool closed_{}, meta_{}, inRdf_{}, inDescription_{};
    Property open_{NoProperty};
};

Document walk(const QByteArray& bytes, unsigned ignored, const std::stop_token& cancel, bool added = false) {
    Document refused;
    if (cancel.stop_requested()) refused.refusal = Refusal::Cancelled;
    else if (bytes.size() > kMaxBytes) refused.refusal = Refusal::TooLarge;
    else if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF") || bytes.startsWith(QByteArrayView("<\0", 2)) || bytes.startsWith('\0'))
        refused.refusal = Refusal::Encoding; // UTF-16 or UTF-32, with or without a byte order mark
    if (refused.refusal != Refusal::None) return refused;
    return Walker(QByteArrayView(bytes).sliced(bytes.startsWith(kBom) ? kBom.size() : 0), ignored, added, cancel).run();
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
    std::optional<int> rating, pick, kept;
    QString label;
    bool listed{}; // darktable's list has a color
    bool conflicting{};
};
State stateOf(const Document& document) {
    State state;
    std::optional<QString> label;
    std::optional<Label> listed;
    const auto keep = [&](auto& kept, const auto& value) {
        if (!value) return;
        if (!kept) kept = value;
        else if (*kept != *value) state.conflicting = true;
    };
    for (const Occurrence& o : document.found) {
        if (o.property == ColorList) for (const QString& item : o.items) keep(listed, darktableColor(item));
        if (!o.simple) continue;
        if (o.property == Rating) keep(state.rating, wholeNumber(o.text, -1, 5));
        if (o.property == Pick) keep(state.pick, wholeNumber(o.text, -1, 1));
        if (o.property == Kept && !state.kept) state.kept = wholeNumber(o.text, 1, 5);
        if (o.property == LabelName) keep(label, std::optional(o.text.trimmed()));
    }
    if (state.rating != -1) state.kept.reset(); // another program has changed the rating since: its value wins
    state.listed = listed.has_value();
    state.label = label.value_or(QString());
    // darktable reads xmp:Label first and its own list only if that is missing or empty. So does this.
    if (listed && state.label.isEmpty()) state.label = labelText(*listed);
    else if (listed && labelFromText(state.label) != *listed) state.conflicting = true;
    if (state.rating == -1 && state.pick == 1) state.conflicting = true;
    return state;
}
Marks marksOf(const State& state) {
    Marks marks;
    marks.stars = std::max(0, state.rating.value_or(0));
    marks.flag = state.rating == -1 || state.pick == -1 ? Flag::Reject : state.pick == 1 ? Flag::Pick : Flag::None;
    marks.starsBeforeReject = state.kept.value_or(0);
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
    Plan plan;
    const auto set = [&](Property p, const QString& text) { plan.push_back({p, text}); };
    std::optional<int> rating = edit.stars, kept;
    if (edit.flag == Flag::Reject) {
        if (!edit.stars) kept = now.rating == -1 ? now.kept : now.rating;
        rating = -1;
    } else if (!edit.stars && now.rating == -1) {
        if (edit.flag) rating = now.kept.value_or(0);
        else kept = now.kept;
    }
    if (rating) set(Rating, QString::number(*rating));
    // Every write leaves our property right: there while it is needed, gone when it isn't.
    if (kept.value_or(0) > 0) set(Kept, QString::number(*kept));
    else if (has(Kept)) plan.push_back({Kept, std::nullopt});

    if (edit.flag == Flag::Pick || edit.flag == Flag::Reject) {
        const bool pick = edit.flag == Flag::Pick;
        set(Pick, pick ? QStringLiteral("1") : QStringLiteral("-1"));
        set(Good, pick ? QStringLiteral("true") : QStringLiteral("false"));
    } else if ((edit.flag && has(Pick)) || (edit.stars && now.rating == -1 && now.pick == -1)) {
        set(Pick, QStringLiteral("0"));
        plan.push_back({Good, std::nullopt});
    }
    if (edit.label) {
        plan.push_back({LabelName, edit.label->isEmpty() ? std::nullopt : edit.label});
        if (now.listed) { // left alone, it would bring the old color back in darktable
            const auto index = std::find(kDarktableColors.begin(), kDarktableColors.end(), labelFromText(*edit.label));
            set(ColorList, index == kDarktableColors.end() ? QString() : QString::number(index - kDarktableColors.begin()));
        }
    }
    return plan;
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
void addProperties(const Plan& missing, const Document& document, std::vector<Splice>& splices) {
    for (int i = 0; i < kSpaces; ++i) {
        const Place& place = document.withPrefix[i] ? *document.withPrefix[i] : *document.first;
        QByteArray prefix = place.prefixes[i], added;
        for (const Assignment& change : missing) {
            if (kNames[change.property].uri != kSpaceUris[i]) continue;
            if (prefix.isEmpty()) {
                prefix = place.unused[i];
                added += place.separator + "xmlns:" + prefix + "=\"" + QByteArray(kSpaceUris[i].data()) + '"';
            }
            added += place.separator + prefix + ':' + QByteArray(kNames[change.property].name.data()) + "=\"" + escaped(*change.text) + '"';
        }
        if (!added.isEmpty()) splices.push_back({{place.at, place.at}, added});
    }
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
void adjustPadding(QByteArrayView text, Span padding, std::vector<Splice>& splices) {
    qsizetype growth = 0;
    for (const Splice& splice : splices) growth += splice.with.size() - (splice.at.end - splice.at.begin);
    QByteArray spaces = text.sliced(padding.begin, padding.end - padding.begin).toByteArray();
    const qsizetype last = spaces.lastIndexOf(' ');
    if (growth == 0 || last < 0) return;
    if (growth < 0) {
        spaces.insert(last + 1, -growth, ' ');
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
    case Refusal::TooManyNamespaces: return "too-many-namespaces";
    case Refusal::Doctype: return "doctype";
    case Refusal::Entity: return "entity";
    case Refusal::ProcessingInstruction: return "processing-instruction";
    case Refusal::Encoding: return "encoding";
    case Refusal::InvalidText: return "invalid-text";
    case Refusal::Malformed: return "malformed";
    case Refusal::NotXmp: return "not-xmp";
    case Refusal::SeveralSubjects: return "several-subjects";
    case Refusal::UnsupportedForm: return "unsupported-form";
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

ReadResult read(const QByteArray& document, std::stop_token cancel) {
    ReadResult result;
    if (document.isEmpty()) return result;
    const Document parsed = walk(document, 0, cancel);
    result.refusal = parsed.refusal;
    result.editRefusal = parsed.refusal != Refusal::None ? parsed.refusal : parsed.editRefusal;
    if (parsed.refusal != Refusal::None) return result;
    const State state = stateOf(parsed);
    result.marks = marksOf(state);
    result.hasStars = state.rating.has_value();
    result.hasFlag = state.pick.has_value() || state.rating == -1;
    result.hasLabel = !state.label.isEmpty();
    result.conflicting = state.conflicting;
    return result;
}

RewriteResult rewrite(const QByteArray& document, const Edit& edit, std::stop_token cancel) {
    RewriteResult result;
    const auto refuse = [](Refusal refusal) { RewriteResult none; none.refusal = refusal; return none; };
    if (edit.stars && (*edit.stars < 0 || *edit.stars > 5 || (*edit.stars > 0 && edit.flag == Flag::Reject))) return refuse(Refusal::InvalidEdit);
    if (edit.label && !validLabel(*edit.label)) return refuse(Refusal::InvalidEdit);

    result.created = document.isEmpty();
    const QByteArray source = result.created ? QByteArray(kNewDocument) : document;
    unsigned touched = bit(Kept);
    if (edit.stars || edit.flag) touched |= bit(Rating) | bit(Pick) | bit(Good);
    if (edit.label) touched |= bit(LabelName) | bit(ColorList);
    Document before = walk(source, touched, cancel);
    if (before.refusal != Refusal::None) return refuse(before.refusal);
    if (before.editRefusal != Refusal::None) return refuse(before.editRefusal);
    for (const Occurrence& o : before.found)
        if ((touched & bit(o.property)) && !o.simple) return refuse(Refusal::UnsupportedForm);
    const State state = stateOf(before);
    result.before = result.after = marksOf(state);

    // Every place that holds a property gets the new value, so no program finds an old one.
    const Plan plan = planOf(edit, state, before);
    std::vector<Splice> splices;
    Plan missing;
    for (const Assignment& change : plan) {
        bool present = false;
        for (const Occurrence& o : before.found) {
            if (o.property != change.property) continue;
            present = true;
            if (!change.text) splices.push_back({o.whole, {}});
            else if (!holds(o, *change.text)) replaceValue(o, *change.text, splices);
        }
        if (!present && change.text) missing.push_back(change);
    }
    const bool addsDescription = !before.first && !missing.empty();
    if (addsDescription) {
        before.first = before.inRdf;
        std::vector<Splice> attributes;
        addProperties(missing, before, attributes);
        splices.push_back(newDescription(before, attributes));
    } else {
        addProperties(missing, before, splices);
    }
    if (splices.empty()) {
        result.created = false;
        result.bytes = document;
        return result;
    }

    const qsizetype bom = source.startsWith(kBom) ? kBom.size() : 0;
    adjustPadding(QByteArrayView(source).sliced(bom), before.padding, splices);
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
    const Document after = walk(result.bytes, touched, cancel, addsDescription);
    switch (after.refusal) {
    case Refusal::None: break;
    case Refusal::Cancelled: case Refusal::TooLarge: case Refusal::TooManyAttributes: case Refusal::TooManyNamespaces: return refuse(after.refusal);
    default: return refuse(Refusal::VerificationFailed);
    }
    if (after.digest != before.digest || after.editRefusal != Refusal::None) return refuse(Refusal::VerificationFailed);
    for (const Assignment& change : plan) {
        const auto count = std::count_if(after.found.begin(), after.found.end(), [&](const Occurrence& o) { return o.property == change.property; });
        const bool right = std::all_of(after.found.begin(), after.found.end(), [&](const Occurrence& o) {
            return o.property != change.property || (change.text && o.simple && holds(o, *change.text)); });
        if (!right || (change.text && count == 0)) return refuse(Refusal::VerificationFailed);
    }
    result.after = marksOf(stateOf(after));
    result.changed = true;
    return result;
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
}

SidecarChoice sidecarsOf(const assets::Member& photo, const assets::GroupingSnapshot& folder) {
    const auto key = [&](const QString& name) { return folder.caseSensitive ? name : name.toCaseFolded(); };
    const QString name = key(nameOf(photo.path)), stem = key(stemOf(nameOf(photo.path)));
    SidecarChoice choice;
    std::vector<std::filesystem::path> plain;
    bool ownsStem = photo.role == assets::Role::Raw || photo.role == assets::Role::Rendered;
    for (const assets::Group& group : folder.groups) {
        const auto has = [&](assets::GroupFlag flag) { return (group.flags & std::uint32_t(flag)) != 0; };
        choice.incomplete = choice.incomplete || has(assets::GroupFlag::Incomplete);
        const bool member = std::any_of(group.members.begin(), group.members.end(),
            [&](const assets::Member& m) { return m.role != assets::Role::Sidecar && key(nameOf(m.path)) == name; });
        const bool usable = member && !has(assets::GroupFlag::Collision) && !has(assets::GroupFlag::AmbiguousSidecar);
        for (const assets::Member& m : group.members) {
            if (m.role != assets::Role::Sidecar) continue;
            const QString described = key(stemOf(nameOf(m.path)));
            if (m.sidecar == assets::SidecarStyle::FullName && described == name) choice.existing.push_back(m.path);
            else if (m.sidecar == assets::SidecarStyle::Stem && described == stem) {
                if (usable) plain.push_back(m.path);
                else choice.ambiguous = true;
            }
        }
        if (group.stemKey == stem.toStdString() && !usable) ownsStem = false;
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
