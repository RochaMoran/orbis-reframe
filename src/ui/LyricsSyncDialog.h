#pragma once

#include "AudioOutput.h"

#include "../core/Lyrics.h"
#include "../core/Montage.h"

#include <QDialog>

class QListWidget;
class QPushButton;
class SongPreview;

// Gives the lines of a song's words their times by ear: the song plays, and a
// press as each line starts puts it there. Text pasted from a page has no
// times, and without them words can't come as they are sung.
class LyricsSyncDialog : public QDialog {
    Q_OBJECT

public:
    // `options`: the video's, for the part of the song it plays from.
    LyricsSyncDialog(const QString &song, const QString &words, const montage::Options &options,
                     QWidget *parent = nullptr,
                     AudioOutput::Backend backend = AudioOutput::Backend::System);

    // The words with the times given, as an .lrc's text.
    QString words() const;

    // How long after hearing a line start it is pressed, about.
    static constexpr double kReactionMs = 200.0;

private:
    void press();
    void undo();
    void showLine(int row);
    void refresh();

    QList<lyrics::Line> m_lines;
    QList<int> m_pressed; // rows, in the order they got their times
    SongPreview *m_song = nullptr;
    QListWidget *m_list = nullptr;
    QPushButton *m_now = nullptr;
    QPushButton *m_back = nullptr;
    QPushButton *m_ok = nullptr;
};
