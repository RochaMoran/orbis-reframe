#include "VoiceDialog.h"

#include "ApiKeyStore.h"
#include "AppLanguage.h"
#include "AppSettings.h"
#include "Captions.h"
#include "SongPreview.h"
#include "../core/Montage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr QSize kOpening(1060, 720);
constexpr int kVoicesWidth = 380;
// About this many letters are spoken a minute.
constexpr double kLettersAMinute = 900.0;

QString service() { return QString::fromLatin1(ElevenLabs::kService); }

QLabel *heading(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("createVideoHeading"));
    return label;
}

void addExplained(QComboBox *box, const QString &name, const QVariant &data, const QString &what)
{
    box->addItem(name, data);
    box->setItemData(
        box->count() - 1,
        QStringLiteral("<p><b>%1</b><br>%2</p>").arg(name.toHtmlEscaped(), what.toHtmlEscaped()),
        Qt::ToolTipRole);
}

void pick(QComboBox *box, const QVariant &data)
{
    if (const int i = box->findData(data); i >= 0)
        box->setCurrentIndex(i);
}

// "narrative_story": what the service calls it, as words.
QString words(QString text)
{
    text.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!text.isEmpty())
        text[0] = text[0].toUpper();
    return text;
}

} // namespace

VoiceDialog::VoiceDialog(const Setup &setup, QWidget *parent)
    : QDialog(parent)
    , m_setup(setup)
    , m_service(nullptr, setup.service)
{
    setObjectName(QStringLiteral("voiceDialog"));
    setWindowTitle(tr("Voice-over from text"));

    auto *columns = new QHBoxLayout;
    columns->setSpacing(24);
    columns->addWidget(voiceColumn());
    columns->addWidget(textColumn(), 1);

    m_playing = new QLabel(this);
    m_playing->setObjectName(QStringLiteral("voicePlaying"));
    m_player = new SongPreview(
        [] {
            montage::Options from;
            from.songFromMs = 0;
            return from;
        },
        this, setup.sound);
    m_player->setStartButton(false);
    m_player->setListenTip(tr("Hear the voice"));

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("voiceStatus"));
    m_status->setWordWrap(true);
    m_make = new QPushButton(tr("&Make the voice"), this);
    m_make->setObjectName(QStringLiteral("voiceMake"));
    m_make->setAutoDefault(false);
    connect(m_make, &QPushButton::clicked, this, &VoiceDialog::make);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setObjectName(QStringLiteral("voiceAdd"));
    m_ok->setText(tr("&Add to the video"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_status, 1);
    foot->addWidget(m_make);
    foot->addWidget(buttons);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(12);
    layout->addWidget(accountRow());
    layout->addLayout(columns, 1);
    layout->addWidget(m_playing);
    layout->addWidget(m_player);
    layout->addLayout(foot);
    resize(kOpening);

    // As it was left the last time.
    const QSettings s = appSettings();
    pick(m_model, s.value(QStringLiteral("voice/model")));
    pick(m_manner, s.value(QStringLiteral("voice/manner")));
    m_speed->setValue(s.value(QStringLiteral("voice/speed"), 100).toInt());
    m_captions->setChecked(s.value(QStringLiteral("voice/captions"), true).toBool());
    pick(m_group, s.value(QStringLiteral("voice/group")));
    pick(m_look, s.value(QStringLiteral("voice/look")));
    const QString ours = language::current();
    pick(m_language, s.value(QStringLiteral("voice/language"), ours));

    connect(m_language, &QComboBox::currentIndexChanged, this, &VoiceDialog::searchVoices);
    connect(m_gender, &QComboBox::currentIndexChanged, this, &VoiceDialog::searchVoices);
    connect(m_source, &QComboBox::currentIndexChanged, this, &VoiceDialog::searchVoices);

    m_service.setKey(apikey::read(service()));
    showKey();
    if (m_service.hasKey()) {
        askAccount();
        searchVoices();
    }
    refresh();
}

VoiceDialog::~VoiceDialog() = default;

