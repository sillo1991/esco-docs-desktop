// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/solgest/solgestlive.h"

#include "accountstate.h"
#include "folder.h"
#include "folderman.h"
#include "libsync/account.h"
#include "libsync/common/utility.h"
#include "libsync/creds/abstractcredentials.h"
#include "libsync/graphapi/spacesmanager.h"
#include "scheduling/syncscheduler.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>

#include <algorithm>
#include <limits>
#include <utility>

using namespace Qt::Literals::StringLiterals;

Q_LOGGING_CATEGORY(lcSolgestLive, "gui.solgest.live", QtInfoMsg)

namespace OCC::Solgest {

QList<SseEvent> SseParser::feed(const QByteArray &chunk)
{
    QList<SseEvent> out;
    _buffer.append(chunk);
    qsizetype start = 0;
    for (;;) {
        if (_skipLf) {
            if (start >= _buffer.size()) {
                break;
            }
            // CRLF spezzato tra due pacchetti: il LF chiude la stessa riga del CR, non una riga vuota
            if (_buffer.at(start) == '\n') {
                ++start;
            }
            _skipLf = false;
        }
        qsizetype end = start;
        while (end < _buffer.size() && _buffer.at(end) != '\r' && _buffer.at(end) != '\n') {
            ++end;
        }
        if (end >= _buffer.size()) {
            break;
        }
        _skipLf = _buffer.at(end) == '\r';
        processLine(_buffer.mid(start, end - start), out);
        start = end + 1;
    }
    _buffer.remove(0, start);
    if (_buffer.size() > maxLineBytes) {
        _buffer.clear();
        _type.clear();
        _data.clear();
        _hasData = false;
    }
    return out;
}

void SseParser::reset()
{
    *this = SseParser();
}

void SseParser::processLine(QByteArray line, QList<SseEvent> &out)
{
    if (_firstLine) {
        _firstLine = false;
        if (line.startsWith("\xEF\xBB\xBF")) {
            line.remove(0, 3);
        }
    }
    if (line.isEmpty()) {
        if (_hasData) {
            if (_data.endsWith(u'\n')) {
                _data.chop(1);
            }
            out.append(SseEvent{_type.isEmpty() ? u"message"_s : _type, _data, _lastId});
        }
        _type.clear();
        _data.clear();
        _hasData = false;
        return;
    }
    if (line.startsWith(':')) {
        return;
    }
    const qsizetype colon = line.indexOf(':');
    const QByteArray field = colon < 0 ? line : line.left(colon);
    QByteArray value = colon < 0 ? QByteArray() : line.mid(colon + 1);
    if (value.startsWith(' ')) {
        value.remove(0, 1);
    }
    if (field == "event") {
        _type = QString::fromUtf8(value);
    } else if (field == "data") {
        _data += QString::fromUtf8(value) + u'\n';
        _hasData = true;
    } else if (field == "id") {
        if (!value.contains('\0')) {
            _lastId = QString::fromUtf8(value);
        }
    }
}

EventScope eventScope(const QString &type)
{
    // cambiano gli spazi visibili o i loro membri: progetto futuro creato, pubblicato, eliminato, permessi
    static const QSet<QString> spaces{
        u"space-created"_s,
        u"space-enabled"_s,
        u"space-disabled"_s,
        u"space-deleted"_s,
        u"space-member-added"_s,
        u"space-member-removed"_s,
        u"space-share-updated"_s,
        u"share-created"_s,
        u"share-updated"_s,
        u"share-removed"_s,
    };
    // cambiano file o cartelle; blocchi, preferiti, metadati e link pubblici non cambiano niente da scaricare
    static const QSet<QString> files{
        u"postprocessing-finished"_s,
        u"file-touched"_s,
        u"folder-created"_s,
        u"item-renamed"_s,
        u"item-moved"_s,
        u"item-trashed"_s,
        u"item-restored"_s,
    };
    if (spaces.contains(type)) {
        return EventScope::Spaces;
    }
    if (files.contains(type)) {
        return EventScope::Files;
    }
    return EventScope::Ignore;
}

QString eventSpaceId(const QString &data)
{
    return QJsonDocument::fromJson(data.toUtf8()).object().value("spaceid"_L1).toString();
}

LiveAction actionFor(EventScope scope, const QString &spaceId, bool spaceKnown)
{
    switch (scope) {
    case EventScope::Ignore:
        return LiveAction::Nothing;
    case EventScope::Spaces:
        return LiveAction::RefreshSpaces;
    case EventScope::Files:
        if (spaceId.isEmpty()) {
            return LiveAction::Nothing;
        }
        return spaceKnown ? LiveAction::SyncSpace : LiveAction::RefreshSpaces;
    }
    Q_UNREACHABLE();
}

BurstGrouper::BurstGrouper(qint64 windowMs)
    : _windowMs(windowMs)
{
}

void BurstGrouper::add(const QString &key, qint64 nowMs)
{
    if (!_due.contains(key)) {
        _due.insert(key, nowMs + _windowMs);
    }
}

QStringList BurstGrouper::takeDue(qint64 nowMs)
{
    QStringList out;
    for (auto it = _due.begin(); it != _due.end();) {
        if (it.value() <= nowMs) {
            out.append(it.key());
            it = _due.erase(it);
        } else {
            ++it;
        }
    }
    out.sort();
    return out;
}

qint64 BurstGrouper::msUntilNext(qint64 nowMs) const
{
    if (_due.isEmpty()) {
        return -1;
    }
    qint64 next = std::numeric_limits<qint64>::max();
    for (const qint64 due : _due) {
        next = std::min(next, due);
    }
    return std::max<qint64>(0, next - nowMs);
}

qint64 ReconnectBackoff::nextDelayMs(qint64 connectedForMs)
{
    if (connectedForMs >= stableMs) {
        _attempt = 0;
    }
    const qint64 delay = std::min(maxMs, minMs << std::min(_attempt, 10));
    if (delay < maxMs) {
        ++_attempt;
    }
    return delay;
}

void ReconnectBackoff::reset()
{
    _attempt = 0;
}

} // namespace OCC::Solgest

