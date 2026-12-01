#!/bin/bash
# Prepara ESCO Docs per il Mac App Store: firma «Apple Distribution» con i profili incorporati e crea il .pkg
# firmato «3rd Party Mac Developer Installer» da caricare su App Store Connect.
#
# Il bundle di partenza deve venire da una build con -DBUILD_FOR_APP_STORE=ON (ricetta Craft: --set appStore=True),
# non dal .dmg Developer ID: senza quell'opzione il programma non funziona in sandbox.
#
# Uso:
#   admin/osx/build-mas-pkg.sh <ESCO Docs.app> <file .pkg da creare>
#   admin/osx/build-mas-pkg.sh local-test <ESCO Docs.app> <cartella di uscita>
#
# local-test firma con il certificato di sviluppo, senza profili né application-identifier, per lanciare il
# programma in sandbox su questo Mac (niente .pkg).
#
# Variabili:
#   APP_PROFILE        profilo «Mac App Store» di it.ipernova.escodocs (.provisionprofile), obbligatorio per il .pkg
#   EXT_PROFILE        profilo «Mac App Store» di it.ipernova.escodocs.FinderSyncExt, obbligatorio per il .pkg
#   SIGN_IDENTITY      predefinita «Apple Distribution: Ipernova srl (55MJAAFUNP)»; meglio l'impronta SHA-1 del certificato
#                      (security find-identity -v) se nei portachiavi ce n'è più d'uno con lo stesso nome
#                      (local-test: «Apple Development: MICHELE SILLETTI (BTTSN2X9WS)», oppure «-» per ad hoc)
#   INSTALLER_IDENTITY predefinita «3rd Party Mac Developer Installer: Ipernova srl (55MJAAFUNP)»
#   MAS_VERSION        versione mostrata nello Store (tre numeri, es. 4.0.0); predefinita: i primi tre del bundle
#   MAS_BUILD          numero di build, deve crescere a ogni caricamento; predefinito: il quarto numero del bundle
#   MIN_MACOS          predefinito 14.4 (le librerie Qt della cache di Craft non partono prima)
#   KEYCHAIN           predefinito il portachiavi dedicato alla firma (~/Library/Keychains/escodocs-firma.keychain-db)
#                      se c'è, altrimenti quello di login
#   ASC_KEY_ID, ASC_ISSUER_ID  chiave API di App Store Connect (file AuthKey_<id>.p8 in ~/.appstoreconnect/private_keys):
#                      se ci sono, il .pkg si controlla con «xcrun altool --validate-app»
set -euo pipefail

MODE=release
if [ "${1:-}" = "local-test" ]; then
    MODE=local-test
    shift
fi
APP_IN=${1:?percorso di ESCO Docs.app}
OUT=${2:?percorso del .pkg (o cartella di uscita per local-test)}
HERE=$(cd "$(dirname "$0")" && pwd)
if [ -z "${KEYCHAIN:-}" ]; then
    KEYCHAIN="$HOME/Library/Keychains/escodocs-firma.keychain-db"
    [ -e "$KEYCHAIN" ] || KEYCHAIN="$HOME/Library/Keychains/login.keychain-db"
fi
MIN_MACOS=${MIN_MACOS:-14.4}
TEAM_ID=55MJAAFUNP
APP_ID=it.ipernova.escodocs
EXT_ID=$APP_ID.FinderSyncExt

if [ "$MODE" = "local-test" ]; then
    IDENTITY=${SIGN_IDENTITY:-"Apple Development: MICHELE SILLETTI (BTTSN2X9WS)"}
