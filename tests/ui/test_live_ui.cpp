// End-to-end UI tests for Live Collaboration Rooms (CollabBar, overlays, host controls, per-user undo, Copy to My Boards, End Room banner).
#include "AppController.h"
#include "CollabCodec.h"
#include "LiveSession.h"
#include "UiTest.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QSignalSpy>

using namespace wb;
using namespace wbtest;

namespace {

class MockUiLiveAssets final : public ILiveAssetStore {
public:
    AssetHash put(const QByteArray& data, const QString& mime) override {
        const AssetHash h = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        m_map.insert(h, {data, mime});
        return h;
    }
    QByteArray get(const AssetHash& h) const override { return m_map.value(h).first; }
    QString mime(const AssetHash& h) const override { return m_map.value(h).second; }
    void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
    void fetchAllMissing(std::function<void(CloudError)> cb) override { if (cb) cb({}); }
    AssetMap allLoadedAssets() const override { return m_map; }
    QVector<ShareAssetMeta> takeNewlyAddedMetas() override { return {}; }
private:
    AssetMap m_map;
};

class MockUiLiveTransport final : public ILiveTransport {
public:
    QVector<LiveOp> sentOps;
    QVector<LiveHostAction> sentHostActions;
    QStringList hostTargets;
    QVector<LiveBannedUser> banned;
    QVector<ObjectId> acquiredLocks;
    QVector<ObjectId> releasedLocks;
    bool readOnly = true;
    bool locked = false;
    QString title = QStringLiteral("Design Sprint");

    void sendOp(const LiveOp& op) override {
        sentOps.append(op);
        if (op.title.has_value()) title = *op.title;
        emit serverMessageReceived(LiveAckMsg{op.clientOpId, sentOps.size()});
    }
    void sendCursor(QPointF, ToolId) override {}
    void sendLockAcquire(ObjectId id) override { acquiredLocks.append(id); }
    void sendLockRelease(ObjectId id) override { releasedLocks.append(id); }
    void sendHostControl(LiveHostAction action, std::optional<bool> value, const QString& userId) override {
        sentHostActions.append(action);
        hostTargets.append(userId);
        if (action == LiveHostAction::SetReadOnly) {
            readOnly = value.value_or(true);
            emit serverMessageReceived(LiveRoomSettingsMsg{readOnly, locked, title});
        } else if (action == LiveHostAction::SetLocked) {
            locked = value.value_or(false);
            emit serverMessageReceived(LiveRoomSettingsMsg{readOnly, locked, title});
        } else if (action == LiveHostAction::SetUserReadOnly) {
            const bool ro = value.value_or(true);
            emit serverMessageReceived(LiveUserAccessMsg{userId, ro == readOnly ? LiveAccess::Room : ro ? LiveAccess::View : LiveAccess::Edit});
        } else if (action == LiveHostAction::KickUser || action == LiveHostAction::BanUser) {
            emit serverMessageReceived(LivePresenceMsg{false, LivePeer{userId, QStringLiteral("Bob"), {}, 0xff16a34a, false}});
            if (action == LiveHostAction::BanUser) banned.append({userId, QStringLiteral("Bob")});
            if (action == LiveHostAction::BanUser) emit serverMessageReceived(LiveBanListMsg{banned});
        } else if (action == LiveHostAction::UnbanUser) {
            banned.removeIf([&](const auto& b) { return b.userId == userId; });
            emit serverMessageReceived(LiveBanListMsg{banned});
        } else if (action == LiveHostAction::EndRoom) {
            emit serverMessageReceived(LiveRoomEndedMsg{QStringLiteral("host_ended"),
                                                        QDateTime::currentMSecsSinceEpoch() + 600'000});
        }
    }
    void disconnectTransport() override {}
};

QObject* singleton(UiTest& t, const char* name) {
    return t.engine->singletonInstance<QObject*>("Whiteboard.Ui", name);
}

}  // namespace

class LiveUiTest : public QObject {
    Q_OBJECT
private slots:
    void hostControlsOverlaysPerUserUndoCopyAndEndBanner() {
        UiTest t;
        QObject* appObj = singleton(t, "App");
        QObject* boardObj = singleton(t, "Board");
        QVERIFY(appObj != nullptr);
        QVERIFY(boardObj != nullptr);

        auto assets = std::make_shared<MockUiLiveAssets>();
        auto transport = std::make_shared<MockUiLiveTransport>();
        auto session = std::make_shared<LiveSession>(assets, transport);

        // Hydrate as host with 1 peer (Bob) and 1 Note object, starting Read-Only by default
        const auto noteObj = note({120, 80}, QStringLiteral("Agenda"));
        LiveWelcomeMsg w;
        w.code = QStringLiteral("K9P4-M7QX");
        w.sessionId = QStringLiteral("s_host");
        w.userId = QStringLiteral("user_alice");
        w.hostUserId = QStringLiteral("user_alice");
        w.color = 0xff2563eb;
        w.seq = 1;
        w.title = QStringLiteral("Design Sprint");
        w.styleCbor = encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32});
        w.readOnly = true;
        w.locked = false;
        w.peers = {
            LivePeer{QStringLiteral("user_alice"), QStringLiteral("Alice"), {}, 0xff2563eb, true},
            LivePeer{QStringLiteral("user_bob"), QStringLiteral("Bob"), {}, 0xff16a34a, false},
        };
        w.objects = {LiveObjectBlob{noteObj->id, encodeObject(*noteObj)}};
        session->applyServerMessage(w);

