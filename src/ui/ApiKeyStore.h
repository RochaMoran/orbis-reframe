#pragma once

#include <QString>

// Where the user's key for an online service is kept: on Windows in the
// system's Credential Manager, elsewhere in a file only the user can read
// beside the settings. Never in the settings, a project or a log.
namespace apikey {

QString read(const QString &service); // empty: none
bool save(const QString &service, const QString &key);
void remove(const QString &service);

// Keeps keys in memory only, for tests.
void keepInMemory();

} // namespace apikey
