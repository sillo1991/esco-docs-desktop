// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/macsandbox.h"

#include "common/filesystembase.h"
#include "configfile.h"

#include <QDir>
#include <QLoggingCategory>
#include <QUrl>

#import <AppKit/AppKit.h>
#import <FinderSync/FinderSync.h>
#import <Foundation/Foundation.h>

#include <pwd.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcMacSandbox, "gui.macsandbox", QtInfoMsg)

namespace OCC::MacSandbox {

bool isSandboxed()
{
    return qEnvironmentVariableIsSet("APP_SANDBOX_CONTAINER_ID");
}

QString realHomePath()
{
    if (const passwd *pw = getpwuid(getuid()); pw && pw->pw_dir) {
        return QString::fromUtf8(pw->pw_dir);
    }
    return QDir::homePath();
}

QByteArray createBookmark(const QString &folder, QString *error)
{
    @autoreleasepool {
        NSError *nsError = nil;
        NSURL *url = [NSURL fileURLWithPath:folder.toNSString() isDirectory:YES];
        NSData *data = [url bookmarkDataWithOptions:NSURLBookmarkCreationWithSecurityScope includingResourceValuesForKeys:nil relativeToURL:nil error:&nsError];
        if (!data) {
            if (error) {
                *error = QString::fromNSString(nsError.localizedDescription);
            }
            return {};
        }
        return QByteArray::fromNSData(data);
    }
}

ResolvedBookmark resolveAndStartAccess(const QByteArray &bookmark, QString *error)
{
    @autoreleasepool {
        NSError *nsError = nil;
        BOOL isStale = NO;
        NSURL *url = [NSURL URLByResolvingBookmarkData:bookmark.toNSData()
                                               options:NSURLBookmarkResolutionWithSecurityScope
                                         relativeToURL:nil
                                   bookmarkDataIsStale:&isStale
                                                 error:&nsError];
        if (!url) {
            if (error) {
                *error = QString::fromNSString(nsError.localizedDescription);
            }
            return {};
        }
        // l'accesso resta aperto fino all'uscita: le cartelle si sincronizzano per tutta la sessione,
        // quindi non si chiama mai stopAccessingSecurityScopedResource
        if (![url startAccessingSecurityScopedResource]) {
            if (error) {
                *error = QStringLiteral("startAccessingSecurityScopedResource failed");
            }
            return {};
        }
        return {QDir::cleanPath(QString::fromNSString(url.path)), static_cast<bool>(isStale)};
    }
}

void restoreFolderAccess()
{
    auto settings = ConfigFile::makeQSettingsPointer();
    BookmarkStore store(settings.get());
    const auto all = store.entries();
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        QString error;
        const auto resolved = resolveAndStartAccess(it.value(), &error);
        if (resolved.path.isEmpty()) {
            // la cartella non c'è più o il segnalibro non vale: la si richiederà all'utente
            qCWarning(lcMacSandbox) << "Cannot restore access to" << it.key() << error;
            continue;
        }
        qCInfo(lcMacSandbox) << "Access restored to" << resolved.path << (resolved.isStale ? "(stale bookmark, renewed)" : "");
        if (resolved.isStale || resolved.path != it.key()) {
            const QByteArray fresh = createBookmark(resolved.path, &error);
            if (fresh.isEmpty()) {
                qCWarning(lcMacSandbox) << "Cannot renew bookmark for" << resolved.path << error;
                continue;
            }
            if (resolved.path != it.key()) {
                store.remove(it.key());
            }
            store.save(resolved.path, fresh);
        }
    }
}

bool rememberChosenFolder(const QString &folder, QString *error)
{
    const QByteArray bookmark = createBookmark(folder, error);
    if (bookmark.isEmpty()) {
        return false;
    }
    auto settings = ConfigFile::makeQSettingsPointer();
    BookmarkStore(settings.get()).save(folder, bookmark);
    return true;
}

bool isUserChosenFolder(const QString &path)
{
    if (path.isEmpty()) {
        return false;
    }
    auto settings = ConfigFile::makeQSettingsPointer();
    return !BookmarkStore(settings.get()).coveringFolder(path).isEmpty();
}

void revealInFinder(const QString &path)
{
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:path.toNSString()];
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];
    }
}

bool isFinderExtensionEnabled()
{
    return FIFinderSyncController.extensionEnabled;
}

void showFinderExtensionSettings()
{
    [FIFinderSyncController showExtensionManagementInterface];
}

} // namespace OCC::MacSandbox
