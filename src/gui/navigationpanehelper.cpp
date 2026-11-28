// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>
// SPDX-FileCopyrightText: Jocelyn Turcotte <jturcotte@woboq.com>

#include "gui/navigationpanehelper.h"
#include "gui/accountmanager.h"
#include "gui/accountstate.h"
#include "libsync/theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QUuid>

#include <shlobj.h>

using namespace OCC;
using namespace Qt::Literals::StringLiterals;

Q_LOGGING_CATEGORY(lcNavPane, "gui.folder.navigationpane", QtInfoMsg)

void OCC::NavigationPaneHelper::removeLegacyCloudStorageRegistry()
{
    // TODO: remove in upcoming version, originally removed in 3.0
    // Start by looking at every registered namespace extension for the sidebar, and look for an "ApplicationName" value
    // that matches ours when we saved.

    auto removeGroup = [](const QString &key) {
        qCDebug(lcNavPane) << u"Removing" << key;
        QSettings settings(key, QSettings::NativeFormat);
        settings.remove(QString());
    };

    const auto groupKey = uR"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace)"_s;
    QSettings explorerNamespaceRegistry(groupKey, QSettings::NativeFormat);
    for (auto &clsi : explorerNamespaceRegistry.childGroups()) {
        const auto key = uR"(%1\%2)"_s.arg(groupKey, clsi);
        if (explorerNamespaceRegistry.value(uR"(%1\ApplicationName)"_s.arg(key)).toString() != Theme::instance()->appNameGUI()) {
            continue;
        }
        Q_ASSERT(!QUuid::fromString(clsi).isNull());
        removeGroup(key);
        removeGroup(QStringLiteral(R"(HKEY_CURRENT_USER\Software\Classes\CLSID\%1)").arg(clsi));
        removeGroup(QStringLiteral(R"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel\%1)").arg(clsi));
    }
}

namespace {
// NOTE: metodo documentato da Microsoft per mettere una cartella nel pannello di navigazione:
// https://learn.microsoft.com/windows/win32/shell/integrate-cloud-storage
const auto namespaceKeyC = uR"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Desktop\NameSpace)"_s;
const auto newStartPanelKeyC = uR"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel)"_s;
const auto clsidKeyC = uR"(HKEY_CURRENT_USER\Software\Classes\CLSID)"_s;
// spazio dei nomi fisso per ricavare dal UUID dell'account un CLSID stabile
const QUuid clsidNamespaceC{u"{6b7e3f2a-5d41-4c8e-9a1f-e5c0d4b2a913}"_s};

QString ownEntriesKey()
{
    // elenco delle voci create da noi; il disinstallatore lo usa per toglierle
    return uR"(HKEY_CURRENT_USER\Software\%1\%2\NavigationPane)"_s.arg(Theme::instance()->vendor(), Theme::instance()->appNameGUI());
}

QString clsidForAccount(const QUuid &accountUuid)
{
    return QUuid::createUuidV5(clsidNamespaceC, accountUuid.toString()).toString(QUuid::WithBraces).toUpper();
}

void removeEntry(const QString &clsid)
{
    qCInfo(lcNavPane) << u"Removing navigation pane entry" << clsid;
    QSettings(uR"(%1\%2)"_s.arg(clsidKeyC, clsid), QSettings::NativeFormat).remove(QString());
    QSettings(uR"(%1\%2)"_s.arg(namespaceKeyC, clsid), QSettings::NativeFormat).remove(QString());
    QSettings(newStartPanelKeyC, QSettings::NativeFormat).remove(clsid);
    QSettings(ownEntriesKey(), QSettings::NativeFormat).remove(clsid);
}

void writeEntry(const QString &clsid, const QString &title, const QString &targetFolder)
{
    qCInfo(lcNavPane) << u"Writing navigation pane entry" << clsid << title << targetFolder;
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());

    QSettings clsidSettings(uR"(%1\%2)"_s.arg(clsidKeyC, clsid), QSettings::NativeFormat);
    clsidSettings.setValue(u"Default"_s, title);
    clsidSettings.setValue(u"System.IsPinnedToNameSpaceTree"_s, 1);
    clsidSettings.setValue(u"SortOrderIndex"_s, 0x42);
    clsidSettings.setValue(u"DefaultIcon/Default"_s, u"%1,0"_s.arg(exe));
    clsidSettings.setValue(u"InProcServer32/Default"_s, uR"(%1\system32\shell32.dll)"_s.arg(qEnvironmentVariable("SystemRoot", uR"(C:\Windows)"_s)));
    clsidSettings.setValue(u"Instance/CLSID"_s, u"{0E5AAE11-A475-4c5b-AB00-C66DE400274E}"_s);
    clsidSettings.setValue(u"Instance/InitPropertyBag/Attributes"_s, 0x11);
    clsidSettings.setValue(u"Instance/InitPropertyBag/TargetFolderPath"_s, QDir::toNativeSeparators(targetFolder));
    clsidSettings.setValue(u"ShellFolder/FolderValueFlags"_s, 0x28);
    clsidSettings.setValue(u"ShellFolder/Attributes"_s, 0xF080004D);

    QSettings(uR"(%1\%2)"_s.arg(namespaceKeyC, clsid), QSettings::NativeFormat).setValue(u"Default"_s, title);
    QSettings(newStartPanelKeyC, QSettings::NativeFormat).setValue(clsid, 1);
    QSettings(ownEntriesKey(), QSettings::NativeFormat).setValue(u"%1/Default"_s.arg(clsid), QDir::toNativeSeparators(targetFolder));
}
}

void OCC::NavigationPaneHelper::updateNavigationPane()
{
    const auto accounts = AccountManager::instance()->accounts();
    QStringList wanted;
    for (const auto &accountState : accounts) {
        const auto account = accountState->account();
        if (!account->hasDefaultSyncRoot()) {
            continue;
        }
        const QString clsid = clsidForAccount(account->uuid());
        const QString title =
            accounts.size() == 1 ? Theme::instance()->appNameGUI() : u"%1 - %2"_s.arg(Theme::instance()->appNameGUI(), account->davDisplayName());
        writeEntry(clsid, title, account->defaultSyncRoot());
        wanted.append(clsid);
    }

    // voci di account non più presenti
    for (const auto &clsid : QSettings(ownEntriesKey(), QSettings::NativeFormat).childGroups()) {
        if (!wanted.contains(clsid, Qt::CaseInsensitive)) {
            removeEntry(clsid);
        }
    }

    // le voci che Windows crea per le sync root degli spazi le nasconde già il plugin cfapi alla registrazione;
    // qui si ripete per sicurezza, nel caso Windows le abbia scritte dopo
    const QString ourSyncRootPrefix = Theme::instance()->appName() + QLatin1Char('!');
    QSettings namespaceSettings(namespaceKeyC, QSettings::NativeFormat);
    for (const auto &clsid : namespaceSettings.childGroups()) {
        if (namespaceSettings.value(u"%1/Default"_s.arg(clsid)).toString().startsWith(ourSyncRootPrefix)) {
            QSettings(uR"(%1\%2)"_s.arg(clsidKeyC, clsid), QSettings::NativeFormat).setValue(u"System.IsPinnedToNameSpaceTree"_s, 0);
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}
