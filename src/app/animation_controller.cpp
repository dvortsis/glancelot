#include "glancelot/animation_controller.hpp"
#include "animation_stream.hpp"
#include <QElapsedTimer>
#include <QTimer>
#include <algorithm>
#include <optional>
#include <utility>

namespace glancelot {

using detail::AnimationLeftovers;
using detail::AnimationPicture;
using detail::AnimationProblem;
using detail::AnimationStream;
using detail::AnimationThread;

struct AnimationController::Private {
    AnimationController* q{nullptr};
    bool active{false};
    bool isAnimated{false};
    bool playing{false};
    int currentFrame{0};
    int frameCount{0}; // 0 while it isn't known
    qreal speed{1.0};
    bool loop{true};
    QImage frameImage;
    QString frameLabel;
    int currentDelayMs{100};
    quint64 currentGeneration{0};

    AnimationThread worker;
    const std::shared_ptr<AnimationLeftovers> leftovers{std::make_shared<AnimationLeftovers>()};
    std::shared_ptr<AnimationStream> stream;
    quint64 serial{0};      // of the stream: a generation can repeat
    quint64 token{0};       // the generation the stream was opened for
    bool begun{false};      // the stream's first picture is shown, so others can be asked for
    bool started{false};    // playback has gone on from the first picture
    bool loadedSent{false};

    // A picture that isn't ready yet. Until it is, the one before stays, and so does the counter.
    struct Wanted {
        int number;
        int step; // 1 or -1 goes on to the next one if this one is damaged or past the end, 0 doesn't
        bool playback;
        int passed = 0; // damaged ones
    };
    std::optional<Wanted> wanted;

    QTimer playbackTimer;
    QElapsedTimer clock;
    qint64 shownAt{0}; // when the shown picture was due, by time(), so that small delays don't add up
    bool visible{true};
    qint64 hiddenAt{0}, hiddenFor{0};

    QTimer check; // of the decoder process, only while it waits

    // Closed files whose reading hasn't ended yet: the first one that is waited for, and the last one.
    using Passed = std::shared_ptr<const std::atomic<bool>>;
    QTimer patience;
    Passed awaited, last;

    QString problem;
    void report(AnimationProblem why) {
        const QString now = why == AnimationProblem::None ? QString() : why == AnimationProblem::File ? QStringLiteral("file")
            : why == AnimationProblem::Memory ? QStringLiteral("memory") : QStringLiteral("decoder");
        if (std::exchange(problem, now) != now) emit q->problemChanged();
    }

    Private(AnimationController* parent) : q(parent) {
        clock.start();
        playbackTimer.setTimerType(Qt::PreciseTimer);
        playbackTimer.setSingleShot(true);
        QObject::connect(&playbackTimer, &QTimer::timeout, [this]() { showNext(); });
        check.setInterval(100);
        check.setTimerType(Qt::CoarseTimer);
        QObject::connect(&check, &QTimer::timeout, [this]() { if (!stream->check()) check.stop(); });
        patience.setSingleShot(true);
        QObject::connect(&patience, &QTimer::timeout, [this]() { endPatience(); });
    }

    void updateFrameLabel() {
        if (!active || frameCount <= 0) {
            frameLabel.clear();
        } else if (isAnimated) {
            frameLabel = QStringLiteral("Frame %1 / %2").arg(currentFrame + 1).arg(frameCount);
        } else {
            frameLabel = QStringLiteral("Page %1 / %2").arg(currentFrame + 1).arg(frameCount);
        }
        emit q->frameLabelChanged();
    }

    void openStream(const QString& path) {
        // Never called after cancel(), so the controller is there.
        stream = std::make_shared<AnimationStream>(worker.pool(), leftovers, path, loop, visible, [this, mine = serial] {
            QMetaObject::invokeMethod(q, [this, mine] { if (mine == serial) update(); }, Qt::QueuedConnection);
        });
        stream->start();
    }

    // True if there was a problem, so problemChanged is due.
    bool dropStream() {
        ++serial;
        playbackTimer.stop();
        check.stop();
        wanted.reset();
        begun = started = loadedSent = false;
        const bool hadProblem = !std::exchange(problem, {}).isEmpty();
        if (!stream) return hadProblem;
        last = stream->cancel();
        stream.reset();
        if (patience.isActive()) return hadProblem; // not put off by each further file
        awaited = last;
        beginPatience();
        return hadProblem;
    }
    void beginPatience() { patience.start(detail::AnimationTestHooks::patience); }

    // If the thread still hasn't come to the end of the file it was reading, another one takes over.
    void endPatience() {
        if (*awaited) {
            awaited = last;
            if (!*awaited) beginPatience();
            return;
        }
        if (!worker.mayBeLeft()) {
            // Closed files' pictures don't wait with it. If no other thread is free now, the next look comes soon.
            QThreadPool::globalInstance()->tryStart([old = leftovers] { old->free(); });
            return beginPatience();
        }
        auto* fresh = AnimationThread::create();
        if (stream && !stream->moveTo(*fresh)) { // it has just come back
            delete fresh;
            return;
        }
        worker.replaceWith(fresh);
        fresh->start([old = leftovers] { old->free(); });
    }

