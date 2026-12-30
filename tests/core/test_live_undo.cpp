#include "BoardFactory.h"
#include "CollabCodec.h"
#include "Document.h"
#include "LiveSession.h"
#include "LiveUndo.h"
#include "TestMain.h"
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QElapsedTimer>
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

        // 4. live_ink & live_preview round-trip and hostile validation
        LiveInkChunk chunk;
        chunk.userId = QStringLiteral("user_alice");
        chunk.reset = true;
        chunk.origin = QPointF(12.5, -34.25);
        chunk.texture = Texture::Pencil;
        chunk.color = 0xff224466u;
        chunk.thickness = 4.5f;
        chunk.points = {InkPoint{0.f, 0.f, 0.4f}, InkPoint{5.f, 10.f, 0.8f}};
        chunk.stablePoints = 1;
        const auto decInk = decodeLiveServerMessage(encodeLiveServerMessage(LiveInkMsg{chunk}));
        QVERIFY(decInk);
        const auto* inkMsg = std::get_if<LiveInkMsg>(&*decInk.value);
        QVERIFY(inkMsg);
        QCOMPARE(inkMsg->chunk.userId, chunk.userId);
        QCOMPARE(inkMsg->chunk.reset, true);
        QCOMPARE(inkMsg->chunk.origin, chunk.origin);
        QCOMPARE(inkMsg->chunk.texture, chunk.texture);
        QCOMPARE(inkMsg->chunk.color, chunk.color);
        QCOMPARE(inkMsg->chunk.points, chunk.points);
        QCOMPARE(inkMsg->chunk.from, -1);                   // older apps do not send it
        chunk.reset = false;
        chunk.from = 7;
        const auto decNext = decodeLiveServerMessage(encodeLiveServerMessage(LiveInkMsg{chunk}));
        QVERIFY(decNext);
        QCOMPARE(std::get<LiveInkMsg>(*decNext.value).chunk, chunk);   // with origin and style, for late joiners

        // Kick, ban and unban, and the list the host gets
        const auto action = [](LiveHostAction a) {
            const QCborMap m = QCborValue::fromCbor(encodeLiveHostControl(a, std::nullopt, QStringLiteral("user_bob"))).toMap();
            return m.value(QLatin1String("action")).toString() + u' ' + m.value(QLatin1String("userId")).toString();
        };
        QCOMPARE(action(LiveHostAction::KickUser), QStringLiteral("kick_user user_bob"));
        QCOMPARE(action(LiveHostAction::BanUser), QStringLiteral("ban_user user_bob"));
        QCOMPARE(action(LiveHostAction::UnbanUser), QStringLiteral("unban_user user_bob"));
        // Setting one person to view only, and what everybody hears about it
        const QCborMap ro = QCborValue::fromCbor(encodeLiveHostControl(LiveHostAction::SetUserReadOnly, false, QStringLiteral("user_bob"))).toMap();
        QCOMPARE(ro.value(QLatin1String("action")).toString(), QStringLiteral("set_user_read_only"));
        QCOMPARE(ro.value(QLatin1String("userId")).toString(), QStringLiteral("user_bob"));
        QCOMPARE(ro.value(QLatin1String("value")), QCborValue(false));
        for (const LiveAccess a : {LiveAccess::Room, LiveAccess::Edit, LiveAccess::View}) {
            const auto dec = decodeLiveServerMessage(encodeLiveServerMessage(LiveUserAccessMsg{QStringLiteral("user_bob"), a}));
            QVERIFY(dec);
            QCOMPARE(std::get<LiveUserAccessMsg>(*dec.value).userId, QStringLiteral("user_bob"));
            QCOMPARE(std::get<LiveUserAccessMsg>(*dec.value).access, a);
            const LivePeer peer{QStringLiteral("user_bob"), QStringLiteral("Bob"), {}, 0xff16a34a, false, a};
            const auto joined = decodeLiveServerMessage(encodeLiveServerMessage(LivePresenceMsg{true, peer}));
            QVERIFY(joined);
            QCOMPARE(std::get<LivePresenceMsg>(*joined.value).peer, peer);
        }
        QVERIFY(!decodeLiveServerMessage(QCborValue(QCborMap{{QStringLiteral("t"), QStringLiteral("user_access")},
                                                             {QStringLiteral("userId"), QStringLiteral("user_bob")},
                                                             {QStringLiteral("access"), QStringLiteral("owner")}}).toCbor()));
        const QVector<LiveBannedUser> banned{{QStringLiteral("user_bob"), QStringLiteral("Bob")}, {QStringLiteral("user_eve"), {}}};
        const auto decBans = decodeLiveServerMessage(encodeLiveServerMessage(LiveBanListMsg{banned}));
        QVERIFY(decBans);
        QCOMPARE(std::get<LiveBanListMsg>(*decBans.value).users, banned);
        QVERIFY(!decodeLiveServerMessage(QCborValue(QCborMap{{QStringLiteral("t"), QStringLiteral("ban_list")},
                                                             {QStringLiteral("users"), 3}}).toCbor()));

        LiveInkChunk doneChunk;
        doneChunk.userId = QStringLiteral("user_alice");
        doneChunk.done = true;
        const auto decDone = decodeLiveServerMessage(encodeLiveServerMessage(LiveInkMsg{doneChunk}));
        QVERIFY(decDone);
        QVERIFY(std::get<LiveInkMsg>(*decDone.value).chunk.done);

        LivePreviewUpdate liftPrev;
        liftPrev.userId = QStringLiteral("user_bob");
        liftPrev.kind = LivePreviewKind::Lift;
        liftPrev.ids = {sampleObj->id};
        liftPrev.transform = QTransform::fromTranslate(25.0, -10.0);
        const auto decLift = decodeLiveServerMessage(encodeLiveServerMessage(LivePreviewMsg{liftPrev}));
        QVERIFY(decLift);
        const auto* liftMsg = std::get_if<LivePreviewMsg>(&*decLift.value);
        QVERIFY(liftMsg);
        QCOMPARE(liftMsg->preview.kind, LivePreviewKind::Lift);
        QCOMPARE(liftMsg->preview.ids, liftPrev.ids);
        QCOMPARE(liftMsg->preview.transform, liftPrev.transform);

        LivePreviewUpdate objPrev;
        objPrev.userId = QStringLiteral("user_bob");
        objPrev.kind = LivePreviewKind::Objects;
        objPrev.objectCbors = {encodeObject(*sampleObj)};
        const auto decObjPrev = decodeLiveServerMessage(encodeLiveServerMessage(LivePreviewMsg{objPrev}));
        QVERIFY(decObjPrev);
        QCOMPARE(std::get<LivePreviewMsg>(*decObjPrev.value).preview.objectCbors, objPrev.objectCbors);

        // Malformed live_ink points (not multiple of 12 bytes) rejected
        QCborMap badInk;
        badInk.insert(QStringLiteral("t"), QStringLiteral("live_ink"));
        badInk.insert(QStringLiteral("userId"), QStringLiteral("u1"));
        badInk.insert(QStringLiteral("points"), QByteArray(5, '\0'));
        QVERIFY(!decodeLiveServerMessage(QCborValue(badInk).toCbor()));

        // Malformed live_preview matrix rejected
        QCborMap badPrev;
        badPrev.insert(QStringLiteral("t"), QStringLiteral("live_preview"));
        badPrev.insert(QStringLiteral("userId"), QStringLiteral("u1"));
        badPrev.insert(QStringLiteral("kind"), QStringLiteral("lift"));
        badPrev.insert(QStringLiteral("ids"), QCborArray{sampleObj->id.toString(QUuid::WithoutBraces)});
        badPrev.insert(QStringLiteral("matrix"), QCborArray{1.0, 2.0});
        QVERIFY(!decodeLiveServerMessage(QCborValue(badPrev).toCbor()));
    }

    void liveSessionSoloGateDeltaInkCoalescingAndAutoClear() {
        class StubAssetStore final : public ILiveAssetStore {
        public:
            AssetHash put(const QByteArray&, const QString&) override { return {}; }
            QByteArray get(const AssetHash&) const override { return {}; }
            QString mime(const AssetHash&) const override { return {}; }
            void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
            void fetchAllMissing(std::function<void(CloudError)> cb) override { if (cb) cb({}); }
            AssetMap allLoadedAssets() const override { return {}; }
            QVector<ShareAssetMeta> takeNewlyAddedMetas() override { return {}; }
        };
        class SpyTransport final : public ILiveTransport {
        public:
            void sendOp(const LiveOp& op) override { ops.append(op); }
            void sendCursor(QPointF p, ToolId) override { cursors.append(p); }
            void sendLiveInk(const LiveInkChunk& c) override { inks.append(c); }
            void sendLivePreview(const LivePreviewUpdate& u) override { previews.append(u); }
            void sendLockAcquire(ObjectId) override {}
            void sendLockRelease(ObjectId) override {}
            void sendHostControl(LiveHostAction, std::optional<bool>, const QString&) override {}
            void disconnectTransport() override {}
            QVector<LiveOp> ops;
            QVector<QPointF> cursors;
            QVector<LiveInkChunk> inks;
            QVector<LivePreviewUpdate> previews;
        };

        auto store = std::make_shared<StubAssetStore>();
        auto tx = std::make_shared<SpyTransport>();
        LiveSession session(store, tx);

        LiveWelcomeMsg w;
        w.code = QStringLiteral("ABCD-2345");
        w.sessionId = QStringLiteral("s1");
        w.userId = QStringLiteral("u_alice");
        w.hostUserId = QStringLiteral("u_alice");
        w.readOnly = false;
        w.peers = {LivePeer{QStringLiteral("u_alice"), QStringLiteral("Alice"), {}, 0xff0000ff, true}};
        session.applyServerMessage(w);

        // Solo mode (1 peer): cursor, live_ink, and live_preview must NOT be sent
        LiveInk ink;
        ink.origin = QPointF(10, 20);
        ink.stroke.texture = Texture::Pen;
        ink.stroke.color = 0xff000000u;
        ink.stroke.thickness = 3.f;
        ink.stroke.points = {InkPoint{0.f, 0.f, 0.5f}, InkPoint{4.f, 4.f, 0.5f}};
        session.sendCursor(QPointF(5, 5), ToolId::Draw);
        session.sendLiveInk(ink);
        session.sendLivePreview({wbtest::emoji({0, 0})});
        QVERIFY(tx->cursors.isEmpty());
        QVERIFY(tx->inks.isEmpty());
        QVERIFY(tx->previews.isEmpty());

        // Peer joins -> streaming turns on immediately
        session.applyServerMessage(LivePresenceMsg{
            true, LivePeer{QStringLiteral("u_bob"), QStringLiteral("Bob"), {}, 0xff00ff00, false}});
        session.sendCursor(QPointF(15, 25), ToolId::Draw);
        QCOMPARE(tx->cursors.size(), 1);

        // Incremental delta live_ink: first chunk sends reset=true + 2 points; second after throttle sends only new point
        session.sendLiveInk(ink);
        QCOMPARE(tx->inks.size(), 1);
        QVERIFY(tx->inks[0].reset);
        QCOMPARE(tx->inks[0].points.size(), 2);

        QCOMPARE(tx->inks[0].from, 0);

        // The first point is final, the second has been calculated again, and the last one is only predicted
        ink.stablePoints = 1;
        session.sendLiveInk(ink);
        ink.stroke.points[1] = InkPoint{5.f, 4.f, 0.5f};
        ink.stroke.points.append(InkPoint{8.f, 9.f, 0.6f});
        ink.stroke.points.append(InkPoint{99.f, 99.f, 0.6f});
        ink.predictedPoints = 1;
        session.sendLiveInk(ink);
        // While ink is sent, the pointer needs no messages of its own
        session.sendCursor(QPointF(18, 29), ToolId::Draw);
        QCOMPARE(tx->cursors.size(), 1);
        QElapsedTimer t;
        t.start();
        while (tx->inks.size() < 2 && t.elapsed() < 500) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        QCOMPARE(tx->inks.size(), 2);
        QVERIFY(!tx->inks[1].reset);
        QCOMPARE(tx->inks[1].from, 0);
        QCOMPARE(tx->inks[1].points.size(), 3);
        QCOMPARE(tx->inks[1].stablePoints, 1);
        ink.stablePoints = 2;
        ink.predictedPoints = 0;
        session.sendLiveInk(ink);
        t.restart();
        while (tx->inks.size() < 3 && t.elapsed() < 500) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        QCOMPARE(tx->inks.size(), 3);
        QCOMPARE(tx->inks[2].from, 1);
        QCOMPARE(tx->inks[2].points.size(), 3);
        session.clearLiveInk();
        QCOMPARE(tx->inks.size(), 4);
        QVERIFY(tx->inks[3].done);
        session.sendCursor(QPointF(30, 30), ToolId::Draw);
        QCOMPARE(tx->cursors.size(), 2);

        // Mergeable op coalescing: 3 rapid edits with same mergeKey produce 1 outgoing op
        const ObjectPtr o1 = wbtest::emoji({1, 1});
        session.document().apply(Command{QStringLiteral("Edit"), {{nullptr, o1}}, {}, QStringLiteral("typing:1")});
        Object o2 = *o1; o2.origin = QPointF(2, 2);
        session.document().apply(Command{QStringLiteral("Edit"), {{o1, std::make_shared<const Object>(o2)}}, {}, QStringLiteral("typing:1")});
        Object o3 = o2; o3.origin = QPointF(3, 3);
        session.document().apply(Command{QStringLiteral("Edit"), {{nullptr, std::make_shared<const Object>(o3)}}, {}, QStringLiteral("typing:1")});
        QCOMPARE(tx->ops.size(), 0);
        t.restart();
        while (tx->ops.isEmpty() && t.elapsed() < 600) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        QCOMPARE(tx->ops.size(), 1);
        QCOMPARE(tx->ops[0].changes.size(), 1);

        // Remote live_ink clears automatically when peer's op arrives
        QSignalSpy remoteInkSpy(&session, &ILiveSession::remoteLiveInkChanged);
        LiveInkChunk peerChunk;
        peerChunk.userId = QStringLiteral("u_bob");
        peerChunk.reset = true;
        peerChunk.points = {InkPoint{1.f, 2.f, 0.5f}};
        session.applyServerMessage(LiveInkMsg{peerChunk});
        QCOMPARE(remoteInkSpy.count(), 1);

        LiveOp bobOp;
        bobOp.seq = 10;
        bobOp.userId = QStringLiteral("u_bob");
        const auto bobObj = wbtest::emoji({99, 99});
        bobOp.changes = {LiveChangeBlob{bobObj->id, encodeObject(*bobObj)}};
        session.applyServerMessage(LiveOpMsg{bobOp});
        QCOMPARE(remoteInkSpy.count(), 2);
        const auto clearedArg = remoteInkSpy.at(1).at(1).value<std::optional<LiveInk>>();
        QVERIFY(!clearedArg.has_value());
    }

    void copyToLocalSupportsReplaceInPlace() {
        class StubAssetStore final : public ILiveAssetStore {
        public:
            AssetHash put(const QByteArray&, const QString&) override { return {}; }
            QByteArray get(const AssetHash&) const override { return {}; }
            QString mime(const AssetHash&) const override { return {}; }
            void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
            void fetchAllMissing(std::function<void(CloudError)> cb) override { if (cb) cb({}); }
            AssetMap allLoadedAssets() const override { return {}; }
            QVector<ShareAssetMeta> takeNewlyAddedMetas() override { return {}; }
        };
        class RecordingLibrary final : public IBoardLibrary {
        public:
            QString folder() const override { return {}; }
            QVector<BoardInfo> boards() const override { return {}; }
            Result<QUuid> create(const QString&, const BoardStyle&, const QVector<PenProfile>&) override { return {}; }
            Result<QUuid> add(const BoardSnapshot& s, const AssetMap&, const QByteArray&) override {
                ++addCalls;
                lastSnap = s;
                return {s.boardId, {}};
            }
            Result<QUuid> replace(QUuid id, const BoardSnapshot& s, const AssetMap&, const QByteArray&) override {
                ++replaceCalls;
                lastReplacedId = id;
                lastSnap = s;
                return {id, {}};
            }
            OpenResult open(QUuid) override { return {}; }
            Result<QUuid> openFile(const QString&) override { return {}; }
            bool rename(QUuid, const QString&) override { return false; }
            void remove(QUuid) override {}
            void undoRemove(QUuid) override {}
            void setFolder(const QString&, bool) override {}
            std::optional<qint64> newestBackup(QUuid) const override { return {}; }
            Result<QUuid> restoreBackup(QUuid) override { return {}; }
            void shutdown() override {}
            int addCalls = 0;
            int replaceCalls = 0;
            QUuid lastReplacedId;
            BoardSnapshot lastSnap;
        };

        auto store = std::make_shared<StubAssetStore>();
        LiveSession session(store, nullptr);
        LiveWelcomeMsg w;
        w.code = QStringLiteral("WXYZ-6789");
        w.sessionId = QStringLiteral("s_copy");
        w.userId = QStringLiteral("u_alice");
        w.hostUserId = QStringLiteral("u_alice");
        w.title = QStringLiteral("Live Copy Room");
        w.readOnly = false;
        w.peers = {LivePeer{QStringLiteral("u_alice"), QStringLiteral("Alice"), {}, 0xff0000ff, true}};
        session.applyServerMessage(w);

        RecordingLibrary lib;
        QUuid firstId;
        session.copyToLocal(lib, {}, [&](QUuid id, CloudError err) { QVERIFY(!err); firstId = id; });
        QCOMPARE(lib.addCalls, 1);
        QCOMPARE(lib.replaceCalls, 0);
        QVERIFY(!firstId.isNull());

        const QUuid targetId = QUuid::createUuid();
        QUuid replacedId;
        session.copyToLocal(lib, {}, [&](QUuid id, CloudError err) { QVERIFY(!err); replacedId = id; }, targetId);
        QCOMPARE(lib.addCalls, 1);
        QCOMPARE(lib.replaceCalls, 1);
        QCOMPARE(lib.lastReplacedId, targetId);
        QCOMPARE(replacedId, targetId);
        QCOMPARE(lib.lastSnap.boardId, targetId);
    }

    void fullWelcomeReloadPreservesUnackedOpsAndRollback() {
        class StubAssetStore final : public ILiveAssetStore {
        public:
            AssetHash put(const QByteArray&, const QString&) override { return {}; }
            QByteArray get(const AssetHash&) const override { return {}; }
            QString mime(const AssetHash&) const override { return {}; }
            void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
            void fetchAllMissing(std::function<void(CloudError)> cb) override { if (cb) cb({}); }
            AssetMap allLoadedAssets() const override { return {}; }
            QVector<ShareAssetMeta> takeNewlyAddedMetas() override { return {}; }
        };
        class SpyTransport final : public ILiveTransport {
        public:
            void sendOp(const LiveOp& op) override { sentOps.append(op); }
            void sendCursor(QPointF, ToolId) override {}
            void sendLockAcquire(ObjectId) override {}
            void sendLockRelease(ObjectId) override {}
            void sendHostControl(LiveHostAction, std::optional<bool>, const QString&) override {}
            void disconnectTransport() override {}
            QVector<LiveOp> sentOps;
        };

        auto store = std::make_shared<StubAssetStore>();
        auto tx = std::make_shared<SpyTransport>();
        LiveSession session(store, tx);

        LiveWelcomeMsg initial;
        initial.code = QStringLiteral("RLOD-1234");
        initial.sessionId = QStringLiteral("s1");
        initial.userId = QStringLiteral("u_alice");
        initial.hostUserId = QStringLiteral("u_alice");
        initial.title = QStringLiteral("Initial Title");
        initial.readOnly = false;
        initial.peers = {LivePeer{QStringLiteral("u_alice"), QStringLiteral("Alice"), {}, 0xff0000ff, true}};
        session.applyServerMessage(initial);

        // Draw 2 local strokes (unacked) + rename title (unacked)
        const auto s1 = wbtest::emoji({10, 10});
        const auto s2 = wbtest::emoji({20, 20});
        session.document().apply(Command{QStringLiteral("Add 1"), {{nullptr, s1}}, {}, {}});
        session.document().apply(Command{QStringLiteral("Add 2"), {{nullptr, s2}}, {}, {}});
        session.setRoomTitle(QStringLiteral("Pending Title"));
        QCOMPARE(tx->sentOps.size(), 3);

        // Server sends full reload (catchUp=false) with older snapshot containing only Bob's note
        const auto bobNote = wbtest::note({100, 100}, QStringLiteral("From Bob"));
        LiveWelcomeMsg reload = initial;
        reload.seq = 1;
        reload.catchUp = false;
        reload.objects = {LiveObjectBlob{bobNote->id, encodeObject(*bobNote)}};
        session.applyServerMessage(reload);

        // Both Bob's note AND the 2 unacked local strokes AND the pending title remain visible!
        QVERIFY(session.document().object(bobNote->id) != nullptr);
        QVERIFY(session.document().object(s1->id) != nullptr);
        QVERIFY(session.document().object(s2->id) != nullptr);
        QCOMPARE(session.title(), QStringLiteral("Pending Title"));

        // Ack clears s1; error rejects only s2 while keeping s1 and Bob's note
        session.applyServerMessage(LiveAckMsg{tx->sentOps[0].clientOpId, 2});
        session.applyServerMessage(LiveErrorMsg{QStringLiteral("conflict"), QStringLiteral("Rejected"), tx->sentOps[1].clientOpId});
        QVERIFY(session.document().object(bobNote->id) != nullptr);
        QVERIFY(session.document().object(s1->id) != nullptr);
        QVERIFY(session.document().object(s2->id) == nullptr);
    }

    void cursorPathCodecRoundTripAndValidation() {
        LiveCursor c;
        c.userId = QStringLiteral("user_alice");
        c.boardPos = QPointF(50.5, 60.25);
        c.tool = ToolId::Draw;
        c.path = {QPointF(10.0, 20.0), QPointF(30.0, 20.0), QPointF(50.5, 60.25)};
        const auto dec = decodeLiveServerMessage(encodeLiveServerMessage(LiveCursorMsg{c}));
        QVERIFY(dec);
        const auto* cm = std::get_if<LiveCursorMsg>(&*dec.value);
        QVERIFY(cm != nullptr);
        QCOMPARE(cm->cursor, c);

        // Malformed cursor path (not multiple of 16 bytes) rejected
        QCborMap bad;
        bad.insert(QStringLiteral("t"), QStringLiteral("cursor"));
        bad.insert(QStringLiteral("userId"), QStringLiteral("u1"));
        bad.insert(QStringLiteral("x"), 1.0);
        bad.insert(QStringLiteral("y"), 2.0);
        bad.insert(QStringLiteral("tool"), 0);
        bad.insert(QStringLiteral("path"), QByteArray(12, '\0'));
        QVERIFY(!decodeLiveServerMessage(QCborValue(bad).toCbor()));
    }
};

WB_TEST_MAIN(LiveUndoAndCodecTest)
#include "test_live_undo.moc"
