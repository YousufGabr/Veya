// End-to-end UI tests for P16 online features (groups, invites, multi-group share & update, preview, likes, account).
#include "UiTest.h"
#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QScreen>
using namespace wbtest;

class CloudUiTest : public QObject {
    Q_OBJECT

    const int m_scale = qRound(QGuiApplication::primaryScreen()->devicePixelRatio() * 100);
    const QString m_shotsDir = qEnvironmentVariable("WB_CLOUD_SHOTS_DIR");

    void maybeShot(UiTest& t, const QString& name, bool checkLayout = true) {
        QTest::mouseMove(t.window, QPoint(t.window->width() / 2, 4));
        t.settle(260);
        if (checkLayout) {
            const QString p = t.layoutProblems();
            QVERIFY2(p.isEmpty(), qPrintable(name + QStringLiteral(": ") + p));
        }
        if (m_shotsDir.isEmpty()) return;
        QDir().mkpath(m_shotsDir);
        const QImage img = t.grab();
        QVERIFY(!img.isNull());
        const QString prefix = qEnvironmentVariableIsSet("WB_DARK") ? QStringLiteral("dark-") : QStringLiteral("light-");
        QVERIFY(img.save(QStringLiteral("%1/%2%3-%4.png").arg(m_shotsDir, prefix, name).arg(m_scale)));
    }

#ifndef WB_REAL_CLOUD
    static BoardSnapshot sampleBoard(const Services& s, const QString& title) {
        BoardSnapshot b = emptyBoard(title);
        b.pens = s.settings->presets().first().pens;
        b.style.pattern = Pattern::Dots;
        b.objects = {
            stroke({-220, -60}, {-40, -20}, Texture::Pen, 4, 0xff1f5fd0),
            shape(ShapeKind::Ellipse, {40, -30}, {150, 90}, 4, 0xffd13438),
            note({230, 20}, QStringLiteral("Shared ideas"))
        };
        return b;
    }
#endif

