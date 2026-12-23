// MainWindow's Create video (montageproject): asking for the clips, the song
// and the style, reading them in the background, and opening the project made
// from them.

#include "MainWindow.h"

#include "CreateVideoDialog.h"
#include "EditToolbar.h"
#include "MediaProbe.h"
#include "MontageProject.h"
#include "ProjectFiles.h"
#include "ProjectLibraryPage.h"
#include "TelemetryCache.h"
#include "TemplatesPanel.h"
#include "ThumbnailCache.h"
#include "../core/MediaPool.h"
#include "../core/Project.h"
#include "../core/ProjectFolder.h"
#include "../core/ProjectLibrary.h"

#include <QDate>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QThread>

#include <atomic>

void MainWindow::createVideo()
{
    // Quiet, for listening to songs.
    if (m_playing)
        QMetaObject::invokeMethod(m_controller, "pause", Qt::QueuedConnection);
    QDir().mkpath(CreateVideoDialog::songsFolder() + QLatin1Char('/') +
                  QLatin1String(CreateVideoDialog::kFreeFolder));
    QStringList clips;
    for (const MediaItem &m : m_project->mediaPool()->items())
        if (!m.missing && m.kind != MediaItem::Kind::Audio)
            clips << m.path;
    // Pictures of files that may never be in this project: the user's cache,
    // not the project's.
    const auto pictures = std::make_shared<ThumbnailCache>();
    CreateVideoDialog dlg(
        clips, CreateVideoDialog::songsFolder(), m_clipBackend.probe,
        [pictures](const MediaItem &item, const QSize &size) {
            return pictures->get(item, size, &mediaThumbnail);
        },
        this);
    if (m_montage)
        dlg.setRequest(*m_montage);
    if (dlg.exec() != QDialog::Accepted)
        return;
    makeVideo(dlg.request());
}

void MainWindow::createVideoAgain()
{
    if (!m_montage)
        return;
    montageproject::Request next = *m_montage;
    ++next.options.seed;
    makeVideo(next);
}

void MainWindow::makeVideo(const montageproject::Request &request)
{
    // Read off the GUI thread: a long clip on a memory card takes seconds.
    QProgressDialog wait(tr("Preparing…"), tr("Cancel"), 0, 100, this);
    wait.setObjectName(QStringLiteral("montageProgress"));
    wait.setWindowTitle(tr("Create video"));
    wait.setWindowModality(Qt::ApplicationModal);
    wait.setMinimumDuration(0);
    wait.setAutoClose(false);
    wait.setAutoReset(false);
    wait.setValue(0);
    std::atomic<bool> stop{false};
    connect(&wait, &QProgressDialog::canceled, &wait, [&stop] { stop = true; });

    montageproject::Media media;
    const montageproject::ReadMotion motion =
        [this](
            const QString &path,
            const std::function<bool(double)> &progress) -> std::shared_ptr<const MotionTelemetry> {
        const auto got = m_telemetry->readingsWait(path)(progress);
        return got ? got->motion : nullptr;
    };
    const auto progress = [&wait, &stop](const QString &label, double fraction) {
        QMetaObject::invokeMethod(
            &wait,
            [&wait, label, fraction] {
                if (wait.wasCanceled())
                    return;
                wait.setLabelText(label);
                wait.setValue(int(fraction * 100.0));
            },
            Qt::QueuedConnection);
        return !stop.load();
    };
    QEventLoop loop;
    QThread *worker = QThread::create([&] {
        media = montageproject::read(request, m_clipBackend, motion, progress);
        // Tests' stand-in clips have no picture to look at.
        if (m_clipBackend.measure && !media.files.isEmpty())
            montageproject::review(media, request, montageproject::stillRenderer(tracks()),
                                   progress, montageproject::faceFinder(tracks()));
    });
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    worker->start();
    loop.exec();
    worker->wait();
    delete worker;
    const bool cancelled = stop.load();
    wait.reset();
    wait.hide();
    if (cancelled)
        return;

    const montage::Style *style = montage::findStyle(request.options.style);
    const QString refused = media.refused.join(QLatin1Char('\n'));
    Project made;
    if (!montageproject::build(made, media, request, [this](const montageproject::Media::File &f) {
            SourceStitch s;
            s.lensGuard = f.lensGuards.forNewClip(s.lensGuard);
            s.lensCalibration = storedLensCalibration(f.item.path, s.lensGuard);
            return s;
        })) {
        QMessageBox::warning(this, tr("Create video"),
                             refused.isEmpty()
                                 ? tr("None of the clips is long enough to make a video from.")
                                 : tr("There is nothing to make a video from:\n%1").arg(refused));
        return;
    }

    // The project that is open first: Cancel keeps it, and nothing is made.
    if (!m_files->confirmDiscard())
        return;
    // A folder of its own in the projects folder, under a free name.
    const QString folder = m_library->projectsFolder();
    const QString name = tr("%1 %2").arg(style ? style->name : tr("Video"),
                                         QDate::currentDate().toString(Qt::ISODate));
    QString free = name;
    for (int n = 2; QFileInfo::exists(QDir(folder).filePath(free)); ++n)
        free = QStringLiteral("%1 (%2)").arg(name).arg(n);
    QString error;
    const QString file = projectfolder::create(folder, free, &error);
    if (file.isEmpty() || !made.save(file, &error)) {
        if (!file.isEmpty())
            projectfolder::removeUnused(file);
        QMessageBox::warning(this, tr("Could not save project"), error);
        return;
    }
    m_montage = std::make_unique<montageproject::Request>(request);
    openProject(file);
    updateMontageActions();
    if (!refused.isEmpty())
        QMessageBox::warning(this, tr("Create video"),
                             tr("The video was made without these:\n%1").arg(refused));
    m_editToolbar->showNotice(
        media.facingUnknown.isEmpty()
            ? tr("Your video is ready: Space plays it. “Another version” makes a different one")
            : tr("Your video is ready. If the road and the rider are swapped, set Camera in "
                 "Create video and make it again"),
        false);
}

void MainWindow::updateMontageActions()
{
    const bool again = m_montage != nullptr;
    m_templatesPanel->setVersionAvailable(again);
    if (m_anotherVersionAction)
        m_anotherVersionAction->setEnabled(again);
}