QWidget *VoiceDialog::accountRow()
{
    auto *row = new QWidget(this);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    m_accountText = new QLabel(row);
    m_accountText->setObjectName(QStringLiteral("voiceAccount"));
    m_accountText->setWordWrap(true);

    m_connect = new QWidget(row);
    auto *connectLayout = new QHBoxLayout(m_connect);
    connectLayout->setContentsMargins(0, 0, 0, 0);
    m_key = new QLineEdit(m_connect);
    m_key->setObjectName(QStringLiteral("voiceKey"));
    m_key->setEchoMode(QLineEdit::Password);
    m_key->setPlaceholderText(tr("Paste your ElevenLabs API key"));
    m_key->setMinimumWidth(280);
    auto *save = new QPushButton(tr("Co&nnect"), m_connect);
    save->setObjectName(QStringLiteral("voiceConnect"));
    save->setAutoDefault(false);
    auto *get = new QPushButton(tr("&Get a key…"), m_connect);
    get->setObjectName(QStringLiteral("voiceGetKey"));
    get->setAutoDefault(false);
    get->setToolTip(tr("Opens your ElevenLabs account in the browser. The key needs access to "
                       "Text to Speech, Voices (read) and User (read)."));
    connectLayout->addWidget(m_key);
    connectLayout->addWidget(save);
    connectLayout->addWidget(get);

    m_changeKey = new QPushButton(tr("Disc&onnect"), row);
    m_changeKey->setObjectName(QStringLiteral("voiceDisconnect"));
    m_changeKey->setAutoDefault(false);
    m_changeKey->setToolTip(tr("Forgets the key on this computer"));

    layout->addWidget(m_accountText, 1);
    layout->addWidget(m_connect);
    layout->addWidget(m_changeKey);

    connect(save, &QPushButton::clicked, this, &VoiceDialog::takeKey);
    connect(m_key, &QLineEdit::returnPressed, this, &VoiceDialog::takeKey);
    connect(get, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(
            QUrl(QStringLiteral("https://elevenlabs.io/app/settings/api-keys")));
    });
    connect(m_changeKey, &QPushButton::clicked, this, [this] {
        m_service.stopSpeaking();
        apikey::remove(service());
        m_service.setKey({});
        m_account.reset();
        showVoices({});
        showKey();
        say({});
        refresh();
    });
    return row;
}

QWidget *VoiceDialog::voiceColumn()
{
    auto *column = new QWidget(this);
    column->setFixedWidth(kVoicesWidth);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(heading(tr("Voice"), column));

    m_source = new QComboBox(column);
    m_source->setObjectName(QStringLiteral("voiceSource"));
    m_source->addItem(tr("All voices"), false);
    m_source->addItem(tr("My voices"), true);
    m_source->setToolTip(tr("My voices: ElevenLabs' basic ones and those saved in your account"));
    m_language = new QComboBox(column);
    m_language->setObjectName(QStringLiteral("voiceLanguage"));
    m_language->addItem(tr("Spanish"), QStringLiteral("es"));
    m_language->addItem(tr("English"), QStringLiteral("en"));
    m_language->addItem(tr("Portuguese"), QStringLiteral("pt"));
    m_language->addItem(tr("French"), QStringLiteral("fr"));
    m_language->addItem(tr("German"), QStringLiteral("de"));
    m_language->addItem(tr("Italian"), QStringLiteral("it"));
    m_language->addItem(tr("Any language"), QString());
    m_gender = new QComboBox(column);
    m_gender->setObjectName(QStringLiteral("voiceGender"));
    m_gender->addItem(tr("Women and men"), QString());
    m_gender->addItem(tr("Women"), QStringLiteral("female"));
    m_gender->addItem(tr("Men"), QStringLiteral("male"));
    layout->addWidget(m_source);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_language, 1);
    filters->addWidget(m_gender, 1);
    layout->addLayout(filters);

    m_search = new QLineEdit(column);
    m_search->setObjectName(QStringLiteral("voiceSearch"));
    m_search->setPlaceholderText(tr("Search: narrator, young, Mexican…"));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);
    // Once typing stops: not a request a letter.
    m_searchSoon = new QTimer(this);
    m_searchSoon->setSingleShot(true);
    m_searchSoon->setInterval(450);
    connect(m_search, &QLineEdit::textChanged, m_searchSoon, qOverload<>(&QTimer::start));
    connect(m_searchSoon, &QTimer::timeout, this, &VoiceDialog::searchVoices);

    m_list = new QListWidget(column);
    m_list->setObjectName(QStringLiteral("voiceList"));
    m_list->setWordWrap(true);
    m_list->setSpacing(2);
    layout->addWidget(m_list, 1);
    m_sample = new QPushButton(tr("&Listen to this voice"), column);
    m_sample->setObjectName(QStringLiteral("voiceSample"));
    m_sample->setAutoDefault(false);
    m_sample->setToolTip(tr("Plays its sample. Takes no credits."));
    layout->addWidget(m_sample);
    connect(m_sample, &QPushButton::clicked, this, &VoiceDialog::listenToSample);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &VoiceDialog::listenToSample);
    connect(m_list, &QListWidget::currentRowChanged, this, &VoiceDialog::refresh);
    return column;
}

