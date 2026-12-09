// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/solgest/solgestorganizer.h"

#include "account.h"
#include "accountstate.h"
#include "application.h"
#include "folder.h"
#include "folderman.h"
#include "gui/notifications/systemnotification.h"
#include "gui/notifications/systemnotificationmanager.h"
#include "gui/openfilemanager.h"
#include "libsync/common/utility.h"
#include "libsync/creds/abstractcredentials.h"
#include "libsync/graphapi/space.h"
#include "libsync/graphapi/spacesmanager.h"
#include "libsync/networkjobs/jsonjob.h"
#include "libsync/vfs/vfs.h"
#include "theme.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

using namespace Qt::Literals::StringLiterals;
using namespace OCC;
using namespace OCC::Solgest;

Q_LOGGING_CATEGORY(lcSolgest, "gui.solgest", QtInfoMsg)

namespace {

// la lettura degli spazi è solo dal database di SolGest: una al minuto basta, più una subito quando cambia
// l'elenco degli spazi o dopo un'azione dell'utente
constexpr qint64 refreshIntervalMs = 55 * 1000;
// dopo la creazione la cartella aspetta il suo spazio (creato dal giro di allineamento di SolGest, di solito
// pochi secondi); oltre questo tempo torna a essere una cartella qualunque
constexpr qint64 awaitSpaceMs = 10 * 60 * 1000;
// uno spazio sparito si toglie dal PC solo se lo è ancora a una lettura successiva, almeno così dopo: una
// risposta strana o un passaggio a metà (spazio rinominato, membri riallineati) non cancella niente. La rilettura
// parte da sola dopo questo tempo, così un'eliminazione arriva sul PC in pochi secondi (richiesta dell'utente del
// 9/12/2026: «l'eliminazione sembra lenta, non scompare subito»)
// uno spazio che OpenCloud non elenca più si toglie alla seconda lettura, a distanza di goneConfirmMs: un elenco
// incompleto per un attimo non fa sparire una cartella (decisione dell'utente del 9/12/2026: 2-3 secondi in tutto)
constexpr qint64 goneConfirmMs = 2 * 1000;

QList<SolgestOrganizer *> &registry()
{
    static QList<SolgestOrganizer *> list;
    return list;
}

QString parentOf(const QString &path)
{
    return QFileInfo(QDir::cleanPath(path)).absolutePath();
}

QString nameOf(const QString &path)
{
    return QFileInfo(QDir::cleanPath(path)).fileName();
}

QString groupLabel(Group g)
{
    switch (g) {
    case Group::Projects:
        return Theme::instance()->projectSpacesFolderName();
    case Group::FutureProjects:
        return Theme::instance()->futureProjectSpacesFolderName();
    case Group::Root:
        return Theme::instance()->appNameGUI();
    }
    Q_UNREACHABLE();
}

QString refuseReason(LocalAction action)
{
    switch (action) {
    case LocalAction::RefuseInProjects:
        return QCoreApplication::translate(
            "Solgest", "In «%1» non si creano cartelle: un impianto nasce da un progetto futuro o dai portali. Sposta la cartella altrove.")
            .arg(Theme::instance()->projectSpacesFolderName());
    case LocalAction::RefuseNoPlanPermission:
        return QCoreApplication::translate("Solgest", "I progetti futuri li crea solo la Direzione.");
    case LocalAction::RefuseNoFolderPermission:
        return QCoreApplication::translate(
            "Solgest", "Le cartelle di primo livello le crea solo l'amministratore della piattaforma. Mettila dentro una cartella che c'è già.");
    case LocalAction::RefuseReservedName:
        return QCoreApplication::translate(
            "Solgest", "I nomi che iniziano con «%1» e un numero sono riservati ai progetti: il numero lo assegna SolGest. Scegli un altro nome.")
            .arg(Theme::instance()->projectSpacePrefix());
    case LocalAction::RefuseFile:
        return QCoreApplication::translate("Solgest", "Qui vanno solo cartelle, quindi il file non si sincronizza. Spostalo dentro una cartella.");
    default:
        return {};
    }
}

QString alreadyThere(const QString &serverName, const QString &targetDir)
{
    return QCoreApplication::translate("Solgest",
        "SolGest l'ha creata con il nome «%1», ma in «%2» c'è già una cartella con questo nome. I tuoi file sono ancora qui: spostali a mano "
        "dentro «%1».")
        .arg(serverName, QDir::toNativeSeparators(targetDir));
}

QString serverMessage(const JsonJob *job)
{
    const QString message = job->data().value("message"_L1).toString();
    if (!message.isEmpty()) {
        return message;
    }
    return QCoreApplication::translate("Solgest", "SolGest non ha risposto. Controlla la connessione e riprova.");
}

QMessageBox *questionBox(const QString &title, const QString &text, const QString &acceptLabel)
{
    auto *box = new QMessageBox(QMessageBox::Question, title, text);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowFlag(Qt::WindowStaysOnTopHint);
    box->addButton(acceptLabel, QMessageBox::AcceptRole);
    box->setDefaultButton(box->addButton(QCoreApplication::translate("Solgest", "Annulla"), QMessageBox::RejectRole));
    return box;
}

void showBox(QMessageBox *box)
{
    box->open();
    box->raise();
    box->activateWindow();
}

} // namespace

SolgestOrganizer::SolgestOrganizer(AccountState *accountState)
    : QObject(accountState)
    , _accountState(accountState)
{
    registry().append(this);
    _scanTimer.setSingleShot(true);
    _scanTimer.setInterval(1500);
    connect(&_scanTimer, &QTimer::timeout, this, &SolgestOrganizer::scan);
    connect(&_watcher, &QFileSystemWatcher::directoryChanged, this, &SolgestOrganizer::scheduleScan);
    _goneTimer.setSingleShot(true);
    // un margine oltre goneConfirmMs: alla rilettura la conferma è già maturata
    _goneTimer.setInterval(static_cast<int>(goneConfirmMs + 500));
    connect(&_goneTimer, &QTimer::timeout, this, [this] {
        // tutte e due le letture da capo: quella di OpenCloud (spazio disattivato o sparito) e quella di SolGest
        if (_accountState) {
            _accountState->account()->spacesManager()->refresh();
            refreshSpaces();
        }
    });

    auto *spaces = accountState->account()->spacesManager();
    connect(spaces, &GraphApi::SpacesManager::updated, this, [this, spaces] {
        QSet<QString> ids;
        for (const auto *s : spaces->spaces()) {
            ids.insert(s->id());
        }
        const bool changed = ids != _knownSpaceIds;
        _knownSpaceIds = ids;
        if (changed || QDateTime::currentMSecsSinceEpoch() - _lastRefreshMs > refreshIntervalMs) {
            refreshSpaces();
        } else {
            reconcile();
        }
    });
    _eventsReconnect.setSingleShot(true);
    connect(&_eventsReconnect, &QTimer::timeout, this, &SolgestOrganizer::connectEvents);
    connect(accountState, &AccountState::isConnectedChanged, this, [this] {
        if (_accountState && _accountState->isConnected()) {
            refreshSpaces();
            _eventsUnsupported = false;
            connectEvents();
        } else {
            _eventsReconnect.stop();
            closeEvents();
        }
    });
    connectEvents();
}

