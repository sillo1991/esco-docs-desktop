// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

// Versione del Mac App Store (src/gui/macsandbox.*): segnalibri delle cartelle scelte dall'utente, radice di
// sincronizzazione dentro la cartella scelta, lunghezza dei percorsi dei socket.

#include "gui/macsandbox.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace OCC;
using namespace OCC::MacSandbox;
using namespace Qt::Literals::StringLiterals;

class TestMacSandbox : public QObject
{
    Q_OBJECT

    QTemporaryDir _dir;

    std::unique_ptr<QSettings> settingsFile(const QString &name) { return std::make_unique<QSettings>(_dir.filePath(name), QSettings::IniFormat); }

private Q_SLOTS:
    void testSavedBookmarkSurvivesReopening()
    {
        {
            auto settings = settingsFile(u"reopen.ini"_s);
            BookmarkStore(settings.get()).save(u"/Users/test/ESCO Docs"_s, QByteArrayLiteral("\x01\x02bookmark"));
        }
        auto settings = settingsFile(u"reopen.ini"_s);
        QCOMPARE(BookmarkStore(settings.get()).entries().value(u"/Users/test/ESCO Docs"_s), QByteArrayLiteral("\x01\x02bookmark"));
    }

    void testSaveReplacesTheSameFolder()
    {
        auto settings = settingsFile(u"replace.ini"_s);
        BookmarkStore store(settings.get());
        store.save(u"/Users/test/ESCO Docs"_s, "old");
        store.save(u"/Users/test/ESCO Docs/"_s, "new");
        QCOMPARE(store.entries(), (QMap<QString, QByteArray>{{u"/Users/test/ESCO Docs"_s, "new"}}));
    }

    void testRemoveForgetsTheFolder()
    {
        auto settings = settingsFile(u"remove.ini"_s);
        BookmarkStore store(settings.get());
        store.save(u"/Users/test/A"_s, "a");
        store.save(u"/Users/test/B"_s, "b");
        store.remove(u"/Users/test/A"_s);
        QCOMPARE(store.entries().keys(), QStringList{u"/Users/test/B"_s});
    }

    void testCoveringFolderFindsTheChosenParent()
    {
        auto settings = settingsFile(u"cover.ini"_s);
        BookmarkStore store(settings.get());
        store.save(u"/Users/test"_s, "home");
        QCOMPARE(store.coveringFolder(u"/Users/test/ESCO Docs/Progetti"_s), u"/Users/test"_s);
    }

    void testCoveringFolderAcceptsTheFolderItself()
    {
        auto settings = settingsFile(u"cover-self.ini"_s);
        BookmarkStore store(settings.get());
        store.save(u"/Users/test/ESCO Docs"_s, "root");
        QCOMPARE(store.coveringFolder(u"/Users/test/ESCO Docs"_s), u"/Users/test/ESCO Docs"_s);
    }

    void testCoveringFolderRejectsASiblingWithTheSamePrefix()
    {
        auto settings = settingsFile(u"sibling.ini"_s);
        BookmarkStore store(settings.get());
        store.save(u"/Users/test/ESCO Docs"_s, "root");
        QVERIFY(store.coveringFolder(u"/Users/test/ESCO Docs 2"_s).isEmpty());
    }

    void testSyncRootIsTheEmptyChosenFolder()
    {
        QTemporaryDir empty;
        QCOMPARE(syncRootInside(empty.path(), u"ESCO Docs"_s), QDir::cleanPath(empty.path()));
    }

    void testSyncRootIsInsideANonEmptyChosenFolder()
    {
        QTemporaryDir home;
        QVERIFY(QDir(home.path()).mkdir(u"Documents"_s));
        QCOMPARE(syncRootInside(home.path(), u"ESCO Docs"_s), QDir::cleanPath(home.path() + u"/ESCO Docs"_s));
    }

    void testSyncRootIsAnExistingFolderWithTheAppName()
    {
        QTemporaryDir home;
        const QString existing = home.filePath(u"ESCO Docs"_s);
        QVERIFY(QDir().mkpath(existing + u"/Progetti"_s));
        QCOMPARE(syncRootInside(existing, u"ESCO Docs"_s), QDir::cleanPath(existing));
    }

    void testSocketPathOf103BytesFits() { QVERIFY(unixSocketPathFits(QString(103, u'a'))); }

    void testSocketPathOf104BytesDoesNotFit() { QVERIFY(!unixSocketPathFits(QString(104, u'a'))); }

    void testSocketPathCountsUtf8Bytes()
    {
        // «è» occupa due byte: 52 caratteri sono 104 byte
        QVERIFY(!unixSocketPathFits(QString(52, u'è')));
    }

#ifdef Q_OS_MACOS
    void testBookmarkRoundTripResolvesTheSameFolder()
    {
        QTemporaryDir folder;
        const QByteArray bookmark = createBookmark(folder.path());
        QCOMPARE(QFileInfo(resolveAndStartAccess(bookmark).path).canonicalFilePath(), QFileInfo(folder.path()).canonicalFilePath());
    }

    void testBookmarkOfAMissingFolderIsEmpty() { QVERIFY(createBookmark(_dir.filePath(u"missing/folder"_s)).isEmpty()); }

    void testRealHomeIsTheUserHomeOutsideTheSandbox() { QCOMPARE(realHomePath(), QDir::homePath()); }
#endif
};

QTEST_GUILESS_MAIN(TestMacSandbox)
#include "testmacsandbox.moc"
