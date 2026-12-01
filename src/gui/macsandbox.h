// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#pragma once

#include "gui/opencloudguilib.h"

#include <QByteArray>
#include <QMap>
#include <QString>

class QSettings;

namespace OCC::MacSandbox {

/**
 * Cartelle scelte dall'utente nella versione del Mac App Store (BUILD_FOR_APP_STORE).
 *
 * In sandbox il programma può usare fuori dal suo contenitore solo le cartelle che l'utente ha scelto nella finestra
 * di sistema (NSOpenPanel). Per riaverle all'avvio successivo serve un segnalibro con ambito di sicurezza
 * (security-scoped bookmark): qui si tengono i segnalibri, uno per cartella, nelle impostazioni del programma.
 * La parte senza macOS (salvataggio e ricerca della cartella che copre un percorso) si prova nei test.
 */
class OPENCLOUD_GUI_EXPORT BookmarkStore
{
public:
    explicit BookmarkStore(QSettings *settings);

    void save(const QString &folder, const QByteArray &bookmark);
    void remove(const QString &folder);
    QMap<QString, QByteArray> entries() const;

    /// la cartella salvata che contiene path (o è path), vuota se nessuna
    QString coveringFolder(const QString &path) const;

private:
    QSettings *_settings;
};

/**
 * La radice di sincronizzazione dentro la cartella scelta: la cartella stessa se è vuota o si chiama già come il
 * programma, altrimenti una sottocartella con il nome del programma (scegliendo la cartella Inizio si ottiene
 * ~/ESCO Docs, come nella versione fuori dal Mac App Store).
 */
OPENCLOUD_GUI_EXPORT QString syncRootInside(const QString &chosen, const QString &appName);

/// Il percorso di un socket Unix deve stare in sockaddr_un.sun_path (104 byte sul Mac, zero finale compreso).
OPENCLOUD_GUI_EXPORT bool unixSocketPathFits(const QString &path);

#ifdef Q_OS_MACOS
/// vero se il programma gira nella sandbox di macOS
OPENCLOUD_GUI_EXPORT bool isSandboxed();

/// la cartella Inizio vera dell'utente; in sandbox QDir::homePath() è quella del contenitore
OPENCLOUD_GUI_EXPORT QString realHomePath();

/// segnalibro con ambito di sicurezza per una cartella a cui il programma ha accesso adesso; vuoto se non riesce
OPENCLOUD_GUI_EXPORT QByteArray createBookmark(const QString &folder, QString *error = nullptr);

struct ResolvedBookmark
{
    QString path;
    bool isStale = false;
};
/// risolve il segnalibro e apre l'accesso alla cartella per tutta la sessione; path vuoto se non riesce
OPENCLOUD_GUI_EXPORT ResolvedBookmark resolveAndStartAccess(const QByteArray &bookmark, QString *error = nullptr);

/// all'avvio, prima di caricare le cartelle: riapre l'accesso a ogni cartella salvata e rinnova i segnalibri vecchi
OPENCLOUD_GUI_EXPORT void restoreFolderAccess();

/// ricorda la cartella appena scelta dall'utente nella finestra di sistema
OPENCLOUD_GUI_EXPORT bool rememberChosenFolder(const QString &folder, QString *error = nullptr);

/// vero se la cartella è dentro una cartella scelta dall'utente nella finestra di sistema
OPENCLOUD_GUI_EXPORT bool isUserChosenFolder(const QString &path);

/// mostra il file nel Finder (in sandbox non si può lanciare /usr/bin/open)
OPENCLOUD_GUI_EXPORT void revealInFinder(const QString &path);

/// estensione del Finder: vero se l'utente l'ha attivata nelle Impostazioni di Sistema
OPENCLOUD_GUI_EXPORT bool isFinderExtensionEnabled();
OPENCLOUD_GUI_EXPORT void showFinderExtensionSettings();
#endif

} // namespace OCC::MacSandbox