SolgestOrganizer::~SolgestOrganizer()
{
    closeEvents();
    registry().removeAll(this);
}

const QList<SolgestOrganizer *> &SolgestOrganizer::all()
{
    return registry();
}

SolgestOrganizer *SolgestOrganizer::forPath(const QString &localPath)
{
    for (auto *o : registry()) {
        const QString root = o->syncRoot();
        if (root.isEmpty()) {
            continue;
        }
        const QString clean = QDir::cleanPath(localPath);
        if (samePath(clean, root) || clean.startsWith(root + '/'_L1, Utility::fsCaseSensitivity())) {
            return o;
        }
    }
    return nullptr;
}

QString SolgestOrganizer::syncRoot() const
{
    if (!_accountState || !_accountState->account()->hasDefaultSyncRoot()) {
        return {};
    }
    return QDir::cleanPath(_accountState->account()->defaultSyncRoot());
}

QList<Folder *> SolgestOrganizer::accountFolders() const
{
    QList<Folder *> out;
    for (auto *f : FolderMan::instance()->folders()) {
        if (f->accountState() == _accountState) {
            out.append(f);
        }
    }
    return out;
}

Folder *SolgestOrganizer::folderForSpace(const QString &spaceId) const
{
    for (auto *f : accountFolders()) {
        if (f->spaceId() == spaceId) {
            return f;
        }
    }
    return nullptr;
}

Folder *SolgestOrganizer::folderAtPath(const QString &path) const
{
    for (auto *f : FolderMan::instance()->folders()) {
        if (samePath(f->cleanPath(), path)) {
            return f;
        }
    }
    return nullptr;
}

// --- Lettura degli spazi e riallineamento ------------------------------------------------------------------

void SolgestOrganizer::refreshSpaces()
{
    if (!_accountState || !_accountState->isConnected()) {
        return;
    }
    if (_refreshRunning) {
        _refreshAgain = true;
        return;
    }
    _refreshRunning = true;
    _lastRefreshMs = QDateTime::currentMSecsSinceEpoch();
    auto account = _accountState->account();
    auto *job = new JsonJob(account, account->url(), u"/api/docs/spaces"_s, "GET", QNetworkRequest{}, this);
    connect(job, &JsonJob::finishedSignal, this, [this, job] {
        _refreshRunning = false;
        const int status = job->httpStatusCode();
        if (status == 200) {
            _info = SpacesInfo::fromJson(job->data());
            _apiState = ApiState::Available;
        } else if (status == 404) {
            // server senza l'API delle cartelle: si resta alla regola del prefisso, niente azioni locali
            _info.reset();
            _apiState = ApiState::Missing;
        } else {
            qCWarning(lcSolgest) << u"Lettura degli spazi di SolGest non riuscita:" << status << job->errorString();
        }
        reconcile();
        if (std::exchange(_refreshAgain, false)) {
            refreshSpaces();
        }
    });
    job->start();
}

// --- Avvisi di SolGest ----------------------------------------------------------------------------------------------
// OpenCloud non avvisa quando uno spazio si rinomina, e la lettura periodica arriva fino a 55 secondi dopo: SolGest
// manda «docs_spaces» appena una cartella o un progetto si crea, si rinomina, si pubblica o si elimina, e si
// rileggono subito tutte e due le parti (decisione dell'utente del 9/12/2026: ogni operazione in 2-3 secondi).

void SolgestOrganizer::connectEvents()
{
    if (_eventsReply || _eventsUnsupported || !_accountState || !_accountState->isConnected()) {
        return;
    }
    auto account = _accountState->account();
    QNetworkRequest req;
    req.setRawHeader("Accept", "text/event-stream");
    req.setRawHeader("Cache-Control", "no-cache");
    req.setRawHeader("Accept-Encoding", "identity");
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    _eventsParser.reset();
    _eventsOpen = false;
    _eventsReply = account->sendRawRequest("GET", Utility::concatUrlPath(account->url(), u"/api/docs/events"_s), req);
    connect(_eventsReply, &QNetworkReply::metaDataChanged, this, &SolgestOrganizer::onEventsMetaData);
    connect(_eventsReply, &QNetworkReply::readyRead, this, &SolgestOrganizer::onEventsReadyRead);
    connect(_eventsReply, &QNetworkReply::finished, this, &SolgestOrganizer::onEventsFinished);
}

