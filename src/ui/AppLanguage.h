#pragma once

#include <QList>
#include <QString>
#include <QStringList>

class QCoreApplication;

// The language the app speaks: English as written in the source, or a
// translation bundled as resources/i18n/orbis_<id>.qm (made from the .ts
// beside it by scripts/update_translations.sh). The user picks one under
// View ▸ Language; it is kept per user (appSettings() ui/language) and taken
// at the next start, since lists of names are filled once.
//
// Only the texts change. Numbers and dates go on following the computer's
// region (QLocale), so a title's date exports as it did.
namespace language {

struct Language {
    QString id;   // "en", "es": the setting's value and the files' suffix
    QString name; // in the language itself
};

// English first, the one there is without a translation.
const QList<Language> &all();
// The language with id `id`; English when there's none.
const Language &byId(const QString &id);

// What the user picked: an id, or empty for Automatic.
QString saved();
void save(const QString &id);

// The first of the computer's display languages the app has, else English.
QString automatic();
QString automaticOf(const QStringList &uiLanguages);

// What the next start takes, and what this run took.
QString nextStart();
QString current();

// Loads the translations nextStart() asks for. Before any text is made.
void installAtStartup(QCoreApplication &app);

} // namespace language
