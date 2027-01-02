#pragma once
#include "glancelot/command_registry.hpp"
#include <QKeySequence>
#include <QList>
#include <utility>

namespace glancelot::bindings {
inline bool usableShortcut(const QKeySequence& sequence) {
    if (sequence.count()>2) return false;
    for (int i=0; i<sequence.count(); ++i) {
        const auto key=sequence[i];
        if (key.key()==Qt::Key_unknown || key==QKeyCombination(Qt::NoModifier,Qt::Key_Escape)) return false;
    }
    return true;
}
inline bool shortcutOverlap(const QKeySequence& left,const QKeySequence& right) {
    return !left.isEmpty() && !right.isEmpty()
        && (left.matches(right)!=QKeySequence::NoMatch || right.matches(left)!=QKeySequence::NoMatch);
}
inline const Command* findCommand(const QString& id) {
    for (const auto& command:glancelot::commandRegistry()) if (QString::fromStdString(command.id)==id) return &command;
    return nullptr;
}
inline QString scopeOf(const QString& id) {
    const auto* command=findCommand(id);
    return command?QString::fromStdString(command->scope):QStringLiteral("global");
}
// "global" overlaps every scope and "workspace" overlaps the content panes and the comparison; other scopes only themselves. So the
// comparison can use a key of the canvas for its own photos.
inline bool scopesOverlap(const QString& left,const QString& right) {
    if (left==right || left=="global" || right=="global") return true;
    auto content=[](const QString& scope){ return scope=="canvas" || scope=="grid" || scope=="compare"; };
    return (left=="workspace" && content(right)) || (right=="workspace" && content(left));
}
inline bool bindingsCollide(const QString& leftId,const QKeySequence& left,const QString& rightId,const QKeySequence& right) {
    // The keys first: nearly all pairs differ there, and a scope is a search through the whole registry. usableBindings() asks for every pair.
    return shortcutOverlap(left,right) && scopesOverlap(scopeOf(leftId),scopeOf(rightId));
}
// C2A: 1 was actual size and is now one star. "Restore defaults" used to save every default, that one too, and it must not keep the
// star's key from the user. A map that knows the star is newer, and what it says is the user's choice.
inline QJsonObject migratedBindings(QJsonObject stored) {
    if (!stored.contains(QStringLiteral("rate-1")) && stored.value(QStringLiteral("actual")).toString()==QLatin1String("1"))
        stored.remove(QStringLiteral("actual"));
    return stored;
}
inline bool usableBindings(const QJsonObject& bindings) {
    QList<std::pair<QString,QKeySequence>> seen;
    for (auto it=bindings.begin();it!=bindings.end();++it) {
        const auto text=it.value().toString();
        const auto sequence=QKeySequence::fromString(text,QKeySequence::PortableText);
        if ((!text.trimmed().isEmpty() && sequence.isEmpty()) || !usableShortcut(sequence)) return false;
        const auto* command=findCommand(it.key());
        if (command && command->hold && sequence.count()>1) return false; // a hold needs one key to release
        for (const auto& other:seen) if (bindingsCollide(it.key(),sequence,other.first,other.second)) return false;
        seen.append({it.key(),sequence});
    }
    return true;
}
}
