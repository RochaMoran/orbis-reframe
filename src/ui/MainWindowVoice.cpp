// MainWindow's voice-over (VoiceDialog): asking for one, keeping its sound in
// the project's voice/ folder, and putting it and its subtitles on the
// timeline at the playhead, as one undo step of ordinary clips and titles.

#include "MainWindow.h"

#include "Captions.h"
#include "EditToolbar.h"
#include "TrackFiles.h"
#include "VoiceDialog.h"
#include "../core/Project.h"
#include "../core/ProjectFolder.h"
#include "../core/Timeline.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

// The first words of what it says, as a file name.
QString fileNameFor(const QString &text)
{
    QString name = text.left(60).simplified();
    name.remove(QRegularExpression(QStringLiteral("[^\\w\\s-]"),
                                   QRegularExpression::UseUnicodePropertiesOption));
    name = name.simplified().left(32).trimmed();
    return name.isEmpty() ? QStringLiteral("voice") : name;
}

} // namespace

void MainWindow::addVoiceOver()
{
    if (m_timeline->count() == 0) {
        m_editToolbar->showNotice(
            tr("A voice-over goes under a video: put a clip on the timeline first"));
        return;
    }
    // Quiet, for listening to voices.
    if (m_playing)
        QMetaObject::invokeMethod(m_controller, "pause", Qt::QueuedConnection);
    VoiceDialog::Setup setup;
    if (!m_voiceService.isEmpty()) {
        setup.service = m_voiceService;
        setup.sound = AudioOutput::Backend::Null;
    }
    setup.aspect = m_project->output().aspectRatio();
    VoiceDialog dlg(setup, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.audioFile().isEmpty())
        placeVoiceOver(dlg.audioFile(), dlg.spokenText(), dlg.cues(), dlg.captionLook());
}

void MainWindow::placeVoiceOver(const QString &made, const QString &text,
                                const QList<speech::Cue> &cues, const QString &look)
{
    QString dir = projectfolder::voiceDir(m_project->filePath());
    if (dir.isEmpty()) // a loose project file: with the user's music
        dir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation) +
              QStringLiteral("/orbis-reframe/voice");
    const QString base = fileNameFor(text);
    QString file;
    if (QDir().mkpath(dir))
        for (int n = 1; n < 1000; ++n) {
            file = dir + QLatin1Char('/') + base +
                   (n > 1 ? QStringLiteral(" %1").arg(n) : QString()) + QStringLiteral(".mp3");
            if (!QFileInfo::exists(file))
                break;
        }
    if (file.isEmpty() || !QFile::copy(made, file)) {
        QMessageBox::warning(this, tr("Voice-over"),
                             tr("Can't save the voice in %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    if (!cues.isEmpty()) {
        // For a site that takes subtitles of its own; the video has them drawn.
        QSaveFile srt(file.chopped(4) + QStringLiteral(".srt"));
        if (srt.open(QIODevice::WriteOnly)) {
            srt.write(speech::srt(cues).toUtf8());
            srt.commit();
        }
    }

    const qint64 atMs = std::clamp<qint64>(m_lastTimelineMs, 0, m_timeline->totalDurationMs());
    m_project->commitPendingUndoPoint(); // an edit just made is its own step
    std::optional<int> sound;
    rebuildModel([&] {
        sound = m_trackFiles->addAudio({file}, 0, atMs);
        if (sound)
            captions::add(*m_timeline, cues, atMs, look, m_project->output().aspectRatio());
    });
    m_project->commitPendingUndoPoint();
    if (!sound)
        return; // it has said why
    selectAdded(sound);
    const TrackClip *clip = m_timeline->trackClipById(*sound);
    const bool over = clip && clip->endMs() > m_timeline->totalDurationMs() + 100;
    m_editToolbar->showNotice(
        over ? tr("The voice is longer than what is left of the video: it is cut off at the end")
             : tr("Voice-over added: Space plays it, Ctrl+Z takes it back"),
        over);
}
