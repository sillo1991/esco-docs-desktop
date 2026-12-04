// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#pragma once

#include "gui/opencloudguilib.h"
#include "libsync/accountfwd.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

class QNetworkReply;

namespace OCC {
class Folder;

namespace Solgest {

    /**
     * Aggiornamento immediato dagli eventi di OpenCloud (decisione dell'utente del 4/12/2026: «in esco docs penso
     * vada dato solo il comando di sincronizzare»). Il server manda gli eventi del servizio clientlog sullo stream
     * SSE /ocs/v2.php/apps/notifications/api/v1/notifications/sse; ESCO Docs non legge il contenuto dei file dagli
     * eventi, li usa solo per rileggere gli spazi o far partire subito la sincronizzazione di una cartella.
     */

    /** Un evento dello stream (text/event-stream). */
    struct SseEvent
    {
        QString type;
        QString data;
        QString id;
    };

    /**
     * Lettore dello stream SSE secondo la specifica HTML: righe chiuse da LF, CRLF o CR, campi event/data/id,
     * commenti che iniziano con «:», evento chiuso da una riga vuota. I pacchetti di rete possono spezzare righe
     * ed eventi in qualsiasi punto, anche tra CR e LF.
     */
    class OPENCLOUD_GUI_EXPORT SseParser
    {
    public:
        /** Una riga senza fine più lunga di così è un server rotto: si butta, la memoria non cresce. */
        static constexpr qsizetype maxLineBytes = 1024 * 1024;

        /** Aggiunge i byte arrivati e restituisce gli eventi completi. */
        QList<SseEvent> feed(const QByteArray &chunk);

        /** Stato da capo, per una connessione nuova. */
        void reset();

    private:
        void processLine(QByteArray line, QList<SseEvent> &out);

        QByteArray _buffer;
        bool _skipLf = false;
        bool _firstLine = true;
        bool _hasData = false;
        QString _type;
        QString _data;
        QString _lastId;
    };

    /** Che cosa tocca un evento: l'elenco degli spazi o i file di uno spazio. */
    enum class EventScope { Ignore, Spaces, Files };

    /** Nomi degli eventi del clientlog di OpenCloud (services/clientlog/pkg/service/service.go). */
    OPENCLOUD_GUI_EXPORT EventScope eventScope(const QString &type);

    /** Il campo «spaceid» dei dati JSON dell'evento, vuoto se manca o i dati non sono JSON. */
    OPENCLOUD_GUI_EXPORT QString eventSpaceId(const QString &data);

    enum class LiveAction { Nothing, RefreshSpaces, SyncSpace };

    /**
     * Cosa fare per un evento: per gli spazi si rilegge l'elenco; per i file si sincronizza lo spazio, ma se lo
     * spazio non è ancora nell'elenco del programma è nuovo e prima va riletto l'elenco.
     */
    OPENCLOUD_GUI_EXPORT LiveAction actionFor(EventScope scope, const QString &spaceId, bool spaceKnown);

    /**
     * Raggruppa le raffiche: la prima segnalazione di una chiave fissa la scadenza, le successive nella stessa
     * finestra non la spostano. Così anche un flusso continuo di eventi (una cartella grande caricata dal sito)
     * fa partire una sincronizzazione per finestra e non la rimanda all'infinito.
     */
    class OPENCLOUD_GUI_EXPORT BurstGrouper
    {
    public:
        explicit BurstGrouper(qint64 windowMs);

        void add(const QString &key, qint64 nowMs);

        /** Le chiavi scadute, tolte dall'elenco. */
        QStringList takeDue(qint64 nowMs);

        /** Millisecondi alla prossima scadenza, -1 se non c'è niente in attesa. */
        qint64 msUntilNext(qint64 nowMs) const;

    private:
        qint64 _windowMs;
        QHash<QString, qint64> _due;
    };

    /**
     * Attesa prima di riconnettersi: raddoppia a ogni caduta da minMs a maxMs e torna da capo quando lo stream era
     * rimasto aperto almeno stableMs (una caduta dopo tanto tempo non è un server che rifiuta di continuo).
     */
    class OPENCLOUD_GUI_EXPORT ReconnectBackoff
    {
    public:
        static constexpr qint64 minMs = 2 * 1000;
        static constexpr qint64 maxMs = 60 * 1000;
        static constexpr qint64 stableMs = 60 * 1000;

        qint64 nextDelayMs(qint64 connectedForMs);
        void reset();

    private:
        int _attempt = 0;
    };

} // namespace Solgest

/**
 * Stream degli eventi di OpenCloud per un account: rilegge gli spazi e sincronizza le cartelle appena qualcuno cambia
 * qualcosa dal sito, dalle app o da un altro PC. Il controllo ogni 30 secondi resta come riserva: se lo stream non c'è
 * (servizio spento, 404/501) il programma si comporta come prima.
 */
class OPENCLOUD_GUI_EXPORT SolgestLiveEvents : public QObject
{
    Q_OBJECT
public:
    /** Finestre di raggruppamento delle raffiche. */
    static constexpr qint64 spacesWindowMs = 1000;
    static constexpr qint64 foldersWindowMs = 1500;
    /**
     * Senza byte per tanto tempo lo stream si riapre: il server di solito non manda segnali di vita e una connessione
     * morta a metà strada (router, rete del PC cambiata) non chiude il socket.
     */
    static constexpr qint64 idleReconnectMs = 10 * 60 * 1000;

    explicit SolgestLiveEvents(AccountState *accountState);
    ~SolgestLiveEvents() override;

private:
    void updateConnection();
    void connectStream();
    void closeStream();
    void onMetaDataChanged();
    void onReadyRead();
    void onFinished();
    void handleEvent(const Solgest::SseEvent &event);
    void scheduleFlush();
    void flush();
    void scheduleReconnect(qint64 delayMs);
    Folder *folderForSpace(const QString &spaceId) const;

    QPointer<AccountState> _accountState;
    QPointer<QNetworkReply> _reply;
    Solgest::SseParser _parser;
    Solgest::BurstGrouper _spaces{spacesWindowMs};
    Solgest::BurstGrouper _folders{foldersWindowMs};
    Solgest::ReconnectBackoff _backoff;
    QTimer _flushTimer;
    QTimer _reconnectTimer;
    QTimer _idleTimer;
    QElapsedTimer _clock;
    QElapsedTimer _connectedFor;
    bool _streamOpen = false;
    bool _wasOpenBefore = false;
    bool _unsupported = false;
};

} // namespace OCC