void SolgestOrganizer::closeEvents()
{
    if (auto reply = std::exchange(_eventsReply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    _eventsOpen = false;
}

void SolgestOrganizer::onEventsMetaData()
{
    if (!_eventsReply || _eventsOpen) {
        return;
    }
    const int status = _eventsReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 || !_eventsReply->rawHeader("Content-Type").startsWith("text/event-stream")) {
        return;
    }
    _eventsOpen = true;
    _eventsOpenFor.start();
    // il server non ripete gli avvisi arrivati mentre il flusso era chiuso (si chiude da solo ogni 5 minuti)
    if (std::exchange(_eventsWereOpen, true)) {
        refreshSpaces();
    }
}

void SolgestOrganizer::onEventsReadyRead()
{
    if (!_eventsReply) {
        return;
    }
    const QByteArray chunk = _eventsReply->readAll();
    if (!_eventsOpen) {
        return;
    }
    bool changed = false;
    for (const auto &event : _eventsParser.feed(chunk)) {
        changed = changed || event.type == u"docs_spaces"_s;
    }
    if (changed && _accountState) {
        qCInfo(lcSolgest) << u"SolGest avvisa che gli spazi sono cambiati: li rileggo";
        _accountState->account()->spacesManager()->refresh();
        refreshSpaces();
    }
}

void SolgestOrganizer::onEventsFinished()
{
    QNetworkReply *reply = std::exchange(_eventsReply, nullptr);
    if (!reply) {
        return;
    }
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 openFor = _eventsOpen ? _eventsOpenFor.elapsed() : 0;
    _eventsOpen = false;
    if (status == 404 || status == 501) {
        qCInfo(lcSolgest) << u"SolGest non ha gli avvisi degli spazi (" << status << u"), resta la lettura periodica";
        _eventsUnsupported = true;
        return;
    }
    if (status == 401 && _accountState) {
        // il token è scaduto: lo rinnova il gestore delle credenziali, come per le altre richieste dell'account
        _accountState->account()->credentials()->checkCredentials(reply);
    }
    const qint64 delay = _eventsBackoff.nextDelayMs(openFor);
    // la chiusura dopo 5 minuti è normale: ci si ricollega subito, senza scriverlo nel registro
    if (openFor < 4 * 60 * 1000) {
        qCInfo(lcSolgest) << u"Avvisi di SolGest chiusi (" << status << reply->errorString() << u"), riprovo tra" << delay << u"ms";
    }
    _eventsReconnect.start(static_cast<int>(openFor >= ReconnectBackoff::stableMs ? 0 : delay));
}

void SolgestOrganizer::reconcile()
{
    if (syncRoot().isEmpty() || !_accountState) {
        return;
    }
    ensureGroupFolders();
    if (_apiState != ApiState::Unknown) {
        removeGoneSpaces();
        addMissingSpaces();
        moveMisplacedFolders();
    }
    updateWatcher();
    writeShellRegistration();
    scheduleScan();
}

void SolgestOrganizer::ensureGroupFolders()
{
    QDir().mkpath(groupPath(syncRoot(), Group::Projects));
    if (_info && _info->canPlan) {
        QDir().mkpath(groupPath(syncRoot(), Group::FutureProjects));
    }
}

void SolgestOrganizer::addMissingSpaces()
{
    const QString root = syncRoot();
    const auto uuid = _accountState->account()->uuid();
    for (const auto *space : _accountState->account()->spacesManager()->spaces()) {
        if (space->disabled() || folderForSpace(space->id())) {
            continue;
        }
        const auto group = groupForSpace(space->id(), space->displayName(), _info);
        if (!group) {
            continue;
        }
        const QString parent = groupPath(root, *group);
        const QString named = parent + '/'_L1 + space->displayName();
        const QFileInfo existing(named);
        if (existing.isDir() && !folderAtPath(named)) {
            if (_busy.contains(named)) {
                continue;
            }
            // cartella creata dall'utente e rinominata con il nome dato da SolGest: si collega con i suoi file
            qCInfo(lcSolgest) << u"Collego la cartella" << named << u"allo spazio" << space->id();
            _awaitingSpace.remove(named);
            unblock(named);
            addSpace(space, named);
            continue;
        }
        addSpace(space, FolderMan::findGoodPathForNewSyncFolder(parent, space->displayName(), FolderMan::NewFolderType::SpacesFolder, uuid));
    }
}

void SolgestOrganizer::removeGoneSpaces()
{
    auto *spaces = _accountState->account()->spacesManager();
    const QString root = syncRoot();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    OpenCloudSpaceState listState;
    // un elenco vuoto è più probabilmente una risposta sbagliata che «nessuno spazio»: non si toglie niente
    listState.listValid = spaces->lastRefreshSucceeded() && !spaces->spaces().isEmpty();
    QSet<QString> gone;
    QList<Folder *> confirmed;
    for (auto *f : accountFolders()) {
        const QString path = f->cleanPath();
        // cartelle scelte a mano fuori dai tre gruppi: le gestisce l'utente
        if (_busy.contains(path) || !groupOfParent(root, parentOf(path))) {
            continue;
        }
        auto state = listState;
        if (const auto *space = spaces->space(f->spaceId())) {
            state.listed = true;
            state.trashed = space->disabled();
        }
        if (spaceFate(f->spaceId(), nameOf(path), state, _info) != SpaceFate::Gone) {
            continue;
        }
        gone.insert(f->spaceId());
        const auto since = _goneSince.constFind(f->spaceId());
        // lo dicono OpenCloud e SolGest insieme: niente da confermare
        if (goneIsCertain(state, _info)) {
            confirmed.append(f);
        } else if (since == _goneSince.cend()) {
            qCInfo(lcSolgest) << u"Spazio eliminato o non più visibile, si conferma alla prossima lettura:" << f->spaceId() << path;
            _goneSince.insert(f->spaceId(), now);
        } else if (now - since.value() >= goneConfirmMs) {
            confirmed.append(f);
        }
    }
    for (auto it = _goneSince.begin(); it != _goneSince.end();) {
        it = gone.contains(it.key()) ? std::next(it) : _goneSince.erase(it);
    }
    for (auto *f : std::as_const(confirmed)) {
        removeGoneSpace(f);
    }
    if (confirmed.size() < gone.size() && !_goneTimer.isActive()) {
        _goneTimer.start();
    }
}

void SolgestOrganizer::removeGoneSpace(Folder *folder)
{
    const QString path = folder->cleanPath();
    const QString name = nameOf(path);
    const QString root = syncRoot();
    _goneSince.remove(folder->spaceId());

    // prima di scollegare: il registro locale dice quali file sono cambiati qui e non sono sul server
    QStringList changes;
    if (QFileInfo(path).isDir()) {
        auto *journal = folder->journalDb();
        changes = localChanges(path, [journal](const QString &relative) -> std::optional<JournalEntry> {
            const auto record = journal->getFileRecord(relative);
            if (!record.isValid()) {
                return std::nullopt;
            }
            return JournalEntry{record.isDirectory(), record.isVirtualFile(), record.size(), static_cast<qint64>(record.modtime())};
        });
    }
    qCInfo(lcSolgest) << u"Tolgo la cartella dello spazio eliminato" << folder->spaceId() << path << u"file non sincronizzati:" << changes.size();
    FolderMan::instance()->removeFolder(folder);

    const QString title = tr("«%1» non c'è più in SolGest").arg(name);
    if (!QFileInfo(path).isDir()) {
        notify(title, tr("Il progetto o la cartella è stato eliminato, oppure non hai più accesso. ESCO Docs ha smesso di sincronizzarlo."));
        return;
    }
    QString saved;
    if (!changes.isEmpty()) {
        const QString area = unsyncedArea(root) + '/'_L1 + name;
        const QStringList failed = moveFilesTo(path, changes, area);
        if (!failed.isEmpty()) {
            _leftovers.insert(path);
            block(path,
                tr("Eliminata in SolGest, ma %n file modificati qui non si sono potuti mettere al sicuro (forse sono aperti). La cartella resta sul PC: "
                   "sposta quei file e poi eliminala.",
                    "", failed.size()));
            return;
        }
        saved = area;
    }
    // qui restano solo copie di file che sono nel cestino del server: si possono togliere
    const bool insideGroup = groupOfParent(root, parentOf(path)).has_value() && !groupOfParent(root, path).has_value();
    if (!insideGroup || !QDir(path).removeRecursively()) {
        _leftovers.insert(path);
        block(path, tr("Eliminata in SolGest, ma non si è potuta togliere del tutto dal PC (forse un file è aperto). Chiudi i file ed eliminala."));
        return;
    }
    if (saved.isEmpty()) {
        notify(title, tr("Il progetto o la cartella è stato eliminato, oppure non hai più accesso. La cartella è stata tolta dal PC."));
    } else {
        notify(title,
            tr("La cartella è stata tolta dal PC. I file che avevi modificato qui e non erano ancora sincronizzati sono in «%1».")
                .arg(QDir::toNativeSeparators(saved)),
            saved, NotifyAction::ShowOnly);
    }
}

void SolgestOrganizer::addSpace(const GraphApi::Space *space, const QString &localPath)
{
    qCInfo(lcSolgest) << u"Aggiungo lo spazio" << space->displayName() << u"in" << localPath;
    const auto drive = space->drive();
    auto def = FolderDefinition{_accountState->account()->uuid(), QUrl(drive.getRoot().getWebDavUrl()), drive.getRoot().getId(), space->displayName()};
    def.setLocalPath(localPath);
    const bool useVfs = VfsPluginManager::instance().bestAvailableVfsMode() != Vfs::Mode::Off;
    if (auto *folder = FolderMan::instance()->addFolderFromWizard(_accountState, std::move(def), useVfs)) {
        folder->setPriority(space->priority());
    }
}

void SolgestOrganizer::moveMisplacedFolders()
{
    const QString root = syncRoot();
    for (auto *f : accountFolders()) {
        const auto *space = f->space();
        const QString path = f->cleanPath();
        if (!space || _busy.contains(path) || !QFileInfo(path).isDir()) {
            continue;
        }
        const auto wanted = groupForSpace(space->id(), space->displayName(), _info);
        const auto target = wantedFolderPath(root, path, wanted, serverFolderName(space->id(), space->displayName(), _info));
        if (!target) {
            continue;
        }
        if (QFileInfo::exists(*target)) {
            qCWarning(lcSolgest) << u"Non sposto" << path << u": c'è già" << *target;
            continue;
        }
        const bool renamed = nameOf(*target) != nameOf(path);
        qCInfo(lcSolgest) << u"Lo spazio" << nameOf(*target) << u"cambia posto o nome:" << path << u"->" << *target;
        if (FolderMan::instance()->relocateFolder(f, *target, true)) {
            notify(renamed ? tr("«%1» ora si chiama «%2»").arg(nameOf(path), nameOf(*target)) : tr("«%1» è in «%2»").arg(nameOf(*target), groupLabel(*wanted)),
                tr("SolGest ha spostato la cartella. I file sono gli stessi, niente da scaricare di nuovo."));
        }
    }
}

void SolgestOrganizer::updateWatcher()
{
    QStringList wanted;
    for (const auto g : {Group::Root, Group::Projects, Group::FutureProjects}) {
        const QString p = groupPath(syncRoot(), g);
        if (QFileInfo(p).isDir()) {
            wanted.append(p);
        }
    }
    const QStringList watched = _watcher.directories();
    for (const auto &p : watched) {
        if (!wanted.contains(p)) {
            _watcher.removePath(p);
        }
    }
    for (const auto &p : wanted) {
        if (!watched.contains(p)) {
            _watcher.addPath(p);
        }
    }
}

// --- Scansione delle cartelle locali -------------------------------------------------------------------------

void SolgestOrganizer::scheduleScan()
{
    _scanTimer.start();
}

void SolgestOrganizer::scan()
{
    if (syncRoot().isEmpty() || _apiState != ApiState::Available) {
        return;
    }
    handleMissingRoots();
    handleNewItems();
    updateWatcher();
}

void SolgestOrganizer::handleMissingRoots()
{
    const QString root = syncRoot();
    QSet<QString> stillMissing;
    for (auto *f : accountFolders()) {
        const QString path = f->cleanPath();
        if (_busy.contains(path) || QFileInfo::exists(path) || !groupOfParent(root, parentOf(path))) {
            continue;
        }
        // una cartella appena sparita può essere uno spostamento ancora in corso: si decide alla scansione dopo
        if (!_missingOnce.contains(path)) {
            stillMissing.insert(path);
            scheduleScan();
            continue;
        }
        const QString name = nameOf(path);
        const QString journal = QFileInfo(f->journalDb()->databaseFilePath()).fileName();

        // dov'è finita? si cerca una cartella nuova con dentro il registro locale di ESCO Docs
        QString found;
        for (const auto g : {Group::Projects, Group::FutureProjects, Group::Root}) {
            const QDir dir(groupPath(root, g));
            for (const auto &entry : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
                const QString candidate = QDir::cleanPath(entry.absoluteFilePath());
                if (folderAtPath(candidate) || !QFileInfo::exists(candidate + '/'_L1 + journal)) {
                    continue;
                }
                // a parità, vince la cartella con lo stesso nome (spostata) su quella con un altro nome (rinominata)
                if (found.isEmpty() || entry.fileName().compare(name, Utility::fsCaseSensitivity()) == 0) {
                    found = candidate;
                }
            }
        }

        const auto *entry = _info ? _info->entry(f->spaceId()) : nullptr;
        if (!found.isEmpty()) {
            const bool isPublishMove =
                entry && entry->kind == SpaceKind::FutureProject && samePath(parentOf(found), groupPath(root, Group::Projects)) && nameOf(found) == name;
            if (isPublishMove) {
                askPublish(f, found);
            } else {
                moveBack(found, path,
                    tr("Le cartelle dei progetti e le cartelle condivise non si rinominano e non si spostano: nome e posto li decide SolGest. "
                       "«%1» è tornata al suo posto.")
                        .arg(name));
            }
            continue;
        }

        // rinominata la cartella del gruppo («Progetti», «Progetti futuri»)?
        const QString groupDir = parentOf(path);
        if (!QFileInfo::exists(groupDir)) {
            const QDir rootDir(root);
            bool restored = false;
            for (const auto &renamed : rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (QFileInfo::exists(renamed.absoluteFilePath() + '/'_L1 + name + '/'_L1 + journal) && !folderAtPath(renamed.absoluteFilePath())) {
                    moveBack(QDir::cleanPath(renamed.absoluteFilePath()), groupDir,
                        tr("«%1» non si rinomina: raccoglie le cartelle di SolGest. È tornata com'era.").arg(nameOf(groupDir)));
                    restored = true;
                    break;
                }
            }
            if (restored) {
                continue;
            }
        }

        // eliminata: i file sono ancora sul server, la cartella si rimette con il prossimo riallineamento
        qCInfo(lcSolgest) << u"Cartella dello spazio eliminata dal PC:" << path;
        notify(tr("«%1» è tornata").arg(name),
            tr("Le cartelle dei progetti e le cartelle condivise non si eliminano dal PC. I file sono ancora sul server: ESCO Docs rimette la "
               "cartella."));
        FolderMan::instance()->removeFolder(f);
        QTimer::singleShot(0, this, &SolgestOrganizer::reconcile);
    }
    _missingOnce = stillMissing;
}

void SolgestOrganizer::handleNewItems()
{
    const QString root = syncRoot();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = _awaitingSpace.begin(); it != _awaitingSpace.end();) {
        it = (now - it.value() > awaitSpaceMs || !QFileInfo::exists(it.key())) ? _awaitingSpace.erase(it) : std::next(it);
    }
    // non sincronizzati spostati altrove dall'utente: non sono più affar nostro
    for (const auto &path : _blocked.keys()) {
        if (!QFileInfo::exists(path)) {
            _blocked.remove(path);
        }
    }
    for (const auto &path : QSet<QString>(_leftovers)) {
        if (!QFileInfo::exists(path)) {
            _leftovers.remove(path);
        }
    }
    for (const auto &path : QSet<QString>(_waitingForName)) {
        if (!QFileInfo::exists(path)) {
            _waitingForName.remove(path);
        }
    }
    for (auto it = _renameLater.begin(); it != _renameLater.end();) {
        const QString from = it.key();
        const QString to = it.value();
        if (!QFileInfo::exists(from)) {
            it = _renameLater.erase(it);
            continue;
        }
        switch (moveToServerName(from, parentOf(to), nameOf(to))) {
        case MoveResult::Moved:
            _awaitingSpace.insert(to, now);
            it = _renameLater.erase(it);
            break;
        case MoveResult::TargetExists:
            block(from, alreadyThere(nameOf(to), parentOf(to)));
            it = _renameLater.erase(it);
            break;
        case MoveResult::Failed:
            ++it;
            break;
        }
    }

    const QStringList groupNames = {Theme::instance()->projectSpacesFolderName(), Theme::instance()->futureProjectSpacesFolderName()};
    for (const auto g : {Group::Root, Group::Projects, Group::FutureProjects}) {
        const QDir dir(groupPath(root, g));
        if (!dir.exists()) {
            continue;
        }
        for (const auto &entry : dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            const QString path = QDir::cleanPath(entry.absoluteFilePath());
            const QString name = entry.fileName();
            if (isIgnoredEntry(name) || (g == Group::Root && groupNames.contains(name, Utility::fsCaseSensitivity())) || folderAtPath(path)
                || _busy.contains(path) || _leftovers.contains(path) || _awaitingSpace.contains(path) || _renameLater.contains(path)) {
                continue;
            }
            // sync root che manca alla scansione precedente e ricompare spostata: se ne occupa handleMissingRoots
            if (entry.isDir() && QFileInfo::exists(path + "/.sync_.db"_L1)) {
                continue;
            }
            handleNewItem(g, path, entry.isDir());
        }
    }
}

