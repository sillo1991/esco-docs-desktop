// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#pragma once

#include "gui/opencloudguilib.h"
#include "gui/solgest/solgestlive.h"
#include "gui/solgest/solgestspaces.h"
#include "libsync/accountfwd.h"

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <optional>

class QMenu;
class QNetworkReply;

namespace OCC {
class Folder;

namespace GraphApi {
    class Space;
}

/**
 * Le azioni del sito e delle app fatte sulle cartelle di ESCO Docs, per un account
 * (richiesta dell'utente del 28/11/2026: «quando creo una cartella… deve funzionare anche lì»).
 *
 * - Ogni spazio va nel suo gruppo: «Progetti», «Progetti futuri» o la radice (vedi Solgest::groupForSpace).
 *   Gli spazi nuovi si aggiungono da soli; alla pubblicazione la cartella passa da «Progetti futuri» a
 *   «Progetti» senza riscaricare i file (FolderMan::relocateFolder).
 * - Una cartella nuova in «Progetti futuri» o in «Progetti» (con plants.plan) diventa un progetto futuro,
 *   una nella radice (amministratore della piattaforma) una cartella libera: si chiede conferma, si chiama
 *   l'API di SolGest, la cartella prende il nome dato dal server (da «Progetti» passa in «Progetti futuri»)
 *   e si collega allo spazio appena c'è, con i file già messi dentro.
 * - Spostare un progetto futuro in «Progetti» vuol dire pubblicarlo, con la conferma del sito.
 * - Il resto (cartelle senza permesso, file nei gruppi) resta dov'è, non sincronizzato:
 *   notifica, elenco nel menu dell'icona e azione per spostarlo. I file dell'utente non si toccano mai.
 * - Le cartelle degli spazi non si rinominano né si spostano: se succede si rimettono a posto con un
 *   messaggio; su Windows il gestore di copia (solgest/copyhook) lo impedisce prima, in Esplora file.
 * - Uno spazio eliminato in SolGest (nel cestino di OpenCloud) o non più visibile si scollega e la cartella si
 *   toglie dal PC; i file modificati qui e non sincronizzati vanno prima in «… - Elementi non sincronizzati»,
 *   fuori dalla radice. Se non si possono spostare la cartella resta, tra le non sincronizzate.
 * - «Apri in SolGest» apre la pagina dell'impianto o la cartella nella pagina Documenti del sito.
 *
 * Le chiamate all'API di SolGest usano il token OpenID Connect dell'account (destinatario «solgest»,
 * vedi docs/security.md di SolGest) e solo quattro rotte: spazi, progetti futuri, pubblicazione,
 * cartelle libere.
 */
class OPENCLOUD_GUI_EXPORT SolgestOrganizer : public QObject
{
    Q_OBJECT
public:
    explicit SolgestOrganizer(AccountState *accountState);
    ~SolgestOrganizer() override;

    /** Organizzatore dell'account che contiene  localPath, se c'è. */
    static SolgestOrganizer *forPath(const QString &localPath);
    static const QList<SolgestOrganizer *> &all();

    /** «Apri in SolGest» su una cartella o un file di ESCO Docs. */
    void openInSolgest(const QString &localPath);

    /** Pubblicazione chiesta da Esplora file (gestore di copia): la conferma l'ha già data l'utente. */
    void publishFromShell(const QString &futureFolderPath);

    /** Voci per il menu dell'icona vicino all'orologio. */
    void addMenuEntries(QMenu *menu);

    /** Cartelle non sincronizzate perché non ammesse, con il motivo. */
    const QHash<QString, QString> &blockedItems() const { return _blocked; }

private:
    enum class ApiState { Unknown, Available, Missing };

    QString syncRoot() const;
    QList<Folder *> accountFolders() const;
    Folder *folderForSpace(const QString &spaceId) const;
    Folder *folderAtPath(const QString &path) const;

    void refreshSpaces();
    void connectEvents();
    void closeEvents();
    void onEventsMetaData();
    void onEventsReadyRead();
    void onEventsFinished();
    void reconcile();
    void scheduleScan();
    void scan();

    void ensureGroupFolders();
    void addMissingSpaces();
    void removeGoneSpaces();
    void removeGoneSpace(Folder *folder);
    void addSpace(const GraphApi::Space *space, const QString &localPath);
    void moveMisplacedFolders();
    void updateWatcher();
    void handleMissingRoots();
    void handleNewItems();
    void handleNewItem(Solgest::Group group, const QString &path, bool isDir);

    void askCreateFutureProject(const QString &path, Solgest::Group group);
    void askCreateRootFolder(const QString &path);
    void createdOnServer(const QString &path, const QString &serverName, const QString &targetDir);
    void askPublish(Folder *future, const QString &movedTo);
    void publish(const QString &spaceId, const QString &currentPath, const QString &projectsPath);
    void moveBack(const QString &from, const QString &to, const QString &message);
    void block(const QString &path, const QString &reason);
    void unblock(const QString &path);
    void moveBlockedElsewhere(const QString &path);
    enum class NotifyAction { MoveOrShow, ShowOnly };
    void notify(const QString &title, const QString &text, const QString &pathForAction = {}, NotifyAction action = NotifyAction::MoveOrShow);
    void writeShellRegistration();

    QPointer<AccountState> _accountState;
    std::optional<Solgest::SpacesInfo> _info;
    ApiState _apiState = ApiState::Unknown;
    QFileSystemWatcher _watcher;
    QTimer _scanTimer;
    qint64 _lastRefreshMs = 0;
    QSet<QString> _knownSpaceIds;
    bool _refreshRunning = false;
    /** Un avviso arrivato durante una lettura: se ne fa un'altra appena finisce, con i dati nuovi. */
    bool _refreshAgain = false;
    /** Avvisi di SolGest (GET /api/docs/events): spazi creati, rinominati, eliminati. */
    QPointer<QNetworkReply> _eventsReply;
    Solgest::SseParser _eventsParser;
    Solgest::ReconnectBackoff _eventsBackoff;
    QTimer _eventsReconnect;
    QElapsedTimer _eventsOpenFor;
    bool _eventsOpen = false;
    bool _eventsWereOpen = false;
    /** Server senza la rotta (SolGest più vecchio): resta la lettura periodica. */
    bool _eventsUnsupported = false;
    /** Percorsi con una domanda o una chiamata in corso: la scansione non li tocca. */
    QSet<QString> _busy;
    /** Percorsi non sincronizzati, con il motivo mostrato all'utente. */
    QHash<QString, QString> _blocked;
    /** Cartelle con il nome proposto dal sistema già viste una volta: alla seconda si avvisa. */
    QSet<QString> _waitingForName;
    /** Cartelle create in SolGest che aspettano il loro spazio, con l'ora della creazione. */
    QHash<QString, qint64> _awaitingSpace;
    /** Cartelle da spostare nel percorso dato da SolGest appena si chiudono i file aperti dentro. */
    QHash<QString, QString> _renameLater;
    /** Cartelle degli spazi sparite alla scansione precedente: si decide alla prossima. */
    QSet<QString> _missingOnce;
    /** Spazi eliminati o non più visibili, con l'ora in cui lo si è visto la prima volta: si toglie alla conferma. */
    QHash<QString, qint64> _goneSince;
    /** Rilettura di conferma degli spazi spariti, senza aspettare il controllo periodico. */
    QTimer _goneTimer;
    /** Cartelle di spazi eliminati rimaste sul PC con file da salvare: la scansione non le tratta come nuove. */
    QSet<QString> _leftovers;
};

} // namespace OCC