    // Stands still while nobody sees the animation.
    qint64 time() const { return visible ? clock.elapsed() - hiddenFor : hiddenAt; }

    void setVisible(bool now) {
        if (now) {
            hiddenFor = clock.elapsed() - hiddenAt;
            visible = true;
        } else {
            hiddenAt = time();
            visible = false;
            playbackTimer.stop();
        }
        if (!stream) return;
        stream->watch(visible);
        if (!visible) return;
        if (playing && begun && !wanted) schedule(shownAt);
        update();
    }

    // The worker has something new. Whoever listens to a signal may open another file, so look before going on.
    void update() {
        const AnimationStream::State state = stream->state();
        if (state.waiting && !check.isActive()) check.start();
        if (!visible) return; // setVisible() comes back to it
        const quint64 mine = serial;
        if (state.still || state.count == 1) {
            const bool tell = !loadedSent;
            const quint64 generation = token;
            q->clear();
            if (serial == mine + 1) report(state.problem); // no other file since
            if (tell) emit q->loaded(generation);
            return;
        }
        if (!begun && state.begun) {
            begin(state);
        } else if (begun && state.count != frameCount) {
            frameCount = state.count;
            updateFrameLabel();
            emit q->frameCountChanged();
        }
        if (mine != serial || !begun) return;
        if (wanted) find(false);
        if (mine != serial) return;
        if (!started && state.ready && !playbackTimer.isActive()) showNext();
        if (mine != serial) return;
        if (state.broken && wanted) {
            giveUp();
            if (mine == serial) report(state.problem);
        }
        if (mine != serial || !state.settled || loadedSent) return;
        loadedSent = true;
        emit q->loaded(token);
    }

    void begin(const AnimationStream::State& state) {
        const quint64 mine = serial;
        const AnimationPicture first = stream->picture(0).value_or(AnimationPicture{}); // empty if it is damaged
        const bool wasPlaying = playing;
        begun = active = true;
        isAnimated = playing = state.animated; // an animation plays when it is opened, pages have no timing
        frameCount = state.count;
        currentFrame = 0;
        currentDelayMs = first.delay;
        frameImage = first.image;
        if (playing) schedule(time());
        updateFrameLabel();
        emit q->activeChanged();
        emit q->isAnimatedChanged();
        emit q->frameCountChanged();
        emit q->currentFrameChanged();
        emit q->frameImageChanged();
        if (mine == serial && playing != wasPlaying) emit q->playingChanged();
    }

    int interval() const { return std::max(10, int(currentDelayMs / (speed > 0.01 ? speed : 1.0))); }

    void schedule(qint64 shown) {
        shownAt = shown;
        if (visible) playbackTimer.start(int(std::max(qint64(0), shownAt + interval() - time())));
    }

    // Playback: the time of the shown picture is over.
    void showNext() {
        if (!playing || !begun || wanted) return;
        if (!started && !stream->state().ready) return; // update() comes back to it
        started = true;
        want({currentFrame + 1, 1, true});
    }

    void want(const Wanted& next) {
        wanted = next;
        find(true);
    }

    // Shows the wanted picture if it is ready, or has it read.
    void find(bool isNew) {
        for (bool ask = isNew;; ask = true) {
            int number = wanted->number;
            if (frameCount > 0 && number >= frameCount) {
                if (wanted->step == 0 || number == AnimationStream::kLast) number = frameCount - 1;
                else if (loop) number = 0;
                else return giveUp();
            }
            if (!stream->unreadable(number)) {
                ask |= number != wanted->number;
                wanted->number = number;
                if (const auto picture = stream->picture(number)) show(*picture);
                else if (ask) stream->focus(number, wanted->step, loop, isNew);
                return;
            }
            if (wanted->step == 0 || wanted->passed++ >= frameCount) return giveUp();
            number += wanted->step;
            if (number < 0 && !loop) return giveUp();
            wanted->number = number < 0 ? frameCount - 1 : number;
        }
    }

    // The shown picture stays.
    void giveUp() {
        const bool playback = wanted->playback;
        wanted.reset();
        stream->focus(currentFrame, 0, loop, false);
        if (playback) q->pause();
        else if (playing && !playbackTimer.isActive()) schedule(time());
    }

