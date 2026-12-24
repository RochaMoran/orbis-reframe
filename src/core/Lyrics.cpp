#include "Lyrics.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace lyrics {
namespace {

// The longest a line without an end stays, and the last one of a file.
constexpr double kMaxLineMs = 5000.0;

QStringList wordsOf(const QString &line)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    return line.split(space, Qt::SkipEmptyParts);
}

// A line in brackets that isn't a time: "[Chorus]", "[ar:Artist]".
bool isHeading(const QString &line)
{
    static const QRegularExpression heading(QStringLiteral("^\\s*\\[(?!\\d+:\\d)[^\\]]*\\]\\s*$"));
    return heading.match(line).hasMatch();
}

// `line` sung over [fromMs, toMs], a line of its own.
void share(QList<Word> &out, const QString &line, int number, double fromMs, double toMs)
{
    const QStringList words = wordsOf(line);
    double total = 0.0;
    for (const QString &w : words)
        total += double(w.size()) + 2.0;
    double at = fromMs;
    for (const QString &w : words) {
        const double end = at + (toMs - fromMs) * (double(w.size()) + 2.0) / total;
        out.push_back({at, end, w, number});
        at = end;
    }
}

double msOf(const QRegularExpressionMatch &m, int minutes)
{
    const QString fraction = m.captured(minutes + 2);
    return m.captured(minutes).toDouble() * 60000.0 + m.captured(minutes + 1).toDouble() * 1000.0 +
           (fraction.isEmpty() ? 0.0 : (QStringLiteral("0.") + fraction).toDouble() * 1000.0);
}

Lyrics parseSrt(const QStringList &lines)
{
    static const QRegularExpression times(QStringLiteral(
        "^\\s*(\\d+):(\\d+):(\\d+)(?:[,.](\\d+))?\\s*-->\\s*(\\d+):(\\d+):(\\d+)(?:[,.](\\d+))?"));
    static const QRegularExpression tags(QStringLiteral("<[^>]*>|\\{[^}]*\\}"));
    Lyrics out;
    out.timed = true;
    int number = 0;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const auto m = times.match(lines[i]);
        if (!m.hasMatch())
            continue;
        const double from = m.captured(1).toDouble() * 3600000.0 + msOf(m, 2);
        const double to = m.captured(5).toDouble() * 3600000.0 + msOf(m, 6);
        QString text;
        while (i + 1 < lines.size() && !lines[i + 1].trimmed().isEmpty())
            text += QLatin1Char(' ') + lines[++i];
        text.remove(tags);
        if (to > from)
            share(out.words, text, number++, from, to);
    }
    return out;
}

Lyrics parseLrc(const QStringList &lines)
{
    static const QRegularExpression lineTime(QStringLiteral("\\[(\\d+):(\\d+)(?:[.:](\\d+))?\\]"));
    static const QRegularExpression wordTime(QStringLiteral("<(\\d+):(\\d+)(?:[.:](\\d+))?>"));
    struct Line {
        double ms;
        QString text;
    };
    QList<Line> all;
    for (const QString &raw : lines) {
        QList<double> at; // a chorus lists each time it is sung
        qsizetype end = 0;
        for (auto it = lineTime.globalMatch(raw); it.hasNext();) {
            const auto m = it.next();
            at.push_back(msOf(m, 1));
            end = m.capturedEnd();
        }
        for (double ms : at)
            all.push_back({ms, raw.mid(end).trimmed()});
    }
    std::stable_sort(all.begin(), all.end(),
                     [](const Line &a, const Line &b) { return a.ms < b.ms; });
    Lyrics out;
    out.timed = true;
    for (qsizetype i = 0; i < all.size(); ++i) {
        const Line &l = all[i];
        const double next = i + 1 < all.size() ? all[i + 1].ms : l.ms + kMaxLineMs;
        const double to = std::min(next, l.ms + kMaxLineMs);
        if (to <= l.ms)
            continue;
        // Word times: each piece runs to the next one's.
        double from = l.ms;
        qsizetype read = 0;
        for (auto it = wordTime.globalMatch(l.text); it.hasNext();) {
            const auto m = it.next();
            const double ms = msOf(m, 1);
            if (ms > from)
                share(out.words, l.text.mid(read, m.capturedStart() - read), int(i), from, ms);
            from = std::max(from, ms);
            read = m.capturedEnd();
        }
        share(out.words, l.text.mid(read), int(i), from, std::max(to, from + 200.0));
    }
    return out;
}

} // namespace

Lyrics parse(const QString &text)
{
    QString t = text;
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const QStringList lines = t.split(QLatin1Char('\n'));
    static const QRegularExpression lrc(QStringLiteral("\\[\\d+:\\d+(?:[.:]\\d+)?\\]"));
    if (t.contains(QStringLiteral("-->")))
        return parseSrt(lines);
    if (t.contains(lrc))
        return parseLrc(lines);
    Lyrics out;
    for (const QString &l : lines) {
        if (l.trimmed().isEmpty() || isHeading(l))
            continue;
        for (const QString &w : wordsOf(l))
            out.words.push_back({0.0, 0.0, w, int(out.lines.size())});
        out.lines << l.simplified();
    }
    return out;
}

QList<Line> linesOf(const QString &text)
{
    static const QRegularExpression time(
        QStringLiteral("\\G\\s*\\[(\\d+):(\\d+)(?:[.:](\\d+))?\\]"));
    static const QRegularExpression wordTime(QStringLiteral("<\\d+:\\d+(?:[.:]\\d+)?>"));
    QList<Line> out;
    if (text.contains(QStringLiteral("-->"))) {
        const Lyrics cues = parse(text);
        int number = -1;
        for (const Word &w : cues.words) {
            if (w.line != number)
                out.push_back({w.fromMs, w.text});
            else
                out.last().text += QLatin1Char(' ') + w.text;
            number = w.line;
        }
        return out;
    }
    bool repeats = false;
    for (const QString &raw : text.split(QLatin1Char('\n'))) {
        if (raw.trimmed().isEmpty() || isHeading(raw))
            continue;
        QList<double> at;
        qsizetype end = 0;
        for (auto m = time.match(raw); m.hasMatch(); m = time.match(raw, end)) {
            at.push_back(msOf(m, 1));
            end = m.capturedEnd();
        }
        const QString words = raw.mid(end).remove(wordTime).simplified();
        if (at.isEmpty())
            out.push_back({-1.0, words});
        for (double ms : at)
            out.push_back({ms, words});
        repeats |= at.size() > 1;
    }
    if (repeats)
        std::stable_sort(out.begin(), out.end(),
                         [](const Line &a, const Line &b) { return a.ms < b.ms; });
    return out;
}

QString withTimes(const QList<Line> &lines)
{
    QString out;
    for (const Line &l : lines) {
        if (l.ms >= 0.0) {
            const qint64 t = std::llround(l.ms / 10.0);
            out += QStringLiteral("[%1:%2.%3]")
                       .arg(t / 6000, 2, 10, QLatin1Char('0'))
                       .arg(t / 100 % 60, 2, 10, QLatin1Char('0'))
                       .arg(t % 100, 2, 10, QLatin1Char('0'));
        }
        out += l.text + QLatin1Char('\n');
    }
    return out;
}

} // namespace lyrics