    static QObject* singleton(UiTest& t, const char* name) {
        return t.engine->singletonInstance<QObject*>("Whiteboard.Ui", name);
    }

private slots:
    void signedOutStartupAndLocalFlow() {
        UiTest t;
        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(cloud != nullptr);
        QVERIFY(!cloud->property("signedIn").toBool());
        // No nagging popups on startup
        QVERIFY(!t.find(QStringLiteral("message")));
        QVERIFY(t.find(QStringLiteral("empty")));
        QCOMPARE(t.layoutProblems(), QString());

        // My Boards works completely offline / signed out
        QVERIFY(t.click(QStringLiteral("firstBoard")));
        QTRY_VERIFY(t.session());
        t.settle();
        QVERIFY(!t.find(QStringLiteral("shareBoardBtn")));
        QVERIFY(!t.find(QStringLiteral("updateSharedBtn")));
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        t.settle();

        const bool configured = cloud->property("configured").toBool();
        if (configured) {
            // Switch to Groups tab while signed out -> friendly empty state, no popups
            QObject* tabs = t.find(QStringLiteral("homeTabs"));
            QVERIFY(tabs != nullptr);
            QVERIFY(QMetaObject::invokeMethod(tabs, "chosen", Q_ARG(QVariant, QStringLiteral("groups"))));
            t.settle();
            QVERIFY(t.find(QStringLiteral("groupsSignedOut")));
            QCOMPARE(t.named(t.window->contentItem()), QString());
            maybeShot(t, QStringLiteral("cloud-groups-signedout"));
        } else {
            QVERIFY(!t.find(QStringLiteral("homeTabs")));
            QVERIFY(!t.find(QStringLiteral("signInBtn")));
        }

        // Account settings page while signed out
        QVERIFY(t.click(QStringLiteral("settings")));
        QVERIFY(t.click(QStringLiteral("page-5")));
        if (configured) {
            QVERIFY(t.find(QStringLiteral("accountSignIn")));
        } else {
            QVERIFY(t.find(QStringLiteral("accountPage")));
        }
        QCOMPARE(t.named(t.window->contentItem()), QString());
        const QString unreached = t.unreached(t.window->contentItem());
        QVERIFY2(unreached.isEmpty(), qPrintable(unreached));

        NO_WARNINGS;
    }

#ifndef WB_REAL_CLOUD
    void groupsInvitesAndMembersFlow() {
        UiTest t;
        QVERIFY(t.cloud != nullptr);
        t.cloud->seedUser(QStringLiteral("usr_bob"), QStringLiteral("Bob Chen"), QStringLiteral("bob@example.com"));

        // Sign in from header button
        QVERIFY(t.click(QStringLiteral("signInBtn")));
        QVERIFY(t.cloud->signedIn());
        QVERIFY(t.find(QStringLiteral("accountBtn")));

        // Switch to Groups tab
        QObject* tabs = t.find(QStringLiteral("homeTabs"));
        QVERIFY(QMetaObject::invokeMethod(tabs, "chosen", Q_ARG(QVariant, QStringLiteral("groups"))));
        t.settle();
        QVERIFY(t.find(QStringLiteral("groupsEmpty")));

        // Create two groups
        QVERIFY(t.click(QStringLiteral("createGroupBtn")));
        QVERIFY(t.opened(QStringLiteral("createJoinGroupDialog")));
        QVERIFY(t.click(QStringLiteral("groupNameField")));
        t.type(QStringLiteral("Design Team"));
        QVERIFY(t.click(QStringLiteral("confirmCreateGroup")));
        t.settle();
        QVERIFY(!t.opened(QStringLiteral("createJoinGroupDialog")));

        QVERIFY(t.click(QStringLiteral("createGroupBtn")));
        QVERIFY(t.opened(QStringLiteral("createJoinGroupDialog")));
        QVERIFY(t.click(QStringLiteral("groupNameField")));
        t.type(QStringLiteral("Study Notes"));
        QVERIFY(t.click(QStringLiteral("confirmCreateGroup")));
        t.settle();

        QObject* cloud = singleton(t, "Cloud");
        QObject* groupsModel = cloud->property("groups").value<QObject*>();
        QCOMPARE(groupsModel->property("count").toInt(), 2);
        maybeShot(t, QStringLiteral("cloud-groups"));

        // Open first group (Study Notes, newest at index 0)
        QVERIFY(t.click(QStringLiteral("groupCard-0")));
        t.settle();
        QVERIFY(t.find(QStringLiteral("groupDetail")));

        // Open Members & Invites -> Invite links -> Create invite
        QVERIFY(t.click(QStringLiteral("groupMembersBtn")));
        QVERIFY(t.opened(QStringLiteral("membersDialog")));
        QVERIFY(t.click(QStringLiteral("openInvitesBtn")));
        QVERIFY(t.opened(QStringLiteral("inviteDialog")));
        QVERIFY(t.click(QStringLiteral("createInviteBtn")));
        t.settle();
        const QVariantList invites = cloud->property("invites").toList();
        QCOMPARE(invites.size(), 1);
        const QString inviteCode = invites[0].toMap().value(QStringLiteral("code")).toString();
        const QString joinUrl = invites[0].toMap().value(QStringLiteral("joinUrl")).toString();
        QVERIFY(!inviteCode.isEmpty());
        QVERIFY(joinUrl.startsWith(QStringLiteral("whiteboard://join/")));
        maybeShot(t, QStringLiteral("cloud-invites"));

        // Copy invite link to clipboard
        QVERIFY(t.click(QStringLiteral("copyInviteLink-0")));
        QCOMPARE(QGuiApplication::clipboard()->text(), joinUrl);
        QVERIFY(t.click(QStringLiteral("inviteCloseBtn")));
        t.settle();

        // Bob joins via the deep-link URL in Join dialog
        t.cloud->signInAs(QStringLiteral("usr_bob"));
        t.settle();
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        t.settle();
        QVERIFY(t.click(QStringLiteral("joinGroupBtn")));
        QVERIFY(t.opened(QStringLiteral("createJoinGroupDialog")));
        QVERIFY(t.click(QStringLiteral("inviteCodeField")));
        t.type(joinUrl);
        QVERIFY(t.click(QStringLiteral("confirmJoinGroup")));
        t.settle();
        QCOMPARE(groupsModel->property("count").toInt(), 1);

        // Switch back to Owner (usr_demo), inspect Members dialog, promote & demote Bob
        t.cloud->signInAs(QStringLiteral("usr_demo"));
        t.settle();
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        t.settle();
        QVERIFY(t.click(QStringLiteral("groupCard-0")));
        t.settle();
        QVERIFY(t.click(QStringLiteral("groupMembersBtn")));
        QVERIFY(t.opened(QStringLiteral("membersDialog")));
        QCOMPARE(cloud->property("members").toList().size(), 2);
        maybeShot(t, QStringLiteral("cloud-members"));

        // Find Bob's roleBtn and promote him to Admin
        const QVariantList members = cloud->property("members").toList();
        int bobIdx = -1;
        for (int i = 0; i < members.size(); ++i) {
            if (members[i].toMap().value(QStringLiteral("userId")).toString() == QStringLiteral("usr_bob")) {
                bobIdx = i;
                break;
            }
        }
        QVERIFY(bobIdx >= 0);
        QVERIFY(t.click(QStringLiteral("roleBtn-%1").arg(bobIdx)));
        t.settle();
        QCOMPARE(cloud->property("members").toList()[bobIdx].toMap().value(QStringLiteral("role")).toString(),
                 QStringLiteral("admin"));

        // Remove Bob
        QVERIFY(t.click(QStringLiteral("removeMemberBtn-%1").arg(bobIdx)));
        t.settle();
        QCOMPARE(cloud->property("members").toList().size(), 1);
        QVERIFY(t.click(QStringLiteral("membersCloseBtn")));
        t.settle();

        NO_WARNINGS;
    }