void SolgestOrganizer::handleNewItem(Group group, const QString &path, bool isDir)
{
    const QString name = nameOf(path);
    const auto action = actionForNewItem(group, isDir, name, *_info);
    switch (action) {
    case LocalAction::CreateFutureProject:
        unblock(path);
        askCreateFutureProject(path, group);
        return;
    case LocalAction::CreateRootFolder:
        unblock(path);
        askCreateRootFolder(path);
        return;
    case LocalAction::WaitForName:
        // la prima volta l'utente sta probabilmente ancora scrivendo il nome; se resta così, glielo si dice
        if (_waitingForName.contains(path)) {
            block(path,
                group == Group::Root ? tr("Dai un nome alla cartella: diventerà il nome della cartella condivisa.")
                                     : tr("Dai un nome alla cartella: diventerà il nome del progetto futuro."));
        } else {
            // si riguarda al prossimo riallineamento (circa mezzo minuto), non subito: Esplora file crea la
            // cartella con il nome proposto e l'utente lo cambia nei secondi dopo
            _waitingForName.insert(path);
        }
        return;
    case LocalAction::WaitForSpace:
        _awaitingSpace.insert(path, QDateTime::currentMSecsSinceEpoch());
        refreshSpaces();
        return;
    default:
        block(path, refuseReason(action));
        return;
    }
}

