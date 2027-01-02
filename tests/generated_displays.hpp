#pragma once
// D4: displays that a test makes up, in place of the system's answer. One is there from the start; the test says what it answers, and
// which one a window is on. They go with this object.
#include "monitor_colour.hpp"
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <atomic>
#include <memory>

class GeneratedDisplays final {
    using Colours = glancelot::render::MonitorColours;
public:
    using Answer = glancelot::render::MonitorAnswer;
    using State = glancelot::render::MonitorState;
    GeneratedDisplays(const QString& first, const QByteArray& profile) : here(first), m_ask(Colours::ask), m_nameOf(Colours::nameOf) {
        set(first, profile);
        Colours::nameOf = [this](const QScreen*) { return here; };
        Colours::ask = [shared = m_shared](const QString& display) {
            ++shared->asked;
            const QMutexLocker lock(&shared->mutex); // a test that holds it keeps the answer back
            return shared->answers.value(display);
        };
    }
    ~GeneratedDisplays() { Colours::ask = m_ask; Colours::nameOf = m_nameOf; Colours::all().refresh(); }
    GeneratedDisplays(const GeneratedDisplays&) = delete;
    GeneratedDisplays& operator=(const GeneratedDisplays&) = delete;
    void set(const QString& display, const Answer& answer) const { change(display, answer); Colours::all().refresh(); }
    void set(const QString& display, const QByteArray& profile) const { set(display, Answer{State::Matched, profile}); }
    void change(const QString& display, const Answer& answer) const { const QMutexLocker lock(&m_shared->mutex); m_shared->answers.insert(display, answer); } // and nobody looks
    int asked() const { return m_shared->asked; }
    QMutex& answers() const { return m_shared->mutex; }
    QString here; // the display of every window
private:
    struct Shared { QMutex mutex; QMap<QString, Answer> answers; std::atomic<int> asked{0}; };
    std::shared_ptr<Shared> m_shared = std::make_shared<Shared>();
    std::function<Answer(const QString&)> m_ask;
    std::function<QString(const QScreen*)> m_nameOf;
};
