#pragma once

#include "AudioOutput.h"

#include "../core/Montage.h"

#include <QWidget>

#include <functional>
#include <memory>

class QLabel;
class QPushButton;
class QSlider;
class QTimer;

// Listening to a song before a video is made to it: play and pause, a bar to
// move through it, and a button that makes the video start where it is now.
// Without a start of its own it plays from the part the video would use
// (montage::songStart), so what is heard is what the video gets.
//
// A thread of its own reads the song and its beats; the first listen to one
// takes a second or so, and moving through it none.
class SongPreview : public QWidget {
    Q_OBJECT

public:
    // `options`: what the video is made with now, asked for as a song starts.
    explicit SongPreview(std::function<montage::Options()> options, QWidget *parent = nullptr,
                         AudioOutput::Backend backend = AudioOutput::Backend::System);
    ~SongPreview() override;

    // The song to listen to; empty: none. One playing gives way to it, so
    // going down the list plays each in turn.
    void setSong(const QString &path);
    // The song start was changed: the next listen begins there.
    void startChanged();

    // Playing from the start of the video or on from where it was stopped, or
    // from `ms`; and stopping.
    void listen();
    void listenFrom(qint64 ms) { play(ms); }
    void stop() { pause(); }
    bool isPlaying() const { return m_playing; }
    // Where in the song it is while it plays; -1: stopped, or not read yet.
    qint64 positionMs() const;
    // The "Start here" button shows (the default) or not.
    void setStartButton(bool shown);
    // What the Listen button says it plays, when it isn't a song.
    void setListenTip(const QString &tip);

    // "1:05", or "1:05.5" with `tenths`.
    static QString asTime(qint64 ms, bool tenths = false);

signals:
    // The video is to start here in the song.
    void startPicked(qint64 ms);
    void playingChanged();

protected:
    void hideEvent(QHideEvent *event) override;

private:
    struct Shared;
    void toggle();
    void play(qint64 fromMs); // -1: where the video starts
    void pause();
    void refresh();

    std::function<montage::Options()> m_options;
    AudioOutput::Backend m_backend;
    QString m_song;
    bool m_playing = false;
    QString m_listenTip;
    qint64 m_pausedMs = -1; // where to go on; -1: at the start
    std::unique_ptr<Shared> m_shared;
    std::unique_ptr<AudioOutput> m_output; // after m_shared, which it pulls from
    QPushButton *m_button = nullptr;
    QSlider *m_bar = nullptr;
    QLabel *m_time = nullptr;
    QPushButton *m_here = nullptr;
    QTimer *m_timer = nullptr;
};
