#include "glancelot/animation_controller.hpp"
#include "animation_stream.hpp"
#include <QElapsedTimer>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <optional>

namespace glancelot {

using detail::AnimationPicture;
using detail::AnimationStream;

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

    QThreadPool worker; // one thread, so one file is read at a time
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
    };
    std::optional<Wanted> wanted;

    QTimer playbackTimer;
    QElapsedTimer clock;
    qint64 shownAt{0}; // when the shown picture was due, by the clock, so that small delays don't add up

    Private(AnimationController* parent) : q(parent) {
        worker.setMaxThreadCount(1);
        worker.setExpiryTimeout(-1); // the reader's objects stay with their thread
        clock.start();
        playbackTimer.setTimerType(Qt::PreciseTimer);
        playbackTimer.setSingleShot(true);
        QObject::connect(&playbackTimer, &QTimer::timeout, [this]() { showNext(); });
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
        // The destructor waits for the worker, so the controller is there whenever this is called.
        stream = std::make_shared<AnimationStream>(worker, path, loop, [this, mine = serial] {
            QMetaObject::invokeMethod(q, [this, mine] { if (mine == serial) update(); }, Qt::QueuedConnection);
        });
        stream->start();
    }

    void dropStream() {
        ++serial;
        playbackTimer.stop();
        wanted.reset();
        begun = started = loadedSent = false;
        if (stream) stream->cancel();
        stream.reset();
    }

    // The worker has something new. Whoever listens to a signal may open another file, so look before going on.
    void update() {
        const quint64 mine = serial;
        const AnimationStream::State state = stream->state();
        if (state.still || state.count == 1) {
            const bool tell = !loadedSent;
            const quint64 generation = token;
            q->clear();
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
        if (state.broken && wanted) giveUp();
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
        if (playing) schedule(clock.elapsed());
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
        playbackTimer.start(int(std::max(qint64(0), shownAt + interval() - clock.elapsed())));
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
        for (int tries = 0;; ++tries) {
            int number = wanted->number;
            if (frameCount > 0 && number >= frameCount) {
                if (wanted->step == 0 || number == AnimationStream::kLast) number = frameCount - 1;
                else if (loop) number = 0;
                else return giveUp();
            }
            if (!stream->unreadable(number)) {
                const bool ask = isNew || number != wanted->number || tries > 0;
                wanted->number = number;
                if (const auto picture = stream->picture(number)) show(*picture);
                else if (ask) stream->focus(number, wanted->step, loop, isNew);
                return;
            }
            if (wanted->step == 0 || tries >= frameCount) return giveUp();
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
        else if (playing && !playbackTimer.isActive()) schedule(clock.elapsed());
    }

    void show(const AnimationPicture& picture) {
        const quint64 mine = serial;
        const Wanted shown = *wanted;
        wanted.reset();
        const qint64 now = clock.elapsed(), due = shown.playback ? shownAt + interval() : now;
        currentFrame = shown.number;
        currentDelayMs = picture.delay;
        frameImage = picture.image;
        stream->focus(currentFrame, shown.step, loop, false);
        // After a wait for the reader the pictures go on from now, not faster to catch up.
        if (playing) schedule(now - due < interval() ? due : now);
        updateFrameLabel();
        if (mine == serial) emit q->currentFrameChanged();
        if (mine == serial) emit q->frameImageChanged();
    }
};

AnimationController::AnimationController(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) {}

AnimationController::~AnimationController() {
    d->dropStream();
    d->worker.waitForDone(); // at most the picture that is being read: every read of the file fails now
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

void AnimationController::play() {
    if (!d->begun || !d->isAnimated || d->playing) return;
    d->playing = true;
    d->schedule(d->clock.elapsed());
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
    if (d->playbackTimer.isActive()) d->schedule(d->clock.elapsed());
    emit speedChanged();
}

void AnimationController::setLoop(bool loop) {
    if (d->loop == loop) return;
    d->loop = loop;
    if (d->begun) d->stream->focus(d->wanted ? d->wanted->number : d->currentFrame, d->wanted ? d->wanted->step : 0, loop, false);
    emit loopChanged();
}

void AnimationController::clear() {
    d->dropStream();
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
}

// What was shown stays until the new file's first picture is ready. The first picture comes with activeChanged; loaded
// comes when there is nothing left to read: all pictures are in memory, or as many as may be kept.
void AnimationController::load(const QString& filePath, quint64 generation) {
    d->dropStream();
    if (generation == 0) {
        d->currentGeneration++;
        generation = d->currentGeneration;
    } else {
        d->currentGeneration = generation;
    }

    if (filePath.isEmpty()) {
        clear();
        emit loaded(d->currentGeneration);
        return;
    }
    d->token = generation;
    d->openStream(filePath);
}

} // namespace glancelot
