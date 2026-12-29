#include "BoardFactory.h"
#include "CollabCodec.h"
#include "Document.h"
#include "LiveUndo.h"
#include "TestMain.h"
#include <QCborMap>
#include <QCborValue>
#include <QSignalSpy>
#include <limits>

using namespace wb;

class LiveUndoAndCodecTest : public QObject {
    Q_OBJECT
private slots:
    void applyRemoteDoesNotTouchUndoHistory() {
        Document doc;
        QSignalSpy allSpy(&doc, &Document::changed);
        QSignalSpy localSpy(&doc, &Document::localChanged);
        QSignalSpy remoteSpy(&doc, &Document::remoteChanged);
        QSignalSpy histSpy(&doc, &Document::historyChanged);

        const auto localObj = wbtest::emoji({10, 20});
        doc.apply({QStringLiteral("add local"), {{nullptr, localObj}}, {}, {}});
        QCOMPARE(allSpy.count(), 1);
        QCOMPARE(localSpy.count(), 1);
        QCOMPARE(remoteSpy.count(), 0);
        QCOMPARE(histSpy.count(), 1);
        QVERIFY(doc.canUndo());

        // Peer adds an object remotely
        Object peerObj = *wbtest::emoji({200, 300});
        peerObj.z = doc.zTop();
        peerObj.created = 12345;
        peerObj.modified = 12345;
        peerObj.revision = 7;
        const auto peerPtr = std::make_shared<const Object>(peerObj);

        bool wasRemoteInsideSignal = false;
        QObject::connect(&doc, &Document::changed, &doc, [&](const Command&) {
            wasRemoteInsideSignal = doc.applyingRemote();
        });

        doc.applyRemote({{}, {{nullptr, peerPtr}}, {}, {}});
        QVERIFY(wasRemoteInsideSignal);
        QVERIFY(!doc.applyingRemote());
        QCOMPARE(allSpy.count(), 2);
        QCOMPARE(localSpy.count(), 1);
        QCOMPARE(remoteSpy.count(), 1);
        QCOMPARE(histSpy.count(), 1);
        QCOMPARE(doc.count(), 2);
        QCOMPARE(doc.object(peerPtr->id)->revision, 7u);
        QCOMPARE(doc.object(peerPtr->id)->created, 12345);

        // Local undo removes only localObj, keeping peerPtr untouched
        doc.undo();
        QCOMPARE(doc.count(), 1);
        QVERIFY(!doc.object(localObj->id));
        QVERIFY(doc.object(peerPtr->id) != nullptr);
    }

    void liveUndoOnlyAffectsOwnEditsAndHandlesPeerDeletionAndLocks() {
        Document doc;
        LiveUndoStack stack;

        QObject::connect(&doc, &Document::localChanged, &doc, [&](const Command& delta) {
            stack.record(delta);
        });

        // User A draws object 1 and moves it
        const auto a1 = wbtest::emoji({0, 0});
        doc.apply({QStringLiteral("draw"), {{nullptr, a1}}, {}, {}});
        const auto a1Moved = moved(doc.object(a1->id), {50, 0});
        doc.apply({QStringLiteral("move"), {{nullptr, a1Moved}}, {}, {}});

        // Peer B draws object 2 remotely
        Object bRaw = *wbtest::emoji({100, 100});
        bRaw.z = doc.zTop();
        const auto b1 = std::make_shared<const Object>(bRaw);
        doc.applyRemote({{}, {{nullptr, b1}}, {}, {}});

        // User A undoes move -> a1 returns to (0,0), peer's b1 untouched
        const auto u1 = stack.popUndo(doc);
        QVERIFY(u1.applied);
        QVERIFY(!u1.skippedConflict);
        doc.applyRemote(u1.command);
        QCOMPARE(doc.object(a1->id)->origin, QPointF(0, 0));
        QVERIFY(doc.object(b1->id) != nullptr);

        // If peer locks a1, undo skips it with notice
        const auto uLocked = stack.popUndo(doc, {a1->id});
        QVERIFY(!uLocked.applied);
        QVERIFY(uLocked.skippedConflict);
        QVERIFY(!uLocked.notice.isEmpty());
        QVERIFY(doc.object(a1->id) != nullptr);

        // User A modifies a1, then peer B deletes a1 remotely -> undo skips cleanly
        doc.apply({QStringLiteral("move2"), {{nullptr, moved(doc.object(a1->id), {10, 10})}}, {}, {}});
        doc.applyRemote({{}, {{doc.object(a1->id), nullptr}}, {}, {}});
        QVERIFY(!doc.object(a1->id));

        const auto uDeleted = stack.popUndo(doc);
        QVERIFY(!uDeleted.applied);
        QVERIFY(uDeleted.skippedConflict);
        QVERIFY(uDeleted.notice.contains(QStringLiteral("removed"), Qt::CaseInsensitive));
    }

