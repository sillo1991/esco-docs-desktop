// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

// Aggiornamento immediato dagli eventi di OpenCloud (src/gui/solgest/solgestlive.cpp): lettura dello stream SSE,
// classificazione degli eventi, raggruppamento delle raffiche e attesa prima di riconnettersi.

#include "gui/solgest/solgestlive.h"

#include <QtTest>

using namespace OCC;
using namespace OCC::Solgest;
using namespace Qt::Literals::StringLiterals;

namespace {
QList<SseEvent> parseAll(const QByteArray &stream)
{
    SseParser parser;
    return parser.feed(stream);
}

// lo stesso stream consegnato un byte alla volta, come il peggiore dei pacchetti di rete
QList<SseEvent> parseByteByByte(const QByteArray &stream)
{
    SseParser parser;
    QList<SseEvent> out;
    for (const char c : stream) {
        out.append(parser.feed(QByteArray(1, c)));
    }
    return out;
}

const QByteArray trashed = "event: item-trashed\ndata: {\"itemid\":\"st$sp!it\",\"spaceid\":\"st$sp\",\"initiatorid\":\"x\"}\n\n";
}

class TestSolgestLive : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testEventTypeIsRead() { QCOMPARE(parseAll(trashed).value(0).type, u"item-trashed"_s); }

    void testEventDataIsRead() { QCOMPARE(parseAll(trashed).value(0).data, uR"({"itemid":"st$sp!it","spaceid":"st$sp","initiatorid":"x"})"_s); }

    void testMultilineDataIsJoinedWithNewlines() { QCOMPARE(parseAll("data: uno\ndata: due\n\n").value(0).data, u"uno\ndue"_s); }

    void testEventWithoutNameIsMessage() { QCOMPARE(parseAll("data: x\n\n").value(0).type, u"message"_s); }

    void testCommentIsIgnored() { QCOMPARE(parseAll(": keepalive\n\n").size(), 0); }

    void testCommentInsideEventIsIgnored() { QCOMPARE(parseAll("event: a\n: keepalive\ndata: x\n\n").value(0).data, u"x"_s); }

    void testEventWithoutDataIsNotDispatched() { QCOMPARE(parseAll("event: a\n\n").size(), 0); }

    void testEmptyDataLineIsDispatched() { QCOMPARE(parseAll("data:\n\n").size(), 1); }

    void testIncompleteEventWaitsForBlankLine() { QCOMPARE(parseAll("event: a\ndata: x\n").size(), 0); }

    void testTwoEventsInOneChunk() { QCOMPARE(parseAll("data: 1\n\ndata: 2\n\n").size(), 2); }

    void testOnlyFirstSpaceAfterColonIsRemoved() { QCOMPARE(parseAll("data:  x\n\n").value(0).data, u" x"_s); }

    void testValueWithoutSpaceAfterColon() { QCOMPARE(parseAll("data:x\n\n").value(0).data, u"x"_s); }

    void testUnknownFieldIsIgnored() { QCOMPARE(parseAll("retry: 3000\nfoo: bar\ndata: x\n\n").value(0).data, u"x"_s); }

    void testEventNameDoesNotLeakIntoNextEvent() { QCOMPARE(parseAll("event: a\ndata: 1\n\ndata: 2\n\n").value(1).type, u"message"_s); }

    void testIdIsRead() { QCOMPARE(parseAll("id: 7\ndata: x\n\n").value(0).id, u"7"_s); }

    void testIdIsKeptForNextEvents() { QCOMPARE(parseAll("id: 7\ndata: 1\n\ndata: 2\n\n").value(1).id, u"7"_s); }

    void testCrLfLinesAreRead() { QCOMPARE(parseAll("event: a\r\ndata: x\r\n\r\n").value(0).type, u"a"_s); }

    void testCrOnlyLinesAreRead() { QCOMPARE(parseAll("event: a\rdata: x\r\r").value(0).data, u"x"_s); }

    void testCrLfSplitAcrossChunksIsOneLineEnd()
    {
        SseParser parser;
        parser.feed("data: x\r");
        parser.feed("\ndata: y\r");
        // il LF dopo il CR chiude la stessa riga: se valesse come riga vuota «x» partirebbe da solo
        QCOMPARE(parser.feed("\n\r\n").value(0).data, u"x\ny"_s);
    }

    void testEventSplitAcrossChunks()
    {
        SseParser parser;
        parser.feed("event: item-mo");
        parser.feed("ved\ndata: {\"spaceid\":");
        QCOMPARE(parser.feed("\"s\"}\n\n").value(0).type, u"item-moved"_s);
    }

    void testByteByByteGivesSameEvents() { QCOMPARE(parseByteByByte(trashed).value(0).data, parseAll(trashed).value(0).data); }

    void testByteByByteCrLfGivesOneEvent() { QCOMPARE(parseByteByByte("data: a\r\n\r\ndata: b\r\n\r\n").size(), 2); }

    void testUtf8IsDecoded() { QCOMPARE(parseAll("data: Citt\xC3\xA0\n\n").value(0).data, u"Città"_s); }

    void testByteOrderMarkIsSkipped()
    {
        QCOMPARE(parseAll("\xEF\xBB\xBF"
                          "event: a\ndata: x\n\n")
                     .value(0)
                     .type,
            u"a"_s);
    }

    void testTooLongLineIsDropped()
    {
        SseParser parser;
        parser.feed("data: " + QByteArray(SseParser::maxLineBytes + 1, 'x'));
        QCOMPARE(parser.feed("\ndata: y\n\n").value(0).data, u"y"_s);
    }

    void testResetForgetsHalfEvent()
    {
        SseParser parser;
        parser.feed("data: vecchio\n");
        parser.reset();
        QCOMPARE(parser.feed("data: nuovo\n\n").value(0).data, u"nuovo"_s);
    }

    void testSpaceCreatedTouchesSpaces() { QCOMPARE(eventScope(u"space-created"_s), EventScope::Spaces); }

    void testSpaceDeletedTouchesSpaces() { QCOMPARE(eventScope(u"space-deleted"_s), EventScope::Spaces); }

    void testSpaceDisabledTouchesSpaces() { QCOMPARE(eventScope(u"space-disabled"_s), EventScope::Spaces); }

    void testMemberRemovedTouchesSpaces() { QCOMPARE(eventScope(u"space-member-removed"_s), EventScope::Spaces); }

    void testShareCreatedTouchesSpaces() { QCOMPARE(eventScope(u"share-created"_s), EventScope::Spaces); }

    void testUploadTouchesFiles() { QCOMPARE(eventScope(u"postprocessing-finished"_s), EventScope::Files); }

    void testTrashTouchesFiles() { QCOMPARE(eventScope(u"item-trashed"_s), EventScope::Files); }

    void testRestoreTouchesFiles() { QCOMPARE(eventScope(u"item-restored"_s), EventScope::Files); }

    void testRenameTouchesFiles() { QCOMPARE(eventScope(u"item-renamed"_s), EventScope::Files); }

    void testMoveTouchesFiles() { QCOMPARE(eventScope(u"item-moved"_s), EventScope::Files); }

    void testFolderCreatedTouchesFiles() { QCOMPARE(eventScope(u"folder-created"_s), EventScope::Files); }

    void testFileTouchedTouchesFiles() { QCOMPARE(eventScope(u"file-touched"_s), EventScope::Files); }

    void testLockIsIgnored() { QCOMPARE(eventScope(u"file-locked"_s), EventScope::Ignore); }

    void testFavoriteIsIgnored() { QCOMPARE(eventScope(u"item-favorite-added"_s), EventScope::Ignore); }

    void testPublicLinkIsIgnored() { QCOMPARE(eventScope(u"link-created"_s), EventScope::Ignore); }

    void testUnknownEventIsIgnored() { QCOMPARE(eventScope(u"message"_s), EventScope::Ignore); }

    void testSpaceIdIsRead() { QCOMPARE(eventSpaceId(uR"({"itemid":"st$sp!it","spaceid":"st$sp"})"_s), u"st$sp"_s); }

    void testSpaceIdOfBrokenDataIsEmpty() { QCOMPARE(eventSpaceId(u"non json"_s), QString()); }

    void testSpaceIdMissingIsEmpty() { QCOMPARE(eventSpaceId(uR"({"userid":"u"})"_s), QString()); }

    void testSpaceEventRefreshesSpaces() { QCOMPARE(actionFor(EventScope::Spaces, u"s"_s, true), LiveAction::RefreshSpaces); }

    void testFileEventInKnownSpaceSyncs() { QCOMPARE(actionFor(EventScope::Files, u"s"_s, true), LiveAction::SyncSpace); }

    void testFileEventInUnknownSpaceRefreshesSpaces() { QCOMPARE(actionFor(EventScope::Files, u"s"_s, false), LiveAction::RefreshSpaces); }

    void testFileEventWithoutSpaceDoesNothing() { QCOMPARE(actionFor(EventScope::Files, QString(), false), LiveAction::Nothing); }

    void testIgnoredEventDoesNothing() { QCOMPARE(actionFor(EventScope::Ignore, u"s"_s, true), LiveAction::Nothing); }

    void testBurstIsNotDueBeforeWindow()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        QCOMPARE(g.takeDue(999), QStringList());
    }

    void testBurstIsDueAfterWindow()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        QCOMPARE(g.takeDue(1000), QStringList{u"a"_s});
    }

    void testBurstGivesOneKeyForManyEvents()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        g.add(u"a"_s, 300);
        g.add(u"a"_s, 600);
        QCOMPARE(g.takeDue(1000), QStringList{u"a"_s});
    }

    void testLaterEventsDoNotPostponeTheDeadline()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        g.add(u"a"_s, 900);
        QCOMPARE(g.msUntilNext(900), 100);
    }

    void testTakenKeyIsNoLongerPending()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        g.takeDue(1000);
        QCOMPARE(g.msUntilNext(1000), -1);
    }

    void testKeysHaveTheirOwnDeadline()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        g.add(u"b"_s, 500);
        QCOMPARE(g.takeDue(1200), QStringList{u"a"_s});
    }

    void testNextDeadlineIsTheEarliest()
    {
        BurstGrouper g(1000);
        g.add(u"b"_s, 500);
        g.add(u"a"_s, 0);
        QCOMPARE(g.msUntilNext(200), 800);
    }

    void testOverdueDeadlineIsZero()
    {
        BurstGrouper g(1000);
        g.add(u"a"_s, 0);
        QCOMPARE(g.msUntilNext(5000), 0);
    }

    void testEmptyGrouperHasNoDeadline() { QCOMPARE(BurstGrouper(1000).msUntilNext(0), -1); }

    void testBackoffStartsAtMinimum() { QCOMPARE(ReconnectBackoff().nextDelayMs(0), ReconnectBackoff::minMs); }

    void testBackoffDoubles()
    {
        ReconnectBackoff b;
        b.nextDelayMs(0);
        QCOMPARE(b.nextDelayMs(0), 2 * ReconnectBackoff::minMs);
    }

    void testBackoffStopsAtMaximum()
    {
        ReconnectBackoff b;
        QList<qint64> delays;
        for (int i = 0; i < 10; ++i) {
            delays.append(b.nextDelayMs(0));
        }
        QCOMPARE(delays, (QList<qint64>{2000, 4000, 8000, 16000, 32000, 60000, 60000, 60000, 60000, 60000}));
    }

    void testStableConnectionRestartsBackoff()
    {
        ReconnectBackoff b;
        b.nextDelayMs(0);
        b.nextDelayMs(0);
        QCOMPARE(b.nextDelayMs(ReconnectBackoff::stableMs), ReconnectBackoff::minMs);
    }

    void testShortConnectionKeepsBackoff()
    {
        ReconnectBackoff b;
        b.nextDelayMs(0);
        QCOMPARE(b.nextDelayMs(ReconnectBackoff::stableMs - 1), 2 * ReconnectBackoff::minMs);
    }

    void testResetRestartsBackoff()
    {
        ReconnectBackoff b;
        b.nextDelayMs(0);
        b.nextDelayMs(0);
        b.reset();
        QCOMPARE(b.nextDelayMs(0), ReconnectBackoff::minMs);
    }
};

QTEST_GUILESS_MAIN(TestSolgestLive)
#include "testsolgestlive.moc"