        // Open the live session on BoardScreen via AppController
        auto* appCtrl = qobject_cast<AppController*>(appObj);
        QVERIFY(appCtrl != nullptr);
        appCtrl->openLiveSession(session);
        QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
        t.settle(200);

        // Verify TitleBar + CollabBar live controls rendered cleanly
        QVERIFY(t.find(QStringLiteral("collabBar")) != nullptr);
        QVERIFY(t.find(QStringLiteral("liveCodePill")) != nullptr);
        QVERIFY(t.find(QStringLiteral("livePeersBtn")) != nullptr);
        QVERIFY(t.find(QStringLiteral("liveCopyToLocalBtn")) != nullptr);
        // The buttons have one height and one middle line, and what is in them lies in their middle.
        {
            QQuickItem* const copy = t.find(QStringLiteral("liveCopyToLocalBtn"));
            const auto middle = [](QQuickItem* i) { return i->mapToScene({i->width() / 2, i->height() / 2}); };
            for (const char* name : {"liveCodePill", "livePeersBtn"}) {
                QQuickItem* const b = t.find(QString::fromLatin1(name));
                QCOMPARE(b->height(), copy->height());
                QVERIFY2(std::abs(middle(b).y() - middle(copy).y()) < 0.6, name);
                auto* const holder = b->property("contentItem").value<QQuickItem*>();
                QVERIFY(holder && holder->childItems().size() == 1);
                QQuickItem* const row = holder->childItems().first();
                QVERIFY2(std::abs(middle(row).x() - middle(b).x()) < 1.1 && std::abs(middle(row).y() - middle(b).y()) < 1.1, name);
                QVERIFY2(row->width() + 12 <= b->width(), name);
            }
        }
        if (qEnvironmentVariableIsSet("WB_LIVE_SHOTS_DIR"))
            for (const bool dark : {true, false})
                for (const int width : {760, 1280}) {
                    t.services.settings->setTheme(dark ? ThemeMode::Dark : ThemeMode::Light);
                    t.window->resize(width, 700);
                    t.settle(1300);                               // a picture followed by a new size holds up the next frame for a second
                    t.window->grabWindow().save(qEnvironmentVariable("WB_LIVE_SHOTS_DIR") + QStringLiteral("/live-%1-%2.png").arg(dark ? "dark" : "light").arg(width));
                }
        QCOMPARE(boardObj->property("liveRoomCode").toString(), QStringLiteral("K9P4-M7QX"));
        QVERIFY(boardObj->property("isLiveHost").toBool());
        QVERIFY(boardObj->property("liveReadOnly").toBool());
        QVERIFY(!boardObj->property("readOnly").toBool());  // host can still edit when room is Read-Only!

        // Remote cursor & soft lock appear in BoardController overlay lists
        emit transport->serverMessageReceived(LiveCursorMsg{LiveCursor{QStringLiteral("user_bob"), {100, 100}, ToolId::Draw}});
        emit transport->serverMessageReceived(LiveLockStateMsg{LiveLockState{
            noteObj->id, QStringLiteral("user_bob"), QStringLiteral("Bob"), true,
            QDateTime::currentMSecsSinceEpoch() + 15'000
        }});
        t.settle(100);
        QCOMPARE(boardObj->property("liveCursors").toList().size(), 1);
        QCOMPARE(boardObj->property("liveLocks").toList().size(), 1);

