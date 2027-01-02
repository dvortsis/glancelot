#pragma once
#include "fs_revision.hpp"
#include <QCryptographicHash>
#include <QJsonObject>

namespace fs_watch {
// Private worker/controller protocol r1. This hashes native metadata, not media
// content. A later external write still requires event/poll reconciliation.
inline QString sourceToken(const Revision& revision) {
    if(!revision.regular||!revision.changed||revision.directory||revision.identity().isEmpty())return {};
    auto bytes=QByteArrayLiteral("Glancelot.SourceRevision");
    bytes.append(char(0));bytes.append(char(1));
    const auto append=[&](std::uint64_t value,unsigned count) {
        for(unsigned byte=0;byte<count;++byte)bytes.append(char((value>>(byte*8))&0xff));
    };
    for(const auto value:{revision.volume,revision.object,revision.born,revision.size,revision.modified,revision.changed})append(value,8);
    append(revision.links,4);
    bytes.append(char(revision.known));bytes.append(char(revision.directory));bytes.append(char(revision.link));
    return QStringLiteral("r1:")+QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
// Filesystem work: call only in an isolated worker, never on the GUI thread.
inline QString probeSourceToken(const QString& path) { return sourceToken(probe(native(path))); }
// Which file the worker read, in its "decoded" message as "seen". A token can only be compared with another one; this tells a file
// that was edited from one that took its name. 64-bit numbers go as text, because JSON has none.
inline QJsonObject seenMessage(const Revision& revision) {
    if(!revision.known||revision.directory)return {};
    const auto text=[](std::uint64_t value){return QString::number(value);};
    return {{"volume",text(revision.volume)},{"file",text(revision.object)},{"born",text(revision.born)},{"changed",text(revision.changed)},
        {"modified",text(revision.modified)},{"bytes",text(revision.size)},{"link",revision.link}};
}
// Unknown unless all of it is there: a command then goes by the path alone.
inline glancelot::SeenFile seenFrom(const QJsonObject& message) {
    bool good=true;
    const auto number=[&](const char* name) {
        bool read=false;const auto value=message.value(QLatin1String(name)).toString().toULongLong(&read);good=good&&read;return std::uint64_t(value);
    };
    glancelot::SeenFile seen;
    seen.identity={number("volume"),number("file")};seen.born=number("born");seen.changed=number("changed");
    seen.modified=std::int64_t(number("modified"));seen.bytes=number("bytes");seen.link=message.value("link").toBool();seen.known=good;
    return good?seen:glancelot::SeenFile{};
}
inline bool validSourceToken(const QString& token) {
    if(token.size()!=67||!token.startsWith(QLatin1String("r1:")))return false;
    for(qsizetype i=3;i<token.size();++i) {
        const auto value=token[i].unicode();
        if(!((value>='0'&&value<='9')||(value>='a'&&value<='f')))return false;
    }
    return true;
}
}
