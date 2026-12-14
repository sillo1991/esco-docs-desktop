// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#pragma once

#include "gui/opencloudguilib.h"
#include "libsync/accountfwd.h"
#include "libsync/syncresult.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

namespace OCC {
class Folder;

namespace Solgest {

    /**
     * Stato di sincronizzazione di ESCO Docs mandato a SolGest, che lo mostra nella pagina Documenti e nel
     * profilo (richiesta dell'utente del 1/12/2026: «nel sito riesci a visualizzare lo stato di
     * sincronizzazione?»). Rotta POST /api/docs/devices/report con il token di ESCO Docs.
     *
     * Il rapporto è piccolo: nome del PC, versione, sistema, stato generale, ultima sincronizzazione riuscita
     * e, solo per gli spazi con qualcosa in sospeso o in errore, i numeri e al più tre nomi dei file in errore.
     */

    enum class OverallState { UpToDate, Syncing, Errors, Paused, Offline };

    /** Una cartella di sincronizzazione vista dal rapporto. */
    struct FolderReport
    {
        QString spaceId;
        SyncResult::Status status = SyncResult::Undefined;
        bool paused = false;
        /** File ancora da sincronizzare nella sincronizzazione in corso. */
        qint64 pending = 0;
        int errors = 0;
        /** Nomi (percorsi nello spazio) dei file in errore, se ci sono. */
        QStringList errorFiles;
        /** Fine dell'ultima sincronizzazione riuscita, se c'è. */
        QDateTime lastSuccess;
    };

    /** Il PC come lo descrive il rapporto. */
    struct DeviceInfo
    {
        /** Identificativo stabile del PC per ESCO Docs (UUID salvato nelle impostazioni). */
        QString deviceId;
        QString name;
        QString clientVersion;
        QString os;
    };

    /** Al più tanti nomi di file in errore per spazio e in tutto: il rapporto resta piccolo. */
    constexpr int maxErrorFilesPerSpace = 3;
    constexpr int maxErrorFiles = 10;
    /** Al più tanti spazi elencati (solo quelli con qualcosa da dire). */
    constexpr int maxReportedSpaces = 50;

    OPENCLOUD_GUI_EXPORT OverallState overallState(bool connected, const QList<FolderReport> &folders);

    OPENCLOUD_GUI_EXPORT QString stateCode(OverallState state);

    /** Corpo di POST /api/docs/devices/report. */
    OPENCLOUD_GUI_EXPORT QJsonObject buildReport(const DeviceInfo &device, bool connected, const QList<FolderReport> &folders);

    /**
     * Impronta del rapporto senza l'ora dell'ultima sincronizzazione: un giro finito senza novità non fa partire
     * un invio, l'ora nuova arriva con il battito periodico.
     */
    OPENCLOUD_GUI_EXPORT QByteArray reportSignature(const QJsonObject &report);

    /**
     * Quando mandare il rapporto: dopo un cambio si aspetta che le cose si calmino (debounceMs), mai prima di
     * minIntervalMs dall'ultimo invio; senza cambi un battito ogni heartbeatMs, così il sito sa che il PC è acceso.
     */
    class OPENCLOUD_GUI_EXPORT ReportThrottle
    {
    public:
        static constexpr qint64 debounceMs = 10 * 1000;
        static constexpr qint64 minIntervalMs = 30 * 1000;
        static constexpr qint64 heartbeatMs = 2 * 60 * 1000;

        /** Millisecondi da aspettare prima di mandare il rapporto con questa impronta (0 = subito, anche il primo). */
        qint64 delayFor(qint64 nowMs, const QByteArray &signature) const;
        void sent(qint64 nowMs, const QByteArray &signature);

    private:
        qint64 _lastSentMs = -1;
        QByteArray _lastSignature;
    };

} // namespace Solgest

/**
 * Raccoglie lo stato delle cartelle di un account e lo manda a SolGest quando cambia (con attesa) e con un
 * battito ogni due minuti. Un errore di rete non si ripete subito: riprova al giro dopo.
 */
class OPENCLOUD_GUI_EXPORT SolgestSyncReporter : public QObject
{
    Q_OBJECT
public:
    explicit SolgestSyncReporter(AccountState *accountState);

private:
    void changed();
    void sendIfDue();
    QList<Solgest::FolderReport> collect() const;
    static Solgest::DeviceInfo deviceInfo();

    QPointer<AccountState> _accountState;
    QTimer _timer;
    Solgest::ReportThrottle _throttle;
    QHash<Folder *, qint64> _pending;
    bool _sending = false;
};

} // namespace OCC
