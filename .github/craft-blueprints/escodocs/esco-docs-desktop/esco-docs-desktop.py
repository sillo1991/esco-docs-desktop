# Ricetta Craft di ESCO Docs.
# Compila questo repository (srcDir impostato dal workflow) e crea l'installer con il marchio ESCO Docs (NSIS su Windows, .dmg sul Mac).
# Le dipendenze vengono dalle ricette di OpenCloud (craft-blueprints-opencloud) e di KDE.
import os
import re
from pathlib import Path

import info
from Blueprints.CraftPackageObject import BlueprintException, CraftPackageObject


class subinfo(info.infoclass):
    def registerOptions(self):
        self.options.dynamic.registerOption("buildNumber", "")
        self.options.dynamic.registerOption("forceAsserts", False)
        # Team ID Apple di Ipernova srl, lo stesso del certificato «Developer ID Application» che firmerà il Mac
        self.options.dynamic.registerOption("macTeamId", "55MJAAFUNP")
        # versione per il Mac App Store (sandbox, BUILD_FOR_APP_STORE); il bundle si firma poi con admin/osx/build-mas-pkg.sh
        self.options.dynamic.registerOption("appStore", False)

    def setTargets(self):
        # il sorgente arriva da srcDir; questo target serve solo a Craft
        self.svnTargets["esco-docs"] = "https://github.com/sillo1991/esco-docs.git|esco-docs"
        self.defaultTarget = "esco-docs"

        self.description = "ESCO Docs"
        self.displayName = "ESCO Docs"
        self.webpage = "https://esco.ipernova.uk"

    def setDependencies(self):
        self.buildDependencies["craft/craft-blueprints-opencloud"] = None
        self.buildDependencies["dev-utils/cmake"] = None
        self.buildDependencies["kde/frameworks/extra-cmake-modules"] = None

        self.runtimeDependencies["opencloud/libre-graph-api-cpp-qt-client"] = None
        self.runtimeDependencies["libs/zlib"] = None
        self.runtimeDependencies["libs/sqlite"] = None
        if CraftCore.compiler.platform.isWindows:
            self.runtimeDependencies["dev-utils/snoretoast"] = None

        self.runtimeDependencies["libs/qt/qtbase"] = None
        self.runtimeDependencies["libs/qt/qttranslations"] = None
        self.runtimeDependencies["libs/qt/qtsvg"] = None
        self.runtimeDependencies["libs/qt/qtimageformats"] = None
        self.runtimeDependencies["libs/qt/qtdeclarative"] = None
        if CraftCore.compiler.platform.isLinux:
            self.runtimeDependencies["libs/qt/qtwayland"] = None

        self.runtimeDependencies["qt-libs/qtkeychain"] = None
        self.runtimeDependencies["libs/kdsingleapplication"] = None


from Package.CMakePackageBase import *


