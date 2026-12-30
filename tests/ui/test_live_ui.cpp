// End-to-end UI tests for Live Collaboration Rooms (CollabBar, overlays, host controls, per-user undo, Copy to My Boards, End Room banner).
#include "AppController.h"
#include "CollabCodec.h"
#include "LiveSession.h"
#include "UiTest.h"
#include <QCryptographicHash>
#include <QDateTime>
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
    void sendHostControl(LiveHostAction action, std::optional<bool> value, const QString&) override {
        sentHostActions.append(action);
        if (action == LiveHostAction::SetReadOnly) {
            readOnly = value.value_or(true);
            emit serverMessageReceived(LiveRoomSettingsMsg{readOnly, locked, title});
        } else if (action == LiveHostAction::SetLocked) {
            locked = value.value_or(false);
            emit serverMessageReceived(LiveRoomSettingsMsg{readOnly, locked, title});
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
