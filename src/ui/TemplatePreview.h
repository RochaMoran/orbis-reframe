#pragma once

#include "../core/Templates.h"

#include <QImage>
#include <QSize>

// What a template's tile shows: its camera move through a small made-up world
// (a road between hills, the rider behind the camera), drawn with the app's
// own projection and keyframe blending, so the tile moves as the clip will.
class TemplatePreview {
public:
    explicit TemplatePreview(const templates::Move &move);
    explicit TemplatePreview(const templates::Template &t);

    // The preview's length, and the moment its still tile shows.
    qint64 lengthMs() const { return m_lengthMs; }
    qint64 posterMs() const { return m_posterMs; }
    // The picture `size` large (times `dpr`) at `ms`, its corners rounded.
    QImage render(qint64 ms, const QSize &size, qreal dpr) const;

private:
    void setMove(const templates::Move &move, double lengthFactor);

    ReframeTrack m_track;
    qint64 m_lengthMs = 3000;
    qint64 m_posterMs = 0;
    double m_roadSpeed = 6.0; // the camera's, camera heights a second
    bool m_inset = false;
    QString m_look;
    QString m_title;
};
