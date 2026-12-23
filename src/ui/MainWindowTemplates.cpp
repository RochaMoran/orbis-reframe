// MainWindow's templates (Templates.h): putting one from the Templates tab on
// the clip at the playhead, as one undo step of ordinary edits.

#include "MainWindow.h"

#include "EditToolbar.h"
#include "SettingsSidebar.h"
#include "TemplatesPanel.h"
#include "../core/ClipItem.h"
#include "../core/Project.h"
#include "../core/Templates.h"
#include "../core/Timeline.h"
#include "../render/EquirectViewportWindow.h"

#include <algorithm>

void MainWindow::connectTemplates()
{
    connect(m_templatesPanel, &TemplatesPanel::applyRequested, this, &MainWindow::applyTemplate);
    connect(m_templatesPanel, &TemplatesPanel::createVideoRequested, this,
            &MainWindow::createVideo);
    connect(m_templatesPanel, &TemplatesPanel::anotherVersionRequested, this,
            &MainWindow::createVideoAgain);
}

void MainWindow::applyTemplate(const QString &id, double lengthFactor)
{
    if (refuseKeysInPreview())
        return;
    const ClipItem *c = m_timeline->clipById(m_clipId);
    if (!c) {
        m_editToolbar->showNotice(tr("A template goes on a clip: put one on the timeline first"));
        return;
    }
    if (c->flat) {
        m_editToolbar->showNotice(
            tr("A template moves the view of a 360° clip; this one is a flat video"));
        return;
    }
    // A camera move by itself is a template with nothing else in it.
    templates::Template t;
    if (const templates::Template *found = templates::find(id)) {
        t = *found;
    } else if (const templates::Move *m = templates::findMove(id)) {
        t.name = m->name;
        t.move = id;
    } else {
        return;
    }

    const int clipId = c->id;
    const qint64 playheadMs = m_lastPositionMs;
    const double speed = t.speed > 0.0 ? t.speed : c->speed;
    const templates::Move *move = templates::findMove(t.move);
    std::optional<templates::Span> span;
    if (move) {
        span = templates::place(*move, c->trimInMs, c->trimOutMs, playheadMs, speed,
                                t.lengthFactor * lengthFactor);
        if (!span) {
            m_editToolbar->showNotice(
                move->anchor == templates::Anchor::Playhead
                    ? tr("There's no room for “%1” here: move the playhead further from the "
                         "clip's end")
                          .arg(t.name)
                    : tr("The clip is too short for “%1”").arg(t.name));
            return;
        }
    }

    // The views as they show now, before any edit moves them.
    view::Pose poses[pane::kMaxPanes];
    m_viewport->PanePoses(poses);
    m_project->commitPendingUndoPoint(); // an edit just made is its own step

    if (t.speed > 0.0)
        m_timeline->setClipSpeed(clipId, t.speed);
    if (t.muteCamera) {
        QList<std::pair<int, double>> sounds; // {clip, gain}
        for (int i = 0; i < m_timeline->trackCount(); ++i)
            for (const TrackClip &a : m_timeline->trackAt(i).clips)
                if (a.linkedClipId == clipId)
                    sounds.push_back({a.id, a.gainDb});
        for (const auto &[soundId, gainDb] : sounds)
            m_timeline->setAudioClipLevel(soundId, gainDb, true);
    }
    c = m_timeline->clipById(clipId);
    if (t.steady > 0.0 && c->stabilization.mode == orbiscore::StabMode::Off) {
        auto stab = orbiscore::StabConfig::preset(orbiscore::StabMode::LeanFollow);
        stab.windowYawSec = stab.windowPitchSec = stab.windowRollSec =
            orbiscore::leanWindowFromStrength(float(t.steady));
        m_timeline->setClipStabilization(clipId, stab);
    }
    if (!t.look.isEmpty()) {
        fx::ClipEffects e = m_timeline->clipById(clipId)->effects;
        e.look = fx::Look{};
        e.look->preset = t.look.toStdString();
        m_timeline->setClipEffects(clipId, e);
    }
    c = m_timeline->clipById(clipId);
    if (t.insetOpposite) {
        // Each pane one view for the whole clip, where it has no path yet.
        pane::Split split = c->split;
        split.layout = pane::Layout::Inset;
        const ReframePose base = c->reframe.isEmpty() ? poses[0] : c->reframe.sample(c->trimInMs);
        std::vector<Timeline::PanePose> keys;
        if (c->reframe.isEmpty())
            keys.push_back({0, base});
        if (c->paneTrack(1).isEmpty())
            for (const Timeline::PanePose &k : fillPoses(split, base))
                keys.push_back(k);
        m_timeline->setClipSplit(clipId, split, c->trimInMs, &keys);
    }
    if (move) {
        c = m_timeline->clipById(clipId);
        const int pane = paneOf(*c);
        const ReframeTrack &track = c->paneTrack(pane);
        QList<ReframeKey> keys = templates::keysFor(*move, *span, track, poses[pane], playheadMs);
        const int group = templates::joinGroup(track, *span, keys);
        m_timeline->replaceClipReframeSpan(clipId, span->fromMs, span->toMs, keys, pane, group);
    }

    // The playhead to where it starts, to watch it from.
    c = m_timeline->clipById(clipId);
    const int index = m_timeline->indexOfId(clipId);
    const qint64 startMs = m_timeline->clipToTimeline(index, 0);
    if (!t.titlePreset.isEmpty()) {
        const qint64 clipMs = c->timelineDurationMs();
        const qint64 spanMs = std::min<qint64>(title::kDefaultSpanMs, clipMs);
        const int titleId = addTitle(
            0, t.titleAt == templates::Anchor::ClipEnd ? startMs + clipMs - spanMs : startMs,
            t.titlePreset, spanMs);
        if (const TrackClip *added = m_timeline->trackClipById(titleId); added && added->title) {
            title::Style style = *added->title;
            style.text = t.titleText;
            m_timeline->setTrackClipTitle(titleId, style);
        }
    }
    navigateTo(span ? startMs + c->localAtSourceMs(span->fromMs) : m_lastTimelineMs, true);
    m_project->commitPendingUndoPoint();
    m_editToolbar->showNotice(tr("“%1” added: Space plays it, Ctrl+Z takes it back").arg(t.name),
                              false);
}
