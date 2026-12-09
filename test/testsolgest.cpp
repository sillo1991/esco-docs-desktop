// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

// Regole di ESCO Docs per le cartelle di SolGest (src/gui/solgest/solgestspaces.cpp) e spostamento di
// una cartella di sincronizzazione senza perdere il registro locale (FolderMan::relocateFolder).

#include "account.h"
#include "accountstate.h"
#include "folderman.h"
#include "gui/solgest/solgestreport.h"
#include "gui/solgest/solgestspaces.h"
#include "libsync/filesystem.h"
#include "testutils/testutils.h"
#include "theme.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using namespace OCC;
using namespace OCC::Solgest;
using namespace Qt::Literals::StringLiterals;

namespace {
SpacesInfo sampleInfo(bool canPlan, bool canManageFolders)
{
    const auto json = QJsonDocument::fromJson(R"({
        "projects": [{ "plant_id": 6, "code": "ESC-0006", "name": "ESC-0006-Arpaia Energia 2017", "space": "s-arpaia", "access": "write" }],
        "future_projects": [{ "plant_id": 14, "code": "ESC-0014", "name": "ESC-0014-Nola", "space": "s-nola", "access": "write" }],
        "folders": [{ "id": 3, "name": "Amministrazione", "space": "s-amm", "access": "read" }],
        "can_manage_folders": false,
        "can_plan": false
    })")
                          .object();
    auto info = SpacesInfo::fromJson(json);
    info.canPlan = canPlan;
    info.canManageFolders = canManageFolders;
    return info;
}

bool writeFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write("ESCO") == 4;
}

OpenCloudSpaceState listedSpace(bool trashed)
{
    return OpenCloudSpaceState{true, true, trashed};
}

OpenCloudSpaceState missingSpace(bool listValid)
{
    return OpenCloudSpaceState{listValid, false, false};
}

// registro locale finto: i file elencati sono «sincronizzati» con la dimensione e la data che hanno ora
JournalLookup journalOf(const QString &root, const QStringList &synced, const QStringList &virtualFiles = {})
{
    QHash<QString, JournalEntry> entries;
    for (const auto &relative : synced) {
        const QString path = root + '/'_L1 + relative;
        entries.insert(relative, JournalEntry{false, false, QFileInfo(path).size(), static_cast<qint64>(FileSystem::getModTime(path))});
    }
    for (const auto &relative : virtualFiles) {
        entries.insert(relative, JournalEntry{false, true, 999, 1});
    }
    return [entries](const QString &relative) -> std::optional<JournalEntry> {
        const auto it = entries.constFind(relative);
        return it == entries.cend() ? std::nullopt : std::optional<JournalEntry>(it.value());
    };
}

QString makeTree(const QTemporaryDir &dir)
{
    const QString root = QDir(dir.path()).canonicalPath();
    QDir().mkpath(root + u"/Foto"_s);
    writeFile(root + u"/offerta.pdf"_s);
    writeFile(root + u"/Foto/tetto.jpg"_s);
    writeFile(root + u"/.sync_journal.db"_s);
    writeFile(root + u"/Desktop.ini"_s);
    return root;
}

FolderReport folderReport(const QString &space, SyncResult::Status status, int errors = 0, qint64 pending = 0)
{
    FolderReport r;
    r.spaceId = space;
    r.status = status;
    r.errors = errors;
    r.pending = pending;
    return r;
}

const DeviceInfo sampleDevice{u"6f1c1d0e-8a7b-4c2d-9e3f-1a2b3c4d5e6f"_s, u"UFFICIO-PC"_s, u"4.0.0.6"_s, u"Windows 11"_s};
}

