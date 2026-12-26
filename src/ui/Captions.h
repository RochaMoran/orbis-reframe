#pragma once

#include "../core/InsetGeometry.h"
#include "../core/Speech.h"
#include "../core/Title.h"

#include <QList>
#include <QString>

class Timeline;

// Words put on the video as they are said or sung: subtitles as ordinary
// titles on a track of their own, and the sizes and fonts Create video's words
// share with them.
namespace captions {

struct Look {
    QString id; // stays the same across versions; a title::designId for a design
    QString name;
    QString toolTip;
};
// The plain looks, then every title design.
QList<Look> looks();

// How many letters fit on a row of a subtitle in `look`.
int lettersPerRow(const QString &look, double aspect);

// `cues` as titles from timeline ms `startMs`, on a "Subtitles" track over the
// other overlays: one with room for them all, else a new one. `aspect`: the
// output's width / height. Returns the first title's id, 0 when there is none.
int add(Timeline &timeline, const QList<speech::Cue> &cues, qint64 startMs, const QString &look,
        double aspect);

// The largest text size at which `text` fits the frame across.
float fittingSize(const QString &text, const title::Style &style, double aspect);
// The heaviest plain font there is, and a plain one of a middle weight.
void setHeavyFont(title::Style &style);
void setQuietFont(title::Style &style);
// The size and height a title in a design gets, `y` its middle.
void placeDesigned(inset::Look &look, const title::Style &style, double aspect, float y,
                   float scale);

} // namespace captions
