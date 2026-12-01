/*
 * Copyright (C) by Daniel Molkentin <danimo@owncloud.com>
 * Copyright (C) by Erik Verbruggen <erik@verbruggen.consulting>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * for more details.
 */

#include "application.h"
#include "guiutility.h"

#include "libsync/theme.h"

#include <QProcess>

#ifdef BUILD_FOR_APP_STORE
#include "accountmanager.h"
#include "configfile.h"
#include "gui/macsandbox.h"

#include <QMessageBox>
#include <QPushButton>
#endif

#import <Foundation/NSBundle.h>

namespace OCC {

void Utility::startShellIntegration()
{
#ifdef BUILD_FOR_APP_STORE
    // in sandbox non si lancia pluginkit: l'estensione installata dal Mac App Store la registra macOS, ma la
    // attiva solo l'utente. Glielo si chiede una volta sola, con il pulsante che apre le Impostazioni giuste.
    if (MacSandbox::isFinderExtensionEnabled()) {
        qCInfo(lcGuiUtility) << "Finder extension enabled";
        return;
    }
    if (AccountManager::instance()->accounts().isEmpty()) {
        // prima l'account: Application::addNewAccount richiama questa funzione alla fine della procedura guidata
        return;
    }
    auto settings = ConfigFile::makeQSettingsPointer();
    const auto askedKey = QStringLiteral("MacSandbox/finderExtensionAsked");
    if (settings->value(askedKey, false).toBool()) {
        qCInfo(lcGuiUtility) << "Finder extension disabled, user already asked";
        return;
    }
    settings->setValue(askedKey, true);
    auto *box = new QMessageBox(
        QMessageBox::Information, Theme::instance()->appNameGUI(), QObject::tr("Attiva l'estensione di ESCO Docs per il Finder"), QMessageBox::NoButton);
    box->setInformativeText(QObject::tr("Con l'estensione il Finder mostra lo stato di sincronizzazione dei file e la voce «Apri in SolGest» nel menu "
                                        "del tasto destro. Si attiva in Impostazioni di Sistema → Generali → Elementi login ed estensioni."));
    auto *open = box->addButton(QObject::tr("Apri Impostazioni"), QMessageBox::AcceptRole);
    box->addButton(QObject::tr("Non ora"), QMessageBox::RejectRole);
    box->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(box, &QMessageBox::buttonClicked, box, [open](QAbstractButton *clicked) {
        if (clicked == open) {
            MacSandbox::showFinderExtensionSettings();
        }
    });
    box->open();
#else
    QString bundlePath = QUrl::fromNSURL([NSBundle mainBundle].bundleURL).path();

    auto _system = [](const QString &cmd, const QStringList &args) {
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(cmd, args);
        if (!process.waitForFinished()) {
            qCWarning(lcGuiUtility) << "Failed to load shell extension:" << cmd << args.join(QLatin1Char(' ')) << process.errorString();
        } else {
            qCInfo(lcGuiUtility) << (process.exitCode() != 0 ? "Failed to load" : "Loaded") << "shell extension:" << cmd << args.join(QLatin1Char(' '))
                                 << process.readAll();
        }
    };

    // Add it again. This was needed for Mojave to trigger a load.
    _system(QStringLiteral("pluginkit"), {QStringLiteral("-a"), QStringLiteral("%1Contents/PlugIns/FinderSyncExt.appex/").arg(bundlePath)});

    // Tell Finder to use the Extension (checking it from System Preferences -> Extensions)
    _system(QStringLiteral("pluginkit"),
        {QStringLiteral("-e"), QStringLiteral("use"), QStringLiteral("-i"), Theme::instance()->orgDomainName() + QStringLiteral(".FinderSyncExt")});
#endif
}

QString Utility::socketApiSocketPath()
{
    // This must match the code signing Team setting of the extension
    // Example for developer builds (with ad-hoc signing identity): "" "eu.opencloud.desktop" ".socketApi"
    // Example for official signed packages: "9B5WD74GWJ." "eu.opencloud.desktop" ".socketApi"
    return QStringLiteral("%1%2.socketApi").arg(QStringLiteral(SOCKETAPI_TEAM_IDENTIFIER_PREFIX), Theme::instance()->orgDomainName());
}

bool Utility::isInstalledByStore()
{
    return false;
}

} // namespace OCC
