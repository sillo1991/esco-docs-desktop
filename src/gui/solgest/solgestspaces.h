// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#pragma once

#include "gui/opencloudguilib.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

namespace OCC::Solgest {

/**
 * Regole di ESCO Docs per le cartelle di SolGest, senza rete (si provano nei test). Tocca il disco solo
 * moveToServerName.
 *
 * La radice di sincronizzazione ha tre gruppi: la radice stessa (cartelle libere), «Progetti»
 * (impianti pubblicati) e «Progetti futuri» (impianti non ancora pubblicati). Quale spazio va dove
 * lo dice l'API di SolGest (GET /api/docs/spaces, la stessa lettura della pagina Documenti del sito):
 * il nome dello spazio non basta, perché un progetto futuro ha lo stesso formato «ESC-0014-…» di uno
 * pubblicato.
 */

enum class SpaceKind { Project, FutureProject, Folder };

enum class Group { Root, Projects, FutureProjects };

/** Uno spazio come lo descrive SolGest. */
struct SpaceEntry
{
    QString spaceId;
    SpaceKind kind = SpaceKind::Folder;
    /** Impianto (progetti e progetti futuri), 0 per le cartelle libere. */
    int plantId = 0;
    /** Cartella libera, 0 per i progetti. */
    int folderId = 0;
    /** Nome della cartella calcolato dal server (per i progetti «ESC-0014-Nome»). */
    QString name;
    bool writable = false;
};

/** Risposta di GET /api/docs/spaces. */
struct OPENCLOUD_GUI_EXPORT SpacesInfo
{
    bool canPlan = false;
    bool canManageFolders = false;
    QHash<QString, SpaceEntry> bySpace;

    static SpacesInfo fromJson(const QJsonObject &json);