QWidget *VoiceDialog::textColumn()
{
    auto *column = new QWidget(this);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(heading(tr("What it says"), column));
    m_text = new QPlainTextEdit(column);
    m_text->setObjectName(QStringLiteral("voiceText"));
    m_text->setTabChangesFocus(true);
    m_text->setPlaceholderText(tr("Write or paste the text here. Commas and full stops make the "
                                  "voice pause."));
    layout->addWidget(m_text, 1);
    m_length = new QLabel(column);
    m_length->setObjectName(QStringLiteral("dialogHint"));
    layout->addWidget(m_length);
    connect(m_text, &QPlainTextEdit::textChanged, this, &VoiceDialog::refresh);

    auto *form = new QFormLayout;
    m_model = new QComboBox(column);
    m_model->setObjectName(QStringLiteral("voiceModel"));
    addExplained(m_model, tr("Natural"), QStringLiteral("eleven_multilingual_v2"),
                 tr("Even and dependable, for telling a story. Multilingual v2."));
    addExplained(m_model, tr("Newest"), QStringLiteral("eleven_v4"),
                 tr("ElevenLabs' latest model. v4."));
    addExplained(m_model, tr("Acted"), QStringLiteral("eleven_v3"),
                 tr("More feeling, and less alike each time. Takes directions such as "
                    "[whispers] or [laughs] in the text. v3."));
    addExplained(m_model, tr("Economical"), QStringLiteral("eleven_flash_v2_5"),
                 tr("Takes about half the credits; a little less natural. Flash v2.5."));
    form->addRow(tr("&Quality"), m_model);
    m_manner = new QComboBox(column);
    m_manner->setObjectName(QStringLiteral("voiceManner"));
    m_manner->addItem(tr("Normal"), 0.5);
    m_manner->addItem(tr("Lively"), 0.0);
    m_manner->addItem(tr("Calm and even"), 1.0);
    form->addRow(tr("Mann&er"), m_manner);
    m_speed = new QSlider(Qt::Horizontal, column);
    m_speed->setObjectName(QStringLiteral("voiceSpeed"));
    m_speed->setRange(70, 120); // what the service takes
    m_speed->setPageStep(5);
    m_speedText = new QLabel(column);
    m_speedText->setMinimumWidth(
        m_speedText->fontMetrics().horizontalAdvance(QStringLiteral("0.00×")));
    auto *speed = new QHBoxLayout;
    speed->addWidget(m_speed, 1);
    speed->addWidget(m_speedText);
    auto *speedLabel = new QLabel(tr("S&peed"), column);
    speedLabel->setBuddy(m_speed);
    form->addRow(speedLabel, speed);
    connect(m_model, &QComboBox::currentIndexChanged, this, &VoiceDialog::refresh);
    connect(m_manner, &QComboBox::currentIndexChanged, this, &VoiceDialog::refresh);
    connect(m_speed, &QSlider::valueChanged, this, &VoiceDialog::refresh);
    layout->addLayout(form);

    layout->addSpacing(10);
    layout->addWidget(heading(tr("Subtitles"), column));
    m_captions = new QCheckBox(tr("Add s&ubtitles in time with the voice"), column);
    m_captions->setObjectName(QStringLiteral("voiceCaptions"));
    layout->addWidget(m_captions);
    auto *captionForm = new QFormLayout;
    m_group = new QComboBox(column);
    m_group->setObjectName(QStringLiteral("voiceGroup"));
    m_group->addItem(tr("A few words"), int(speech::Group::Few));
    m_group->addItem(tr("Word by word"), int(speech::Group::Word));
    m_group->addItem(tr("Whole lines"), int(speech::Group::Line));
    captionForm->addRow(tr("S&how"), m_group);
    m_look = new QComboBox(column);
    m_look->setObjectName(QStringLiteral("voiceLook"));
    for (const captions::Look &l : captions::looks())
        addExplained(m_look, l.name, l.id, l.toolTip);
    captionForm->addRow(tr("St&yle"), m_look);
    layout->addLayout(captionForm);
    connect(m_captions, &QCheckBox::toggled, this, &VoiceDialog::refresh);
    return column;
}