// --- Creazione dalle cartelle --------------------------------------------------------------------------------

void SolgestOrganizer::askCreateFutureProject(const QString &path, Group group)
{
    const QString name = nameOf(path).trimmed();
    _busy.insert(path);
    const QString numbering =
        tr("SolGest gli dà il prossimo numero di progetto e la cartella prende il nome completo («%1…-%2»). Finché non viene pubblicato lo vedono "
           "solo la Direzione e l'amministratore della piattaforma.")
            .arg(Theme::instance()->projectSpacePrefix(), name);
    // da «Progetti» la cartella passa in «Progetti futuri»: lo si dice prima, perché la vedrà spostarsi
    const QString question = group == Group::Projects
        ? tr("Creare il progetto futuro «%1»?\n\nLa cartella va in «%2»: diventerà un progetto in «%3» quando lo pubblicherai. %4")
              .arg(name, groupLabel(Group::FutureProjects), groupLabel(Group::Projects), numbering)
        : tr("Creare il progetto futuro «%1»?\n\n%2").arg(name, numbering);
    auto *box = questionBox(tr("Nuovo progetto futuro"), question, tr("Crea progetto futuro"));
    connect(box, &QMessageBox::finished, this, [this, box, path, name] {
        if (box->buttonRole(box->clickedButton()) != QMessageBox::AcceptRole || !_accountState) {
            _busy.remove(path);
            block(path, tr("Il progetto non è stato creato: la cartella resta solo sul PC. Rinominala per riprovare."));
            return;
        }
        auto account = _accountState->account();
        auto *job = new JsonJob(account, account->url(), u"/api/plants/future"_s, "POST", futureProjectRequest(name), QNetworkRequest{}, this);
        connect(job, &JsonJob::finishedSignal, this, [this, job, path] {
            _busy.remove(path);
            if (const auto created = createdFolderName(job->httpStatusCode(), job->data())) {
                // un progetto futuro sta sempre in «Progetti futuri», anche se la cartella è nata in «Progetti»
                createdOnServer(path, *created, groupPath(syncRoot(), Group::FutureProjects));
            } else {
                block(path, tr("Progetto non creato: %1").arg(serverMessage(job)));
            }
        });
        job->start();
    });
    showBox(box);
}