    const SpaceEntry *entry(const QString &spaceId) const;
    /** Spazio di SolGest con questo nome di cartella nel gruppo  group, se c'è. */
    const SpaceEntry *entryByName(Group group, const QString &name) const;
};

/** Cartella del gruppo dentro la radice di sincronizzazione. */
OPENCLOUD_GUI_EXPORT QString groupPath(const QString &syncRoot, Group group);

/** Gruppo in cui va uno spazio di questo tipo. */
OPENCLOUD_GUI_EXPORT Group groupForKind(SpaceKind kind);

/**
 * Gruppo dello spazio  spaceId (nome  spaceName).
 *
 * Con la risposta di SolGest ( info) vale quella. Senza ( info vuoto: server che non ha ancora
 * l'API) si torna alla regola del prefisso («ESC-» in Progetti). Uno spazio con il prefisso che SolGest
 * non conosce (ancora) restituisce std::nullopt: si aspetta, per non metterlo nel gruppo sbagliato.
 * Gli altri spazi (es. le condivisioni) vanno nella radice.
 */
OPENCLOUD_GUI_EXPORT std::optional<Group> groupForSpace(const QString &spaceId, const QString &spaceName, const std::optional<SpacesInfo> &info);

/** Gruppo la cui cartella è  parentPath, se è uno dei tre. */
OPENCLOUD_GUI_EXPORT std::optional<Group> groupOfParent(const QString &syncRoot, const QString &parentPath);

/**
 * Dove deve stare sul PC la cartella di uno spazio già sincronizzato: nel gruppo  wanted e con il nome dato dal
 * server  serverName, così uno spazio spostato tra i gruppi o rinominato (dal sito, dalle app o da un altro PC)
 * cambia anche sul PC. std::nullopt se la cartella va bene dov'è, se è fuori dai tre gruppi (scelta a mano), se il
 * gruppo non si sa ancora o se il nome del server non è un nome di cartella valido su Windows e Mac (allora resta il
 * nome locale).
 */
OPENCLOUD_GUI_EXPORT std::optional<QString> wantedFolderPath(
    const QString &syncRoot, const QString &currentPath, std::optional<Group> wanted, const QString &serverName);

/** Vero se i due percorsi indicano la stessa cartella (senza maiuscole su Windows e Mac). */
OPENCLOUD_GUI_EXPORT bool samePath(const QString &a, const QString &b);

/** Che cosa fare di una cartella o di un file nuovo comparso in un gruppo. */
enum class LocalAction {
    /**
     * Cartella nuova in «Progetti futuri» o in «Progetti» con plants.plan: progetto futuro (POST /api/plants/future).
     * Da «Progetti» la cartella passa poi in «Progetti futuri» (richiesta dell'utente del 1/12/2026).
     */
    CreateFutureProject,
    /** Cartella nuova nella radice dell'amministratore della piattaforma: cartella libera (POST /api/admin/docs/folders). */
    CreateRootFolder,
    /** Nome ancora quello proposto dal sistema («Nuova cartella»): si aspetta che l'utente lo cambi. */
    WaitForName,
    /** C'è già lo spazio di SolGest con questo nome: la cartella si collega appena lo spazio arriva. */
    WaitForSpace,
    /** In «Progetti» senza plants.plan: un impianto nasce da un progetto futuro o dai portali. */
    RefuseInProjects,
    /** «Progetti futuri» senza il permesso plants.plan. */
    RefuseNoPlanPermission,
    /** Radice senza essere amministratore della piattaforma. */
    RefuseNoFolderPermission,
    /** Nome riservato ai numeri di progetto («ESC-0001…»): li assegna solo SolGest. */
    RefuseReservedName,
    /** Un file nei gruppi: lì ci sono solo cartelle. */
    RefuseFile,
};

OPENCLOUD_GUI_EXPORT LocalAction actionForNewItem(Group group, bool isDir, const QString &name, const SpacesInfo &info);

/** Corpo di POST /api/plants/future: solo il nome scritto dall'utente, come il sito e le app. */
OPENCLOUD_GUI_EXPORT QJsonObject futureProjectRequest(const QString &folderName);

/**
 * Nome della cartella calcolato da SolGest se la creazione (progetto futuro o cartella libera) è riuscita
 * (201), std::nullopt se il server l'ha rifiutata: allora la cartella resta dov'è.
 */
OPENCLOUD_GUI_EXPORT std::optional<QString> createdFolderName(int httpStatus, const QJsonObject &body);

enum class MoveResult { Moved, TargetExists, Failed };

/**
 * Porta la cartella  path in  targetDir con il nome dato da SolGest ( serverName), con tutti i file dentro.
 * Non sovrascrive mai: se la destinazione c'è già o lo spostamento non riesce (un file aperto), la cartella resta
 * dov'è.
 */
OPENCLOUD_GUI_EXPORT MoveResult moveToServerName(const QString &path, const QString &targetDir, const QString &serverName);

/** Vero per i nomi che Esplora file e Finder danno alle cartelle nuove («Nuova cartella (2)», «untitled folder»…). */
OPENCLOUD_GUI_EXPORT bool isDefaultFolderName(const QString &name);

/** Vero per i nomi che sembrano un numero di progetto (prefisso del cliente seguito da cifre). */
OPENCLOUD_GUI_EXPORT bool looksLikeProjectCode(const QString &name);

/** File e cartelle di sistema da non considerare mai (Desktop.ini, nascosti, temporanei di Office…). */
OPENCLOUD_GUI_EXPORT bool isIgnoredEntry(const QString &name);

/**
 * Pagina del sito per una cartella: il dettaglio dell'impianto per la cartella di un progetto,
 * altrimenti la cartella nella pagina Documenti ( relativePath dentro lo spazio, «/» per la radice).
 */
OPENCLOUD_GUI_EXPORT QUrl siteUrl(const QUrl &serverUrl, const SpaceEntry &entry, const QString &relativePath);


/** Che cosa fare della cartella di uno spazio già collegata. */
enum class SpaceFate {
    Keep,
    /** Spazio eliminato in SolGest (nel cestino di OpenCloud) o non più visibile: si scollega e si toglie dal PC. */
    Gone,
};

/** Come OpenCloud vede lo spazio di una cartella collegata, nell'ultima lettura di /me/drives. */
struct OpenCloudSpaceState
{
    /** L'ultima lettura degli spazi è riuscita (senza, non si decide niente). */
    bool listValid = false;
    bool listed = false;
    /** root.deleted.state == "trashed": spazio disattivato, nel cestino degli spazi. */
    bool trashed = false;
};

/**
 * Destino della cartella collegata allo spazio  spaceId (cartella  folderName).
 *
 * Gone se OpenCloud lo dà nel cestino, se OpenCloud non lo elenca più (lettura riuscita) e SolGest nemmeno,
 * oppure se è la cartella di un progetto («ESC-…») che SolGest ( info, risposta riuscita) non elenca più.
 * Le altre cartelle senza risposta di SolGest restano: condivisioni e spazi creati a mano non sono in SolGest.
 */
OPENCLOUD_GUI_EXPORT SpaceFate spaceFate(
    const QString &spaceId, const QString &folderName, const OpenCloudSpaceState &openCloud, const std::optional<SpacesInfo> &info);

/**
 * Per una cartella che spaceFate dà Gone: vero se lo dicono tutte e due le parti (OpenCloud la mette nel cestino,
 * oppure SolGest ha risposto e non la elenca), e allora si toglie subito; falso se si sa solo da OpenCloud, e allora
 * si conferma con una seconda lettura.
 */
OPENCLOUD_GUI_EXPORT bool goneIsCertain(const OpenCloudSpaceState &openCloud, const std::optional<SpacesInfo> &info);

/**
 * Nome della cartella dello spazio: quello calcolato da SolGest, se lo elenca, altrimenti quello di OpenCloud. SolGest
 * lo sa subito; OpenCloud prende il nome nuovo di una cartella rinominata solo al giro di allineamento successivo.
 */
OPENCLOUD_GUI_EXPORT QString serverFolderName(const QString &spaceId, const QString &openCloudName, const std::optional<SpacesInfo> &info);

/** Quello che il registro locale sa di un file, per capire se sul PC è cambiato. */
struct JournalEntry
{
    bool isDirectory = false;
    /** File su richiesta non scaricato: sul PC non c'è contenuto, quindi niente da perdere. */
    bool isVirtual = false;
    qint64 size = 0;
    qint64 modtime = 0;
};

using JournalLookup = std::function<std::optional<JournalEntry>(const QString &relativePath)>;

/**
 * File della cartella  folderPath che hanno modifiche non sincronizzate: assenti dal registro locale, o con
 * dimensione o data diverse da quelle registrate. Percorsi relativi con «/», in ordine. I file di servizio del
 * client (registro, log, Desktop.ini) e i temporanei di Office non contano. Legge solo dati dei file, mai il
 * contenuto: i file su richiesta non si scaricano.
 */
OPENCLOUD_GUI_EXPORT QStringList localChanges(const QString &folderPath, const JournalLookup &lookup);

/** Cartella fuori dalla radice in cui finiscono i file non sincronizzati di uno spazio eliminato. */
OPENCLOUD_GUI_EXPORT QString unsyncedArea(const QString &syncRoot);

/**
 * Sposta i file  relativePaths da  folderPath in  targetDir, con le loro sottocartelle. Non sovrascrive mai: un
 * nome già preso diventa «nome (2).ext». Restituisce i file non spostati (vuoto = tutto spostato).
 */
OPENCLOUD_GUI_EXPORT QStringList moveFilesTo(const QString &folderPath, const QStringList &relativePaths, const QString &targetDir);

} // namespace OCC::Solgest