class Package(CMakePackageBase):
    APPLICATION_EXECUTABLE = "escodocs"
    MAC_APP_NAME = "ESCO Docs.app"

    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.subinfo.options.fetch.checkoutSubmodules = True
        # niente controllo né aggiornamento automatico in questa prima versione (vedi README)
        self.subinfo.options.configure.args += ["-DWITH_UPDATE_NOTIFICATION=OFF", "-DWITH_AUTO_UPDATER=OFF", "-DBETA_CHANNEL_BUILD=OFF"]
        if self.subinfo.options.dynamic.forceAsserts:
            self.subinfo.options.configure.args += ["-DFORCE_ASSERTS=ON"]
        if self.subinfo.options.dynamic.buildNumber:
            self.subinfo.options.configure.args += [f"-DMIRALL_VERSION_BUILD={self.subinfo.options.dynamic.buildNumber}"]
        if CraftCore.compiler.platform.isMacOS and self.subinfo.options.dynamic.macTeamId:
            # il gruppo di app condiviso con l'estensione del Finder (socket di «Apri in SolGest» e delle icone)
            # deve iniziare con il Team ID del certificato Developer ID, altrimenti la sandbox lo nega
            self.subinfo.options.configure.args += [f"-DSOCKETAPI_TEAM_IDENTIFIER_PREFIX={self.subinfo.options.dynamic.macTeamId}."]
        if CraftCore.compiler.platform.isMacOS:
            self.subinfo.options.configure.args += [f"-DBUILD_FOR_APP_STORE={'ON' if self.subinfo.options.dynamic.appStore else 'OFF'}"]

    def buildNumber(self):
        if self.subinfo.options.dynamic.buildNumber:
            return self.subinfo.options.dynamic.buildNumber
        return super().buildNumber()

    def escoDocsVersion(self) -> str:
        text = (self.sourceDir() / "VERSION.cmake").read_text(encoding="utf-8")

        def number(name):
            return re.search(rf"set\(\s*{name}\s+(\d+)\s*\)", text).group(1)

        version = ".".join(number(n) for n in ("MIRALL_VERSION_MAJOR", "MIRALL_VERSION_MINOR", "MIRALL_VERSION_PATCH"))
        if self.subinfo.options.dynamic.buildNumber:
            version += f".{self.subinfo.options.dynamic.buildNumber}"
        return version

    def silentNsisTemplate(self) -> Path:
        """Copia del modello NSIS di Craft in cui ogni MessageBox ha una risposta per l'installazione silenziosa.

        Il Microsoft Store installa con /S e non ammette finestre: senza /SD un errore (copia o esecuzione
        del disinstallatore precedente, Windows a 32 bit) aprirebbe comunque una finestra e bloccherebbe
        l'installazione. Con /SD IDOK la finestra si salta e Abort chiude con codice di uscita 2.
        Il modello si legge da Craft a ogni pacchetto, così gli aggiornamenti di Craft arrivano lo stesso.
        """
        import Packager.NullsoftInstallerPackager as nsisPackager

        original = Path(nsisPackager.__file__).parent / "Nsis" / "NullsoftInstaller.nsi"
        text = original.read_text(encoding="utf-8")
        # MessageBox <opzioni> [\ a capo] "testo" senza /SD subito dopo; nel testo le virgolette sono $\"
        pattern = re.compile(r'(MessageBox\s+[A-Z_|]+\s+(?:\\\s*\n\s*)?"(?:\$\\"|\$(?!\\")|[^"$])*")(?!\s*/SD)')
        patched, count = pattern.subn(r"\1 /SD IDOK", text)
        left = [line for line in patched.splitlines() if "MessageBox" in line and "/SD" not in line and not line.rstrip().endswith("\\")]
        if count == 0 or left:
            raise BlueprintException(f"modello NSIS di Craft cambiato, MessageBox senza /SD: {left}", self.package)
        target = Path(self.workDir()) / "escodocs-installer.nsi"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(patched, encoding="utf-8")
        CraftCore.log.info(f"Modello NSIS per l'installazione silenziosa: {count} MessageBox con /SD IDOK in {target}")
        return target

    def createPackage(self):
        if CraftCore.compiler.platform.isWindows:
            self.scriptname = self.silentNsisTemplate()

        upstream = CraftPackageObject.get("opencloud/opencloud-desktop")
        if upstream and upstream.source:
            # stesso elenco di file da escludere della ricetta originale
            self.blacklist_file.append(str(Path(upstream.source).parent / "blacklist.txt"))

        self.defines["appname"] = "ESCO Docs"
        self.defines["productname"] = "ESCO Docs"
        self.defines["display_name"] = "ESCO Docs"
        self.defines["company"] = "ESCO Energia"
        self.defines["desktopFile"] = self.APPLICATION_EXECUTABLE
        self.defines["version"] = self.escoDocsVersion()
        self.defines["license"] = str(self.sourceDir() / "COPYING")

        exePath = Path(f"bin/{self.APPLICATION_EXECUTABLE}{CraftCore.compiler.platform.executableSuffix}")
        self.defines["shortcuts"] = [
            {
                "name": "ESCO Docs",
                "target": str(exePath),
                "description": "ESCO Docs",
                "appId": "it.ipernova.escodocs",
            }
        ]
        # l'icona generata da ecm_add_app_icon mantiene il nome dei file sorgente (APPLICATION_ICON_NAME)
        self.defines["icon"] = self.buildDir() / "src/gui/opencloud.ico"
        # alla disinstallazione si tolgono le voci «ESCO Docs» del pannello di navigazione di Esplora file,
        # elencate dal programma in HKCU\Software\ESCO Energia\ESCO Docs\NavigationPane
        self.defines["un_sections"] = r"""
Section "un.ESCODocsNavigationPane"
  StrCpy $R1 "Software\ESCO Energia\ESCO Docs\NavigationPane"
  navpane_loop:
    EnumRegKey $R0 HKCU "$R1" 0
    StrCmp $R0 "" navpane_done
    DeleteRegKey HKCU "Software\Classes\CLSID\$R0"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace\$R0"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel" "$R0"
    DeleteRegKey HKCU "$R1\$R0"
    Goto navpane_loop
  navpane_done:
  DeleteRegKey HKCU "$R1"
  ; «Apri in SolGest» nel menu del tasto destro, gestore di copia e cartelle protette (SolgestOrganizer)
  DeleteRegKey HKCU "Software\Classes\Directory\shell\ESCODocs.OpenInSolgest"
  DeleteRegKey HKCU "Software\Classes\Directory\shellex\CopyHookHandlers\ESCODocs"
  DeleteRegKey HKCU "Software\Classes\CLSID\{8E5C3F4A-2B7D-4E61-9C1A-5D3F7B2E9A41}"
  DeleteRegKey HKCU "Software\ESCO Energia\ESCO Docs\Protected"
  RMDir /r /REBOOTOK "$LOCALAPPDATA\ESCO Energia\ESCO Docs\copyhook"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
"""

        if CraftCore.compiler.platform.isMacOS:
            # il bundle compilato si chiama ESCODocs.app (APPLICATION_SHORTNAME); nel Finder e in Applicazioni
            # deve leggersi «ESCO Docs»: preArchive lo rinomina, il nome dell'eseguibile dentro resta ESCODocs
            self.defines["apppath"] = f"Applications/KDE/{self.MAC_APP_NAME}"
            self.defines["setupname"] = self.packageDestinationDir() / f"ESCO_Docs-{self.escoDocsVersion()}-macos-{os.uname().machine}"

        self.addExecutableFilter(rf"(bin|libexec)/(?!({self.APPLICATION_EXECUTABLE}|snoretoast)).*")
        self.ignoredPackages += ["binary/mysql"]
        if not CraftCore.compiler.platform.isLinux:
            self.ignoredPackages += ["libs/dbus"]
        return super().createPackage()

    def preArchive(self):
        if CraftCore.compiler.platform.isMacOS:
            built = Path(self.archiveDir()) / "Applications/KDE/ESCODocs.app"
            if built.exists():
                built.rename(built.with_name(self.MAC_APP_NAME))
        return super().preArchive()
