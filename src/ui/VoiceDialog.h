#pragma once

#include "AudioOutput.h"
#include "ElevenLabs.h"

#include "../core/Speech.h"

#include <QDialog>
#include <QTemporaryDir>
#include <QUrl>

#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSlider;
class QTimer;
class SongPreview;

// A voice-over from text: the voices ElevenLabs has, with their samples, the
// text and how it is spoken, and the subtitles that go with it. The result can
// be listened to before it is taken, and is only made when asked for: it uses
// up the user's credits.
class VoiceDialog : public QDialog {
    Q_OBJECT

public:
    struct Setup {
        double aspect = 16.0 / 9.0; // the output's, for the subtitles
        QUrl service = QUrl(QStringLiteral("https://api.elevenlabs.io"));
        AudioOutput::Backend sound = AudioOutput::Backend::System;
    };
    explicit VoiceDialog(const Setup &setup, QWidget *parent = nullptr);
    ~VoiceDialog() override;

    // What was made, once accepted: a file that goes with the dialog, and the
    // subtitles, none when they aren't wanted.
    QString audioFile() const { return m_file; }
    QString spokenText() const { return m_spokenText; }
    QList<speech::Cue> cues() const;
    QString captionLook() const;

    // The most a request may have.
    static constexpr int kMostLetters = 5000;

    void done(int result) override;
    void reject() override; // asks first when a voice was made

private:
    QWidget *accountRow();
    QWidget *voiceColumn();
    QWidget *textColumn();
    void showKey();
    void takeKey();
    void askAccount();
    void searchVoices();
    void showVoices(const speech::VoicePage &page);
    void listenToSample();
    void make();
    void play(const QString &file, const QString &what);
    void refresh();
    void say(const QString &text, bool problem = false);
    const speech::Voice *voice() const;
    bool onFreePlan() const;
    bool isMade() const; // what is asked for is what was made last
    ElevenLabs::Request request() const;

    Setup m_setup;
    ElevenLabs m_service;
    QTemporaryDir m_temp;
    QList<speech::Voice> m_voices;
    std::optional<speech::Account> m_account;
    std::optional<speech::Spoken> m_spoken;
    ElevenLabs::Request m_made; // what m_spoken was made from
    QString m_file;
    QString m_spokenText;
    int m_count = 0; // files made

    QWidget *m_connect = nullptr;
    QLineEdit *m_key = nullptr;
    QLabel *m_accountText = nullptr;
    QPushButton *m_changeKey = nullptr;
    QComboBox *m_source = nullptr;
    QComboBox *m_language = nullptr;
    QComboBox *m_gender = nullptr;
    QLineEdit *m_search = nullptr;
    QTimer *m_searchSoon = nullptr;
    QListWidget *m_list = nullptr;
    QPushButton *m_sample = nullptr;
    QPlainTextEdit *m_text = nullptr;
    QLabel *m_length = nullptr;
    QComboBox *m_model = nullptr;
    QComboBox *m_manner = nullptr;
    QSlider *m_speed = nullptr;
    QLabel *m_speedText = nullptr;
    QCheckBox *m_captions = nullptr;
    QComboBox *m_group = nullptr;
    QComboBox *m_look = nullptr;
    QLabel *m_playing = nullptr;
    SongPreview *m_player = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_make = nullptr;
    QPushButton *m_ok = nullptr;
};