else
    IDENTITY=${SIGN_IDENTITY:-"Apple Distribution: Ipernova srl ($TEAM_ID)"}
    INSTALLER_IDENTITY=${INSTALLER_IDENTITY:-"3rd Party Mac Developer Installer: Ipernova srl ($TEAM_ID)"}
    APP_PROFILE=${APP_PROFILE:?profilo Mac App Store del programma (APP_PROFILE)}
    EXT_PROFILE=${EXT_PROFILE:?profilo Mac App Store dell\'estensione (EXT_PROFILE)}
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
APP="$WORK/ESCO Docs.app"
ditto "$APP_IN" "$APP"
xattr -cr "$APP"
PLIST="$APP/Contents/Info.plist"
APPEX="$APP/Contents/PlugIns/FinderSyncExt.appex"
EXT_PLIST="$APPEX/Contents/Info.plist"
pb() { /usr/libexec/PlistBuddy "$@"; }
set_key() { # file chiave tipo valore
    pb -c "Delete :$2" "$1" 2>/dev/null || true
    pb -c "Add :$2 $3 $4" "$1"
}

# 1. controlli: il bundle deve essere quello della build per lo Store
if [ -e "$APP/Contents/MacOS/escodocscmd" ]; then
    echo "Errore: c'è escodocscmd, quindi il bundle non viene da una build con BUILD_FOR_APP_STORE=ON" >&2
    exit 1
fi
if [ "$(pb -c 'Print :CFBundleIdentifier' "$PLIST")" != "$APP_ID" ] || [ "$(pb -c 'Print :CFBundleIdentifier' "$EXT_PLIST")" != "$EXT_ID" ]; then
    echo "Errore: identificativi del bundle diversi da $APP_ID / $EXT_ID" >&2
    exit 1
fi

# 2. Info.plist: il Mac App Store vuole versioni di al massimo tre numeri, uguali nell'estensione, e la categoria
FULL_VERSION=$(pb -c 'Print :CFBundleShortVersionString' "$PLIST")
IFS=. read -r V1 V2 V3 V4 <<<"$FULL_VERSION"
MAS_VERSION=${MAS_VERSION:-"$V1.${V2:-0}.${V3:-0}"}
MAS_BUILD=${MAS_BUILD:-${V4:-1}}
for p in "$PLIST" "$EXT_PLIST"; do
    set_key "$p" CFBundleShortVersionString string "$MAS_VERSION"
    set_key "$p" CFBundleVersion string "$MAS_BUILD"
    set_key "$p" LSMinimumSystemVersion string "$MIN_MACOS"
done
set_key "$PLIST" LSApplicationCategoryType string public.app-category.productivity
# solo HTTPS e TLS standard: esente dagli obblighi di esportazione (da confermare in App Store Connect)
set_key "$PLIST" ITSAppUsesNonExemptEncryption bool false
for k in SUAllowsAutomaticUpdates SUPublicDSAKeyFile SUPublicEDKey SUShowReleaseNotes; do
    pb -c "Delete :$k" "$PLIST" 2>/dev/null || true
done
# il plugin del linguaggio QML (qmlls) serve solo agli editor, non al programma
rm -rf "$APP/Contents/PlugIns/qmlls"

# 3. entitlement: nelle prove locali senza profilo application-identifier e team-identifier farebbero
#    rifiutare il programma da macOS
APP_ENT="$WORK/escodocs.entitlements"
EXT_ENT="$WORK/findersync.entitlements"
cp "$HERE/mas/escodocs.entitlements" "$APP_ENT"
cp "$HERE/mas/findersync.entitlements" "$EXT_ENT"
if [ "$MODE" = "local-test" ]; then
    for e in "$APP_ENT" "$EXT_ENT"; do
        pb -c "Delete :com.apple.application-identifier" "$e"
        pb -c "Delete :com.apple.developer.team-identifier" "$e"
    done
else
    profile_app_id() { security cms -D -i "$1" | plutil -extract "Entitlements.com\.apple\.application-identifier" raw -o - -; }
    [ "$(profile_app_id "$APP_PROFILE")" = "$TEAM_ID.$APP_ID" ] || { echo "Errore: APP_PROFILE non è di $TEAM_ID.$APP_ID" >&2; exit 1; }
    [ "$(profile_app_id "$EXT_PROFILE")" = "$TEAM_ID.$EXT_ID" ] || { echo "Errore: EXT_PROFILE non è di $TEAM_ID.$EXT_ID" >&2; exit 1; }
    cp "$APP_PROFILE" "$APP/Contents/embedded.provisionprofile"
    cp "$EXT_PROFILE" "$APPEX/Contents/embedded.provisionprofile"
fi

sign=(codesign --force --sign "$IDENTITY")
if [ "$IDENTITY" != "-" ]; then
    sign+=(--keychain "$KEYCHAIN")
fi
is_macho() { file -b "$1" | grep -q "Mach-O"; }

# 4. dall'interno verso l'esterno: librerie e plugin sciolti (anche i plugin QML in Resources/qml), poi i framework,
#    poi l'estensione e il programma con i loro entitlement
MAIN_EXE="$APP/Contents/MacOS/$(pb -c 'Print :CFBundleExecutable' "$PLIST")"
while IFS= read -r -d '' f; do
    if [ "$f" != "$MAIN_EXE" ] && is_macho "$f"; then
        "${sign[@]}" "$f"
    fi
done < <(find "$APP/Contents" -type f -not -path "*.framework/*" -not -path "*.appex/*" -print0)
while IFS= read -r -d '' fw; do
    "${sign[@]}" "$fw"
done < <(find "$APP/Contents" -type d -name "*.framework" -prune -print0)
"${sign[@]}" --entitlements "$EXT_ENT" "$APPEX"
"${sign[@]}" --entitlements "$APP_ENT" "$APP"

codesign --verify --deep --strict --verbose=2 "$APP"
codesign -d --entitlements - --xml "$APP" | plutil -p - | grep -q "app-sandbox" || { echo "Errore: manca la sandbox" >&2; exit 1; }

if [ "$MODE" = "local-test" ]; then
    mkdir -p "$OUT"
    rm -rf "$OUT/ESCO Docs.app"
    ditto "$APP" "$OUT/ESCO Docs.app"
    echo "Bundle in sandbox per le prove: $OUT/ESCO Docs.app ($MAS_VERSION build $MAS_BUILD)"
    exit 0
fi

# 5. pacchetto per App Store Connect: installa in /Applications, firmato con il certificato dell'installatore
rm -f "$OUT"
productbuild --component "$APP" /Applications --sign "$INSTALLER_IDENTITY" --keychain "$KEYCHAIN" "$OUT"
pkgutil --check-signature "$OUT"

if [ -n "${ASC_KEY_ID:-}" ] && [ -n "${ASC_ISSUER_ID:-}" ]; then
    xcrun altool --validate-app -f "$OUT" -t macos --apiKey "$ASC_KEY_ID" --apiIssuer "$ASC_ISSUER_ID"
else
    echo "Niente ASC_KEY_ID/ASC_ISSUER_ID: il .pkg non è stato controllato con App Store Connect (lo si fa con Transporter)."
fi
echo "Pacchetto per il Mac App Store: $OUT ($MAS_VERSION build $MAS_BUILD)"
shasum -a 256 "$OUT"
