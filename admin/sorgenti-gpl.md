# ESCO Docs - Pubblicare i sorgenti completi (GPLv2 §3)

Bozza operativa, non è un parere legale.

## Situazione di oggi (verificata l'1/12/2026)

- Il sorgente è pubblico dall'1/12/2026 su https://github.com/sillo1991/esco-docs-desktop (ramo `esco-docs`, storia con l'email
  m.silletti@ipernovasrl.com). Il ramo `esco-docs-mas` (versione per il Mac App Store) va pubblicato lì prima di
  mandare la prima build in revisione, con il tag della versione caricata.
- La versione Windows (4.0.0.x) è già distribuita (Microsoft Store e `https://esco.ipernova.uk/download/`).
  La GPLv2 §3 vale già per quella: con il repository pubblico resta da mettere, accanto a ogni download e nella
  finestra Informazioni, il link al tag esatto della versione (vedi sotto).
- Nel codice: 349 file GPL-2.0-or-later (282 con l'avviso testuale, 67 con SPDX), 40 LGPL-2.1-or-later,
  2 MIT (QProgressIndicator), 57 senza intestazione (quasi tutti test). I file nuovi di ESCO
  (`src/gui/solgest/…`, `test/testsolgest.cpp`) sono `GPL-2.0-or-later` con
  `SPDX-FileCopyrightText: 2026 ESCO Energia`: decidere se il titolare è ESCO Energia o Ipernova srl e allineare
  intestazioni ed EULA.

## Cosa deve contenere il "sorgente completo e corrispondente"

GPLv2 §3: "the complete source code means all the source code for all modules it contains, plus any associated
interface definition files, plus the scripts used to control compilation and installation of the executable".
Per ESCO Docs:

1. Tutto il codice del ramo `esco-docs` al commit esatto da cui è stato compilato il binario, con le modifiche
   di ESCO (marchio, `src/gui/solgest/`, gestore di copia `escodocs_copyhook.dll`, integrazione Finder).
2. Il progetto Xcode dell'estensione del Finder (`shell_integration/MacOSX/OpenCloudFinderExtension/`, con
   `.xcodeproj`, `Info.plist`, `.entitlements`).
3. Gli script che controllano compilazione e installazione:
   - ricetta Craft `.github/craft-blueprints/escodocs/esco-docs-desktop/esco-docs-desktop.py`;
   - `.craft.shelf`, `.github/workflows/craft_override.ini`, `.github/workflows/main.yml`, `.craft.ini`;
   - `admin/osx/` (`craft.sh`, `sign-notarize-dmg.sh`, `escodocs.entitlements`, `macosx.pkgproj.cmake`,
     `pre_install.sh.cmake`, `post_install.sh.cmake`), `admin/clean-leftovers.ps1`;
   - CMake (`CMakeLists.txt`, `OPENCLOUD.cmake`, `THEME.cmake`, `VERSION.cmake`, `cmake/`);
   - il modello NSIS modificato: la ricetta lo genera da quello di Craft (`work\escodocs-installer.nsi`); basta
     che la ricetta sia pubblicata e che la versione di Craft sia fissata (vedi sotto);
   - per la build del Mac App Store, gli entitlements e le impostazioni specifiche di quella build (ramo
     `esco-docs-mas` se viene usato per il binario MAS: va pubblicato anche quello).
4. **Versioni fissate delle dipendenze**: `.craft.shelf` oggi ha `craft-blueprints-kde = master`,
   `craft-blueprints-opencloud = main`, `craft-core = master`, `cmake = latest`. Con "master" il sorgente non
   permette di ricostruire lo stesso binario. A ogni rilascio annotare i commit esatti di questi tre repository
   (file `RELEASE-SOURCES.txt` nel tag o nel README del rilascio).
5. Librerie di terzi incluse nel pacchetto (Qt 6.12 LGPL-3, OpenSSL 3.6.5 Apache-2.0, qtkeychain BSD,
   KDSingleApplication MIT, libre-graph-api-cpp-qt-client Apache-2.0, sqlite pubblico dominio, zlib, ed
   eventualmente dbus/glib LGPL se finiscono nel bundle): il GPLv2 esclude dal sorgente obbligatorio i
   "componenti principali del sistema operativo", non queste librerie. Per le LGPL (Qt, glib) serve comunque
   offrire il sorgente della versione usata, anche solo con un riferimento preciso (versione + link) o meglio
   una copia degli archivi sorgente usati da Craft (Craft li scarica in `~/craft/.../download/`). Per Apache,
   BSD e MIT bastano licenze e avvisi (NOTICE di OpenSSL) nel pacchetto.
6. Testi delle licenze dentro i pacchetti: `COPYING` (GPLv2), LGPL 2.1 e 3, Apache-2.0, BSD, MIT, e il file
   `src/3rdparty/LGPL_EXCEPTION.txt`. Da verificare che `.dmg`, `.app` e installer Windows li contengano
   davvero (es. una voce "Licenze" in Informazioni o una cartella `licenses/` nel bundle).

