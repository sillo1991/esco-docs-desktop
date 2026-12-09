// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/solgest/solgestspaces.h"

#include "libsync/common/utility.h"
#include "libsync/filesystem.h"
#include "libsync/theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUrlQuery>

using namespace Qt::Literals::StringLiterals;

namespace OCC::Solgest {

namespace {
    void readProjects(const QJsonArray &list, SpaceKind kind, QHash<QString, SpaceEntry> &out)
    {
        for (const auto &value : list) {
            const auto o = value.toObject();
            SpaceEntry e;
            e.spaceId = o.value("space"_L1).toString();
            if (e.spaceId.isEmpty()) {
                continue;
            }
            e.kind = kind;
            e.plantId = o.value("plant_id"_L1).toInt();
            e.name = o.value("name"_L1).toString();
            e.writable = o.value("access"_L1).toString() == "write"_L1;
            out.insert(e.spaceId, e);
        }
    }

    Qt::CaseSensitivity pathCase()
    {
        return Utility::fsCaseSensitivity();
    }
}

SpacesInfo SpacesInfo::fromJson(const QJsonObject &json)
{
    SpacesInfo info;
    info.canPlan = json.value("can_plan"_L1).toBool();
    info.canManageFolders = json.value("can_manage_folders"_L1).toBool();
    readProjects(json.value("projects"_L1).toArray(), SpaceKind::Project, info.bySpace);
    readProjects(json.value("future_projects"_L1).toArray(), SpaceKind::FutureProject, info.bySpace);
    for (const auto &value : json.value("folders"_L1).toArray()) {
        const auto o = value.toObject();
        SpaceEntry e;
        e.spaceId = o.value("space"_L1).toString();
        if (e.spaceId.isEmpty()) {
            continue;
        }
        e.kind = SpaceKind::Folder;
        e.folderId = o.value("id"_L1).toInt();
        e.name = o.value("name"_L1).toString();
        e.writable = o.value("access"_L1).toString() == "write"_L1;
        info.bySpace.insert(e.spaceId, e);
    }
    return info;
}

const SpaceEntry *SpacesInfo::entry(const QString &spaceId) const
{
    const auto it = bySpace.constFind(spaceId);
    return it == bySpace.cend() ? nullptr : &it.value();
}

const SpaceEntry *SpacesInfo::entryByName(Group group, const QString &name) const
{
    for (const auto &e : bySpace) {
        if (groupForKind(e.kind) == group && e.name.compare(name, pathCase()) == 0) {
            return &e;
        }
    }
    return nullptr;
}

QString groupPath(const QString &syncRoot, Group group)
{
    switch (group) {
    case Group::Root:
        return QDir::cleanPath(syncRoot);
    case Group::Projects:
        return QDir::cleanPath(syncRoot + '/'_L1 + Theme::instance()->projectSpacesFolderName());
    case Group::FutureProjects:
        return QDir::cleanPath(syncRoot + '/'_L1 + Theme::instance()->futureProjectSpacesFolderName());
    }
    Q_UNREACHABLE();
}

Group groupForKind(SpaceKind kind)
{
    switch (kind) {
    case SpaceKind::Project:
        return Group::Projects;
    case SpaceKind::FutureProject:
        return Group::FutureProjects;
    case SpaceKind::Folder:
        return Group::Root;
    }
    Q_UNREACHABLE();
}

std::optional<Group> groupForSpace(const QString &spaceId, const QString &spaceName, const std::optional<SpacesInfo> &info)
{
    const QString prefix = Theme::instance()->projectSpacePrefix();
    const bool hasPrefix = !prefix.isEmpty() && spaceName.startsWith(prefix, Qt::CaseSensitive);
    if (!info.has_value()) {
        return hasPrefix ? Group::Projects : Group::Root;
    }
    if (const auto *e = info->entry(spaceId)) {
        return groupForKind(e->kind);
    }
    if (hasPrefix) {
        return std::nullopt;
    }
    return Group::Root;
}

bool samePath(const QString &a, const QString &b)
{
    return QDir::cleanPath(a).compare(QDir::cleanPath(b), pathCase()) == 0;
}

std::optional<Group> groupOfParent(const QString &syncRoot, const QString &parentPath)
{
    for (const auto g : {Group::Root, Group::Projects, Group::FutureProjects}) {
        if (samePath(groupPath(syncRoot, g), parentPath)) {
            return g;
        }
    }
    return std::nullopt;
}

std::optional<QString> wantedFolderPath(const QString &syncRoot, const QString &currentPath, std::optional<Group> wanted, const QString &serverName)
{
    const QFileInfo current(QDir::cleanPath(currentPath));
    if (!wanted || !groupOfParent(syncRoot, current.absolutePath())) {
        return std::nullopt;
    }
    // nomi che Esplora file o il Finder non accettano: si tiene il nome locale e si sposta solo di gruppo
    static const QRegularExpression invalid(uR"([<>:"/\\|?*\x00-\x1f])"_s);
    const bool usable = !serverName.isEmpty() && serverName == serverName.trimmed() && !serverName.endsWith('.'_L1) && !invalid.match(serverName).hasMatch();
    const QString target = groupPath(syncRoot, *wanted) + '/'_L1 + (usable ? serverName : current.fileName());
    // un cambio di sole maiuscole non si segue: su Windows e Mac sarebbe la stessa cartella
    if (samePath(target, current.filePath())) {
        return std::nullopt;
    }
    return target;
}