void SolgestOrganizer::askCreateRootFolder(const QString &path)
{
    const QString name = nameOf(path).trimmed();
    _busy.insert(path);
    auto *box = questionBox(tr("Nuova cartella condivisa"),
        tr("Creare la cartella condivisa «%1»?\n\nChi può entrarci lo scegli nella pagina Documenti di SolGest («Chi può entrare»). "
           "All'inizio la vedi solo tu.")
            .arg(name),
        tr("Crea cartella"));
    connect(box, &QMessageBox::finished, this, [this, box, path, name] {
        if (box->buttonRole(box->clickedButton()) != QMessageBox::AcceptRole || !_accountState) {
            _busy.remove(path);
            block(path, tr("La cartella non è stata creata in SolGest: resta solo sul PC. Rinominala per riprovare."));
            return;
        }
        auto account = _accountState->account();
        auto *job = new JsonJob(account, account->url(), u"/api/admin/docs/folders"_s, "POST", QJsonObject{{u"name"_s, name}}, QNetworkRequest{}, this);
        connect(job, &JsonJob::finishedSignal, this, [this, job, path] {
            _busy.remove(path);
            if (const auto created = createdFolderName(job->httpStatusCode(), job->data())) {
                createdOnServer(path, *created, parentOf(path));
            } else {
                block(path, tr("Cartella non creata: %1").arg(serverMessage(job)));
            }
        });
        job->start();
    });
    showBox(box);
}

void SolgestOrganizer::createdOnServer(const QString &path, const QString &serverName, const QString &targetDir)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString target = QDir::cleanPath(targetDir) + '/'_L1 + (serverName.isEmpty() ? nameOf(path) : serverName);
    // «Progetti futuri» nasce al riallineamento: per chi è appena diventato Direzione può non esserci ancora
    QDir().mkpath(targetDir);
    switch (moveToServerName(path, targetDir, serverName)) {
    case MoveResult::Moved:
        break;
    case MoveResult::TargetExists:
        // creata in SolGest, ma il posto è occupato: la cartella dell'utente resta dov'è con i suoi file
        block(path, alreadyThere(nameOf(target), targetDir));
        refreshSpaces();
        return;
    case MoveResult::Failed:
        // un file aperto dentro la cartella impedisce di spostarla: si riprova a ogni scansione
        _renameLater.insert(path, target);
        notify(tr("Chiudi i file aperti in «%1»").arg(nameOf(path)),
            tr("SolGest l'ha creata con il nome «%1»: ESCO Docs la sposta e la sincronizza appena i file sono chiusi.").arg(nameOf(target)));
        refreshSpaces();
        return;
    }
    _awaitingSpace.insert(target, now);
    notify(tr("«%1» creata in SolGest").arg(nameOf(target)), tr("La cartella si sincronizza tra pochi secondi, con i file che ci hai messo."));
    // lo spazio nuovo arriva prima se si rileggono subito gli spazi di OpenCloud e di SolGest
    _accountState->account()->spacesManager()->refresh();
    refreshSpaces();
}

// --- Pubblicazione ---------------------------------------------------------------------------------------------

void SolgestOrganizer::askPublish(Folder *future, const QString &movedTo)
{
    const QString oldPath = future->cleanPath();
    const QString spaceId = future->spaceId();
    const QString name = nameOf(oldPath);
    _busy.insert(oldPath);
    _busy.insert(movedTo);
    auto *box = questionBox(tr("Pubblicare «%1»?").arg(name),
        tr("Pubblicare il progetto? Diventerà visibile a tutti in Panoramica e la cartella passerà in Progetti con lo stesso numero."), tr("Pubblica"));
    connect(box, &QMessageBox::finished, this, [this, box, oldPath, movedTo, spaceId] {
        if (box->buttonRole(box->clickedButton()) != QMessageBox::AcceptRole) {
            _busy.remove(oldPath);
            _busy.remove(movedTo);
            moveBack(movedTo, oldPath, tr("Il progetto non è stato pubblicato: la cartella è tornata in «%1».").arg(groupLabel(Group::FutureProjects)));
            return;
        }
        publish(spaceId, movedTo, oldPath);
    });
    showBox(box);
}

void SolgestOrganizer::publishFromShell(const QString &futureFolderPath)
{
    const QString path = QDir::cleanPath(futureFolderPath);
    auto *f = folderAtPath(path);
    const auto *entry = (f && _info) ? _info->entry(f->spaceId()) : nullptr;
    if (!entry || entry->kind != SpaceKind::FutureProject) {
        notify(tr("Pubblicazione non riuscita: riprova."), tr("ESCO Docs non riconosce «%1» come progetto futuro.").arg(nameOf(path)));
        return;
    }
    // Esplora file non ha spostato niente: la cartella si sposta dopo la risposta di SolGest
    _busy.insert(path);
    publish(f->spaceId(), path, path);
}

