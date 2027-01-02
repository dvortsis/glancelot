#pragma once

#include <QObject>
#include <QImage>
#include <QString>
#include <memory>

namespace glancelot {

class AnimationController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
    Q_PROPERTY(bool isAnimated READ isAnimated NOTIFY isAnimatedChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playingChanged)
    Q_PROPERTY(int currentFrame READ currentFrame NOTIFY currentFrameChanged)
    Q_PROPERTY(int frameCount READ frameCount NOTIFY frameCountChanged)
    Q_PROPERTY(qreal speed READ speed WRITE setSpeed NOTIFY speedChanged)
    Q_PROPERTY(bool loop READ isLoop WRITE setLoop NOTIFY loopChanged)
    Q_PROPERTY(QImage frameImage READ frameImage NOTIFY frameImageChanged)
    // Whether anybody can see it. Until then nothing is read or played, and then it goes on where it was. True at first.
    Q_PROPERTY(bool visible READ isVisible WRITE setVisible NOTIFY visibleChanged)
    Q_PROPERTY(QString frameLabel READ frameLabel NOTIFY frameLabelChanged)
    Q_PROPERTY(int currentDelayMs READ currentDelayMs NOTIFY currentFrameChanged)
    // Why no more pictures can be shown: "file" if it can't be read, "decoder" if the decoder process stopped,
    // "memory" if there isn't enough. Empty if they can.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)

public:
    explicit AnimationController(QObject* parent = nullptr);
    ~AnimationController() override;

    bool isActive() const;
    bool isAnimated() const;
    bool isPlaying() const;
    int currentFrame() const;
    int frameCount() const;
    qreal speed() const;
    bool isLoop() const;
    bool isVisible() const;
    QImage frameImage() const;
    QString frameLabel() const;
    int currentDelayMs() const;
    QString problem() const;

public Q_SLOTS:
    void play();
    void pause();
    void togglePlayPause();
    void nextFrame();
    void previousFrame();
    void jumpToFrame(int frame);
    void setSpeed(qreal speedMultiplier);
    void setLoop(bool loop);
    void setVisible(bool visible);
    void load(const QString& filePath, quint64 generation = 0);
    void clear();

Q_SIGNALS:
    void activeChanged();
    void isAnimatedChanged();
    void playingChanged();
    void currentFrameChanged();
    void frameCountChanged();
    void speedChanged();
    void loopChanged();
    void visibleChanged();
    void frameImageChanged();
    void frameLabelChanged();
    void problemChanged();
    void loaded(quint64 generation);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace glancelot
