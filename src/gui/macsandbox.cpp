// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/macsandbox.h"

#include "common/filesystembase.h"

#include <QDir>
#include <QSettings>

#include <sys/un.h>

namespace {
// i percorsi contengono «/», che QSettings non ammette nelle chiavi: si salva un elenco di coppie
auto groupC()
{
    return QStringLiteral("MacSandbox/Bookmarks");
}
auto folderC()
{
    return QStringLiteral("folder");
}
auto bookmarkC()
{
    return QStringLiteral("bookmark");
}

QString normalized(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}
}

namespace OCC::MacSandbox {

BookmarkStore::BookmarkStore(QSettings *settings)
    : _settings(settings)
{
}

QMap<QString, QByteArray> BookmarkStore::entries() const
{
    QMap<QString, QByteArray> out;
    const int size = _settings->beginReadArray(groupC());
    for (int i = 0; i < size; ++i) {
        _settings->setArrayIndex(i);
        out.insert(_settings->value(folderC()).toString(), _settings->value(bookmarkC()).toByteArray());
    }
    _settings->endArray();
    return out;
}

static void writeAll(QSettings *settings, const QMap<QString, QByteArray> &all)
{
    settings->remove(groupC());
    settings->beginWriteArray(groupC(), static_cast<int>(all.size()));
    int i = 0;
    for (auto it = all.cbegin(); it != all.cend(); ++it, ++i) {
        settings->setArrayIndex(i);
        settings->setValue(folderC(), it.key());
        settings->setValue(bookmarkC(), it.value());
    }
    settings->endArray();
    settings->sync();
}

void BookmarkStore::save(const QString &folder, const QByteArray &bookmark)
{
    auto all = entries();
    all.insert(normalized(folder), bookmark);
    writeAll(_settings, all);
}

void BookmarkStore::remove(const QString &folder)
{
    auto all = entries();
    if (all.remove(normalized(folder)) > 0) {
        writeAll(_settings, all);
    }
}

QString BookmarkStore::coveringFolder(const QString &path) const
{
    const QString wanted = normalized(path);
    const auto all = entries();
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (!it.key().isEmpty() && FileSystem::isChildPathOf(wanted, it.key())) {
            return it.key();
        }
    }
    return {};
}

QString syncRootInside(const QString &chosen, const QString &appName)
{
    const QDir dir(chosen);
    if (dir.dirName() == appName || dir.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        return normalized(chosen);
    }
    return normalized(dir.filePath(appName));
}

bool unixSocketPathFits(const QString &path)
{
    return static_cast<size_t>(path.toUtf8().size()) < sizeof(sockaddr_un::sun_path);
}

} // namespace OCC::MacSandbox