void SolgestOrganizer::publish(const QString &spaceId, const QString &currentPath, const QString &registeredPath)
{
    const auto *entry = _info ? _info->entry(spaceId) : nullptr;
    auto done = [this, currentPath, registeredPath] {
        _busy.remove(currentPath);
        _busy.remove(registeredPath);
    };
    if (!entry || !_accountState) {
        done();
        moveBack(currentPath, registeredPath, tr("Pubblicazione non riuscita: riprova."));
        return;
    }
    auto account = _accountState->account();
    auto *job = new JsonJob(account, account->url(), u"/api/plants/%1/publish"_s.arg(entry->plantId), "POST", QJsonObject{}, QNetworkRequest{}, this);
    connect(job, &JsonJob::finishedSignal, this, [this, job, spaceId, currentPath, registeredPath, done] {
        done();
        if (job->httpStatusCode() != 200) {
            moveBack(currentPath, registeredPath, tr("Pubblicazione non riuscita: %1").arg(serverMessage(job)));
            return;
        }
        if (_info) {
            _info->bySpace[spaceId].kind = SpaceKind::Project;
        }
        const QString target = groupPath(syncRoot(), Group::Projects) + '/'_L1 + nameOf(registeredPath);
        if (auto *f = folderForSpace(spaceId)) {
            // spostata dall'utente: si aggiorna solo il posto; dal gestore di copia: la sposta ESCO Docs
            const bool moveOnDisk = samePath(currentPath, registeredPath);
            FolderMan::instance()->relocateFolder(f, target, moveOnDisk);
        }
        notify(tr("«%1» pubblicato").arg(nameOf(target)), tr("Ora lo vedono tutti in Panoramica e la cartella è in «%1».").arg(groupLabel(Group::Projects)));
        refreshSpaces();
    });
    job->start();
}

void SolgestOrganizer::moveBack(const QString &from, const QString &to, const QString &message)
{
    if (samePath(from, to)) {
        notify(nameOf(to), message);
        return;
    }
    if (QDir().rename(from, to)) {
        notify(nameOf(to), message);
    } else {
        qCWarning(lcSolgest) << u"Non riesco a rimettere" << from << u"in" << to;
        notify(tr("Rimetti «%1» al suo posto").arg(nameOf(to)),
            tr("%1\n\nESCO Docs non è riuscito a spostarla (forse c'è un file aperto): riportala a mano in «%2».").arg(message, parentOf(to)), from);
    }
}

// --- Cartelle non ammesse ------------------------------------------------------------------------------------

void SolgestOrganizer::block(const QString &path, const QString &reason)
{
    if (_blocked.value(path) == reason) {
        return;
    }
    qCInfo(lcSolgest) << u"Non sincronizzata:" << path << reason;
    _blocked.insert(path, reason);
    notify(tr("«%1» non si sincronizza").arg(nameOf(path)), reason, path);
}

void SolgestOrganizer::unblock(const QString &path)
{
    _blocked.remove(path);
    _waitingForName.remove(path);
}

void SolgestOrganizer::moveBlockedElsewhere(const QString &path)
{
    const QString start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString destDir = QFileDialog::getExistingDirectory(nullptr, tr("Dove spostare «%1»?").arg(nameOf(path)), start);
    if (destDir.isEmpty()) {
        return;
    }
    QString dest = QDir::cleanPath(destDir) + '/'_L1 + nameOf(path);
    for (int i = 2; QFileInfo::exists(dest); ++i) {
        dest = QDir::cleanPath(destDir) + '/'_L1 + u"%1 (%2)"_s.arg(nameOf(path)).arg(i);
    }
    if (!QDir().rename(path, dest)) {
        QMessageBox::warning(nullptr, Theme::instance()->appNameGUI(),
            tr("Non sono riuscito a spostare «%1» (forse un file è aperto, o la destinazione è su un altro disco). Spostala a mano con Esplora file.")
                .arg(nameOf(path)));
        return;
    }
    unblock(path);
    showInFileManager(dest);
}

void SolgestOrganizer::notify(const QString &title, const QString &text, const QString &pathForAction, NotifyAction action)
{
    SystemNotificationRequest request(title, text, Theme::instance()->applicationIcon());
    const QString moveLabel = tr("Sposta…");
    const QString showLabel = tr("Mostra");
    if (!pathForAction.isEmpty()) {
        request.setButtons(action == NotifyAction::ShowOnly ? QStringList{showLabel} : QStringList{moveLabel, showLabel});
    }
    if (auto *n = ocApp()->systemNotificationManager()->notify(std::move(request)); n && !pathForAction.isEmpty()) {
        connect(n, &SystemNotification::buttonClicked, this, [this, pathForAction, moveLabel](const QString &button) {
            if (button == moveLabel) {
                moveBlockedElsewhere(pathForAction);
            } else {
                showInFileManager(pathForAction);
            }
        });
    }
}

// --- Apri in SolGest e menu ----------------------------------------------------------------------------------

void SolgestOrganizer::openInSolgest(const QString &localPath)
{
    const QUrl server = _accountState->account()->url();
    QString relative;
    auto *f = FolderMan::instance()->folderForPath(QDir::cleanPath(localPath), &relative);
    const auto *entry = (f && _info) ? _info->entry(f->spaceId()) : nullptr;
    QUrl url;
    if (entry) {
        QString rel = u"/"_s + relative;
        if (QFileInfo(localPath).isFile()) {
            rel = rel.left(rel.lastIndexOf('/'_L1));
        }
        while (rel.size() > 1 && rel.endsWith('/'_L1)) {
            rel.chop(1);
        }
        url = siteUrl(server, *entry, rel.isEmpty() ? u"/"_s : rel);
    } else {
        url = server;
        url.setPath(u"/documenti"_s);
    }
    qCInfo(lcSolgest) << u"Apri in SolGest:" << localPath << url;
    QDesktopServices::openUrl(url);
}

