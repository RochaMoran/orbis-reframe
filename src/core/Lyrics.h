#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// A song's words, for putting them on the picture one by one as they are
// sung: read from an .lrc file's text (line times, or word times too), an
// .srt file's, or plain text without times.
namespace lyrics {

struct Word {
    double fromMs = 0.0; // song time
    double toMs = 0.0;
    QString text;
    int line = 0; // which line of the text it is in, counting up
};
struct Lyrics {
    // Do the words carry the song's times? Not for plain text.
    bool timed = false;
    QList<Word> words;
    QStringList lines; // the text's own lines, without times; empty ones left out
};
// A line with one time shares it out among its words, longer words longer.
Lyrics parse(const QString &text);

// The text line by line, to give lines their times by ear: each with where it
// starts in the song, -1 where the text doesn't say. A chorus with several
// times comes once for each. Headings ("[Chorus]") and tags are left out.
struct Line {
    double ms = -1.0;
    QString text;
};
QList<Line> linesOf(const QString &text);
// ... and back: an .lrc's text, those without a time as they are.
QString withTimes(const QList<Line> &lines);

} // namespace lyrics
