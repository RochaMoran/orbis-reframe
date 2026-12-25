#pragma once

#include <QDialog>

#include "ClipPickList.h"
#include "MontageProject.h"

#include <optional>

class DesignPreview;
class QComboBox;
class QDialogButtonBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QToolButton;
class SongPreview;

// File ▸ Create video…: which clips, which song, the style, length and shape
// of the video montageproject::build then makes as a new project.
class CreateVideoDialog : public QDialog {
    Q_OBJECT

public:
    // `clips`: offered from the start (the open project's). `songsFolder`:
    // whose songs are listed. `probe` and `thumbnail`: how the clips' facts
    // and pictures are read (ClipPickList).
    CreateVideoDialog(const QStringList &clips, const QString &songsFolder, ClipProbeFn probe,
                      ClipPickList::ThumbnailFn thumbnail, QWidget *parent = nullptr);

    montageproject::Request request() const;
    // As a request had them ("Create video…" again).
    void setRequest(const montageproject::Request &request);

    // Where songs to pick from are kept: Music/orbis-reframe.
    static QString songsFolder();
    // The folder in there for songs free to publish with; the name is part of
    // the file system, so it isn't translated.
    static constexpr const char *kFreeFolder = "Copyright-free";
    // Whether a song is marked free to publish with: it is in kFreeFolder, or
    // its file name says so, as NCS's do ("[NCS Release]").
    static bool isFreeSong(const QString &path);

private:
    void addSong(const QString &path);
    // Puts the songs the filter lets through in the list.
    void listSongs();
    void songChanged();
    void pickClips();
    void pickFolder();
    // Watching the video selected and marking the parts to use (ClipPartsDialog).
    void pickParts();
    void showPartsNote();
    QString clipsFolder() const;
    void pickSong();
    void pickWords();
    void findWords();
    // Gives the words their times by ear (LyricsSyncDialog), kept next to the
    // song for the next video.
    void syncWords();
    // Whether the style puts the song's words on the picture.
    bool sings() const;
    void showWordsNote();
    void selectSong(const QString &path);
    // The song start as typed, "1:05" or "65"; -1 when empty, none when it
    // isn't a time.
    std::optional<qint64> songFromMs() const;
    void listStyles();
    void styleChanged();
    QString styleId() const;
    QToolButton *moreButton(const QString &name);
    void showMore();
    // The preview shows the design chosen, with the title as typed.
    void showDesign();
    void validate();

    ClipPickList *m_clips = nullptr;
    QLabel *m_partsNote = nullptr;
    QComboBox *m_group = nullptr; // which of the styles the list shows
    QListWidget *m_style = nullptr;
    QLabel *m_styleHint = nullptr;
    QStringList m_songs; // every one, whatever the filter
    QComboBox *m_songFilter = nullptr;
    QComboBox *m_song = nullptr;
    QLineEdit *m_songFrom = nullptr;
    SongPreview *m_listen = nullptr;
    QComboBox *m_length = nullptr;
    QComboBox *m_shape = nullptr;
    QComboBox *m_facing = nullptr;
    QLineEdit *m_title = nullptr;
    QComboBox *m_design = nullptr;
    DesignPreview *m_preview = nullptr;
    QLineEdit *m_endTitle = nullptr;
    QFormLayout *m_textForm = nullptr;
    QToolButton *m_moreText = nullptr;
    QFormLayout *m_lengthForm = nullptr;
    QToolButton *m_moreLength = nullptr;
    QLabel *m_wordsLabel = nullptr;
    QWidget *m_wordsRow = nullptr;
    QPlainTextEdit *m_words = nullptr;
    QWidget *m_syncRow = nullptr;
    QLabel *m_syncNote = nullptr;
    QComboBox *m_wordsLook = nullptr;
    QLabel *m_problem = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
};