        // Bob's lock blocks editing actions (deleteSelected skips Bob's locked Note)
        QVERIFY(session->isLockedByOther(noteObj->id));
        t.services.edit->selectAll();
        t.services.edit->deleteSelected();
        QVERIFY(session->document().object(noteObj->id) != nullptr);

        // Host draws a stroke and runs per-user undo via Board.run("undo")
        const auto myStroke = stroke({-50, 0}, {50, 40}, Texture::Pen, 4, 0xff2563eb);
        session->document().apply({QStringLiteral("draw"), {{nullptr, myStroke}}, {}, {}});
        QVERIFY(boardObj->property("canUndo").toBool());
        QMetaObject::invokeMethod(boardObj, "run", Q_ARG(QString, QStringLiteral("undo")));
        QVERIFY(!session->document().object(myStroke->id));
        QVERIFY(session->document().object(noteObj->id) != nullptr);

        // Host toggles Read-Only OFF and Lock Room ON
        QMetaObject::invokeMethod(boardObj, "setLiveReadOnly", Q_ARG(bool, false));
        QMetaObject::invokeMethod(boardObj, "setLiveLocked", Q_ARG(bool, true));
        QVERIFY(!boardObj->property("liveReadOnly").toBool());
        QVERIFY(boardObj->property("liveLocked").toBool());

        // Host ends room -> liveEndedBanner becomes visible and canvas becomes local read-only
        QMetaObject::invokeMethod(boardObj, "endLiveRoom");
        QTRY_VERIFY(boardObj->property("liveEnded").toBool());
        QVERIFY(boardObj->property("readOnly").toBool());
        t.settle(150);
        QVERIFY(t.find(QStringLiteral("liveEndedBanner")) != nullptr);

        // Copy to My Boards still works after room ended (grace window)
        const int boardsBefore = int(t.services.library->boards().size());
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        NO_WARNINGS;
    }

