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
  `escodocs-desktop`, destinatario `solgest`) e solo quattro rotte di SolGest. Con un server senza questa API il
  programma torna alla regola del prefisso.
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
- compila solo Windows x64 (`windows-cl-msvc2022-x86_64`); macOS e Linux sono nella matrice ma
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