    void show(const AnimationPicture& picture) {
        const quint64 mine = serial;
        const Wanted shown = *wanted;
        wanted.reset();
        const qint64 now = time(), due = shown.playback ? shownAt + interval() : now;
        currentFrame = shown.number;
        currentDelayMs = picture.delay;
        frameImage = picture.image;
        stream->focus(currentFrame, shown.step, loop, false);
        // After a wait for the reader the pictures go on from now, not faster to catch up.
        if (playing) schedule(now - due < interval() ? due : now);
        updateFrameLabel();
        if (mine == serial) emit q->currentFrameChanged();
        if (mine == serial) emit q->frameImageChanged();
        if (mine == serial) report(AnimationProblem::None);
    }
};

AnimationController::AnimationController(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) {}

AnimationController::~AnimationController() {
    d->dropStream(); // then the thread has a moment to end
}

bool AnimationController::isActive() const {
    return d->active;
}

bool AnimationController::isAnimated() const {
    return d->isAnimated;
}

bool AnimationController::isPlaying() const {
    return d->playing;
}

int AnimationController::currentFrame() const {
    return d->currentFrame;
}

int AnimationController::frameCount() const {
    return d->frameCount;
}

qreal AnimationController::speed() const {
    return d->speed;
}

bool AnimationController::isLoop() const {
    return d->loop;
}

QImage AnimationController::frameImage() const {
    return d->frameImage;
}

QString AnimationController::frameLabel() const {
    return d->frameLabel;
}

int AnimationController::currentDelayMs() const {
    return d->currentDelayMs;
}

QString AnimationController::problem() const {
    return d->problem;
}

bool AnimationController::isVisible() const {
    return d->visible;
}

void AnimationController::play() {
    if (!d->begun || !d->isAnimated || d->playing) return;
    d->playing = true;
    d->schedule(d->time());
    emit playingChanged();
}

void AnimationController::pause() {
    if (!d->playing) return;
    d->playing = false;
    d->playbackTimer.stop();
    if (d->wanted && d->wanted->playback) d->giveUp();
    emit playingChanged();
}

void AnimationController::togglePlayPause() {
    if (d->playing) {
        pause();
    } else {
        play();
    }
}

// Steps count from the picture that is waited for, so that none is lost when a key repeats.
void AnimationController::nextFrame() {
    if (!d->begun) return;
    pause();
    if (!d->begun) return;
    const int from = d->wanted ? d->wanted->number : d->currentFrame;
    const bool last = from == AnimationStream::kLast || (d->frameCount > 0 && from + 1 >= d->frameCount);
    if (last && !d->loop) return;
    d->want({last ? 0 : from + 1, 1, false});
}

void AnimationController::previousFrame() {
    if (!d->begun) return;
    pause();
    if (!d->begun) return;
    const int from = d->wanted ? d->wanted->number : d->currentFrame;
    if (from == AnimationStream::kLast || (from == 0 && !d->loop)) return;
    d->want({from > 0 ? from - 1 : d->frameCount > 0 ? d->frameCount - 1 : AnimationStream::kLast, -1, false});
}

void AnimationController::jumpToFrame(int frame) {
    if (!d->begun) return;
    frame = std::clamp(frame, 0, d->frameCount > 0 ? d->frameCount - 1 : AnimationStream::kLast - 1);
    if (frame == d->currentFrame && !d->frameImage.isNull()) {
        if (d->wanted) d->giveUp();
        return;
    }
    d->want({frame, 0, false});
}

void AnimationController::setSpeed(qreal speedMultiplier) {
    const qreal clamped = std::clamp(speedMultiplier, 0.1, 4.0);
    if (qFuzzyCompare(clamped, d->speed)) return;
    d->speed = clamped;
    if (d->playbackTimer.isActive()) d->schedule(d->time());
    emit speedChanged();
}

void AnimationController::setLoop(bool loop) {
    if (d->loop == loop) return;
    d->loop = loop;
    if (d->begun) d->stream->focus(d->wanted ? d->wanted->number : d->currentFrame, d->wanted ? d->wanted->step : 0, loop, false);
    emit loopChanged();
}

void AnimationController::setVisible(bool visible) {
    if (d->visible == visible) return;
    d->setVisible(visible);
    emit visibleChanged();
}

void AnimationController::clear() {
    const bool hadProblem = d->dropStream();
    d->currentGeneration++;
    d->active = false;
    d->isAnimated = false;
    d->playing = false;
    d->currentFrame = 0;
    d->frameCount = 0;
    d->currentDelayMs = 100;
    d->frameImage = QImage();
    d->updateFrameLabel();
    emit activeChanged();
    emit isAnimatedChanged();
    emit playingChanged();
    emit currentFrameChanged();
    emit frameCountChanged();
    emit frameImageChanged();
    if (hadProblem) emit problemChanged();
}

// What was shown stays until the new file's first picture is ready. The first picture comes with activeChanged; loaded
// comes when there is nothing left to read: all pictures are in memory, or as many as may be kept.
void AnimationController::load(const QString& filePath, quint64 generation) {
    const bool hadProblem = d->dropStream();
    if (generation == 0) {
        d->currentGeneration++;
        generation = d->currentGeneration;
    } else {
        d->currentGeneration = generation;
    }

    if (filePath.isEmpty()) {
        clear();
        if (hadProblem) emit problemChanged();
        emit loaded(d->currentGeneration);
        return;
    }
    d->token = generation;
    d->openStream(filePath);
    if (hadProblem) emit problemChanged();
}

} // namespace glancelot