class TestSolgest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (Theme::instance()->projectSpacePrefix().isEmpty()) {
            QSKIP("Il marchio non definisce un prefisso per gli spazi di progetto");
        }
    }

    void testFutureProjectIsRead() { QCOMPARE(sampleInfo(true, false).entry(u"s-nola"_s)->kind, SpaceKind::FutureProject); }

    void testProjectKeepsThePlant() { QCOMPARE(sampleInfo(true, false).entry(u"s-arpaia"_s)->plantId, 6); }

    void testFolderKeepsItsId() { QCOMPARE(sampleInfo(true, false).entry(u"s-amm"_s)->folderId, 3); }

    void testFolderAccessIsRead() { QCOMPARE(sampleInfo(true, false).entry(u"s-amm"_s)->writable, false); }

    void testPermissionsAreRead()
    {
        const auto info = SpacesInfo::fromJson(QJsonObject{{u"can_plan"_s, true}, {u"can_manage_folders"_s, true}});
        QCOMPARE(info.canPlan && info.canManageFolders, true);
    }

    void testFutureSpaceGoesToFutureProjects()
    {
        QCOMPARE(groupForSpace(u"s-nola"_s, u"ESC-0014-Nola"_s, sampleInfo(true, false)), std::optional(Group::FutureProjects));
    }

    void testPublishedSpaceGoesToProjects()
    {
        QCOMPARE(groupForSpace(u"s-arpaia"_s, u"ESC-0006-Arpaia Energia 2017"_s, sampleInfo(true, false)), std::optional(Group::Projects));
    }

    void testFreeFolderGoesToTheRoot() { QCOMPARE(groupForSpace(u"s-amm"_s, u"Amministrazione"_s, sampleInfo(true, false)), std::optional(Group::Root)); }

    void testUnknownProjectSpaceWaits() { QCOMPARE(groupForSpace(u"s-nuovo"_s, u"ESC-0015-Nuovo"_s, sampleInfo(true, false)), std::nullopt); }

    void testUnknownOtherSpaceGoesToTheRoot()
    {
        QCOMPARE(groupForSpace(u"s-shares"_s, u"Condivisioni"_s, sampleInfo(true, false)), std::optional(Group::Root));
    }

    void testWithoutTheApiThePrefixDecides() { QCOMPARE(groupForSpace(u"s-nola"_s, u"ESC-0014-Nola"_s, std::nullopt), std::optional(Group::Projects)); }

    void testGroupFoldersSitInTheSyncRoot()
    {
        QCOMPARE(groupPath(u"C:/Users/a/ESCO Docs"_s, Group::FutureProjects), u"C:/Users/a/ESCO Docs/"_s + Theme::instance()->futureProjectSpacesFolderName());
    }

    void testParentFolderIsRecognised()
    {
        QCOMPARE(groupOfParent(u"/home/a/ESCO Docs"_s, u"/home/a/ESCO Docs/"_s + Theme::instance()->projectSpacesFolderName()), std::optional(Group::Projects));
    }

    void testOtherParentIsNoGroup() { QCOMPARE(groupOfParent(u"/home/a/ESCO Docs"_s, u"/home/a/Documenti"_s), std::nullopt); }

    void testNewFolderInFutureProjectsCreatesAProject()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, true, u"Nola nuova"_s, sampleInfo(true, false)), LocalAction::CreateFutureProject);
    }

    void testNewFolderInFutureProjectsNeedsThePermission()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, true, u"Nola nuova"_s, sampleInfo(false, false)), LocalAction::RefuseNoPlanPermission);
    }

    void testNewFolderInTheRootOfTheAdminCreatesAFolder()
    {
        QCOMPARE(actionForNewItem(Group::Root, true, u"Commerciale"_s, sampleInfo(false, true)), LocalAction::CreateRootFolder);
    }

    void testNewFolderInTheRootNeedsTheAdmin()
    {
        QCOMPARE(actionForNewItem(Group::Root, true, u"Commerciale"_s, sampleInfo(true, false)), LocalAction::RefuseNoFolderPermission);
    }

    void testNewFolderInProjectsOfAPlannerCreatesAFutureProject()
    {
        QCOMPARE(actionForNewItem(Group::Projects, true, u"prova michele"_s, sampleInfo(true, false)), LocalAction::CreateFutureProject);
    }

    void testNewFolderInProjectsIsRefusedWithoutThePlanPermission()
    {
        QCOMPARE(actionForNewItem(Group::Projects, true, u"Impianto nuovo"_s, sampleInfo(false, true)), LocalAction::RefuseInProjects);
    }

    void testDefaultNameInProjectsWaitsForTheRealOne()
    {
        QCOMPARE(actionForNewItem(Group::Projects, true, u"Nuova cartella"_s, sampleInfo(true, false)), LocalAction::WaitForName);
    }

    void testProjectCodeNameInProjectsIsReserved()
    {
        QCOMPARE(actionForNewItem(Group::Projects, true, u"ESC-0099 prova"_s, sampleInfo(true, false)), LocalAction::RefuseReservedName);
    }

    void testFutureProjectRequestHasOnlyTheName() { QCOMPARE(futureProjectRequest(u" prova michele "_s), QJsonObject({{u"name"_s, u"prova michele"_s}})); }

    void testCreatedProjectGivesTheServerName()
    {
        const QJsonObject body{{u"plant_id"_s, 14}, {u"code"_s, u"ESC-0014"_s}, {u"name"_s, u"ESC-0014-Prova michele"_s}};
        QCOMPARE(createdFolderName(201, body), std::optional(u"ESC-0014-Prova michele"_s));
    }

    void testRefusedProjectGivesNoName()
    {
        const QJsonObject body{{u"error"_s, u"conflict"_s}, {u"message"_s, u"Nome già usato"_s}};
        QCOMPARE(createdFolderName(409, body), std::nullopt);
    }

    void testFolderFromProjectsGoesToFutureProjectsWithItsFiles()
    {
        QTemporaryDir dir;
        const QString from = groupPath(dir.path(), Group::Projects) + u"/prova michele"_s;
        const QString futureDir = groupPath(dir.path(), Group::FutureProjects);
        QVERIFY(QDir().mkpath(from + u"/Foto"_s) && QDir().mkpath(futureDir) && writeFile(from + u"/Foto/tetto.jpg"_s));

        moveToServerName(from, futureDir, u"ESC-0014-Prova michele"_s);

        QVERIFY(QFileInfo::exists(futureDir + u"/ESC-0014-Prova michele/Foto/tetto.jpg"_s));
    }

    void testTakenNameIsReported()
    {
        QTemporaryDir dir;
        const QString from = groupPath(dir.path(), Group::Projects) + u"/prova michele"_s;
        const QString futureDir = groupPath(dir.path(), Group::FutureProjects);
        QVERIFY(QDir().mkpath(from) && QDir().mkpath(futureDir + u"/ESC-0014-Prova michele"_s));

        QCOMPARE(moveToServerName(from, futureDir, u"ESC-0014-Prova michele"_s), MoveResult::TargetExists);
    }

    void testTakenNameLeavesTheFolderWithItsFiles()
    {
        QTemporaryDir dir;
        const QString from = groupPath(dir.path(), Group::Projects) + u"/prova michele"_s;
        const QString futureDir = groupPath(dir.path(), Group::FutureProjects);
        QVERIFY(QDir().mkpath(from) && QDir().mkpath(futureDir + u"/ESC-0014-Prova michele"_s) && writeFile(from + u"/offerta.pdf"_s));

        moveToServerName(from, futureDir, u"ESC-0014-Prova michele"_s);

        QVERIFY(QFileInfo::exists(from + u"/offerta.pdf"_s));
    }

    void testServerNameRenamesInPlace()
    {
        QTemporaryDir dir;
        const QString futureDir = groupPath(dir.path(), Group::FutureProjects);
        QVERIFY(QDir().mkpath(futureDir + u"/Nola nuova"_s) && writeFile(futureDir + u"/Nola nuova/offerta.pdf"_s));

        moveToServerName(futureDir + u"/Nola nuova"_s, futureDir, u"ESC-0015-Nola nuova"_s);

        QVERIFY(QFileInfo::exists(futureDir + u"/ESC-0015-Nola nuova/offerta.pdf"_s));
    }

    void testFileInAGroupIsRefused()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, false, u"offerta.pdf"_s, sampleInfo(true, true)), LocalAction::RefuseFile);
    }

    void testDefaultNameWaitsForTheRealOne()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, true, u"Nuova cartella (2)"_s, sampleInfo(true, false)), LocalAction::WaitForName);
    }

    void testProjectCodeNameIsReserved()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, true, u"ESC-0099 prova"_s, sampleInfo(true, false)), LocalAction::RefuseReservedName);
    }

    void testFolderNamedLikeItsSpaceWaitsForTheSpace()
    {
        QCOMPARE(actionForNewItem(Group::FutureProjects, true, u"ESC-0014-Nola"_s, sampleInfo(true, false)), LocalAction::WaitForSpace);
    }

    void testFreeFolderNamedLikeItsSpaceWaitsForTheSpace()
    {
        QCOMPARE(actionForNewItem(Group::Root, true, u"Amministrazione"_s, sampleInfo(false, true)), LocalAction::WaitForSpace);
    }

    void testFinderDefaultNameIsRecognised() { QVERIFY(isDefaultFolderName(u"untitled folder 3"_s)); }

    void testRealNameIsNotADefaultName() { QVERIFY(!isDefaultFolderName(u"Nuova sede Nola"_s)); }

    void testDesktopIniIsIgnored() { QVERIFY(isIgnoredEntry(u"Desktop.ini"_s)); }

    void testOfficeTemporaryFileIsIgnored() { QVERIFY(isIgnoredEntry(u"~$offerta.docx"_s)); }

    void testNormalFolderIsNotIgnored() { QVERIFY(!isIgnoredEntry(u"Contratti"_s)); }

    void testProjectFolderOpensThePlantPage()
    {
        const auto info = sampleInfo(true, false);
        const auto *e = info.entry(u"s-arpaia"_s);
        QCOMPARE(siteUrl(QUrl(u"https://solgest.example.it"_s), *e, u"/"_s), QUrl(u"https://solgest.example.it/impianti/6"_s));
    }

    void testSubfolderOpensTheDocumentsPage()
    {
        const auto info = sampleInfo(true, false);
        const auto *e = info.entry(u"s-arpaia"_s);
        const QUrl url = siteUrl(QUrl(u"https://solgest.example.it"_s), *e, u"/Foto cantiere"_s);
        QCOMPARE(url.toString(QUrl::FullyEncoded), u"https://solgest.example.it/documenti?spazio=s-arpaia&percorso=/Foto%20cantiere"_s);
    }

    void testFreeFolderOpensTheDocumentsPage()
    {
        const auto info = sampleInfo(true, false);
        const auto *e = info.entry(u"s-amm"_s);
        QCOMPARE(
            siteUrl(QUrl(u"https://solgest.example.it"_s), *e, u"/"_s).toString(QUrl::FullyEncoded), u"https://solgest.example.it/documenti?spazio=s-amm"_s);
    }

    // --- Cartella degli spazi rinominati o spostati di gruppo ---------------------------------------------

    static QString root() { return QDir::cleanPath(QDir::tempPath() + u"/ESCO Docs"_s); }

    void testRenamedSpaceGetsServerName()
    {
        QCOMPARE(wantedFolderPath(root(), root() + u"/Contratti"_s, Group::Root, u"Contratti 2026"_s), std::optional(root() + u"/Contratti 2026"_s));
    }

    void testSameNameStaysPut() { QCOMPARE(wantedFolderPath(root(), root() + u"/Contratti"_s, Group::Root, u"Contratti"_s), std::nullopt); }

    void testCaseOnlyChangeStaysPut()
    {
        if (Utility::fsCaseSensitivity() == Qt::CaseSensitive) {
            QSKIP("solo su Windows e Mac");
        }
        QCOMPARE(wantedFolderPath(root(), root() + u"/Contratti"_s, Group::Root, u"contratti"_s), std::nullopt);
    }

    void testPublishedProjectMovesToProjects()
    {
        const QString from = groupPath(root(), Group::FutureProjects) + u"/ESC-0020-Nola"_s;
        QCOMPARE(wantedFolderPath(root(), from, Group::Projects, u"ESC-0020-Nola"_s), std::optional(groupPath(root(), Group::Projects) + u"/ESC-0020-Nola"_s));
    }

    void testInvalidServerNameKeepsLocalName()
    {
        const QString from = groupPath(root(), Group::FutureProjects) + u"/ESC-0021-Gissi"_s;
        QCOMPARE(wantedFolderPath(root(), from, Group::Projects, u"ESC-0021-Gissi: nuovo"_s),
            std::optional(groupPath(root(), Group::Projects) + u"/ESC-0021-Gissi"_s));
    }

    void testInvalidServerNameInSameGroupStaysPut()
    {
        QCOMPARE(wantedFolderPath(root(), root() + u"/Contratti"_s, Group::Root, u"Contratti."_s), std::nullopt);
    }

    void testFolderOutsideGroupsStaysPut()
    {
        QCOMPARE(wantedFolderPath(root(), QDir::cleanPath(QDir::tempPath() + u"/Altro/Contratti"_s), Group::Root, u"Contratti 2026"_s), std::nullopt);
    }

    void testUnknownGroupStaysPut() { QCOMPARE(wantedFolderPath(root(), root() + u"/Contratti"_s, std::nullopt, u"Contratti 2026"_s), std::nullopt); }

    // --- Spazi eliminati -----------------------------------------------------------------------------------

    void testTrashedSpaceIsGone() { QCOMPARE(spaceFate(u"s-nola"_s, u"ESC-0014-Nola"_s, listedSpace(true), sampleInfo(true, false)), SpaceFate::Gone); }

    void testSpaceNoLongerListedAnywhereIsGone()
    {
        QCOMPARE(spaceFate(u"s-old"_s, u"ESC-0015-Stefano"_s, missingSpace(true), sampleInfo(true, false)), SpaceFate::Gone);
    }

    void testSpaceMissingAfterAFailedReadIsKept()
    {
        QCOMPARE(spaceFate(u"s-old"_s, u"ESC-0015-Stefano"_s, missingSpace(false), sampleInfo(true, false)), SpaceFate::Keep);
    }

    void testSpaceMissingInOpenCloudButListedBySolgestIsKept()
    {
        QCOMPARE(spaceFate(u"s-nola"_s, u"ESC-0014-Nola"_s, missingSpace(true), sampleInfo(true, false)), SpaceFate::Keep);
    }

    void testActiveProjectListedBySolgestIsKept()
    {
        QCOMPARE(spaceFate(u"s-arpaia"_s, u"ESC-0006-Arpaia Energia 2017"_s, listedSpace(false), sampleInfo(true, false)), SpaceFate::Keep);
    }

    void testActiveProjectNoLongerInSolgestIsGone()
    {
        QCOMPARE(spaceFate(u"s-old"_s, u"ESC-0015-Stefano"_s, listedSpace(false), sampleInfo(true, false)), SpaceFate::Gone);
    }

    void testActiveProjectWithoutSolgestAnswerIsKept()
    {
        QCOMPARE(spaceFate(u"s-old"_s, u"ESC-0015-Stefano"_s, listedSpace(false), std::nullopt), SpaceFate::Keep);
    }

    void testSharesNotInSolgestAreKept()
    {
        QCOMPARE(
            spaceFate(u"a0ca6a90-a365-4782-871e-d44447bbc668$a0ca6a90"_s, u"Condivisioni"_s, listedSpace(false), sampleInfo(true, false)), SpaceFate::Keep);
    }

    void testGoneWithSolgestAnswerIsCertain() { QVERIFY(goneIsCertain(missingSpace(true), sampleInfo(true, false))); }

    void testTrashedSpaceIsCertainWithoutSolgest() { QVERIFY(goneIsCertain(listedSpace(true), std::nullopt)); }

    void testMissingOnlyInOpenCloudNeedsConfirmation() { QVERIFY(!goneIsCertain(missingSpace(true), std::nullopt)); }

    void testFolderNameComesFromSolgest()
    {
        QCOMPARE(serverFolderName(u"s-amm"_s, u"Amministrazione vecchia"_s, sampleInfo(true, false)), u"Amministrazione"_s);
    }

    void testFolderNameFallsBackToOpenCloud() { QCOMPARE(serverFolderName(u"s-altro"_s, u"Condivisioni"_s, sampleInfo(true, false)), u"Condivisioni"_s); }

    void testFolderNameWithoutSolgestAnswerIsOpenClouds() { QCOMPARE(serverFolderName(u"s-amm"_s, u"Amministrazione"_s, std::nullopt), u"Amministrazione"_s); }

    void testUnchangedFilesAreNotLocalChanges()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        QVERIFY(localChanges(root, journalOf(root, {u"offerta.pdf"_s, u"Foto/tetto.jpg"_s})).isEmpty());
    }

    void testFileUnknownToTheJournalIsALocalChange()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        QCOMPARE(localChanges(root, journalOf(root, {u"offerta.pdf"_s})), QStringList{u"Foto/tetto.jpg"_s});
    }

    void testFileWithAnotherSizeIsALocalChange()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        const auto journal = journalOf(root, {u"offerta.pdf"_s, u"Foto/tetto.jpg"_s});
        QFile f(root + u"/offerta.pdf"_s);
        QVERIFY(f.open(QIODevice::Append) && f.write("modificato") > 0);
        f.close();
        QCOMPARE(localChanges(root, journal), QStringList{u"offerta.pdf"_s});
    }

    void testOnDemandFileIsNotALocalChange()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        QVERIFY(localChanges(root, journalOf(root, {u"offerta.pdf"_s}, {u"Foto/tetto.jpg"_s})).isEmpty());
    }

    void testUnsyncedAreaIsNextToTheSyncRoot()
    {
        // percorso assoluto sul sistema dove gira il test: «C:/…» sul Mac sarebbe relativo
        const QString home = QDir::cleanPath(QDir::tempPath());
        QCOMPARE(unsyncedArea(home + u"/ESCO Docs"_s), home + u"/ESCO Docs - Elementi non sincronizzati"_s);
    }

    void testMovedFilesKeepTheirSubfolder()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        const QString target = QDir(dir.path()).canonicalPath() + u"/salvati"_s;
        QVERIFY(moveFilesTo(root, {u"Foto/tetto.jpg"_s}, target).isEmpty());
        QVERIFY(QFileInfo::exists(target + u"/Foto/tetto.jpg"_s));
    }

    void testMoveNeverOverwrites()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        const QString target = QDir(dir.path()).canonicalPath() + u"/salvati"_s;
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(target + u"/offerta.pdf"_s));
        QVERIFY(moveFilesTo(root, {u"offerta.pdf"_s}, target).isEmpty());
        QVERIFY(QFileInfo::exists(target + u"/offerta (2).pdf"_s));
    }

    void testMissingFileIsReportedAsNotMoved()
    {
        QTemporaryDir dir;
        const QString root = makeTree(dir);
        QCOMPARE(moveFilesTo(root, {u"sparito.pdf"_s}, root + u"/salvati"_s), QStringList{u"sparito.pdf"_s});
    }

    // --- Rapporto di sincronizzazione ------------------------------------------------------------------------

    void testDisconnectedIsOffline() { QCOMPARE(overallState(false, {folderReport(u"a"_s, SyncResult::Success)}), OverallState::Offline); }

    void testErrorItemsMeanErrors()
    {
        QCOMPARE(overallState(true, {folderReport(u"a"_s, SyncResult::Problem, 2), folderReport(u"b"_s, SyncResult::SyncRunning)}), OverallState::Errors);
    }

    void testFolderErrorMeansErrors() { QCOMPARE(overallState(true, {folderReport(u"a"_s, SyncResult::Error)}), OverallState::Errors); }

    void testRunningSyncMeansSyncing()
    {
        QCOMPARE(overallState(true, {folderReport(u"a"_s, SyncResult::Success), folderReport(u"b"_s, SyncResult::SyncRunning, 0, 4)}), OverallState::Syncing);
    }

    void testAllPausedMeansPaused()
    {
        auto f = folderReport(u"a"_s, SyncResult::Paused);
        f.paused = true;
        QCOMPARE(overallState(true, {f}), OverallState::Paused);
    }

    void testSuccessMeansUpToDate() { QCOMPARE(overallState(true, {folderReport(u"a"_s, SyncResult::Success)}), OverallState::UpToDate); }

    void testReportListsOnlySpacesWithSomethingToSay()
    {
        const auto report =
            buildReport(sampleDevice, true, {folderReport(u"ok"_s, SyncResult::Success), folderReport(u"run"_s, SyncResult::SyncRunning, 0, 3)});
        const QJsonArray expected{QJsonObject{{u"space"_s, u"run"_s}, {u"pending"_s, 3}}};
        QCOMPARE(report.value("spaces"_L1).toArray(), expected);
    }

    void testReportTotalsPendingAndErrors()
    {
        const auto report = buildReport(sampleDevice, true,
            {folderReport(u"a"_s, SyncResult::Problem, 2), folderReport(u"b"_s, SyncResult::Error), folderReport(u"c"_s, SyncResult::SyncRunning, 0, 5)});
        QCOMPARE(QList<qint64>({report.value("pending"_L1).toInteger(), report.value("errors"_L1).toInteger()}), QList<qint64>({5, 3}));
    }

    void testReportKeepsAtMostThreeErrorNamesPerSpace()
    {
        auto f = folderReport(u"a"_s, SyncResult::Problem, 5);
        f.errorFiles = {u"1.pdf"_s, u"2.pdf"_s, u"3.pdf"_s, u"4.pdf"_s, u"5.pdf"_s};
        const auto report = buildReport(sampleDevice, true, {f});
        QCOMPARE(report.value("spaces"_L1).toArray().at(0).toObject().value("error_files"_L1).toArray().size(), maxErrorFilesPerSpace);
    }

    void testReportKeepsAtMostTenErrorNamesInAll()
    {
        QList<FolderReport> folders;
        for (int i = 0; i < 5; ++i) {
            auto f = folderReport(u"s%1"_s.arg(i), SyncResult::Problem, 3);
            f.errorFiles = {u"a.pdf"_s, u"b.pdf"_s, u"c.pdf"_s};
            folders.append(f);
        }
        int names = 0;
        for (const auto &space : buildReport(sampleDevice, true, folders).value("spaces"_L1).toArray()) {
            names += space.toObject().value("error_files"_L1).toArray().size();
        }
        QCOMPARE(names, maxErrorFiles);
    }

    void testReportHasTheLatestSuccessfulSync()
    {
        auto a = folderReport(u"a"_s, SyncResult::Success);
        a.lastSuccess = QDateTime(QDate(2026, 12, 1), QTime(13, 2), QTimeZone::UTC);
        auto b = folderReport(u"b"_s, SyncResult::Success);
        b.lastSuccess = QDateTime(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
        QCOMPARE(buildReport(sampleDevice, true, {a, b}).value("last_sync_at"_L1).toString(), u"2026-12-01T13:02:00Z"_s);
    }

    void testReportCarriesTheDevice()
    {
        const auto report = buildReport(sampleDevice, true, {});
        QCOMPARE(QStringList({report.value("device_id"_L1).toString(), report.value("name"_L1).toString(), report.value("state"_L1).toString()}),
            QStringList({sampleDevice.deviceId, u"UFFICIO-PC"_s, u"up_to_date"_s}));
    }

    void testSignatureIgnoresTheSyncTime()
    {
        auto a = folderReport(u"a"_s, SyncResult::Success);
        a.lastSuccess = QDateTime::currentDateTimeUtc();
        auto b = a;
        b.lastSuccess = a.lastSuccess.addSecs(60);
        QCOMPARE(reportSignature(buildReport(sampleDevice, true, {a})), reportSignature(buildReport(sampleDevice, true, {b})));
    }

    void testSignatureChangesWithTheState()
    {
        QVERIFY(reportSignature(buildReport(sampleDevice, true, {folderReport(u"a"_s, SyncResult::Success)}))
            != reportSignature(buildReport(sampleDevice, true, {folderReport(u"a"_s, SyncResult::Error)})));
    }

    void testFirstReportWaitsForTheDebounce() { QCOMPARE(ReportThrottle().delayFor(1000, "x"), ReportThrottle::debounceMs); }

    void testChangedReportWaitsForTheMinimumInterval()
    {
        ReportThrottle t;
        t.sent(0, "x");
        QCOMPARE(t.delayFor(10 * 1000, "y"), ReportThrottle::minIntervalMs - 10 * 1000);
    }

    void testChangedReportAfterTheIntervalGoesNow()
    {
        ReportThrottle t;
        t.sent(0, "x");
        QCOMPARE(t.delayFor(ReportThrottle::minIntervalMs + 1, "y"), 0);
    }

    void testSameReportWaitsForTheHeartbeat()
    {
        ReportThrottle t;
        t.sent(0, "x");
        QCOMPARE(t.delayFor(60 * 1000, "x"), ReportThrottle::heartbeatMs - 60 * 1000);
    }

    void testRelocatedFolderKeepsItsJournal()
    {
        auto dir = TestUtils::createTempDir();
        QVERIFY(dir.isValid());
        const QString root = QDir(dir.path()).canonicalPath();
        const QString from = groupPath(root, Group::FutureProjects) + u"/ESC-0014-Nola"_s;
        const QString to = groupPath(root, Group::Projects) + u"/ESC-0014-Nola"_s;
        QVERIFY(QDir().mkpath(from));
        QVERIFY(QDir().mkpath(groupPath(root, Group::Projects)));

        auto *folderman = TestUtils::folderMan();
        auto account = TestUtils::createDummyAccount();
        auto *folder = folderman->addFolder(account.get(), TestUtils::createDummyFolderDefinition(account->account(), from));
        QVERIFY(folder);
        // un elemento nel registro locale: dopo lo spostamento deve esserci ancora (niente da riscaricare)
        QVERIFY(folder->journalDb()->setFileRecord(SyncJournalFileRecord::fromSyncFileItem(TestUtils::dummyItem(u"documento.pdf"_s))));

        auto *moved = folderman->relocateFolder(folder, to, true);
        QVERIFY(moved);
        QVERIFY(moved->journalDb()->getFileRecord(u"documento.pdf"_s).isValid());
        folderman->removeFolder(moved);
    }
};

QTEST_GUILESS_MAIN(TestSolgest)
#include "testsolgest.moc"