    void kickBanWithQuestionAndUnban() {
        UiTest t;
        QObject* boardObj = singleton(t, "Board");
        auto* appCtrl = qobject_cast<AppController*>(singleton(t, "App"));
        QVERIFY(boardObj && appCtrl);
        auto transport = std::make_shared<MockUiLiveTransport>();
        auto session = std::make_shared<LiveSession>(std::make_shared<MockUiLiveAssets>(), transport);
        const LivePeer alice{QStringLiteral("user_alice"), QStringLiteral("Alice"), {}, 0xff2563eb, true};
        const LivePeer bob{QStringLiteral("user_bob"), QStringLiteral("Bob"), {}, 0xff16a34a, false};
        LiveWelcomeMsg w;
        w.code = QStringLiteral("K1CK-2345");
        w.sessionId = QStringLiteral("s_kick");
        w.userId = w.hostUserId = alice.userId;
        w.title = QStringLiteral("Kick Room");
        w.styleCbor = encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32});
        w.readOnly = false;
        w.peers = {alice, bob};
        session->applyServerMessage(w);
        appCtrl->openLiveSession(session);
        QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
        t.settle(200);

        // Kick: at once, without a question, and no ban
        QVERIFY(t.click(QStringLiteral("livePeersBtn")));
        QVERIFY(t.opened(QStringLiteral("livePeersPopup")));
        QCOMPARE(t.layoutProblems(), QString());
        t.window->grabWindow().save(qEnvironmentVariable("WB_LIVE_SHOTS", QDir::tempPath()) + QStringLiteral("/live-peers.png"));
        QVERIFY(t.click(QStringLiteral("kickPeerBtn_user_bob")));
        QCOMPARE(transport->sentHostActions, QVector<LiveHostAction>{LiveHostAction::KickUser});
        QCOMPARE(transport->hostTargets, QStringList{bob.userId});
        QCOMPARE(boardObj->property("livePeers").toList().size(), 1);
        QVERIFY(boardObj->property("liveBanned").toList().isEmpty());

        // Ban: asks first, and "Cancel" does nothing
        emit transport->serverMessageReceived(LivePresenceMsg{true, bob});
        t.settle();
        QVERIFY(t.click(QStringLiteral("banPeerBtn_user_bob")));
        QVERIFY(t.opened(QStringLiteral("banConfirmDialog")));
        QCOMPARE(t.layoutProblems(), QString());
        t.window->grabWindow().save(qEnvironmentVariable("WB_LIVE_SHOTS", QDir::tempPath()) + QStringLiteral("/live-ban-question.png"));
        QCOMPARE(transport->sentHostActions.size(), 1);
        QVERIFY(t.click(QStringLiteral("cancelBan")));
        QTRY_VERIFY(!t.popup(QStringLiteral("banConfirmDialog"))->property("visible").toBool());
        QCOMPARE(transport->sentHostActions.size(), 1);

        QVERIFY(t.click(QStringLiteral("livePeersBtn")));
        QVERIFY(t.opened(QStringLiteral("livePeersPopup")));
        QVERIFY(t.click(QStringLiteral("banPeerBtn_user_bob")));
        QVERIFY(t.opened(QStringLiteral("banConfirmDialog")));
        QVERIFY(t.click(QStringLiteral("confirmBan")));
        QTRY_VERIFY(!t.popup(QStringLiteral("banConfirmDialog"))->property("visible").toBool());
        QCOMPARE(transport->sentHostActions.last(), LiveHostAction::BanUser);
        QCOMPARE(transport->hostTargets.last(), bob.userId);
        QCOMPARE(boardObj->property("liveBanned").toList().size(), 1);

        // Unban from the list under the participants
        QVERIFY(t.click(QStringLiteral("livePeersBtn")));
        QVERIFY(t.opened(QStringLiteral("livePeersPopup")));
        QCOMPARE(t.layoutProblems(), QString());
        t.window->grabWindow().save(qEnvironmentVariable("WB_LIVE_SHOTS", QDir::tempPath()) + QStringLiteral("/live-banned.png"));
        QVERIFY(t.click(QStringLiteral("unbanBtn_user_bob")));
        QCOMPARE(transport->sentHostActions.last(), LiveHostAction::UnbanUser);
        QVERIFY(boardObj->property("liveBanned").toList().isEmpty());
        NO_WARNINGS;
    }

    void accessOfOnePerson() {
        const LivePeer alice{QStringLiteral("user_alice"), QStringLiteral("Alice"), {}, 0xff2563eb, true};
        const LivePeer bob{QStringLiteral("user_bob"), QStringLiteral("Bartholomew Longname"), {}, 0xff16a34a, false};
        const LivePeer carol{QStringLiteral("user_carol"), QStringLiteral("Carol"), {}, 0xffdc2626, false};
        const QString shots = qEnvironmentVariable("WB_LIVE_SHOTS", QDir::tempPath());
        const auto welcome = [&](const LivePeer& me) {
            LiveWelcomeMsg w;
            w.code = QStringLiteral("ACCE-2345");
            w.sessionId = QStringLiteral("s_access");
            w.userId = me.userId;
            w.hostUserId = alice.userId;
            w.title = QStringLiteral("Access Room");
            w.styleCbor = encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32});
            w.readOnly = false;
            w.peers = {alice, bob, carol};
            return w;
        };
        {   // the host
            UiTest t;
            QObject* boardObj = singleton(t, "Board");
            auto transport = std::make_shared<MockUiLiveTransport>();
            transport->readOnly = false;
            auto session = std::make_shared<LiveSession>(std::make_shared<MockUiLiveAssets>(), transport);
            session->applyServerMessage(welcome(alice));
            qobject_cast<AppController*>(singleton(t, "App"))->openLiveSession(session);
            QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
            t.settle(200);
            QVERIFY(t.click(QStringLiteral("livePeersBtn")));
            QVERIFY(t.opened(QStringLiteral("livePeersPopup")));
            QVERIFY(!t.find(QStringLiteral("ownAccessHint")));
            QVERIFY(t.click(QStringLiteral("accessPeerBtn_user_bob")));
            QCOMPARE(transport->sentHostActions, QVector<LiveHostAction>{LiveHostAction::SetUserReadOnly});
            QCOMPARE(transport->hostTargets, QStringList{bob.userId});
            QVERIFY(!session->canEdit(bob.userId));
            QVERIFY(session->canEdit(carol.userId));
            t.settle();
            QCOMPARE(t.find(QStringLiteral("accessPeerBtn_user_bob"))->property("text").toString(), QStringLiteral("View only"));
            QCOMPARE(t.find(QStringLiteral("accessPeerBtn_user_carol"))->property("text").toString(), QStringLiteral("Can edit"));
            QVERIFY(t.find(QStringLiteral("ownAccessHint")));
            QCOMPARE(t.layoutProblems(), QString());
            t.window->grabWindow().save(shots + QStringLiteral("/live-access.png"));

            // The room switch still works for the others, and Bob keeps his own setting
            QVERIFY(t.click(QStringLiteral("hostReadOnlySwitch")));
            QVERIFY(!session->canEdit(carol.userId));
            QVERIFY(t.click(QStringLiteral("accessPeerBtn_user_carol")));
            QVERIFY(session->canEdit(carol.userId));
            QVERIFY(!session->canEdit(bob.userId));
            QVERIFY(session->canEdit(alice.userId));
            NO_WARNINGS;
        }
        {   // the person it is about
            UiTest t;
            QObject* boardObj = singleton(t, "Board");
            auto transport = std::make_shared<MockUiLiveTransport>();
            auto session = std::make_shared<LiveSession>(std::make_shared<MockUiLiveAssets>(), transport);
            session->applyServerMessage(welcome(bob));
            qobject_cast<AppController*>(singleton(t, "App"))->openLiveSession(session);
            QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
            t.settle(200);
            QVERIFY(!boardObj->property("readOnly").toBool());
            QSignalSpy notices(session.get(), &ILiveSession::notice);
            emit transport->serverMessageReceived(LiveUserAccessMsg{carol.userId, LiveAccess::View});
            QVERIFY(!boardObj->property("readOnly").toBool());
            QCOMPARE(notices.count(), 0);
            emit transport->serverMessageReceived(LiveUserAccessMsg{bob.userId, LiveAccess::View});
            QVERIFY(boardObj->property("readOnly").toBool());
            QCOMPARE(boardObj->property("mouseTool").toString(), QStringLiteral("pan"));
            QCOMPARE(notices.count(), 1);
            session->setPeerReadOnly(bob.userId, false);           // only the host can
            QVERIFY(transport->sentHostActions.isEmpty());
            t.settle();
            QVERIFY(t.click(QStringLiteral("livePeersBtn")));
            QVERIFY(t.opened(QStringLiteral("livePeersPopup")));
            QVERIFY(t.find(QStringLiteral("viewOnlyPeer_user_bob")));
            QCOMPARE(t.layoutProblems(), QString());
            t.window->grabWindow().save(shots + QStringLiteral("/live-access-guest.png"));

            // Allowed to edit although the room is view only
            emit transport->serverMessageReceived(LiveRoomSettingsMsg{true, false, QStringLiteral("Access Room")});
            QVERIFY(boardObj->property("readOnly").toBool());
            emit transport->serverMessageReceived(LiveUserAccessMsg{bob.userId, LiveAccess::Edit});
            QVERIFY(!boardObj->property("readOnly").toBool());
            QCOMPARE(notices.count(), 2);
            NO_WARNINGS;
        }
    }

    void pointerFollowsInkAndIsNotRebuilt() {
        UiTest t;
        QObject* boardObj = singleton(t, "Board");
        auto* appCtrl = qobject_cast<AppController*>(singleton(t, "App"));
        QVERIFY(boardObj && appCtrl);
        auto transport = std::make_shared<MockUiLiveTransport>();
        auto session = std::make_shared<LiveSession>(std::make_shared<MockUiLiveAssets>(), transport);
        const QString bob = QStringLiteral("user_bob");
        LiveWelcomeMsg w;
        w.code = QStringLiteral("M0VE-2345");
        w.sessionId = QStringLiteral("s_move");
        w.userId = w.hostUserId = QStringLiteral("user_alice");
        w.title = QStringLiteral("Moving Room");
        w.styleCbor = encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32});
        w.readOnly = false;
        w.peers = {LivePeer{w.userId, QStringLiteral("Alice"), {}, 0xff2563eb, true},
                   LivePeer{bob, QStringLiteral("Bob"), {}, 0xff16a34a, false}};
        session->applyServerMessage(w);
        appCtrl->openLiveSession(session);
        QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
        emit transport->serverMessageReceived(LiveCursorMsg{LiveCursor{bob, {0, 0}, ToolId::Draw}});
        t.settle(100);
        QQuickItem* overlay = t.find(QStringLiteral("remoteCursorsOverlay"));
        QVERIFY(overlay);
        const auto pointer = [&]() -> QQuickItem* {
            for (QQuickItem* i : overlay->childItems()) if (!i->inherits("QQuickRepeater")) return i;
            return nullptr;
        };
        const QPointer<QQuickItem> first = pointer();
        QVERIFY(first);
        const double x0 = first->x();

        // Bob draws: only ink arrives, and his pointer goes along
        LiveInkChunk c;
        c.userId = bob;
        c.reset = true;
        c.from = 0;
        for (int i = 0; i <= 20; ++i) c.points << InkPoint{float(i * 5), 0.f, 0.5f};
        emit transport->serverMessageReceived(LiveInkMsg{c});
        const double zoom = t.canvas()->view().zoom;
        QTRY_VERIFY(first && std::abs(first->x() - (x0 + 100 * zoom)) < 0.5);
        QCOMPARE(pointer(), first.data());                  // still the same item
        NO_WARNINGS;
    }

    void copyConflictPromptReplaceDuplicateCancelAndDeletedCopy() {
        UiTest t;
        QObject* appObj = singleton(t, "App");
        QObject* boardObj = singleton(t, "Board");
        QVERIFY(appObj != nullptr);
        QVERIFY(boardObj != nullptr);

        auto assets = std::make_shared<MockUiLiveAssets>();
        auto transport = std::make_shared<MockUiLiveTransport>();
        auto session = std::make_shared<LiveSession>(assets, transport);

        const auto note1 = note({120, 80}, QStringLiteral("First Note"));
        LiveWelcomeMsg w;
        w.code = QStringLiteral("C0PY-7777");
        w.sessionId = QStringLiteral("s_copy");
        w.userId = QStringLiteral("user_alice");
        w.hostUserId = QStringLiteral("user_alice");
        w.color = 0xff2563eb;
        w.seq = 1;
        w.title = QStringLiteral("Copy Conflict Room");
        w.styleCbor = encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32});
        w.readOnly = false;
        w.locked = false;
        w.peers = {LivePeer{QStringLiteral("user_alice"), QStringLiteral("Alice"), {}, 0xff2563eb, true}};
        w.objects = {LiveObjectBlob{note1->id, encodeObject(*note1)}};
        session->applyServerMessage(w);

        auto* appCtrl = qobject_cast<AppController*>(appObj);
        QVERIFY(appCtrl != nullptr);
        appCtrl->openLiveSession(session);
        QTRY_VERIFY(boardObj->property("isLiveRoom").toBool());
        t.settle(200);

        const int boardsBefore = int(t.services.library->boards().size());
        // 1. First copy proceeds directly without dialog
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        const QUuid firstCopyId = t.services.library->boards().first().id;
        QVERIFY(!t.opened(QStringLiteral("copyConflictDialog")));

        // 2. Second copy opens confirmation dialog without creating a board yet
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QCOMPARE(t.layoutProblems(), QString());
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);

        // 3. Cancel closes dialog and leaves boards untouched
        QVERIFY(t.click(QStringLiteral("copyConflictCancel")));
        QTRY_VERIFY(!t.popup(QStringLiteral("copyConflictDialog"))->property("opened").toBool());
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);

        // 4. Add a new object and choose Replace current copy -> same count, same UUID, updated content
        const auto note2 = note({240, 120}, QStringLiteral("Updated Note"));
        session->document().apply({QStringLiteral("add note"), {{nullptr, note2}}, {}, {}});
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QVERIFY(t.click(QStringLiteral("copyConflictReplace")));
        QTRY_VERIFY(!t.popup(QStringLiteral("copyConflictDialog"))->property("opened").toBool());
        t.settle(150);
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        QCOMPARE(t.services.library->boards().first().id, firstCopyId);
        {
            const auto opened = t.services.library->open(firstCopyId);
            QVERIFY(opened.session != nullptr);
            QCOMPARE(opened.session->document().count(), 2);
        }

        // 5. Choose Create another copy -> count increments, new UUID
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QVERIFY(t.click(QStringLiteral("copyConflictNew")));
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 2);
        const QUuid secondCopyId = t.services.library->boards().first().id;
        QVERIFY(secondCopyId != firstCopyId);

        // 6. Deleting the recorded copy lets the next copy proceed directly without dialog
        t.services.library->remove(secondCopyId);
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        QMetaObject::invokeMethod(boardObj, "copyLiveRoomToLocal");
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 2);
        QVERIFY(!t.opened(QStringLiteral("copyConflictDialog")));
        NO_WARNINGS;
    }
};

WB_TEST_MAIN(LiveUiTest)
#include "test_live_ui.moc"
