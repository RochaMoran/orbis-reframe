#include "Speech.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace speech {

namespace {

using nlohmann::json;

json parsed(const QByteArray &text)
{
    return json::parse(text.begin(), text.end(), nullptr, false);
}

QString textOf(const json &j, const char *key)
{
    if (!j.is_object())
        return {};
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? QString::fromStdString(it->get<std::string>())
                                            : QString();
}

qint64 numberOf(const json &j, const char *key)
{
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? qint64(it->get<double>()) : 0;
}

bool endsSentence(const QString &word)
{
    for (auto it = word.crbegin(); it != word.crend(); ++it) {
        if (QStringLiteral("\"')]}»”’").contains(*it))
            continue;
        return QStringLiteral(".!?…:;").contains(*it);
    }
    return false;
}

QString inRows(const QString &text, int width)
{
    if (text.size() <= width)
        return text;
    // Two rows about as long as each other read better than a full one and
    // a word.
    qsizetype best = -1;
    for (qsizetype i = text.indexOf(QLatin1Char(' ')); i >= 0;
         i = text.indexOf(QLatin1Char(' '), i + 1))
        if (best < 0 || std::abs(2 * i - text.size()) < std::abs(2 * best - text.size()))
            best = i;
    QString out = text;
    if (best >= 0)
        out[best] = QLatin1Char('\n');
    return out;
}

// A pause this long ends a subtitle; a shorter one is bridged.
constexpr double kPauseMs = 600.0;
constexpr double kShortestMs = 120.0;

} // namespace

std::optional<Spoken> parseSpoken(const QByteArray &text)
{
    const json j = parsed(text);
    if (!j.is_object())
        return std::nullopt;
    Spoken out;
    out.audio = QByteArray::fromBase64(textOf(j, "audio_base64").toLatin1());
    if (out.audio.isEmpty())
        return std::nullopt;
    const auto a = j.find("alignment");
    if (a == j.end() || !a->is_object())
        return out;
    const auto list = [&](const char *key) {
        const auto it = a->find(key);
        return it != a->end() && it->is_array() ? *it : json::array();
    };
    const json letters = list("characters");
    const json from = list("character_start_times_seconds");
    const json to = list("character_end_times_seconds");
    const size_t n = std::min({letters.size(), from.size(), to.size()});
    Word word;
    bool inTag = false;
    const auto finish = [&] {
        if (!word.text.isEmpty())
            out.words << word;
        word = {};
    };
    for (size_t i = 0; i < n; ++i) {
        if (!letters[i].is_string() || !from[i].is_number() || !to[i].is_number())
            continue;
        const QString c = QString::fromStdString(letters[i].get<std::string>());
        if (c == QLatin1String("["))
            inTag = true;
        if (inTag) {
            finish();
            inTag = c != QLatin1String("]");
            continue;
        }
        if (c.trimmed().isEmpty()) {
            finish();
            continue;
        }
        if (word.text.isEmpty())
            word.fromMs = from[i].get<double>() * 1000.0;
        word.toMs = std::max(word.fromMs, to[i].get<double>() * 1000.0);
        word.text += c;
    }
    finish();
    // A dash or a mark by itself goes with the word before it.
    for (qsizetype i = 0; i < out.words.size();) {
        const bool letters =
            std::any_of(out.words[i].text.cbegin(), out.words[i].text.cend(),
                        [](QChar c) { return c.isLetterOrNumber() || c.isSurrogate(); });
        if (letters || i == 0) {
            ++i;
            continue;
        }
        out.words[i - 1].text += QLatin1Char(' ') + out.words[i].text;
        out.words.removeAt(i);
    }
    return out;
}

VoicePage parseVoices(const QByteArray &text)
{
    VoicePage page;
    const json j = parsed(text);
    if (!j.is_object())
        return page;
    if (const auto more = j.find("has_more"); more != j.end() && more->is_boolean())
        page.more = more->get<bool>();
    const auto voices = j.find("voices");
    if (voices == j.end() || !voices->is_array())
        return page;
    for (const json &v : *voices) {
        if (!v.is_object())
            continue;
        Voice voice;
        voice.id = textOf(v, "voice_id");
        voice.name = textOf(v, "name");
        voice.description = textOf(v, "description").simplified();
        voice.sampleUrl = textOf(v, "preview_url");
        // The library has these on the voice, the account's own in "labels".
        const auto labels = v.find("labels");
        const json &about = labels != v.end() && labels->is_object() ? *labels : v;
        voice.accent = textOf(about, "accent");
        voice.gender = textOf(about, "gender");
        voice.use = textOf(about, "use_case");
        if (const auto free = v.find("free_users_allowed"); free != v.end() && free->is_boolean())
            voice.freePlan = free->get<bool>();
        if (!voice.id.isEmpty())
            page.voices << voice;
    }
    return page;
}

