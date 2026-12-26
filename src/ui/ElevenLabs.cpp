#include "ElevenLabs.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

#include <nlohmann/json.hpp>

#include <utility>

namespace {

constexpr int kTimeoutMs = 20000;
// A few minutes of speech take a while to make.
constexpr int kSpeakTimeoutMs = 180000;
constexpr int kVoices = 100; // the most a page has

void drop(QPointer<QNetworkReply> &reply)
{
    if (QNetworkReply *r = std::exchange(reply, nullptr)) {
        r->disconnect();
        r->abort();
        r->deleteLater();
    }
}

} // namespace

ElevenLabs::ElevenLabs(QObject *parent, const QUrl &base)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
    , m_base(base)
{
}

QNetworkRequest ElevenLabs::requestFor(const QString &path) const
{
    QUrl url = m_base;
    const qsizetype query = path.indexOf(QLatin1Char('?'));
    url.setPath(path.left(query < 0 ? path.size() : query));
    if (query >= 0)
        url.setQuery(path.mid(query + 1));
    QNetworkRequest r(url);
    r.setRawHeader("xi-api-key", m_key.toUtf8());
    // The key goes to this address and no other.
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setTransferTimeout(kTimeoutMs);
    return r;
}

QString ElevenLabs::reason(QNetworkReply *reply, const QByteArray &body)
{
    const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (http == 0)
        return reply->error() == QNetworkReply::OperationCanceledError
                   ? tr("ElevenLabs took too long to answer. Try again.")
                   : tr("Can't reach ElevenLabs. Check the internet connection.");
    const speech::Refusal why = speech::parseRefusal(http, body);
    using Kind = speech::Refusal::Kind;
    QString text;
    switch (why.kind) {
    case Kind::Key:
        text = tr("ElevenLabs doesn't accept the key, or the key isn't allowed to do this.");
        break;
    case Kind::Credits:
        text = tr("There aren't enough credits left in your ElevenLabs plan for this text.");
        break;
    case Kind::Plan:
        text = tr("Your ElevenLabs plan doesn't include this voice or model.");
        break;
    case Kind::Busy:
        text = tr("ElevenLabs is busy. Try again in a moment.");
        break;
    case Kind::Other:
        text = tr("ElevenLabs couldn't do it (error %1).").arg(http);
        break;
    }
    return why.message.isEmpty() ? text : text + QLatin1Char('\n') + why.message.left(300);
}

void ElevenLabs::whenDone(QNetworkReply *reply, std::function<void(const QByteArray &)> read,
                          Failed failed)
{
    connect(reply, &QNetworkReply::finished, this,
            [reply, read = std::move(read), failed = std::move(failed)] {
                reply->deleteLater();
                const QByteArray body = reply->readAll();
                const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() != QNetworkReply::NoError || http < 200 || http >= 300)
                    failed(reason(reply, body));
                else
                    read(body);
            });
}

void ElevenLabs::account(Done<speech::Account> done, Failed failed)
{
    whenDone(
        m_net->get(requestFor(QStringLiteral("/v1/user/subscription"))),
        [done, failed](const QByteArray &body) {
            if (const auto a = speech::parseAccount(body))
                done(*a);
            else
                failed(tr("ElevenLabs sent an answer this version can't read."));
        },
        failed);
}

void ElevenLabs::voices(const Wanted &wanted, Done<speech::VoicePage> done, Failed failed)
{
    drop(m_searching);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("page_size"), QString::number(kVoices));
    const auto add = [&q](const char *key, const QString &value) {
        if (!value.isEmpty())
            q.addQueryItem(QLatin1String(key), QString::fromLatin1(QUrl::toPercentEncoding(value)));
    };
    add("search", wanted.search);
    if (!wanted.own) {
        add("language", wanted.language);
        add("gender", wanted.gender);
        add("sort", QStringLiteral("usage_character_count_1y"));
    }
    m_searching = m_net->get(requestFor(
        (wanted.own ? QStringLiteral("/v2/voices?") : QStringLiteral("/v1/shared-voices?")) +
        q.toString(QUrl::FullyEncoded)));
    whenDone(
        m_searching, [done](const QByteArray &body) { done(speech::parseVoices(body)); }, failed);
}

void ElevenLabs::speak(const Request &request, Done<speech::Spoken> done, Failed failed)
{
    drop(m_speaking);
    QNetworkRequest r = requestFor(
        QStringLiteral("/v1/text-to-speech/%1/with-timestamps?output_format=mp3_44100_128")
            .arg(QString::fromLatin1(QUrl::toPercentEncoding(request.voice))));
    r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    r.setTransferTimeout(kSpeakTimeoutMs);
    nlohmann::json body{
        {"text", request.text.toStdString()},
        {"model_id", request.model.toStdString()},
        {"voice_settings", {{"stability", request.steadiness}, {"speed", request.speed}}}};
    // Not one of this model's settings.
    if (!request.language.isEmpty() && request.model != QLatin1String("eleven_multilingual_v2"))
        body["language_code"] = request.language.toStdString();
    m_speaking = m_net->post(r, QByteArray::fromStdString(body.dump()));
    whenDone(
        m_speaking,
        [this, done, failed](const QByteArray &answer) {
            m_speaking = nullptr;
            if (const auto spoken = speech::parseSpoken(answer))
                done(*spoken);
            else
                failed(tr("ElevenLabs sent an answer this version can't read."));
        },
        [this, failed](const QString &error) {
            m_speaking = nullptr;
            failed(error);
        });
}

void ElevenLabs::stopSpeaking() { drop(m_speaking); }

void ElevenLabs::sample(const QUrl &url, Done<QByteArray> done, Failed failed)
{
    drop(m_sampling);
    QNetworkRequest r(url);
    r.setTransferTimeout(kTimeoutMs);
    m_sampling = m_net->get(r);
    whenDone(m_sampling, [done](const QByteArray &body) { done(body); }, failed);
}