    void collabCodecRoundTripAndHostileInput() {
        // 1. Welcome snapshot round-trip
        LiveWelcomeMsg w;
        w.code = QStringLiteral("ABCD-2345");
        w.sessionId = QStringLiteral("s_01");
        w.userId = QStringLiteral("user_alice");
        w.hostUserId = QStringLiteral("user_alice");
        w.color = 0xff2563eb;
        w.seq = 42;
        w.title = QStringLiteral("Physics 101");
        w.styleCbor = encodeStyle(BoardStyle{0xff101820, Pattern::Grid, 32});
        w.readOnly = true;
        w.locked = false;
        w.peers = {LivePeer{QStringLiteral("user_alice"), QStringLiteral("Alice"),
                            QUrl(QStringLiteral("https://cdn.example.com/a.png")), 0xff2563eb, true}};
        const auto sampleObj = wbtest::emoji({5, 15});
        w.locks = {LiveLockState{sampleObj->id, QStringLiteral("user_alice"), QStringLiteral("Alice"), true, 99999}};
        w.assets = {ShareAssetMeta{QByteArray(32, '\xab'), QStringLiteral("image/png"), 2048}};
        w.catchUp = false;
        w.objects = {LiveObjectBlob{sampleObj->id, encodeObject(*sampleObj)}};

        const QByteArray encodedWelcome = encodeLiveServerMessage(w);
        const auto decodedWelcome = decodeLiveServerMessage(encodedWelcome);
        QVERIFY(decodedWelcome);
        const auto* dw = std::get_if<LiveWelcomeMsg>(&*decodedWelcome.value);
        QVERIFY(dw != nullptr);
        QCOMPARE(dw->code, w.code);
        QCOMPARE(dw->seq, 42);
        QCOMPARE(dw->readOnly, true);
        QCOMPARE(dw->peers.size(), 1);
        QCOMPARE(dw->locks.size(), 1);
        QCOMPARE(dw->assets.size(), 1);
        QCOMPARE(dw->objects.size(), 1);
        QCOMPARE(dw->objects[0].id, sampleObj->id);

        // 2. Command <-> LiveOp round-trip
        Document doc;
        Command cmd;
        cmd.changes << Change{nullptr, sampleObj};
        cmd.style = std::make_pair(BoardStyle{}, BoardStyle{0xffeeeeee, Pattern::Dots, 24});
        doc.apply(cmd);

        Command delta;
        delta.changes << Change{nullptr, doc.object(sampleObj->id)};
        delta.style = std::make_pair(BoardStyle{}, doc.style());
        const LiveOp op = commandToLiveOp(delta, QStringLiteral("op-123"), QStringLiteral("New Title"));
        const QByteArray opWire = encodeLiveOp(op);
        QVERIFY(!opWire.isEmpty());

        const auto rebuilt = liveOpToCommand(op);
        QVERIFY(rebuilt);
        QCOMPARE(rebuilt.value->changes.size(), 1);
        QCOMPARE(rebuilt.value->changes[0].after->id, sampleObj->id);
        QVERIFY(rebuilt.value->style.has_value());
        QCOMPARE(rebuilt.value->style->second.pattern, Pattern::Dots);

        // 3. Hostile inputs must fail cleanly without crashing
        QVERIFY(!decodeLiveServerMessage(QByteArray()));
        QVERIFY(!decodeLiveServerMessage(QByteArray("\xff\xff\xff", 3)));
        QVERIFY(!decodeLiveServerMessage(encodedWelcome, 4));
        QCborMap badCursor;
        badCursor.insert(QStringLiteral("t"), QStringLiteral("cursor"));
        badCursor.insert(QStringLiteral("userId"), QStringLiteral("u1"));
        badCursor.insert(QStringLiteral("x"), std::numeric_limits<double>::quiet_NaN());
        badCursor.insert(QStringLiteral("y"), 0.0);
        badCursor.insert(QStringLiteral("tool"), 0);
        QVERIFY(!decodeLiveServerMessage(QCborValue(badCursor).toCbor()));
    }
};

WB_TEST_MAIN(LiveUndoAndCodecTest)
#include "test_live_undo.moc"
