#pragma once

#include <QByteArray>
#include <QSettings>
#include <QString>

// The app's own settings -- window layout, export options, "don't show this
// again", the GPU picked: QSettings of organization and application
// "orbis-reframe", everywhere through appSettings(). On Linux Qt's native
// file, ~/.config/orbis-reframe/orbis-reframe.conf. On Windows an INI file,
// %APPDATA%\orbis-reframe\orbis-reframe.ini, rather than Qt's native
// registry key: one file that a user can move or reset, and that tests can
// point elsewhere, as XDG_CONFIG_HOME does on Linux. Not the default
// QSettings(): that needs an organization name set on the application,
// which would also move the cache folder (~/.cache/orbis-reframe).
inline QSettings appSettings()
{
#ifdef _WIN32
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("orbis-reframe"),
                     QStringLiteral("orbis-reframe"));
#else
    return QSettings(QStringLiteral("orbis-reframe"), QStringLiteral("orbis-reframe"));
#endif
}

// Keeps appSettings() in `dir` instead of the user's settings, for tests.
// Before the first appSettings() of the process.
inline void appSettingsFolder(const QString &dir)
{
#ifdef _WIN32
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
#else
    qputenv("XDG_CONFIG_HOME", dir.toLocal8Bit());
#endif
}