    void multiGroupShareUpdatePreviewLikesSortAndCopy() {
        UiTest t;
        QVERIFY(t.cloud != nullptr);
        t.cloud->seedUser(QStringLiteral("usr_alice"), QStringLiteral("Alice Park"), QStringLiteral("alice@example.com"));
        t.cloud->signInAs(QStringLiteral("usr_alice"));
        const CloudGroup g1 = t.cloud->seedGroup(QStringLiteral("Architecture"), QStringLiteral("usr_alice"));
        const CloudGroup g2 = t.cloud->seedGroup(QStringLiteral("Product Sync"), QStringLiteral("usr_alice"));

        QObject* cloud = singleton(t, "Cloud");
        QObject* board = singleton(t, "Board");
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        t.settle();

        // Create and open a local board
        QVERIFY(t.openBoard(sampleBoard(t.services, QStringLiteral("Sprint Roadmap"))));
        QVERIFY(!board->property("isCloudPreview").toBool());
        QVERIFY(t.find(QStringLiteral("shareBoardBtn")));

        // Share local board to BOTH groups via ShareBoardDialog
        QVERIFY(t.click(QStringLiteral("shareBoardBtn")));
        QVERIFY(t.opened(QStringLiteral("shareBoardDialog")));
        QVERIFY(t.click(QStringLiteral("shareGroupCheck-0")));
        QVERIFY(t.click(QStringLiteral("shareGroupCheck-1")));
        maybeShot(t, QStringLiteral("cloud-share-dialog"));
        QVERIFY(t.click(QStringLiteral("shareConfirmBtn")));
        t.settle();
        QVERIFY(!t.opened(QStringLiteral("shareBoardDialog")));

        QCOMPARE(board->property("shareLinks").toList().size(), 2);
        QVERIFY(!board->property("hasUnpushedChanges").toBool());
        QVERIFY(t.find(QStringLiteral("updateSharedBtn")));

        // Edit the local board -> unpushed indicator appears
        t.doc().apply({QStringLiteral("draw"), {{nullptr, stroke({-80, 120}, {160, 140}, Texture::Pen, 5, 0xff107c41)}}, {}, {}});
        t.settle();
        QVERIFY(board->property("hasUnpushedChanges").toBool());
        QVERIFY(t.find(QStringLiteral("unpushedDot")));
        maybeShot(t, QStringLiteral("cloud-board-local-shared"));

        // Click "Update shared" -> multi-group UpdateSharedDialog updates both groups to v2
        QVERIFY(t.click(QStringLiteral("updateSharedBtn")));
        QVERIFY(t.opened(QStringLiteral("updateSharedDialog")));
        maybeShot(t, QStringLiteral("cloud-update-dialog"));
        QVERIFY(t.click(QStringLiteral("confirmUpdateShared")));
        t.settle();
        QVERIFY(!t.opened(QStringLiteral("updateSharedDialog")));
        QVERIFY(!board->property("hasUnpushedChanges").toBool());

        const QVariantList updatedLinks = board->property("shareLinks").toList();
        QCOMPARE(updatedLinks.size(), 2);
        QCOMPARE(updatedLinks[0].toMap().value(QStringLiteral("version")).toInt(), 2);
        QCOMPARE(updatedLinks[1].toMap().value(QStringLiteral("version")).toInt(), 2);

        // Return home, share 2 more boards into g1 for sort & search verification
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        t.settle();

        const auto idZ = t.library->add(sampleBoard(t.services, QStringLiteral("Zebra Diagram")), {});
        const auto idA = t.library->add(sampleBoard(t.services, QStringLiteral("Alpha Notes")), {});
        QVERIFY(idZ && idA);
        QVERIFY(QMetaObject::invokeMethod(cloud, "shareLocalBoard",
                                          Q_ARG(QString, idZ.value->toString(QUuid::WithoutBraces)),
                                          Q_ARG(QStringList, QStringList{g1.id})));
        QVERIFY(QMetaObject::invokeMethod(cloud, "shareLocalBoard",
                                          Q_ARG(QString, idA.value->toString(QUuid::WithoutBraces)),
                                          Q_ARG(QStringList, QStringList{g1.id})));
        t.settle();

        // Switch to Groups tab and open g1 ("Architecture")
        QObject* tabs = t.find(QStringLiteral("homeTabs"));
        QVERIFY(QMetaObject::invokeMethod(tabs, "chosen", Q_ARG(QVariant, QStringLiteral("groups"))));
        t.settle();
        QVERIFY(QMetaObject::invokeMethod(cloud, "openGroup", Q_ARG(QString, g1.id)));
        t.settle();
        QVERIFY(t.find(QStringLiteral("groupDetail")));

        QObject* sharedModel = cloud->property("sharedBoards").value<QObject*>();
        QCOMPARE(sharedModel->property("count").toInt(), 3);

        // Like Zebra Diagram (give it 1 like)
        QString zebraBid;
        for (int i = 0; i < 3; ++i) {
            QVariantMap row;
            QVERIFY(QMetaObject::invokeMethod(sharedModel, "get", Q_RETURN_ARG(QVariantMap, row), Q_ARG(int, i)));
            if (row.value(QStringLiteral("title")).toString() == QStringLiteral("Zebra Diagram")) {
                zebraBid = row.value(QStringLiteral("id")).toString();
                QVERIFY(t.click(QStringLiteral("likeBtn-%1").arg(i)));
                break;
            }
        }
        QVERIFY(!zebraBid.isEmpty());
        t.settle();

        // Sort by Most liked -> Zebra Diagram comes first
        QObject* sortSeg = t.find(QStringLiteral("groupSort"));
        QVERIFY(QMetaObject::invokeMethod(sortSeg, "chosen", Q_ARG(QVariant, QStringLiteral("likes"))));
        t.settle();
        QVariantMap firstLiked;
        QVERIFY(QMetaObject::invokeMethod(sharedModel, "get", Q_RETURN_ARG(QVariantMap, firstLiked), Q_ARG(int, 0)));
        QCOMPARE(firstLiked.value(QStringLiteral("title")).toString(), QStringLiteral("Zebra Diagram"));
        QCOMPARE(firstLiked.value(QStringLiteral("likeCount")).toInt(), 1);
        maybeShot(t, QStringLiteral("cloud-group-detail"));

        // Open LikersPopup from card like count
        QVERIFY(t.click(QStringLiteral("likeCountBtn-0")));
        QVERIFY(t.opened(QStringLiteral("likersPopup")));
        QCOMPARE(cloud->property("likers").toList().size(), 1);
        QCOMPARE(cloud->property("likers").toList()[0].toMap().value(QStringLiteral("displayName")).toString(),
                 QStringLiteral("Alice Park"));
        maybeShot(t, QStringLiteral("cloud-likers"));
        t.key(Qt::Key_Escape);
        t.settle();

        // Sort by By name -> Alpha Notes comes first
        QVERIFY(QMetaObject::invokeMethod(sortSeg, "chosen", Q_ARG(QVariant, QStringLiteral("name"))));
        t.settle();
        QVariantMap firstByName;
        QVERIFY(QMetaObject::invokeMethod(sharedModel, "get", Q_RETURN_ARG(QVariantMap, firstByName), Q_ARG(int, 0)));
        QCOMPARE(firstByName.value(QStringLiteral("title")).toString(), QStringLiteral("Alpha Notes"));

        // Search filter
        QVERIFY(t.click(QStringLiteral("groupSearch")));
        t.type(QStringLiteral("Sprint"));
        t.settle();
        QCOMPARE(sharedModel->property("count").toInt(), 1);
        t.key(Qt::Key_Escape);
        t.settle();
        QCOMPARE(sharedModel->property("count").toInt(), 3);

        // Open read-only preview on BoardScreen
        QVERIFY(t.click(QStringLiteral("sharedBoardCard")));
        QTRY_VERIFY(board->property("isOpen").toBool());
        t.settle();
        QVERIFY(board->property("isCloudPreview").toBool());
        QVERIFY(board->property("readOnly").toBool());
        QVERIFY(!t.find(QStringLiteral("toolbar")));
        QVERIFY(t.find(QStringLiteral("previewBadge")));
        QVERIFY(t.find(QStringLiteral("previewLikeBtn")));
        QVERIFY(t.find(QStringLiteral("copyToLocalBtn")));

        // Like from Preview TitleBar & open Liked by popup
        const int beforeLikes = board->property("previewBoard").toMap().value(QStringLiteral("likeCount")).toInt();
        const bool wasLiked = board->property("previewBoard").toMap().value(QStringLiteral("likedByMe")).toBool();
        QVERIFY(t.click(QStringLiteral("previewLikeBtn")));
        t.settle();
        QCOMPARE(board->property("previewBoard").toMap().value(QStringLiteral("likedByMe")).toBool(), !wasLiked);
        QCOMPARE(board->property("previewBoard").toMap().value(QStringLiteral("likeCount")).toInt(),
                 wasLiked ? beforeLikes - 1 : beforeLikes + 1);
        maybeShot(t, QStringLiteral("cloud-preview"));

        QVERIFY(t.click(QStringLiteral("previewLikeCountBtn")));
        QVERIFY(t.opened(QStringLiteral("likersPopup")));
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened(QStringLiteral("likersPopup")));