void VoiceDialog::showKey()
{
    const bool has = m_service.hasKey();
    m_connect->setVisible(!has);
    m_changeKey->setVisible(has);
    if (!has) {
        m_accountText->setText(tr("The voices come from ElevenLabs: connect your account. Your "
                                  "text is sent there to be spoken; nothing else is."));
        return;
    }
    if (!m_account) {
        m_accountText->setText(tr("Connected to ElevenLabs"));
        return;
    }
    const QLocale l;
    QString text = tr("Connected to ElevenLabs · %1 of %2 credits left")
                       .arg(l.toString(m_account->left()), l.toString(m_account->limit));
    if (onFreePlan())
        text += QLatin1Char('\n') +
                tr("Free plan: only the voices under My voices, and not for commercial use, such "
                   "as videos for a business.");
    m_accountText->setText(text);
}

void VoiceDialog::takeKey()
{
    const QString key = m_key->text().trimmed();
    if (key.isEmpty())
        return;
    m_service.setKey(key);
    say(tr("Connecting…"));
    // Kept once it has been seen to work.
    ElevenLabs::Wanted any;
    any.language = m_language->currentData().toString();
    m_service.voices(
        any,
        [this, key](const speech::VoicePage &page) {
            if (!apikey::save(service(), key))
                say(tr("The key works, but couldn't be kept: you'll be asked for it again."), true);
            else
                say({});
            m_key->clear();
            showVoices(page);
            showKey();
            askAccount();
            refresh();
        },
        [this](const QString &error) {
            m_service.setKey({});
            say(error, true);
            refresh();
        });
}

void VoiceDialog::askAccount()
{
    // A key without access to it still makes voices: then the credits just
    // don't show.
    m_service.account(
        [this](const speech::Account &a) {
            const bool first = !m_account;
            m_account = a;
            showKey();
            // The library is no use to a free plan here.
            if (first && onFreePlan())
                m_source->setCurrentIndex(m_source->findData(true));
            refresh();
        },
        [](const QString &) { });
}

void VoiceDialog::searchVoices()
{
    m_searchSoon->stop();
    const bool own = m_source->currentData().toBool();
    m_language->setEnabled(!own);
    m_gender->setEnabled(!own);
    if (!m_service.hasKey())
        return;
    ElevenLabs::Wanted w;
    w.own = own;
    w.language = m_language->currentData().toString();
    w.gender = m_gender->currentData().toString();
    w.search = m_search->text().trimmed();
    m_service.voices(
        w,
        [this](const speech::VoicePage &page) {
            if (!m_service.isSpeaking())
                say({});
            showVoices(page);
        },
        [this](const QString &error) { say(error, true); });
}

