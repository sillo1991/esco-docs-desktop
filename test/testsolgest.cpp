// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

// Regole di ESCO Docs per le cartelle di SolGest (src/gui/solgest/solgestspaces.cpp) e spostamento di
// una cartella di sincronizzazione senza perdere il registro locale (FolderMan::relocateFolder).

#include "account.h"
#include "accountstate.h"
#include "folderman.h"
#include "gui/solgest/solgestspaces.h"
#include "testutils/testutils.h"
#include "theme.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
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
