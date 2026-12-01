# ESCO Docs

ESCO Docs è il programma per Windows che tiene sincronizzati sul PC i documenti di ESCO Energia
(spazi personali, spazi condivisi e spazi di progetto) con il server documentale di SolGest.
Usa i file su richiesta di Windows: in Esplora file si vedono tutte le cartelle, ma un file viene
scaricato solo quando lo si apre.

## Da dove viene

ESCO Docs è una versione con un altro marchio di
[OpenCloud Desktop](https://github.com/opencloud-eu/desktop), il client di sincronizzazione di
OpenCloud, distribuito con la licenza
[GNU General Public License versione 2 o successiva](COPYING) (GPL-2.0-or-later).
Il ramo `esco-docs` parte dal rilascio `v4.0.0` di OpenCloud Desktop; il ramo `main` resta uguale
all'originale e serve a seguire le versioni nuove.

Gli avvisi di copyright di OpenCloud GmbH e ownCloud GmbH restano nel codice, nel file
[COPYING](COPYING) e nella finestra «Informazioni» del programma, come chiede la GPL. Il sorgente di
ogni versione distribuita si fornisce a chi riceve il programma, insieme all'installer o su
richiesta, come prevede la GPL. Il README originale è in [README.opencloud.md](README.opencloud.md).

## Cosa cambia rispetto a OpenCloud Desktop

- **Marchio**: nome «ESCO Docs» in finestre, menu, area di notifica, installer e voce di Esplora file;
  eseguibile `escodocs.exe`; dominio dell'applicazione `it.ipernova.escodocs`; icone ricavate dal
  marchio ESCO; colori della procedura guidata verdi ESCO. I nomi sono in `OPENCLOUD.cmake`, le icone
  in `src/resources/theme/` (stessi nomi di file e stesse dimensioni degli originali).
  Il nome tecnico senza spazi (`ESCODocs`) si usa per impostazioni, portachiavi e registrazione
  delle cartelle in Windows, così ESCO Docs convive con un client OpenCloud installato sullo stesso PC.
- **Server predefinito**: `https://esco.ipernova.uk` (la produzione di SolGest, dall'1/12/2026; prima era
  l'ambiente di prova `solgest.casasilletti.uk`). Gli account già configurati tengono l'indirizzo con cui sono stati
  creati: chi usava la prova deve togliere l'account e aggiungerlo di nuovo. La procedura guidata non mostra il campo
  dell'indirizzo: basta «Avanti» per arrivare all'accesso. Un amministratore può sostituirlo con il valore di registro
  `HKLM\Software\ESCO Energia\ESCO Docs\Wizard\ServerUrl`.
- **Cartella di sincronizzazione**: `C:\Users\<utente>\ESCO Docs`, con una sottocartella per spazio.
- **Cartella «Progetti»**: gli spazi il cui nome inizia con `ESC-` finiscono in
  `ESCO Docs\Progetti\<nome dello spazio>` invece che direttamente nella radice. Gli altri spazi
  restano come sono. `Progetti` è una cartella normale: ogni spazio resta una cartella di
  sincronizzazione separata per Windows. Prefisso e nome della cartella sono in `OPENCLOUD.cmake`
  (`APPLICATION_PROJECT_SPACE_PREFIX`, `APPLICATION_PROJECT_SPACES_FOLDER`); il codice è in
  `FolderMan::spaceParentPath` (`src/gui/folderman.cpp`), con il test
  `testProjectSpacesGoToProjectsFolder` in `test/testfolderman.cpp`.
- **Azioni di SolGest sulle cartelle** (`src/gui/solgest/`, test in `test/testsolgest.cpp`): quale spazio va in
  `Progetti`, in `Progetti futuri` o nella radice lo dice SolGest (`GET /api/docs/spaces`); gli spazi nuovi si
  aggiungono da soli e alla pubblicazione la cartella passa in `Progetti` senza riscaricare i file
  (`FolderMan::relocateFolder`). Una cartella creata in `Progetti futuri` diventa un progetto futuro, una creata nella
  radice dall'amministratore della piattaforma una cartella libera (con conferma); spostare un progetto futuro in
  `Progetti` lo pubblica. Anche una cartella creata in `Progetti` da chi può pianificare (Direzione e amministratore
  della piattaforma, `can_plan`) diventa un progetto futuro, con conferma, appena ha un nome vero (non «Nuova
  cartella»): SolGest le dà numero e nome (`ESC-0014-…`) ed ESCO Docs la sposta in `Progetti futuri` con quel nome e
  con i file dentro, che si caricano nello spazio del progetto. Non si pubblica niente: in `Progetti` il progetto
  arriva solo con la pubblicazione. Per chi non può pianificare, se si risponde no o se SolGest rifiuta, la cartella
  resta in `Progetti` con i suoi file, non sincronizzata. Le cartelle non ammesse restano sul PC, non sincronizzate,
  con una notifica e l'elenco
  «Non sincronizzate» nel menu dell'icona. Le chiamate usano il token dell'account (client OpenID Connect
  `escodocs-desktop`, destinatario `solgest`) e solo cinque rotte di SolGest (le quattro delle cartelle e il rapporto
  sullo stato, sotto). Con un server senza questa API il programma torna alla regola del prefisso.
- **Progetti e cartelle eliminati** (4.0.0.6): uno spazio nel cestino di OpenCloud (`root.deleted.state` =
  `trashed`), sparito dall'elenco di OpenCloud (lettura riuscita e non vuota) e non elencato da SolGest, oppure un
  progetto `ESC-…` che SolGest non elenca più, si scollega e la sua cartella si toglie dal PC. Si decide solo se lo è
  ancora a una lettura almeno 50 secondi dopo. Prima di scollegare, il registro locale dice quali file sono cambiati
  sul PC e non sono sul server (nuovi, o con dimensione o data diverse; i file su richiesta non scaricati non
  contano): vanno in `ESCO Docs - Elementi non sincronizzati\<cartella>` accanto alla radice, senza sovrascrivere
  niente. Se non si possono spostare (un file aperto) la cartella resta, tra le «Non sincronizzate», con una
  notifica. Le cartelle fuori dai tre gruppi non si toccano.
- **Stato della sincronizzazione nel sito** (4.0.0.6, `src/gui/solgest/solgestreport.cpp`): ESCO Docs manda a SolGest
  (`POST /api/docs/devices/report`) nome del computer, versione, sistema, stato generale (aggiornato, in
  sincronizzazione, errori, in pausa), ora dell'ultima sincronizzazione riuscita e, solo per le cartelle con file in
  attesa o in errore, i numeri e al più tre nomi dei file in errore. Parte 10 secondi dopo un cambio, mai prima di 30
  secondi dal precedente, e ogni 2 minuti; l'identificativo del PC è un UUID salvato nelle impostazioni
  (`Solgest/deviceId`). Il sito lo mostra nella pagina Documenti e nel profilo.
- **Esplora file**: voce «Apri in SolGest» nel menu del tasto destro delle cartelle di ESCO Docs (su Windows 11 sotto
  «Mostra altre opzioni») e gestore di copia `escodocs_copyhook.dll` (`src/gui/solgest/copyhook/`), che impedisce di
  rinominare, spostare o eliminare le cartelle degli spazi e chiede conferma quando si trascina un progetto futuro in
  `Progetti`. Il programma registra tutti e due per l'utente (`HKCU`) a ogni avvio; Esplora file carica il gestore di
  copia solo quando riparte, quindi la prima volta serve uscire e rientrare in Windows. Il disinstallatore li toglie.
  Sul Mac «Apri in SolGest» passa dall'estensione del Finder (socket API) e gli spostamenti vietati si correggono dopo,
  perché il Finder non ha un gestore di copia.
- **Aggiornamenti spenti**: in questa prima versione il programma non controlla né scarica
  aggiornamenti e non contatta `update.opencloud.eu` (`WITH_UPDATE_NOTIFICATION=OFF`,
  `WITH_AUTO_UPDATER=OFF`). Le versioni nuove si installano a mano con l'installer.

### Riattivare gli aggiornamenti con un canale nostro

Quando servirà:

1. pubblicare su un nostro indirizzo (per esempio sul server di SolGest) un file JSON con lo stesso
   formato di `https://update.opencloud.eu/desktop.json` (canali `stable`/`beta` con
   `current_version` e `url` della pagina di download);
2. rendere configurabile l'indirizzo, oggi scritto in `src/gui/updatenotifier.cpp`, con una variabile
   CMake (per esempio `APPLICATION_UPDATE_NOTIFIER_URL` in `OPENCLOUD.cmake`, passata in
   `src/libsync/config.h.in` come le altre);
3. togliere `set( WITH_UPDATE_NOTIFICATION OFF )` da `OPENCLOUD.cmake` e
   `-DWITH_UPDATE_NOTIFICATION=OFF` dalla ricetta Craft.

L'aggiornamento automatico vero (scarica e installa) richiede `WITH_AUTO_UPDATER=ON`, un canale in
formato compatibile con `src/gui/updater/` e, per Windows, un installer firmato.

## Come si compila

La compilazione avviene in GitHub Actions con [KDE Craft](https://community.kde.org/Craft), come per
OpenCloud Desktop:

- workflow: `.github/workflows/main.yml`; parte a ogni push sul ramo `esco-docs` e a mano
  (*Run workflow*);
- compila solo Windows x64 (`windows-cl-msvc2022-x86_64`); macOS (per ora compilato a mano sul Mac, vedi «macOS») e Linux sono nella matrice ma
  commentati, si riattivano togliendo il commento;
- la ricetta Craft di ESCO Docs è `.github/craft-blueprints/escodocs/esco-docs-desktop/`; le
  dipendenze vengono dalle ricette di OpenCloud e di KDE elencate in `.craft.shelf`;
- il risultato è l'installer NSIS `ESCO_Docs-<numero di build>-….exe`, scaricabile come artifact
  del run. L'installer **non è firmato**: Windows SmartScreen mostra un avviso al primo avvio
  («Ulteriori informazioni» → «Esegui comunque»).

La versione è `4.0.0.<numero di build>`: le prime tre cifre vengono da `VERSION.cmake`, il numero di build
dall'opzione `buildNumber` della ricetta (in locale in `etc\BlueprintSettings.ini` di Craft, sezione
`[escodocs/esco-docs-desktop]`, fuori da questo repository).

### Installazione silenziosa e Microsoft Store

Il Microsoft Store installa con `ESCO_Docs-….exe /S` e non ammette finestre. Il modello NSIS di Craft
(`bin\Packager\Nsis\NullsoftInstaller.nsi`) ha quattro `MessageBox` senza risposta predefinita (Windows a
32 bit, disinstallatore precedente non copiato, non avviato o fallito) che si aprirebbero anche con `/S`. La
ricetta non modifica Craft: a ogni pacchetto legge quel modello, aggiunge `/SD IDOK` a ogni `MessageBox` che non
ha già `/SD` e passa a Craft la copia (`work\escodocs-installer.nsi` nella cartella di build). Se un
aggiornamento di Craft cambia il modello e resta un `MessageBox` senza `/SD`, il pacchetto si ferma con un errore.
In modo silenzioso, quindi:

- gli errori non aprono finestre: l'installer si ferma con codice di uscita 2 (`Abort`);
- se ESCO Docs è aperto, la macro `EndProcessWithDialog` di Craft ha già `/SD IDYES`: senza chiedere chiude
  (`Stop-Process`) i programmi che girano dalla cartella di installazione e continua; con l'installazione normale
  invece chiede «Sì / No / Annulla»;
- l'installer chiede i diritti più alti disponibili (`MULTIUSER_EXECUTIONLEVEL Highest`, cioè
  `RequestExecutionLevel highest`): con un account amministratore Windows mostra la richiesta UAC e installa in
  `C:\Program Files\ESCO Docs` per tutti, con un utente standard installa senza UAC solo per quell'utente
  (`/CurrentUser` installa solo per l'utente anche da amministratore, ma la richiesta UAC resta); un aggiornamento riusa il modo dell'installazione precedente. L'unica altra
  finestra di `MultiUser.nsh` si apre solo passando `/AllUsers` senza diritti di amministratore;
- la cartella si può scegliere con `/D=<percorso>` (ultimo parametro).

Nella finestra «Informazioni» c'è il link all'informativa sulla privacy,
`https://esco.ipernova.uk/privacy/esco-docs.html` (lo stesso da indicare nella scheda dello Store).

Per compilare in locale servono Visual Studio 2022 e Craft, seguendo `PACKAGING.md` e la
documentazione di Craft, con il pacchetto `escodocs/esco-docs-desktop` al posto di
`opencloud/opencloud-desktop`.

### Pulizia dopo i test su Windows

I test con i file su richiesta (modalità cfapi) registrano in Windows delle cartelle di prova con
il nome `OC-TEST!…`. Se un test si interrompe (per esempio quando più test registrano cartelle
nello stesso istante ed esce l'errore `0x80070103`), la registrazione resta e può comparire una
voce «OC-TEST» nel pannello di navigazione di Esplora file. Per toglierle, da PowerShell
dell'utente (non serve l'amministratore):

```powershell
$null = [Windows.Storage.Provider.StorageProviderSyncRootManager,Windows.Storage.Provider,ContentType=WindowsRuntime]
Get-ChildItem 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\SyncRootManager' |
  Where-Object PSChildName -like 'OC-TEST!*' |
  ForEach-Object { try { [Windows.Storage.Provider.StorageProviderSyncRootManager]::Unregister($_.PSChildName) } catch {} }
Get-ChildItem $env:TEMP -Directory -Filter 'OpenCloud-unit-test-*' | Remove-Item -Recurse -Force
```

Restano a volte chiavi vuote `OC-TEST!…` in `HKLM`, residui di registrazioni non riuscite: non
fanno nulla e si possono cancellare solo come amministratore. Se i test cfapi falliscono con
`0x80070103`, rilanciarli uno alla volta: da soli passano.

## macOS

ESCO Docs per Mac è lo stesso codice della versione Windows, compilato con KDE Craft sul Mac (Apple Silicon,
target `macos-clang-arm64`) e distribuito come immagine disco `ESCO_Docs-<versione>-macos-arm64.dmg` dalla pagina
`https://esco.ipernova.uk/download/`.

### Cosa cambia sul Mac

- **Niente file su richiesta**: OpenCloud Desktop 4.0 sul Mac non ha un'estensione File Provider (i plugin dei file
  virtuali sono solo `cfapi` per Windows e `openvfs` per Linux). La cartella `~/ESCO Docs` è una cartella normale e
  ogni file viene scaricato.
- **Estensione del Finder** (`FinderSyncExt.appex`, Finder Sync, in sandbox): icone di stato e voce «Apri in SolGest»
  nel menu del tasto destro. Parla con il programma attraverso un socket nel gruppo di app
  `55MJAAFUNP.it.ipernova.escodocs` (`~/Library/Group Containers/`). Il prefisso è il Team ID di Ipernova srl e deve
  essere quello del certificato che firma: lo passa la ricetta Craft (opzione `macTeamId`, variabile CMake
  `SOCKETAPI_TEAM_IDENTIFIER_PREFIX`). Con la firma ad hoc l'estensione può non caricarsi o non raggiungere il
  socket: l'integrazione con il Finder va provata con la build firmata Developer ID.
- **Cartelle di SolGest** (`src/gui/solgest/`): come su Windows. «Progetti» e «Progetti futuri» stanno in
  `~/ESCO Docs`; una cartella nuova in «Progetti futuri» (o in «Progetti», per chi può pianificare) diventa un progetto
  futuro con conferma, una nella radice una cartella libera (amministratore); spostare un progetto futuro in
  «Progetti» lo pubblica con conferma. Con il nome proposto dal Finder («cartella senza titolo», «untitled folder»)
  il programma aspetta che si dia un nome vero.
- **Protezione delle cartelle dei progetti**: sul Mac **non c'è un gestore di copia** che fermi il Finder prima.
  ESCO Docs corregge dopo, alla scansione successiva (circa mezzo minuto): una cartella di spazio rinominata o spostata
  torna al suo posto con una notifica; «Progetti» o «Progetti futuri» rinominate tornano com'erano; una cartella di
  spazio eliminata (finita nel Cestino) viene tolta dalla sincronizzazione e rimessa dal server, quindi riscaricata.
  Una cartella di sincronizzazione che manca non viene sincronizzata come eliminazione, quindi i file sul server non
  si perdono. Come su Windows resta possibile eliminare file e sottocartelle **dentro** un progetto se il ruolo ha la
  scrittura: quelle eliminazioni arrivano al server (nel cestino di OpenCloud).
- **Requisito reale: macOS 14.4 o successivo.** Le librerie Qt 6.12 della cache di Craft sono compilate per 14.4,
  mentre `LSMinimumSystemVersion` nel bundle dice 13.3 (valore di Craft e di OpenCloud): su macOS 13 il programma non
  parte.

### Compilare

Sul Mac servono Xcode (con gli strumenti a riga di comando) e Python 3.10 o successivo. Il Python di sistema (3.9) non
basta: si usa [uv](https://docs.astral.sh/uv/) installato nella cartella dell'utente, senza Homebrew:

```sh
curl -LsSf https://astral.sh/uv/install.sh | env UV_NO_MODIFY_PATH=1 sh   # ~/.local/bin/uv
~/.local/bin/uv python install 3.12                                      # ~/.local/share/uv/python
git clone --depth=1 https://invent.kde.org/kde/craftmaster.git ~/craft/CraftMaster/CraftMaster
```

Poi, dalla cartella del repository (Craft va in `~/craft/CraftMaster/macos-clang-arm64`; CMake, Ninja, Qt e le altre
dipendenze arrivano dalla cache binaria di KDE):

```sh
admin/osx/craft.sh --setup
admin/osx/craft.sh -c --unshelve "$PWD/.craft.shelf"
admin/osx/craft.sh -c craft
admin/osx/craft.sh -c --set "srcDir=$PWD" escodocs/esco-docs-desktop
admin/osx/craft.sh -c --set "buildNumber=5" escodocs/esco-docs-desktop
admin/osx/craft.sh -c --install-deps escodocs/esco-docs-desktop
admin/osx/craft.sh -c --no-cache escodocs/esco-docs-desktop             # compila
admin/osx/craft.sh -c --no-cache --test escodocs/esco-docs-desktop      # test
admin/osx/craft.sh -c --no-cache --package escodocs/esco-docs-desktop   # ~/craft/binaries/ESCO_Docs-4.0.0.5-macos-arm64.dmg
```

`--setup` copia `craft_override.ini` in `~/craft/CraftMaster/macos-clang-arm64/etc/CraftSettings.ini`: dopo una
modifica di `craft_override.ini` va rilanciato. Se il pacchetto è già installato, `--no-cache` non ricompila: dopo una
modifica al codice si usa `-c --no-cache -i escodocs/esco-docs-desktop`.

Il pacchetto lo fa `MacDMGPackager` di Craft (impostato in `craft_override.ini`): il bundle compilato `ESCODocs.app`
diventa `ESCO Docs.app` (l'eseguibile dentro resta `ESCODocs`), con dentro le librerie e Qt, firmato ad hoc.

**Test**: 35 programmi. `testcredentialmanager` scrive nel portachiavi: da una sessione SSH il portachiavi di login è
chiuso e il test fallisce con «User interaction is not allowed», quindi va lanciato dal Terminale del Mac (o dopo
`security unlock-keychain`). I test solo per Windows (cfapi, gestore di copia) sul Mac non ci sono.

### Firmare e notarizzare

Fuori dal Mac App Store il programma si firma con il certificato **«Developer ID Application: Ipernova srl
(55MJAAFUNP)»** (da creare in developer.apple.com → Certificates, tipo «Developer ID Application», e da installare nel
portachiavi di login del Mac con la sua chiave privata). Il Team ID deve restare 55MJAAFUNP: è compilato nel gruppo di
app del programma e dell'estensione.

Una volta sola, dal Terminale del Mac (non da SSH), si salva nel portachiavi la password specifica per l'app (creata su
account.apple.com → Accesso e sicurezza → Password specifiche per le app):

```sh
xcrun notarytool store-credentials escodocs-notary --apple-id <Apple ID dello sviluppatore> --team-id 55MJAAFUNP
```

Poi, a ogni versione, partendo dal `.dmg` fatto da Craft:

```sh
hdiutil attach -nobrowse -readonly ~/craft/binaries/ESCO_Docs-4.0.0.5-macos-arm64.dmg
mkdir -p ~/craft/binaries/firmato
admin/osx/sign-notarize-dmg.sh "/Volumes/ESCO_Docs-4.0.0.5-macos-arm64/ESCO Docs.app" \
    ~/craft/binaries/firmato/ESCO_Docs-4.0.0.5-macos-arm64.dmg escodocs-notary
hdiutil detach /Volumes/ESCO_Docs-4.0.0.5-macos-arm64
```

Lo script `admin/osx/sign-notarize-dmg.sh` copia il bundle e lo firma dall'interno verso l'esterno, sempre con il
runtime protetto (`--options runtime`) e la marca temporale (`--timestamp`):

1. librerie, plugin di Qt ed `escodocscmd`;
2. i framework di Qt;
3. `FinderSyncExt.appex` con i suoi entitlement (sandbox e gruppo di app, ripresi dalla firma di xcodebuild);
4. `ESCO Docs.app` con `admin/osx/escodocs.entitlements` (lo stesso gruppo di app, così macOS non chiede il permesso
   di accedere ai dati di un'altra app).

Poi verifica la firma (`codesign --verify --deep --strict`), crea il `.dmg` con il collegamento ad Applicazioni
(`hdiutil create … -format ULMO`), firma il `.dmg`, lo manda ad Apple (`xcrun notarytool submit … --keychain-profile
escodocs-notary --wait`), attacca il ticket (`xcrun stapler staple`) e controlla con `spctl`. Con `SIGN_IDENTITY=-`
firma ad hoc, per provare lo script senza certificato.

**Portachiavi da SSH**: in una sessione SSH il portachiavi di login è chiuso e `codesign` fallisce
(`errSecInternalComponent`). Due strade, tutte e due fatte dall'utente, senza scrivere la password in file o script:

- lanciare lo script dal Terminale del Mac (anche con Condivisione schermo); la prima volta macOS chiede se
  `codesign` può usare la chiave: «Consenti sempre»;
- oppure, nella sessione SSH, prima dello script: `security unlock-keychain ~/Library/Keychains/login.keychain-db`
  (chiede la password del Mac) e, una volta sola, `security set-key-partition-list -S apple-tool:,apple:,codesign:
  -s ~/Library/Keychains/login.keychain-db`, così `codesign` può usare la chiave senza finestra.

### Distribuire

Il `.dmg` firmato e notarizzato va nella pagina `https://esco.ipernova.uk/download/` accanto all'installer di
Windows, con il suo SHA-256 (`shasum -a 256`). L'utente lo apre, trascina «ESCO Docs» in Applicazioni e, se macOS lo
chiede, attiva l'estensione del Finder (Impostazioni di Sistema → Generali → Elementi login ed estensioni). Senza firma
Developer ID e notarizzazione macOS blocca il programma scaricato: la build ad hoc serve solo per le prove.

Il Mac App Store è un'altra strada (app in sandbox, firma «Apple Distribution», pacchetto `.pkg` firmato con «Mac
Installer Distribution»): oggi il programma non ne rispetta i requisiti.