bool isDefaultFolderName(const QString &name)
{
    // Esplora file in italiano e in inglese, Finder in italiano e in inglese, con l'eventuale « (2)» o « 2»
    static const QRegularExpression re(
        uR"(^(nuova cartella|new folder|cartella senza titolo|untitled folder)( \(?\d+\)?)?$)"_s, QRegularExpression::CaseInsensitiveOption);
    return re.match(name.trimmed()).hasMatch();
}

bool looksLikeProjectCode(const QString &name)
{
    const QString prefix = Theme::instance()->projectSpacePrefix();
    if (prefix.isEmpty()) {
        return false;
    }
    const QString trimmed = name.trimmed();
    return trimmed.startsWith(prefix, Qt::CaseInsensitive) && trimmed.size() > prefix.size() && trimmed.at(prefix.size()).isDigit();
}

bool isIgnoredEntry(const QString &name)
{
    if (name.isEmpty() || name.startsWith('.'_L1) || name.startsWith("~$"_L1) || name.endsWith(".tmp"_L1, Qt::CaseInsensitive)) {
        return true;
    }
    static const QStringList systemNames = {u"desktop.ini"_s, u"thumbs.db"_s, u"icon\r"_s, u"$recycle.bin"_s};
    return systemNames.contains(name.toLower());
}

LocalAction actionForNewItem(Group group, bool isDir, const QString &name, const SpacesInfo &info)
{
    if (!isDir) {
        return LocalAction::RefuseFile;
    }
    if (info.entryByName(group, name)) {
        return LocalAction::WaitForSpace;
    }
    const bool allowed = group == Group::Root ? info.canManageFolders : info.canPlan;
    if (!allowed) {
        switch (group) {
        case Group::Projects:
            return LocalAction::RefuseInProjects;
        case Group::FutureProjects:
            return LocalAction::RefuseNoPlanPermission;
        case Group::Root:
            return LocalAction::RefuseNoFolderPermission;
        }
    }
    if (looksLikeProjectCode(name)) {
        return LocalAction::RefuseReservedName;
    }
    if (isDefaultFolderName(name)) {
        return LocalAction::WaitForName;
    }
    // da «Progetti» nasce un progetto futuro, mai un impianto pubblicato: la pubblicazione resta un passo a parte
    return group == Group::Root ? LocalAction::CreateRootFolder : LocalAction::CreateFutureProject;
}

QJsonObject futureProjectRequest(const QString &folderName)
{
    return QJsonObject{{u"name"_s, folderName.trimmed()}};
}

std::optional<QString> createdFolderName(int httpStatus, const QJsonObject &body)
{
    if (httpStatus != 201) {
        return std::nullopt;
    }
    return body.value("name"_L1).toString();
}

MoveResult moveToServerName(const QString &path, const QString &targetDir, const QString &serverName)
{
    const QString name = serverName.isEmpty() ? QFileInfo(QDir::cleanPath(path)).fileName() : serverName;
    const QString target = QDir::cleanPath(targetDir) + '/'_L1 + name;
    if (target == QDir::cleanPath(path)) {
        return MoveResult::Moved;
    }
    // stessa cartella con un'altra grafia (solo maiuscole) non è un conflitto: la si rinomina e basta
    if (!samePath(target, path) && QFileInfo::exists(target)) {
        return MoveResult::TargetExists;
    }
    return QDir().rename(path, target) ? MoveResult::Moved : MoveResult::Failed;
}

