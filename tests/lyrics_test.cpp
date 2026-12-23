// A song's words out of .lrc, .srt and plain text (lyrics::parse).

#include "support/ModelTest.h"

#include "Lyrics.h"

#include <cmath>

using namespace lyrics;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 0.5; }

void testLrc()
{
    const Lyrics l = parse(QStringLiteral("[ar:Someone]\r\n[00:10.50]Ride with me\r\n[00:12.5]\r\n"
                                          "[01:02.00][00:20.00]Again\r\n"));
    CHECK(l.timed && l.words.size() == 5);
    CHECK(l.words[0].text == QStringLiteral("Ride") && near(l.words[0].fromMs, 10500));
    CHECK(near(l.words[2].toMs, 12500)); // the empty line ends it
    CHECK(near(l.words[3].fromMs, 20000) && near(l.words[4].fromMs, 62000));
    CHECK(near(l.words[4].toMs, 67000)); // the last has no end
    for (int i = 1; i < l.words.size(); ++i)
        CHECK(l.words[i].fromMs >= l.words[i - 1].toMs - 0.5);

    const Lyrics w = parse(QStringLiteral("[00:01.00]<00:01.00>one <00:01.80>two\n[00:03.00]x"));
    CHECK(w.words.size() == 3 && near(w.words[0].toMs, 1800) && near(w.words[1].fromMs, 1800) &&
          near(w.words[1].toMs, 3000));
}

void testSrt()
{
    const Lyrics l = parse(QStringLiteral("1\n00:00:01,000 --> 00:00:02,500\n<i>ab cd</i>\n\n"
                                          "2\n01:00:00,000 --> 01:00:01,000\nlast\none\n"));
    CHECK(l.timed && l.words.size() == 4);
    CHECK(l.words[0].text == QStringLiteral("ab") && near(l.words[0].fromMs, 1000) &&
          near(l.words[0].toMs, 1750) && near(l.words[1].toMs, 2500));
    CHECK(near(l.words[2].fromMs, 3600000));
}

void testPlain()
{
    const Lyrics l = parse(QStringLiteral("one  two\nthree\n"));
    CHECK(!l.timed && l.words.size() == 3 && l.words[2].text == QStringLiteral("three"));
    CHECK(parse(QString()).words.isEmpty());
}

} // namespace

int main()
{
    testLrc();
    testSrt();
    testPlain();
    return modeltest::finish("lyrics_test");
}