std::optional<Account> parseAccount(const QByteArray &text)
{
    const json j = parsed(text);
    if (!j.is_object() || !j.contains("character_limit"))
        return std::nullopt;
    return Account{textOf(j, "tier"), numberOf(j, "character_count"),
                   numberOf(j, "character_limit")};
}

Refusal parseRefusal(int http, const QByteArray &body)
{
    Refusal out;
    const json j = parsed(body);
    QStringList codes;
    if (j.is_object())
        if (const auto detail = j.find("detail"); detail != j.end()) {
            if (detail->is_object()) {
                codes = {textOf(*detail, "code"), textOf(*detail, "status")};
                out.message = textOf(*detail, "message");
            } else if (detail->is_array() && !detail->empty()) {
                out.message = textOf(detail->front(), "msg");
            } else if (detail->is_string()) {
                out.message = QString::fromStdString(detail->get<std::string>());
            }
        }
    const auto any = [&](std::initializer_list<const char *> of) {
        return std::any_of(of.begin(), of.end(),
                           [&](const char *c) { return codes.contains(QLatin1String(c)); });
    };
    using Kind = Refusal::Kind;
    if (any({"insufficient_credits", "quota_exceeded"}))
        out.kind = Kind::Credits; // (an older answer says 401 to this)
    else if (any({"subscription_required", "feature_not_available", "voice_access_denied",
                  "model_access_denied", "paid_plan_required"}) ||
             http == 402)
        out.kind = Kind::Plan;
    else if (http == 401 || http == 403)
        out.kind = Kind::Key;
    else if (http == 429 || http == 503)
        out.kind = Kind::Busy;
    return out;
}

QList<Cue> cues(const QList<Word> &words, Group group, int letters)
{
    QList<Cue> out;
    letters = std::max(letters, 8);
    const int most = group == Group::Word ? 1 : group == Group::Few ? 3 : 1000;
    const qsizetype longest = group == Group::Few ? letters : 2 * qsizetype(letters) - 6;
    QList<double> ends;
    for (qsizetype i = 0; i < words.size();) {
        QString text = words[i].text;
        qsizetype n = 1;
        while (n < most && i + n < words.size()) {
            const Word &last = words[i + n - 1];
            if (words[i + n].fromMs - last.toMs >= kPauseMs || endsSentence(last.text))
                break;
            const QString more = text + QLatin1Char(' ') + words[i + n].text;
            if (more.size() > longest)
                break;
            text = more;
            ++n;
        }
        const double from = words[i].fromMs;
        out << Cue{std::llround(from), 0, group == Group::Line ? inRows(text, letters) : text};
        ends << words[i + n - 1].toMs;
        i += n;
    }
    for (qsizetype i = 0; i < out.size(); ++i) {
        const double from = double(out[i].startMs);
        double to = std::max(ends[i], from + kShortestMs);
        if (i + 1 < out.size()) {
            const double next = double(out[i + 1].startMs);
            if (next - to < kPauseMs)
                to = next;
        } else {
            to += 300.0; // the last one a little longer than its word
        }
        out[i].spanMs = std::llround(to - from);
    }
    // Two that start together: the later one alone.
    out.removeIf([](const Cue &c) { return c.spanMs < 1; });
    return out;
}

QString srt(const QList<Cue> &cues)
{
    const auto time = [](qint64 ms) {
        return QStringLiteral("%1:%2:%3,%4")
            .arg(ms / 3600000, 2, 10, QLatin1Char('0'))
            .arg(ms / 60000 % 60, 2, 10, QLatin1Char('0'))
            .arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'))
            .arg(ms % 1000, 3, 10, QLatin1Char('0'));
    };
    QString out;
    for (qsizetype i = 0; i < cues.size(); ++i)
        out += QStringLiteral("%1\n%2 --> %3\n")
                   .arg(i + 1)
                   .arg(time(cues[i].startMs), time(cues[i].startMs + cues[i].spanMs)) +
               cues[i].text + QStringLiteral("\n\n");
    return out;
}

} // namespace speech