QUrl siteUrl(const QUrl &serverUrl, const SpaceEntry &entry, const QString &relativePath)
{
    QUrl url(serverUrl);
    const QString path = relativePath.isEmpty() ? u"/"_s : relativePath;
    const bool isProject = entry.kind != SpaceKind::Folder && entry.plantId > 0;
    if (isProject && path == "/"_L1) {
        url.setPath(u"/impianti/%1"_s.arg(entry.plantId));
        return url;
    }
    url.setPath(u"/documenti"_s);
    QUrlQuery query;
    query.addQueryItem(u"spazio"_s, QString::fromLatin1(QUrl::toPercentEncoding(entry.spaceId)));
    if (path != "/"_L1) {
        query.addQueryItem(u"percorso"_s, QString::fromLatin1(QUrl::toPercentEncoding(path, "/")));
    }
    url.setQuery(query);
    return url;
}


SpaceFate spaceFate(const QString &spaceId, const QString &folderName, const OpenCloudSpaceState &openCloud, const std::optional<SpacesInfo> &info)
{
    if (openCloud.listed && openCloud.trashed) {
        return SpaceFate::Gone;
    }
    const bool knownToSolgest = info.has_value() && info->entry(spaceId);
    if (openCloud.listValid && !openCloud.listed && !knownToSolgest) {
        return SpaceFate::Gone;
    }
    // un progetto attivo in OpenCloud ma non più in SolGest (eliminato, o l'utente non lo vede più)
    if (openCloud.listed && info.has_value() && !knownToSolgest && looksLikeProjectCode(folderName)) {
        return SpaceFate::Gone;
    }
    return SpaceFate::Keep;
}

bool goneIsCertain(const OpenCloudSpaceState &openCloud, const std::optional<SpacesInfo> &info)
{
    return (openCloud.listed && openCloud.trashed) || info.has_value();
}

QString serverFolderName(const QString &spaceId, const QString &openCloudName, const std::optional<SpacesInfo> &info)
{
    if (info.has_value()) {
        if (const auto *e = info->entry(spaceId); e && !e->name.isEmpty()) {
            return e->name;
        }
    }
    return openCloudName;
}

namespace {
    // file scritti dal client stesso nella cartella: non sono dati dell'utente
    bool isClientFile(const QString &name)
    {
        return name.startsWith(".sync_"_L1) || name.startsWith("._sync_"_L1) || name.compare(".OpenCloudSync.log"_L1, Qt::CaseInsensitive) == 0
            || name.compare("desktop.ini"_L1, Qt::CaseInsensitive) == 0 || name.compare("thumbs.db"_L1, Qt::CaseInsensitive) == 0 || name.startsWith("~$"_L1);
    }
}

QStringList localChanges(const QString &folderPath, const JournalLookup &lookup)
{
    const QDir base(folderPath);
    QStringList out;
    QDirIterator it(folderPath, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        if (isClientFile(info.fileName())) {
            continue;
        }
        const QString relative = base.relativeFilePath(info.absoluteFilePath());
        const auto entry = lookup(relative);
        if (!entry || entry->isDirectory) {
            out.append(relative);
            continue;
        }
        if (entry->isVirtual) {
            continue;
        }
        const qint64 modtime = static_cast<qint64>(FileSystem::getModTime(info.absoluteFilePath()));
        if (entry->size != info.size() || entry->modtime != modtime) {
            out.append(relative);
        }
    }
    out.sort();
    return out;
}

QString unsyncedArea(const QString &syncRoot)
{
    const QFileInfo root(QDir::cleanPath(syncRoot));
    return QDir::cleanPath(root.absolutePath() + '/'_L1 + QCoreApplication::translate("Solgest", "%1 - Elementi non sincronizzati").arg(root.fileName()));
}

QStringList moveFilesTo(const QString &folderPath, const QStringList &relativePaths, const QString &targetDir)
{
    QStringList failed;
    for (const auto &relative : relativePaths) {
        const QString from = QDir::cleanPath(folderPath + '/'_L1 + relative);
        const QFileInfo wanted(QDir::cleanPath(targetDir + '/'_L1 + relative));
        QString to = wanted.absoluteFilePath();
        for (int i = 2; QFileInfo::exists(to); ++i) {
            const QString suffix = wanted.suffix();
            const QString stem = suffix.isEmpty() ? wanted.fileName() : wanted.completeBaseName();
            to = wanted.absolutePath() + '/'_L1 + u"%1 (%2)"_s.arg(stem).arg(i) + (suffix.isEmpty() ? QString() : '.'_L1 + suffix);
        }
        if (!QDir().mkpath(wanted.absolutePath()) || !QFile::rename(from, to)) {
            failed.append(relative);
        }
    }
    return failed;
}

} // namespace OCC::Solgest