        // Copy preview to My Boards -> new independent local board created
        const int localBefore = int(t.library->boards().size());
        QVERIFY(t.click(QStringLiteral("copyToLocalBtn")));
        t.settle();
        QCOMPARE(int(t.library->boards().size()), localBefore + 1);
        QVERIFY(t.find(QStringLiteral("messageAction")));

        // Clicking "Open" in toast opens the new editable local copy
        QVERIFY(t.click(QStringLiteral("messageAction")));
        QTRY_VERIFY(board->property("isOpen").toBool() && !board->property("isCloudPreview").toBool());
        t.settle();
        QVERIFY(!board->property("readOnly").toBool());
        QVERIFY(t.find(QStringLiteral("toolbar")));

        // Return home cleanly
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        t.settle();

        NO_WARNINGS;
    }

    void offlineLikeRollbackAndAccountSettings() {
        UiTest t;
        QVERIFY(t.cloud != nullptr);
        t.cloud->seedUser(QStringLiteral("usr_demo"), QStringLiteral("Demo User"), QStringLiteral("demo@example.com"));
        t.cloud->signInAs(QStringLiteral("usr_demo"));
        const CloudGroup g = t.cloud->seedGroup(QStringLiteral("Offline Check"), QStringLiteral("usr_demo"));
        const auto localId = t.library->add(sampleBoard(t.services, QStringLiteral("Offline Board")), {});
        QVERIFY(localId);

        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        QVERIFY(QMetaObject::invokeMethod(cloud, "shareLocalBoard",
                                          Q_ARG(QString, localId.value->toString(QUuid::WithoutBraces)),
                                          Q_ARG(QStringList, QStringList{g.id})));
        QObject* tabs = t.find(QStringLiteral("homeTabs"));
        QVERIFY(QMetaObject::invokeMethod(tabs, "chosen", Q_ARG(QVariant, QStringLiteral("groups"))));
        QVERIFY(QMetaObject::invokeMethod(cloud, "openGroup", Q_ARG(QString, g.id)));
        t.settle();

        // Go offline and attempt to like -> must rollback and show toast
        t.cloud->setOffline(true);
        QVERIFY(t.click(QStringLiteral("likeBtn-0")));
        t.settle();
        QObject* sharedModel = cloud->property("sharedBoards").value<QObject*>();
        QVariantMap row;
        QVERIFY(QMetaObject::invokeMethod(sharedModel, "get", Q_RETURN_ARG(QVariantMap, row), Q_ARG(int, 0)));
        QCOMPARE(row.value(QStringLiteral("likedByMe")).toBool(), false);
        QCOMPARE(row.value(QStringLiteral("likeCount")).toInt(), 0);
        QVERIFY(t.find(QStringLiteral("message")));

        // Back online -> check Account settings page
        t.cloud->setOffline(false);
        QVERIFY(t.click(QStringLiteral("groupBack")));
        t.settle();
        QVERIFY(t.click(QStringLiteral("accountBtn")));
        t.settle();
        QVERIFY(t.find(QStringLiteral("accountPage")));
        maybeShot(t, QStringLiteral("cloud-account"));

        QVERIFY(t.click(QStringLiteral("accountDisplayName")));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type(QStringLiteral("Dana Lin"));
        QVERIFY(t.click(QStringLiteral("accountSaveName")));
        t.settle();
        QCOMPARE(cloud->property("user").toMap().value(QStringLiteral("displayName")).toString(),
                 QStringLiteral("Dana Lin"));

        // Sign out
        QVERIFY(t.click(QStringLiteral("accountSignOut")));
        t.settle();
        QVERIFY(!cloud->property("signedIn").toBool());
        NO_WARNINGS;
    }

    void idleDrawsZeroFrames() {
        UiTest t;
        QVERIFY(t.cloud != nullptr);
        t.cloud->seedUser(QStringLiteral("usr_demo"), QStringLiteral("Demo User"));
        t.cloud->signInAs(QStringLiteral("usr_demo"));
        const CloudGroup g = t.cloud->seedGroup(QStringLiteral("Idle Group"), QStringLiteral("usr_demo"));
        const auto localId = t.library->add(sampleBoard(t.services, QStringLiteral("Idle Board")), {});
        QVERIFY(localId);

        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        QVERIFY(QMetaObject::invokeMethod(cloud, "shareLocalBoard",
                                          Q_ARG(QString, localId.value->toString(QUuid::WithoutBraces)),
                                          Q_ARG(QStringList, QStringList{g.id})));
        QObject* tabs = t.find(QStringLiteral("homeTabs"));
        QVERIFY(QMetaObject::invokeMethod(tabs, "chosen", Q_ARG(QVariant, QStringLiteral("groups"))));
        QVERIFY(QMetaObject::invokeMethod(cloud, "openGroup", Q_ARG(QString, g.id)));
        t.settle(800);

        // Wait for any toast to fade out before measuring idle frames
        t.settle(5000);
        std::atomic<int> frames = 0;
        const auto conn = connect(t.window, &QQuickWindow::frameSwapped, this, [&] { ++frames; }, Qt::DirectConnection);
        QTest::qWait(3000);
        disconnect(conn);
        QCOMPARE(int(frames), 0);

        // Open preview and verify 0 idle frames on preview BoardScreen
        QVERIFY(t.click(QStringLiteral("sharedBoardCard")));
        QTRY_VERIFY(singleton(t, "Board")->property("isCloudPreview").toBool());
        t.settle(1500);
        frames = 0;
        const auto conn2 = connect(t.window, &QQuickWindow::frameSwapped, this, [&] { ++frames; }, Qt::DirectConnection);
        QTest::qWait(3000);
        disconnect(conn2);
        QCOMPARE(int(frames), 0);
        NO_WARNINGS;
    }
#endif
};

WB_TEST_MAIN(CloudUiTest)
#include "test_cloud_ui.moc"
