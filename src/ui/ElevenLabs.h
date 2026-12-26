#pragma once

#include "../core/Speech.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

// Asks ElevenLabs for voices, for a voice-over, and for how much of the plan
// is left, with the user's own key. Only when the user is in the voice-over
// window and asks for something: nothing else in the app goes online.
//
// Every answer comes on the GUI thread, never after this object is gone. An
// error comes as a sentence to show.
class ElevenLabs : public QObject {
    Q_OBJECT

public:
    static constexpr const char *kService = "elevenlabs"; // apikey's

    // `base`: the service's address; another one for tests.
    explicit ElevenLabs(QObject *parent = nullptr,
                        const QUrl &base = QUrl(QStringLiteral("https://api.elevenlabs.io")));

    void setKey(const QString &key) { m_key = key.trimmed(); }
    bool hasKey() const { return !m_key.isEmpty(); }

    template <class T> using Done = std::function<void(const T &)>;
    using Failed = std::function<void(const QString &error)>;

    void account(Done<speech::Account> done, Failed failed);

    struct Wanted {
        bool own = false; // the account's voices, not the library's
        QString language; // "es"; empty: any
        QString gender;   // "female", "male"; empty: any
        QString search;
    };
    // A new search takes the place of one still under way.
    void voices(const Wanted &wanted, Done<speech::VoicePage> done, Failed failed);

    struct Request {
        QString voice; // its id
        QString text;
        QString model;
        QString language; // of the text; empty: the service finds out
        double speed = 1.0;
        double steadiness = 0.5; // 0 lively .. 1 even
    };
    // This is what takes credits. One at a time.
    void speak(const Request &request, Done<speech::Spoken> done, Failed failed);
    void stopSpeaking();
    bool isSpeaking() const { return !m_speaking.isNull(); }

    // A voice's sample. Takes no credits; the key isn't sent.
    void sample(const QUrl &url, Done<QByteArray> done, Failed failed);

private:
    QNetworkRequest requestFor(const QString &path) const;
    // The sentence for a request that failed.
    static QString reason(QNetworkReply *reply, const QByteArray &body);
    // `read` with the answer's body once it's here and is no error.
    void whenDone(QNetworkReply *reply, std::function<void(const QByteArray &)> read,
                  Failed failed);

    QNetworkAccessManager *m_net;
    QUrl m_base;
    QString m_key;
    QPointer<QNetworkReply> m_searching;
    QPointer<QNetworkReply> m_speaking;
    QPointer<QNetworkReply> m_sampling;
};