**Non vanno pubblicati**: chiavi e certificati di firma (Developer ID, Apple Distribution, certificato
SignPath/Authenticode), profili di provisioning, password e chiavi dell'API di notarizzazione, segreti di
GitHub Actions. La GPLv2 non li chiede (la clausola sulle "Installation Information" è solo nella GPLv3, e
riguarda i prodotti di consumo con firma obbligatoria, non un'app per Mac).

## Due strade

**A. Specchio pubblico del repository (consigliata)**
- Repository pubblico separato (fatto: `github.com/sillo1991/esco-docs-desktop`) con solo i rami
  `esco-docs` (e `esco-docs-mas` se usato) e i tag dei rilasci; i rami interni o di prova non servono.
  Si può creare con `git push <pubblico> esco-docs:esco-docs --tags` dopo il controllo dei segreti.
- Per ogni rilascio, in GitHub Releases, allegare anche l'archivio `git archive` del tag (il §3 a) chiede il
  sorgente "on a medium customarily used for software interchange": un download dallo stesso posto del binario
  va bene).
- Pagina `https://esco.ipernova.uk/download/` e scheda dello Store: link "Codice sorgente" accanto a ogni
  download, verso il tag esatto.

**B. Archivio per rilascio + offerta scritta**
- Ad ogni rilascio un `.tar.gz` del sorgente pubblicato accanto ai binari, oppure un'offerta scritta (§3 b)
  valida almeno 3 anni, a qualunque terzo, al solo costo della copia. Più scomoda da gestire e da dimostrare:
  la strada A la rende superflua.

## Tag di ogni build distribuita

Convenzione proposta (un tag annotato e, se possibile, firmato, sul commit esatto della build):

| Build | Tag | Note |
|---|---|---|
| Windows NSIS (download diretto) | `escodocs-v4.0.0.5-win` | numero di build della ricetta (`buildNumber`) |
| Microsoft Store (stesso `.exe` con `/S`) | stesso tag della build NSIS, oppure `escodocs-v4.0.0.5-msstore` se l'installer differisce | |
| macOS `.dmg` Developer ID | `escodocs-v4.0.0.5-macos` | |
| Mac App Store | `escodocs-v4.0.0.5-mas` | dal ramo/commit usato per la build MAS |

Se più build vengono dallo stesso commit basta un tag `escodocs-v4.0.0.5` e un `RELEASE-SOURCES.txt` che elenca
binari, SHA-256 e commit di Craft/blueprint. La versione mostrata in "Informazioni" (4.0.0.x) deve coincidere
col tag, e il commit nella finestra Informazioni (se presente, `MIRALL_VERSION_SUFFIX`/hash) aiuta a provarlo.
Recuperare i commit delle build già distribuite (4.0.0.x Windows) dai log di GitHub Actions o dalla cronologia
e taggarle a ritroso.

## Controlli prima di rendere pubblico

1. Segreti nella storia, non solo nell'ultimo commit:
   - `git log -p --all -G "(?i)(api[_-]?key|secret|password|token|BEGIN (RSA |EC |OPENSSH )?PRIVATE KEY)"`
     e uno strumento dedicato (`gitleaks detect --log-opts="--all"` o `trufflehog git file://.`);
   - file: `git log --all --name-only --format= | sort -u | grep -Ei "\.env|\.p12|\.pfx|\.pem|\.key$|\.cer|\.mobileprovision|\.provisionprofile|\.p8|credentials"`.
     Oggi tracciati: `admin/osx/sparkle/dsa_pub.pem` (chiave **pubblica** di Sparkle dell'upstream: va bene) e
     `test/gui/.woodpecker.env` (contiene solo un hash di versione di ATSPI: va bene).
   - `.signpath/policies` e `.woodpecker/*.yaml`: controllare che non contengano token o ID di progetto SignPath
     di Ipernova.
   - Workflow GitHub: i segreti devono stare in `secrets.*`, mai scritti nel file.
2. Indirizzi e identificativi:
   - vanno bene (sono comunque nel binario): `https://esco.ipernova.uk`, l'app ID `it.ipernova.escodocs`, il
     Team ID `55MJAAFUNP` (pubblico in ogni app firmata), la pagina privacy;
   - da togliere o valutare: l'ambiente di prova `solgest.casasilletti.uk` citato nel README, eventuali
     indirizzi IP o nomi di macchine interne, percorsi locali con nomi utente, account di prova, credenziali di
     test.
3. Documenti interni: il README di ESCO descrive scelte interne (Progetti, cartelle protette): è codice e
   documentazione legittimi, ma rileggerlo come testo pubblico.
4. Marchi: la GPL non impone di cedere i marchi; scrivere nel README che "ESCO Docs" e i loghi non sono
   coperti dalla GPL (chi ridistribuisce versioni modificate deve cambiare nome e loghi). Verificare anche i
   termini dei marchi OpenCloud/ownCloud per il testo "basato su OpenCloud".
5. Prova di ricostruzione: da un clone pulito del tag, seguendo solo il README pubblico, la build deve partire
   (anche senza firma). È la prova pratica che il sorgente è "completo".

## Dopo

- Ogni nuova versione: tag, push sullo specchio pubblico, archivio sorgente nel rilascio, link nella pagina
  download, aggiornamento di `RELEASE-SOURCES.txt`, poi pubblicazione dei binari (Store compresi).
- Il link dell'EULA del Mac App Store (https://github.com/sillo1991/esco-docs-desktop) punta a questo repository: se cambia indirizzo, va
  cambiato anche il contratto in App Store Connect.
