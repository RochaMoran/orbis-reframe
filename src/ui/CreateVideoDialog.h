#pragma once

#include <QDialog>

#include "MontageProject.h"

class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;

// File ▸ Create video…: which clips, which song, the style, length and shape
// of the video montageproject::build then makes as a new project.
class CreateVideoDialog : public QDialog {
    Q_OBJECT

public:
    // `clips`: offered from the start (the open project's). `songsFolder`:
    // whose songs are listed.
    CreateVideoDialog(const QStringList &clips, const QString &songsFolder,
                      QWidget *parent = nullptr);

    montageproject::Request request() const;
    // As a request had them ("Create video…" again).
    void setRequest(const montageproject::Request &request);
    void addClips(const QStringList &paths);

    // Where songs to pick from are kept: Music/orbis-reframe.
    static QString songsFolder();

private:
    void pickClips();
    void pickSong();
    void pickWords();
    void findWords();
    void selectSong(const QString &path);
    void styleChanged();
    void validate();

    QListWidget *m_clips = nullptr;
    QComboBox *m_style = nullptr;
    QLabel *m_styleHint = nullptr;
    QComboBox *m_song = nullptr;
    QComboBox *m_length = nullptr;
    QComboBox *m_shape = nullptr;
    QComboBox *m_facing = nullptr;
    QLineEdit *m_title = nullptr;
    QLineEdit *m_endTitle = nullptr;
    QLabel *m_wordsLabel = nullptr;
    QWidget *m_wordsRow = nullptr;
    QPlainTextEdit *m_words = nullptr;
    QLabel *m_problem = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};
