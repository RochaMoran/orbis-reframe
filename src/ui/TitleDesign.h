#pragma once

#include "../core/Title.h"

#include <QImage>
#include <QList>
#include <QPainterPath>
#include <QString>

// The graphic designs a title can be drawn in (title::Design): each breaks
// the text into lines of its own, sizes and colours them, adds what belongs
// round them (bars, a burst, a frame, a glow) and has its own way of coming
// on. titlerender makes the picture through draw(); the fonts are bundled
// (resources/fonts), so a design looks the same on every computer.
namespace titledesign {

struct Info {
    title::Design design = title::Design::None;
    QString id; // title::designId
    QString name;
    QString toolTip;
    QString font; // the bundled family it is made for
    uint32_t rgb = 0xffffff;
    uint32_t accent = 0xffd400;
};
// Every design, in the order lists show them. `None` isn't one.
const QList<Info> &all();
const Info *find(title::Design design);
const Info *find(const QString &id);
// `style` in design `d`, with its font and colours; the text stays.
title::Style styled(title::Style style, title::Design d);

// Makes the bundled fonts known to Qt; does so once. Before a font list is
// read or a design is drawn.
void registerFonts();
// The family to draw text asked for in `family` with: that one, or where it
// isn't installed the one Qt took before the bundled fonts were added -- left
// to Qt, a missing font could come out as a design's script or brush letters.
QString familyFor(const QString &family);

// `style`'s text in its design at `fontPx` pixels to the em, `q` of the way
// on: 1 at rest, 0 not there yet. The image is the same size for every `q`,
// the design's middle in its middle. Null for blank text. On the overlay text
// thread (OverlayText.h).
QImage draw(const title::Style &style, int fontPx, double q);

// `style`'s text as an outline in its font for a cover's moving letters (ems,
// its middle at 0, 0): the lines all as wide as each other and close together,
// or all of it on one.
QPainterPath letters(const title::Style &style, bool oneLine);

} // namespace titledesign
