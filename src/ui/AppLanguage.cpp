#include "AppLanguage.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

#include <cstdio>

#include "AppSettings.h"

namespace language {

namespace {

const QString kKey = QStringLiteral("ui/language");

// Key names as keyboards print them, over the ones Qt's own translations
// write out ("Control+Mayúsculas+K"): a menu's shortcuts stay short.
[[maybe_unused]] const char *const kKeyNames[] = {
    QT_TRANSLATE_NOOP("QShortcut", "Ctrl"),
    QT_TRANSLATE_NOOP("QShortcut", "Shift"),
    QT_TRANSLATE_NOOP("QShortcut", "Del"),
    QT_TRANSLATE_NOOP("QShortcut", "Esc"),
};

QString g_current = QStringLiteral("en");

bool has(const QString &id)
{
    for (const Language &l : all())
        if (l.id == id)
            return true;
    return false;
}

} // namespace

const QList<Language> &all()
{
    static const QList<Language> list = {
        {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("es"), QStringLiteral("Español")},
    };
    return list;
}

const Language &byId(const QString &id)
{
    for (const Language &l : all())
        if (l.id == id)
            return l;
    return all().constFirst();
}

QString saved()
{
    const QString id = appSettings().value(kKey).toString();
    return has(id) ? id : QString();
}

void save(const QString &id)
{
    if (id.isEmpty())
        appSettings().remove(kKey);
    else
        appSettings().setValue(kKey, id);
}

QString automaticOf(const QStringList &uiLanguages)
{
    // "es-NI", "es-Latn-NI", "es_NI": the language is what comes first.
    for (const QString &tag : uiLanguages) {
        const QString id = tag.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0);
        if (has(id.toLower()))
            return id.toLower();
    }
    return all().constFirst().id;
}

QString automatic() { return automaticOf(QLocale::system().uiLanguages()); }

QString nextStart()
{
    const QString id = saved();
    return id.isEmpty() ? automatic() : id;
}

QString current() { return g_current; }

void installAtStartup(QCoreApplication &app)
{
    const QString id = nextStart();
    if (id == all().constFirst().id)
        return;
    // Qt's own texts first (buttons, key names), then the app's, which win.
    for (const char *file : {"qtbase", "orbis"}) {
        auto *t = new QTranslator(&app);
        const QString path = QStringLiteral(":/i18n/%1_%2.qm").arg(QLatin1String(file), id);
        if (t->load(path))
            QCoreApplication::installTranslator(t);
        else
            std::fprintf(stderr, "[language] %s can't be loaded; its texts stay in English\n",
                         path.toUtf8().constData());
    }
    g_current = id;
}

} // namespace language
