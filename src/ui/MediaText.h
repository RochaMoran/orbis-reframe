#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include "../core/MediaPool.h"

// A frame rate and a file's picture format as the lists of files show them.
inline QString fpsText(double fps)
{
    QString s = QString::number(fps, 'f', 2);
    while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    return QObject::tr("%1 fps").arg(s);
}

// "5.7K · 30 fps" for a 360 clip whose camera names its mode (as the Media
// information panel does), "1920×1080 · 25 fps" for a flat video, or a 360
// clip whose mode isn't known (yet).
inline QString formatText(const MediaItem &m, const QString &mode)
{
    QStringList parts;
    if (!mode.isEmpty())
        parts << mode;
    else if (m.width > 0 && m.height > 0)
        parts << QStringLiteral("%1×%2").arg(m.width).arg(m.height);
    if (m.fps > 0)
        parts << fpsText(m.fps);
    return parts.join(QStringLiteral(" · "));
}
