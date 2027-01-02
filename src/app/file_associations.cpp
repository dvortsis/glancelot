#include "file_associations.hpp"
#include "own_parts.hpp"
#include <QDesktopServices>
#include <QOperatingSystemVersion>
#include <memory>
#include <utility>

namespace glancelot {
namespace {
constexpr int kLastWaitMs = 2000; // for a change that is under way when the app ends
QString word(shell_associations::State state) {
    using enum shell_associations::State;
    switch (state) {
    case Off: return QStringLiteral("off");
    case On: return QStringLiteral("on");
    case Outdated: return QStringLiteral("outdated");
    case OtherCopy: return QStringLiteral("other");
    case Foreign: return QStringLiteral("foreign");
    }
    return {};
}
}

FileAssociations::FileAssociations(shell_associations::Place place, QString program, QObject* parent)
    : QObject(parent), m_place(std::move(place)), m_program(std::move(program)) {}
FileAssociations::~FileAssociations() { if (m_thread) m_thread->wait(kLastWaitMs); }

void FileAssociations::refresh() { run(Step::Look); }
void FileAssociations::setOn(bool on) { run(on ? Step::Add : Step::Remove); }

void FileAssociations::run(Step step) {
    if (m_thread) return; // the switch is off limits until then
    if (step != Step::Look) m_on = step == Step::Add;
    struct Found { shell_associations::State state{}; bool ok{true}; };
    const auto found = std::make_shared<Found>();
    QThread* thread = QThread::create([found, step, place = m_place, program = m_program] {
        if (step == Step::Add) found->ok = shell_associations::add(place, program);
        if (step == Step::Remove) found->ok = shell_associations::remove(place);
        found->state = shell_associations::state(place, program);
    });
    m_thread = thread;
    connect(thread, &QThread::finished, this, [this, found, step] {
        m_thread.clear();
        m_state = word(found->state);
        m_on = found->state != shell_associations::State::Off && found->state != shell_associations::State::Foreign;
        if (step != Step::Look) m_failed = !found->ok;
        emit changed();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
    emit changed();
}

std::function<bool(const QUrl&)>& FileAssociations::opener() {
    static std::function<bool(const QUrl&)> opener;
    return opener;
}

bool FileAssociations::openDefaultApps() {
    // Windows 11 can go straight to this app (learn.microsoft.com, "Launch the Default Apps settings page").
    const bool direct = QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11;
    const QUrl page(direct ? QStringLiteral("ms-settings:defaultapps?registeredAppUser=Glancelot") : QStringLiteral("ms-settings:defaultapps"));
    const own_parts::OpeningAProgram opening;
    return opener() ? opener()(page) : QDesktopServices::openUrl(page);
}
}