namespace OCC {

using namespace Solgest;

SolgestLiveEvents::SolgestLiveEvents(AccountState *accountState)
    : QObject(accountState)
    , _accountState(accountState)
{
    _clock.start();
    _flushTimer.setSingleShot(true);
    _reconnectTimer.setSingleShot(true);
    _idleTimer.setSingleShot(true);
    connect(&_flushTimer, &QTimer::timeout, this, &SolgestLiveEvents::flush);
    connect(&_reconnectTimer, &QTimer::timeout, this, &SolgestLiveEvents::connectStream);
    connect(&_idleTimer, &QTimer::timeout, this, [this] {
        qCInfo(lcSolgestLive) << u"Stream degli eventi fermo da troppo tempo, lo riapro";
        if (_reply) {
            _reply->abort();
        }
    });
    connect(accountState, &AccountState::isConnectedChanged, this, &SolgestLiveEvents::updateConnection);
    updateConnection();
}

SolgestLiveEvents::~SolgestLiveEvents()
{
    closeStream();
}

void SolgestLiveEvents::updateConnection()
{
    if (_accountState && _accountState->isConnected()) {
        if (!_reply && !_reconnectTimer.isActive()) {
            connectStream();
        }
        return;
    }
    closeStream();
    _reconnectTimer.stop();
    _backoff.reset();
    // al prossimo collegamento si riprova anche se prima lo stream non c'era: il server può essere stato aggiornato
    _unsupported = false;
}

void SolgestLiveEvents::connectStream()
{
    if (_reply || _unsupported || !_accountState || !_accountState->isConnected()) {
        return;
    }
    auto account = _accountState->account();
    QNetworkRequest req;
    req.setRawHeader("Accept", "text/event-stream");
    req.setRawHeader("Cache-Control", "no-cache");
    // niente compressione: con alcuni proxy un flusso compresso arriva a blocchi e gli eventi in ritardo
    req.setRawHeader("Accept-Encoding", "identity");
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    _parser.reset();
    _streamOpen = false;
    _reply = account->sendRawRequest("GET", Utility::concatUrlPath(account->url(), u"/ocs/v2.php/apps/notifications/api/v1/notifications/sse"_s), req);
    connect(_reply, &QNetworkReply::metaDataChanged, this, &SolgestLiveEvents::onMetaDataChanged);
    connect(_reply, &QNetworkReply::readyRead, this, &SolgestLiveEvents::onReadyRead);
    connect(_reply, &QNetworkReply::finished, this, &SolgestLiveEvents::onFinished);
    _idleTimer.start(static_cast<int>(idleReconnectMs));
}

void SolgestLiveEvents::closeStream()
{
    _idleTimer.stop();
    if (auto reply = std::exchange(_reply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    _streamOpen = false;
}

void SolgestLiveEvents::onMetaDataChanged()
{
    if (!_reply || _streamOpen) {
        return;
    }
    const int status = _reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray contentType = _reply->rawHeader("Content-Type");
    if (status != 200 || !contentType.startsWith("text/event-stream")) {
        return;
    }
    _streamOpen = true;
    _connectedFor.start();
    qCInfo(lcSolgestLive) << u"Stream degli eventi aperto";
    // gli eventi arrivati mentre lo stream era chiuso non vengono ripetuti dal server: si rilegge una volta
    if (std::exchange(_wasOpenBefore, true)) {
        if (auto *spaces = _accountState->account()->spacesManager()) {
            spaces->refresh();
        }
    }
}

void SolgestLiveEvents::onReadyRead()
{
    if (!_reply) {
        return;
    }
    const QByteArray chunk = _reply->readAll();
    if (!_streamOpen) {
        return;
    }
    _idleTimer.start(static_cast<int>(idleReconnectMs));
    for (const auto &event : _parser.feed(chunk)) {
        handleEvent(event);
    }
}

void SolgestLiveEvents::onFinished()
{
    QNetworkReply *reply = std::exchange(_reply, nullptr);
    if (!reply) {
        return;
    }
    reply->deleteLater();
    _idleTimer.stop();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray contentType = reply->rawHeader("Content-Type");
    const qint64 connectedFor = _streamOpen ? _connectedFor.elapsed() : 0;
    _streamOpen = false;

    if (status == 404 || status == 501 || (status == 200 && !contentType.startsWith("text/event-stream"))) {
        qCInfo(lcSolgestLive) << u"Il server non ha lo stream degli eventi (" << status << u"), resta il controllo periodico";
        _unsupported = true;
        return;
    }
    if (status == 401) {
        // il token è scaduto: lo rinnova il gestore delle credenziali, come per le altre richieste dell'account
        _accountState->account()->credentials()->checkCredentials(reply);
    }
    const qint64 delay = _backoff.nextDelayMs(connectedFor);
    qCInfo(lcSolgestLive) << u"Stream degli eventi chiuso (" << status << reply->errorString() << u"), riprovo tra" << delay << u"ms";
    scheduleReconnect(delay);
}

void SolgestLiveEvents::handleEvent(const SseEvent &event)
{
    const EventScope scope = eventScope(event.type);
    if (scope == EventScope::Ignore) {
        return;
    }
    auto *spaces = _accountState ? _accountState->account()->spacesManager() : nullptr;
    if (!spaces) {
        return;
    }
    const QString spaceId = eventSpaceId(event.data);
    const qint64 now = _clock.elapsed();
    switch (actionFor(scope, spaceId, spaces->space(spaceId) != nullptr)) {
    case LiveAction::Nothing:
        return;
    case LiveAction::RefreshSpaces:
        qCDebug(lcSolgestLive) << u"Evento" << event.type << u"sullo spazio" << spaceId << u": rileggo gli spazi";
        _spaces.add(u"spaces"_s, now);
        break;
    case LiveAction::SyncSpace:
        // spazi che il PC non sincronizza: niente da fare
        if (!folderForSpace(spaceId)) {
            return;
        }
        qCDebug(lcSolgestLive) << u"Evento" << event.type << u"sullo spazio" << spaceId << u": sincronizzo";
        _folders.add(spaceId, now);
        break;
    }
    scheduleFlush();
}

void SolgestLiveEvents::scheduleFlush()
{
    const qint64 now = _clock.elapsed();
    const qint64 spaces = _spaces.msUntilNext(now);
    const qint64 folders = _folders.msUntilNext(now);
    if (spaces < 0 && folders < 0) {
        _flushTimer.stop();
        return;
    }
    const qint64 next = spaces < 0 ? folders : (folders < 0 ? spaces : std::min(spaces, folders));
    _flushTimer.start(static_cast<int>(next));
}

void SolgestLiveEvents::flush()
{
    const qint64 now = _clock.elapsed();
    if (_accountState && !_spaces.takeDue(now).isEmpty()) {
        if (auto *spaces = _accountState->account()->spacesManager()) {
            spaces->refresh();
        }
    }
    auto *scheduler = FolderMan::instance()->scheduler();
    for (const auto &spaceId : _folders.takeDue(now)) {
        auto *folder = folderForSpace(spaceId);
        // una cartella già in coda parte comunque; quella in sincronizzazione si rimette in coda, perché il
        // cambiamento può essere arrivato dopo che il giro in corso ha già letto il server
        if (folder && folder->canSync() && !scheduler->isFolderQueued(folder)) {
            scheduler->enqueueFolder(folder);
        }
    }
    scheduleFlush();
}

void SolgestLiveEvents::scheduleReconnect(qint64 delayMs)
{
    _reconnectTimer.start(static_cast<int>(delayMs));
}

Folder *SolgestLiveEvents::folderForSpace(const QString &spaceId) const
{
    for (auto *folder : FolderMan::instance()->folders()) {
        if (folder->accountState() == _accountState && folder->spaceId() == spaceId) {
            return folder;
        }
    }
    return nullptr;
}

} // namespace OCC
