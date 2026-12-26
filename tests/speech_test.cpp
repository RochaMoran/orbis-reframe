// What ElevenLabs answers (speech::parse*), and the subtitles made from when
// each word is spoken.

#include "support/ModelTest.h"

#include "Speech.h"

#include <cmath>

using namespace speech;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 0.5; }

// The answer for `text`, each letter 100 ms.
QByteArray answer(const QString &text)
{
    QString letters, from, to;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QString comma = i ? QStringLiteral(",") : QString();
        letters += comma + QLatin1Char('"') + text[i] + QLatin1Char('"');
        from += comma + QString::number(double(i) / 10.0);
        to += comma + QString::number(double(i + 1) / 10.0);
    }
    return QStringLiteral("{\"audio_base64\":\"SUQz\",\"alignment\":{\"characters\":[%1],"
                          "\"character_start_times_seconds\":[%2],"
                          "\"character_end_times_seconds\":[%3]}}")
        .arg(letters, from, to)
        .toUtf8();
}

void testSpoken()
{
    const auto s = parseSpoken(answer(QStringLiteral("[risas] ¡Qué día! - Sí")));
    CHECK(s && s->audio == "ID3");
    CHECK(s && s->words.size() == 3);
    if (s && s->words.size() == 3) {
        CHECK(s->words[0].text == QStringLiteral("¡Qué") && near(s->words[0].fromMs, 800) &&
              near(s->words[0].toMs, 1200));
        CHECK(s->words[1].text == QStringLiteral("día! -"));
        CHECK(s->words[2].text == QStringLiteral("Sí"));
    }
    CHECK(!parseSpoken("{}") && !parseSpoken("no") && !parseSpoken("[1]"));
    const auto bare = parseSpoken("{\"audio_base64\":\"SUQz\",\"alignment\":null}");
    CHECK(bare && bare->words.isEmpty());
}

void testVoices()
{
    const VoicePage p = parseVoices(
        "{\"voices\":[{\"voice_id\":\"a\",\"name\":\"Ana\",\"accent\":\"mexican\",\"gender\":"
        "\"female\",\"use_case\":\"narrative_story\",\"free_users_allowed\":false,\"preview_url\":"
        "\"https://x/y.mp3\"},{\"name\":\"no "
        "id\"},{\"voice_id\":\"b\",\"name\":\"Mine\",\"labels\":"
        "{\"accent\":\"latin\"},\"description\":null}],\"has_more\":true}");
    CHECK(p.more && p.voices.size() == 2);
    CHECK(p.voices[0].name == QStringLiteral("Ana") && !p.voices[0].freePlan &&
          p.voices[0].use == QStringLiteral("narrative_story"));
    CHECK(p.voices[1].accent == QStringLiteral("latin") && p.voices[1].freePlan);
    CHECK(parseVoices("oops").voices.isEmpty());
}

void testAccountAndRefusals()
{
    const auto a =
        parseAccount("{\"tier\":\"free\",\"character_count\":2500,\"character_limit\":10000}");
    CHECK(a && a->plan == QStringLiteral("free") && a->left() == 7500);
    CHECK(!parseAccount("{}"));
    using Kind = Refusal::Kind;
    CHECK(parseRefusal(401, "{\"detail\":{\"code\":\"unauthorized\",\"status\":\"invalid_api_key\","
                            "\"message\":\"Invalid API key\"}}")
              .kind == Kind::Key);
    CHECK(parseRefusal(401, "{\"detail\":{\"status\":\"quota_exceeded\"}}").kind == Kind::Credits);
    CHECK(parseRefusal(402, "").kind == Kind::Plan);
    CHECK(parseRefusal(429, "<html>").kind == Kind::Busy);
    const Refusal r = parseRefusal(422, "{\"detail\":[{\"msg\":\"too long\"}]}");
    CHECK(r.kind == Kind::Other && r.message == QStringLiteral("too long"));
}

void testCues()
{
    // "uno dos tres. cuatro" and, a second later, "cinco"
    const QList<Word> words{{0, 300, QStringLiteral("uno")},
                            {350, 600, QStringLiteral("dos")},
                            {650, 900, QStringLiteral("tres.")},
                            {1000, 1400, QStringLiteral("cuatro")},
                            {2400, 2800, QStringLiteral("cinco")}};
    const auto one = cues(words, Group::Word, 20);
    CHECK(one.size() == 5 && one[0].startMs == 0 && one[0].spanMs == 350);
    CHECK(one[3].spanMs == 400); // a pause isn't bridged
    const auto few = cues(words, Group::Few, 20);
    CHECK(few.size() == 3 && few[0].text == QStringLiteral("uno dos tres."));
    for (const Group g : {Group::Word, Group::Few, Group::Line}) {
        const auto c = cues(words, g, 10);
        for (qsizetype i = 1; i < c.size(); ++i)
            CHECK(c[i].startMs >= c[i - 1].startMs + c[i - 1].spanMs);
    }
    CHECK(cues({}, Group::Line, 20).isEmpty());

    QList<Word> line;
    for (int i = 0; i < 8; ++i)
        line << Word{i * 200.0, i * 200.0 + 200.0, QStringLiteral("palabra")};
    const auto rows = cues(line, Group::Line, 20);
    CHECK(rows.size() == 2 && rows[0].text.count(QLatin1Char('\n')) == 1);
    CHECK(srt(one).startsWith(QStringLiteral("1\n00:00:00,000 --> 00:00:00,350\nuno\n\n2\n")));
}

} // namespace

int main()
{
    testSpoken();
    testVoices();
    testAccountAndRefusals();
    testCues();
    return modeltest::finish("speech_test");
}
