#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

// A voice-over made from text by ElevenLabs (ui/ElevenLabs asks the service):
// what the service's answers say, and the subtitles made from when each word
// is spoken. Nothing here goes online.
namespace speech {

struct Word {
    double fromMs = 0.0; // from the voice-over's start
    double toMs = 0.0;
    QString text;
};

struct Spoken {
    QByteArray audio; // an .mp3 file
    QList<Word> words;
};
// The answer to a "with-timestamps" request; none when there is no sound in
// it. Tags for the voice ("[laughs]") aren't words.
std::optional<Spoken> parseSpoken(const QByteArray &json);

struct Voice {
    QString id;
    QString name;
    QString accent;
    QString gender;
    QString use; // what it is made for: "narrative_story"
    QString description;
    QString sampleUrl;
    bool freePlan = true; // may be used without paying
};
struct VoicePage {
    QList<Voice> voices;
    bool more = false;
};
// A page of the voice library's, or of the account's own voices.
VoicePage parseVoices(const QByteArray &json);

struct Account {
    QString plan; // "free", "starter", ...
    qint64 used = 0;
    qint64 limit = 0;
    qint64 left() const { return qMax<qint64>(0, limit - used); }
};
std::optional<Account> parseAccount(const QByteArray &json);

// Why a request was refused.
struct Refusal {
    enum class Kind {
        Other,
        Key,     // no such key, or it may not do this
        Credits, // none left
        Plan,    // the voice or the setting needs a paid plan
        Busy     // too much at once: again in a moment
    };
    Kind kind = Kind::Other;
    QString message; // the service's own words, in English
};
Refusal parseRefusal(int httpStatus, const QByteArray &body);

// How many words a subtitle shows at a time.
enum class Group {
    Word,
    Few, // up to three
    Line // up to two rows
};
struct Cue {
    qint64 startMs = 0;
    qint64 spanMs = 0;
    QString text; // may have a line break
};
// The subtitles of `words`, none over another. A sentence starts a new one,
// and so does a pause; one stays up until the next where that is near, so
// that they don't flicker. `letters`: how many fit on a row (Group::Line).
QList<Cue> cues(const QList<Word> &words, Group group, int letters);

// The cues as a .srt file, for sites that take subtitles of their own.
QString srt(const QList<Cue> &cues);

} // namespace speech
