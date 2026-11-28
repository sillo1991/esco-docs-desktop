# Marchio ESCO Docs, basato su OpenCloud Desktop.
# NOTE: APPLICATION_SHORTNAME è senza spazi perché finisce in identificatori tecnici
# (cartella delle impostazioni, portachiavi, ID delle sync root di Windows, pacchetto CMake);
# il nome mostrato e la cartella di sincronizzazione usano APPLICATION_NAME.
set( APPLICATION_NAME       "ESCO Docs")
set( APPLICATION_SHORTNAME  "ESCODocs" )
set( APPLICATION_EXECUTABLE "escodocs" )
set( APPLICATION_VENDOR     "ESCO Energia" )
# i file delle icone mantengono il nome originale (src/resources/theme/*/opencloud-icon*)
set( APPLICATION_ICON_NAME  "opencloud" )
set( APPLICATION_REV_DOMAIN "it.ipernova.escodocs" )

# server predefinito: la procedura guidata non chiede l'indirizzo
# (si può ancora sostituire dal registro, HKLM\Software\<vendor>\<nome>\Wizard\ServerUrl)
set( APPLICATION_SERVER_URL "https://solgest.casasilletti.uk" )

# gli spazi il cui nome inizia con questo prefisso vanno in <radice>\Progetti\<spazio>
set( APPLICATION_PROJECT_SPACE_PREFIX  "ESC-" )
set( APPLICATION_PROJECT_SPACES_FOLDER "Progetti" )
# i progetti futuri (non ancora pubblicati in SolGest) vanno in <radice>\Progetti futuri\<spazio>;
# quale spazio è futuro lo dice l'API di SolGest (GET /api/docs/spaces), vedi src/gui/solgest/
set( APPLICATION_FUTURE_PROJECT_SPACES_FOLDER "Progetti futuri" )

# per ora nessun controllo degli aggiornamenti (vedi README)
set( WITH_UPDATE_NOTIFICATION OFF )

if(BETA_CHANNEL_BUILD)
    set( APPLICATION_NAME       "${APPLICATION_NAME} Beta")
    set( APPLICATION_SHORTNAME  "${APPLICATION_SHORTNAME}Beta" )
    set( APPLICATION_EXECUTABLE "${APPLICATION_EXECUTABLE}_beta" )
    set( APPLICATION_VENDOR     "${APPLICATION_VENDOR} Beta" )
    set( APPLICATION_REV_DOMAIN "${APPLICATION_REV_DOMAIN}.beta" )
endif()
# TODO: re enable once we got icons
#set( MAC_INSTALLER_BACKGROUND_FILE "${CMAKE_SOURCE_DIR}/admin/osx/installer-background.png")

set( THEME_CLASS            "OpenCloudTheme" )

set( THEME_INCLUDE          "opencloudtheme.h" )

option( WITH_CRASHREPORTER "Build crashreporter" OFF )