void SolgestOrganizer::addMenuEntries(QMenu *menu)
{
    if (!_accountState) {
        return;
    }
    auto *open = menu->addMenu(tr("Apri in SolGest"));
    open->addAction(tr("Documenti"), this, [this] { openInSolgest(syncRoot()); });
    if (_info) {
        QList<std::pair<QString, QString>> entries; // etichetta, percorso
        for (auto *f : accountFolders()) {
            if (const auto *e = _info->entry(f->spaceId())) {
                const QString prefix = e->kind == SpaceKind::FutureProject ? tr("Progetto futuro · ") : QString();
                entries.append({prefix + nameOf(f->cleanPath()), f->cleanPath()});
            }
        }
        std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) { return a.first.localeAwareCompare(b.first) < 0; });
        if (!entries.isEmpty()) {
            open->addSeparator();
        }
        for (const auto &[label, path] : entries) {
            open->addAction(label, this, [this, path] { openInSolgest(path); });
        }
    }
    if (!_blocked.isEmpty()) {
        auto *blocked = menu->addMenu(tr("Non sincronizzate (%1)").arg(_blocked.size()));
        for (auto it = _blocked.cbegin(); it != _blocked.cend(); ++it) {
            const QString path = it.key();
            auto *item = blocked->addMenu(nameOf(path));
            item->setToolTipsVisible(true);
            auto *reason = item->addAction(it.value());
            reason->setEnabled(false);
            item->addSeparator();
            item->addAction(tr("Mostra in Esplora file"), this, [path] { showInFileManager(path); });
            item->addAction(tr("Sposta…"), this, [this, path] { moveBlockedElsewhere(path); });
        }
    }
}

// --- Registrazione in Esplora file (Windows) ------------------------------------------------------------------

void SolgestOrganizer::writeShellRegistration()
{
#ifdef Q_OS_WIN
    const QString base = uR"(HKEY_CURRENT_USER\Software\%1\%2)"_s.arg(Theme::instance()->vendor(), Theme::instance()->appNameGUI());

    // cartelle protette di questo account, lette dal gestore di copia a ogni operazione di Esplora file
    QSettings protectedPaths(uR"(%1\Protected\%2)"_s.arg(base, _accountState->account()->uuid().toString(QUuid::WithoutBraces)), QSettings::NativeFormat);
    protectedPaths.remove(QString());
    const QString root = syncRoot();
    QStringList items = {u"root|"_s + QDir::toNativeSeparators(root), u"group:projects|"_s + QDir::toNativeSeparators(groupPath(root, Group::Projects)),
        u"group:future|"_s + QDir::toNativeSeparators(groupPath(root, Group::FutureProjects))};
    for (auto *f : accountFolders()) {
        const auto *e = _info ? _info->entry(f->spaceId()) : nullptr;
        const QString kind = !e                   ? u"space:other"_s
            : e->kind == SpaceKind::FutureProject ? u"space:future"_s
            : e->kind == SpaceKind::Project       ? u"space:project"_s
                                                  : u"space:folder"_s;
        items.append(kind + '|'_L1 + QDir::toNativeSeparators(f->cleanPath()));
    }
    for (int i = 0; i < items.size(); ++i) {
        protectedPaths.setValue(u"item%1"_s.arg(i), items.at(i));
    }

    // «Apri in SolGest» nel menu del tasto destro delle cartelle dentro le radici di ESCO Docs
    QStringList conditions;
    for (const auto *o : registry()) {
        if (const QString r = o->syncRoot(); !r.isEmpty()) {
            conditions.append(uR"(System.ItemPathDisplay:~<"%1")"_s.arg(QDir::toNativeSeparators(r)));
        }
    }
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QSettings verb(uR"(HKEY_CURRENT_USER\Software\Classes\Directory\shell\%1.OpenInSolgest)"_s.arg(Theme::instance()->appName()), QSettings::NativeFormat);
    verb.setValue(u"Default"_s, tr("Apri in SolGest"));
    verb.setValue(u"Icon"_s, u"%1,0"_s.arg(exe));
    verb.setValue(u"AppliesTo"_s, conditions.join(u" OR "_s));
    verb.setValue(u"command/Default"_s, uR"("%1" --open-in-solgest "%2")"_s.arg(exe, u"%1"_s));

    // gestore di copia: Esplora file chiede a lui prima di rinominare, spostare o eliminare una cartella.
    // Esplora file tiene la DLL caricata finché non si riavvia: se ne registra una copia con un nome per
    // versione fuori dalla cartella del programma, così l'installer di una versione nuova può sempre
    // sostituire i suoi file.
    const QFileInfo original(QCoreApplication::applicationDirPath() + u"/escodocs_copyhook.dll"_s);
    if (original.exists()) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/copyhook"_s;
        const QString copy = u"%1/escodocs_copyhook-%2-%3.dll"_s.arg(dir).arg(original.size()).arg(original.lastModified().toMSecsSinceEpoch());
        QDir().mkpath(dir);
        if (!QFileInfo::exists(copy) && !QFile::copy(original.absoluteFilePath(), copy)) {
            qCWarning(lcSolgest) << u"Copia del gestore di copia non riuscita:" << copy;
            return;
        }
        // le copie vecchie si cancellano quando Esplora file non le usa più
        for (const auto &old : QDir(dir).entryInfoList({u"escodocs_copyhook-*.dll"_s}, QDir::Files)) {
            if (!samePath(old.absoluteFilePath(), copy)) {
                QFile::remove(old.absoluteFilePath());
            }
        }
        const QString dll = QDir::toNativeSeparators(copy);
        const QString clsid = u"{8E5C3F4A-2B7D-4E61-9C1A-5D3F7B2E9A41}"_s;
        QSettings server(uR"(HKEY_CURRENT_USER\Software\Classes\CLSID\%1)"_s.arg(clsid), QSettings::NativeFormat);
        server.setValue(u"Default"_s, u"%1 Copy Hook"_s.arg(Theme::instance()->appNameGUI()));
        server.setValue(u"InprocServer32/Default"_s, dll);
        server.setValue(u"InprocServer32/ThreadingModel"_s, u"Apartment"_s);
        QSettings(uR"(HKEY_CURRENT_USER\Software\Classes\Directory\shellex\CopyHookHandlers\%1)"_s.arg(Theme::instance()->appName()), QSettings::NativeFormat)
            .setValue(u"Default"_s, clsid);
    }
#endif
}