void VoiceDialog::showVoices(const speech::VoicePage &page)
{
    const QString had =
        voice() ? voice()->id : appSettings().value(QStringLiteral("voice/voice")).toString();
    m_voices = page.voices;
    // The service gives the library's voices to paid plans only when it is
    // asked by a program.
    const bool library = !m_source->currentData().toBool();
    const QSignalBlocker quiet(m_list);
    m_list->clear();
    int row = 0;
    for (const speech::Voice &v : m_voices) {
        QStringList about;
        for (const QString &t : {v.accent, v.use})
            if (!t.isEmpty())
                about << words(t);
        if (v.gender == QLatin1String("female"))
            about.insert(0, tr("Woman"));
        else if (v.gender == QLatin1String("male"))
            about.insert(0, tr("Man"));
        if (!v.freePlan || (library && onFreePlan()))
            about << tr("paid plans");
        auto *item =
            new QListWidgetItem(v.name + QLatin1Char('\n') + about.join(QStringLiteral(" · ")));
        if (!v.description.isEmpty())
            item->setToolTip(QStringLiteral("<p>%1</p>").arg(v.description.toHtmlEscaped()));
        m_list->addItem(item);
        if (v.id == had)
            row = m_list->count() - 1;
    }
    if (m_list->count() > 0) {
        m_list->setCurrentRow(row);
        m_list->scrollToItem(m_list->item(row));
    } else if (m_service.hasKey()) {
        say(tr("No voice found. Try fewer words, or another language."));
    }
    refresh();
}

bool VoiceDialog::onFreePlan() const
{
    return m_account && m_account->plan == QLatin1String("free");
}

const speech::Voice *VoiceDialog::voice() const
{
    const int row = m_list->currentRow();
    return row >= 0 && row < m_voices.size() ? &m_voices[row] : nullptr;
}

void VoiceDialog::listenToSample()
{
    const speech::Voice *v = voice();
    if (!v || v->sampleUrl.isEmpty())
        return;
    const QString name = v->name;
    say(tr("Getting the sample…"));
    m_service.sample(
        QUrl(v->sampleUrl),
        [this, name](const QByteArray &sound) {
            const QString file = m_temp.filePath(QStringLiteral("sample-%1.mp3").arg(++m_count));
            QFile f(file);
            if (!f.open(QIODevice::WriteOnly) || f.write(sound) != sound.size()) {
                say(tr("Can't write a temporary file: is the disk full?"), true);
                return;
            }
            f.close();
            say({});
            play(file, tr("Sample: %1").arg(name));
        },
        [this](const QString &error) { say(error, true); });
}

void VoiceDialog::play(const QString &file, const QString &what)
{
    m_playing->setText(what);
    m_player->setSong(file);
    m_player->listenFrom(0);
}

ElevenLabs::Request VoiceDialog::request() const
{
    ElevenLabs::Request r;
    if (const speech::Voice *v = voice())
        r.voice = v->id;
    r.text = m_text->toPlainText().trimmed();
    r.model = m_model->currentData().toString();
    if (!m_source->currentData().toBool())
        r.language = m_language->currentData().toString();
    r.speed = m_speed->value() / 100.0;
    r.steadiness = m_manner->currentData().toDouble();
    // The ends of the scale go wrong on the older models: garbled or flat.
    if (r.model != QLatin1String("eleven_v3"))
        r.steadiness = r.steadiness < 0.25 ? 0.3 : r.steadiness > 0.75 ? 0.8 : 0.5;
    return r;
}

bool VoiceDialog::isMade() const
{
    const ElevenLabs::Request r = request();
    return m_spoken && r.voice == m_made.voice && r.text == m_made.text &&
           r.model == m_made.model && r.speed == m_made.speed &&
           r.steadiness == m_made.steadiness && r.language == m_made.language;
}

