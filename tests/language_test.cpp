// The app's language (src/ui/AppLanguage): which one a start takes, and each
// bundled translation: every text translated, its placeholders, line breaks
// and tags those of the English one, and the .qm the app loads made from the
// .ts beside it. Exit code is the failure count.

#include "AppLanguage.h"
#include "AppSettings.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTranslator>
#include <QXmlStreamReader>

#include <cstdio>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::printf("FAIL  %s:%d  %s\n", __FILE__, __LINE__, #cond);                           \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

void testAutomatic()
{
    CHECK(language::automaticOf({}) == "en");
    CHECK(language::automaticOf({"es-NI", "en-US"}) == "es");
    CHECK(language::automaticOf({"es-Latn-MX"}) == "es");
    CHECK(language::automaticOf({"es_ES"}) == "es");
    CHECK(language::automaticOf({"en-US", "es-NI"}) == "en");
    // One the app doesn't have: the next the user reads.
    CHECK(language::automaticOf({"fi-FI", "es-ES", "en-US"}) == "es");
    CHECK(language::automaticOf({"fi-FI"}) == "en");
}

void testSaved()
{
    CHECK(language::saved().isEmpty());
    CHECK(language::nextStart() == language::automatic());
    language::save("es");
    CHECK(language::saved() == "es" && language::nextStart() == "es");
    CHECK(language::current() == "en"); // only a start changes it
    language::save(QString());
    CHECK(language::saved().isEmpty());
    appSettings().setValue("ui/language", "xx"); // from another version
    CHECK(language::saved().isEmpty());
    appSettings().remove("ui/language");
}

QStringList marks(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("%\\d|%n|<[^>]+>|\\n"));
    QStringList out;
    for (auto it = re.globalMatch(text); it.hasNext();)
        out << it.next().captured(0);
    out.sort();
    out.removeDuplicates();
    return out;
}

struct Message {
    QString context, source;
    QStringList translations; // one, or one per plural form
    bool finished = true, plural = false;
};

QList<Message> readTs(const QString &path)
{
    QList<Message> out;
    QFile f(path);
    CHECK(f.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&f);
    QString context;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == QLatin1String("name")) {
            context = xml.readElementText();
        } else if (xml.name() == QLatin1String("message")) {
            out.append({context, {}, {}, true, xml.attributes().hasAttribute("numerus")});
        } else if (xml.name() == QLatin1String("source")) {
            out.last().source = xml.readElementText();
        } else if (xml.name() == QLatin1String("translation")) {
            out.last().finished = !xml.attributes().hasAttribute("type");
            if (!out.last().plural)
                out.last().translations << xml.readElementText();
        } else if (xml.name() == QLatin1String("numerusform")) {
            out.last().translations << xml.readElementText();
        }
    }
    CHECK(!xml.hasError());
    return out;
}

void testTranslation(const QString &id)
{
    const QList<Message> messages = readTs(QStringLiteral(ORBIS_I18N_DIR "/orbis_%1.ts").arg(id));
    CHECK(messages.size() > 1000);
    QTranslator qm;
    CHECK(qm.load(QStringLiteral(":/i18n/orbis_%1.qm").arg(id)));
    QTranslator qt;
    CHECK(qt.load(QStringLiteral(":/i18n/qtbase_%1.qm").arg(id)));
    for (const Message &m : messages) {
        const auto fail = [&m](const char *what) {
            std::printf("FAIL  %s: \"%s\" %s\n", qPrintable(m.context), qPrintable(m.source), what);
            ++g_failures;
        };
        if (!m.finished || m.translations.isEmpty() || m.translations.contains(QString())) {
            fail("isn't translated");
            continue;
        }
        for (const QString &t : m.translations)
            if (marks(t) != marks(m.source))
                fail("has other placeholders, line breaks or tags in its translation");
        const QString loaded =
            qm.translate(m.context.toUtf8().constData(), m.source.toUtf8().constData(), nullptr,
                         m.plural ? 1 : -1);
        if (loaded != m.translations.first())
            fail("differs in the .qm: run scripts/update_translations.sh");
    }
}

} // namespace

int main(int argc, char *argv[])
{
    QTemporaryDir settings;
    appSettingsFolder(settings.path());
    QCoreApplication app(argc, argv);
    testAutomatic();
    testSaved();
    for (const language::Language &l : language::all())
        if (l.id != QLatin1String("en"))
            testTranslation(l.id);
    std::printf(g_failures ? "%d failure(s)\n" : "all passed\n", g_failures);
    return g_failures;
}
