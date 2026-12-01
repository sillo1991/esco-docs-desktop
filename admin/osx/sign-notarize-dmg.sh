#!/bin/bash
# Firma ESCO Docs per il Mac (Developer ID, runtime protetto), crea il .dmg, lo notarizza e ci attacca il ticket.
#
# Uso:
#   admin/osx/sign-notarize-dmg.sh <ESCO Docs.app> <file .dmg da creare> [profilo notarytool]
#
# Variabili:
#   SIGN_IDENTITY  identità di firma (predefinita: «Developer ID Application: Ipernova srl (55MJAAFUNP)»);
#                  «-» firma ad hoc, per provare lo script senza certificato (niente notarizzazione)
#   KEYCHAIN       portachiavi con il certificato (predefinito: quello di login)
#
# Il profilo di notarytool si crea una volta sola, dal Terminale del Mac:
#   xcrun notarytool store-credentials escodocs-notary --apple-id <Apple ID> --team-id 55MJAAFUNP
# (chiede la password specifica per l'app creata su account.apple.com e la tiene nel portachiavi).
# Senza profilo lo script firma e crea il .dmg ma non lo notarizza.
set -euo pipefail

APP_IN=${1:?percorso di ESCO Docs.app}
DMG=${2:?percorso del .dmg da creare}
NOTARY_PROFILE=${3:-}
IDENTITY=${SIGN_IDENTITY:-"Developer ID Application: Ipernova srl (55MJAAFUNP)"}
KEYCHAIN=${KEYCHAIN:-"$HOME/Library/Keychains/login.keychain-db"}
HERE=$(cd "$(dirname "$0")" && pwd)

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
APP="$WORK/stage/ESCO Docs.app"
mkdir -p "$WORK/stage"
ditto "$APP_IN" "$APP"

sign=(codesign --force --sign "$IDENTITY" --options runtime)
if [ "$IDENTITY" != "-" ]; then
    sign+=(--timestamp --keychain "$KEYCHAIN")
fi

is_macho() { file -b "$1" | grep -q "Mach-O"; }

# 1. dall'interno verso l'esterno: librerie, plugin e programmi di aiuto sciolti (non quelli dentro framework ed estensione)
MAIN_EXE="$APP/Contents/MacOS/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$APP/Contents/Info.plist")"
while IFS= read -r -d '' f; do
    if [ "$f" != "$MAIN_EXE" ] && is_macho "$f"; then
        "${sign[@]}" "$f"
    fi
done < <(find "$APP/Contents" -type f -not -path "*.framework/*" -not -path "*.appex/*" -print0)

# 2. framework di Qt e delle altre librerie
while IFS= read -r -d '' fw; do
    "${sign[@]}" "$fw"
done < <(find "$APP/Contents" -type d -name "*.framework" -prune -print0)

# 3. estensione del Finder: sandbox e gruppo di app, presi dalla firma fatta da xcodebuild
APPEX="$APP/Contents/PlugIns/FinderSyncExt.appex"
if [ -d "$APPEX" ]; then
    codesign -d --entitlements "$WORK/findersync.entitlements" --xml "$APPEX"
    "${sign[@]}" --entitlements "$WORK/findersync.entitlements" "$APPEX"
fi

# 4. il programma, con il gruppo di app condiviso con l'estensione
"${sign[@]}" --entitlements "$HERE/escodocs.entitlements" "$APP"

codesign --verify --deep --strict --verbose=2 "$APP"
if [ "$IDENTITY" != "-" ]; then
    spctl --assess --type execute --verbose "$APP" || echo "spctl: atteso «Unnotarized Developer ID» finché il .dmg non è notarizzato"
fi

# 5. immagine disco con il collegamento ad Applicazioni
ln -s /Applications "$WORK/stage/Applications"
rm -f "$DMG"
hdiutil create -volname "ESCO Docs" -srcfolder "$WORK/stage" -fs HFS+ -format ULMO "$DMG"

if [ "$IDENTITY" = "-" ]; then
    echo "Firma ad hoc: niente firma del .dmg né notarizzazione."
else
    codesign --force --sign "$IDENTITY" --timestamp --keychain "$KEYCHAIN" "$DMG"
    if [ -n "$NOTARY_PROFILE" ]; then
        xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" --wait
        xcrun stapler staple "$DMG"
        xcrun stapler validate "$DMG"
        spctl --assess --type open --context context:primary-signature --verbose "$DMG"
    else
        echo "Nessun profilo notarytool: il .dmg è firmato ma non notarizzato."
    fi
fi
shasum -a 256 "$DMG"