void VoiceDialog::make()
{
    if (m_service.isSpeaking()) {
        m_service.stopSpeaking();
        say(tr("Stopped. ElevenLabs may still have counted the credits."));
        refresh();
        return;
    }
    const ElevenLabs::Request r = request();
    if (r.voice.isEmpty() || r.text.isEmpty() || r.text.size() > kMostLetters)
        return;
    say(tr("Making the voice…"));
    m_service.speak(
        r,
        [this, r](const speech::Spoken &spoken) {
            const QString file = m_temp.filePath(QStringLiteral("voice-%1.mp3").arg(++m_count));
            QFile f(file);
            if (!f.open(QIODevice::WriteOnly) || f.write(spoken.audio) != spoken.audio.size()) {
                say(tr("Can't write a temporary file: is the disk full?"), true);
                refresh();
                return;
            }
            f.close();
            m_spoken = spoken;
            m_made = r;
            m_file = file;
            m_spokenText = r.text;
            say(spoken.words.isEmpty()
                    ? tr("The voice is ready, but without the times for subtitles.")
                    : QString());
            play(file, tr("Your voice-over"));
            askAccount();
            refresh();
        },
        [this](const QString &error) {
            say(error, true);
            refresh();
        });
    refresh();
}

void VoiceDialog::say(const QString &text, bool problem)
{
    m_status->setText(text);
    m_status->setProperty("problem", problem);
    m_status->style()->unpolish(m_status);
    m_status->style()->polish(m_status);
}

void VoiceDialog::refresh()
{
    if (!m_ok)
        return; // still being made
    const QString text = m_text->toPlainText().trimmed();
    const int letters = int(text.size());
    const int seconds =
        int(std::lround(letters / kLettersAMinute * 60.0 * 100.0 / std::max(1, m_speed->value())));
    QString length;
    if (letters > kMostLetters)
        length = tr("%1 letters: at most %2 at a time").arg(letters).arg(kMostLetters);
    else if (letters > 0)
        length = tr("%1 letters · about %2 of voice")
                     .arg(letters)
                     .arg(SongPreview::asTime(seconds * 1000));
    m_length->setText(length);
    m_speedText->setText(
        QStringLiteral("%1×").arg(QLocale().toString(m_speed->value() / 100.0, 'f', 2)));

    const speech::Voice *v = voice();
    const bool speaking = m_service.isSpeaking();
    m_sample->setEnabled(v && !v->sampleUrl.isEmpty());
    // The same again would take the credits again.
    const bool same = isMade();
    m_make->setText(speaking ? tr("&Stop") : same ? tr("&Make it again") : tr("&Make the voice"));
    m_make->setEnabled(speaking ||
                       (m_service.hasKey() && v && letters > 0 && letters <= kMostLetters));
    m_make->setToolTip(speaking ? QString()
                                : tr("Uses credits of your ElevenLabs plan, about one a letter"));
    m_ok->setEnabled(same && !speaking);
    m_ok->setToolTip(m_spoken && !same ? tr("Something changed since the voice was made: make it "
                                            "again to add it")
                                       : QString());
    m_group->setEnabled(m_captions->isChecked());
    m_look->setEnabled(m_captions->isChecked());
}

QList<speech::Cue> VoiceDialog::cues() const
{
    if (!m_spoken || !m_captions->isChecked())
        return {};
    return speech::cues(m_spoken->words, speech::Group(m_group->currentData().toInt()),
                        captions::lettersPerRow(captionLook(), m_setup.aspect));
}

QString VoiceDialog::captionLook() const { return m_look->currentData().toString(); }

void VoiceDialog::reject()
{
    if (m_spoken &&
        QMessageBox::question(this, windowTitle(),
                              tr("The voice you made isn't in the video yet, and making it again "
                                 "takes credits again. Close without it?")) != QMessageBox::Yes)
        return;
    QDialog::reject();
}

void VoiceDialog::done(int result)
{
    m_player->stop();
    m_service.stopSpeaking();
    QSettings s = appSettings();
    if (const speech::Voice *v = voice())
        s.setValue(QStringLiteral("voice/voice"), v->id);
    s.setValue(QStringLiteral("voice/model"), m_model->currentData());
    s.setValue(QStringLiteral("voice/manner"), m_manner->currentData());
    s.setValue(QStringLiteral("voice/speed"), m_speed->value());
    s.setValue(QStringLiteral("voice/captions"), m_captions->isChecked());
    s.setValue(QStringLiteral("voice/group"), m_group->currentData());
    s.setValue(QStringLiteral("voice/look"), m_look->currentData());
    s.setValue(QStringLiteral("voice/language"), m_language->currentData());
    QDialog::done(result);
}
