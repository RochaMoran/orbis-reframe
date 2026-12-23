#pragma once

#include "../core/Title.h"

#include <QColor>
#include <QImage>
#include <QPointF>

class QPainter;

// The pictures of the covers that aren't a colour with a hole in it but
// something in front of the video (title::Cover::scenery): falling snow, a
// string of lights, soft lights out of focus. Each is a function of the time
// alone, so playback and the export draw the same.
namespace scenery {

// `cover` as it is `sec` seconds into its clip, on a clear ground;
// premultiplied.
QImage draw(const title::Cover &cover, int width, int height, double sec);

// The colour of a string's bulb `i`.
QColor bulbColour(int i);
// A bulb hanging from `top`, `size` long, `lit` 0..1 of the way on, with its
// glow around it.
void bulb(QPainter &p, const QPointF &top, double size, const QColor &c, double lit);

} // namespace scenery
