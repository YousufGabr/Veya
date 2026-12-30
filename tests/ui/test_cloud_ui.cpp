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
        b.pens = s.settings->penPresets().first().pens;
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
#ifndef WB_REAL_CLOUD
    // Signed in, with groups "Group 0", "Group 1", ... and an open board that is shared to all of them.
    static QStringList openShared(UiTest& t, int groups) {
        t.cloud->seedUser(QStringLiteral("usr_alice"), QStringLiteral("Alice Park"), QStringLiteral("alice@example.com"));
        t.cloud->signInAs(QStringLiteral("usr_alice"));
        QStringList ids;
        for (int i = 0; i < groups; ++i) ids << t.cloud->seedGroup(QStringLiteral("Group %1").arg(i), QStringLiteral("usr_alice")).id;
        QObject* cloud = singleton(t, "Cloud");
        QMetaObject::invokeMethod(cloud, "refreshGroups");
        if (!t.openBoard(sampleBoard(t.services, QStringLiteral("Shared board")))) return {};
        QMetaObject::invokeMethod(cloud, "shareLocalBoard", Q_ARG(QString, t.session()->boardId().toString(QUuid::WithoutBraces)), Q_ARG(QStringList, ids));
        if (!QTest::qWaitFor([&] { return singleton(t, "Board")->property("shareLinks").toList().size() == groups; }, 3000)) return {};
        t.settle();
        return ids;
    }
    static void draw(UiTest& t, float y) {
        t.doc().apply({QStringLiteral("draw"), {{nullptr, stroke({-200, y}, {200, y + 30}, Texture::Pen, 30, 0xffd13438)}}, {}, {}});
        t.settle();
    }
    static bool isBusy(UiTest& t, const QString& name) { auto* b = t.find(name); return b && b->property("busy").toBool(); }
    static bool isOn(UiTest& t, const QString& name) { auto* b = t.find(name); return b && b->isEnabled(); }
    static int version(UiTest& t, int link) { return singleton(t, "Board")->property("shareLinks").toList().value(link).toMap().value(QStringLiteral("version")).toInt(); }
    static void openGroupScreen(UiTest& t, const QString& gid) {
        QMetaObject::invokeMethod(t.find(QStringLiteral("homeTabs")), "chosen", Q_ARG(QVariant, QStringLiteral("groups")));
        QMetaObject::invokeMethod(singleton(t, "Cloud"), "openGroup", Q_ARG(QString, gid));
        t.settle();
    }
#endif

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

        // Open Members & Invites -> Invite codes -> Create invite
        QVERIFY(t.click(QStringLiteral("groupMembersBtn")));
        QVERIFY(t.opened(QStringLiteral("membersDialog")));
        QVERIFY(t.click(QStringLiteral("openInvitesBtn")));
        QVERIFY(t.opened(QStringLiteral("inviteDialog")));
        QVERIFY(t.click(QStringLiteral("createInviteBtn")));
        t.settle();
        const QVariantList invites = cloud->property("invites").toList();
        QCOMPARE(invites.size(), 1);
        const QString inviteCode = invites[0].toMap().value(QStringLiteral("code")).toString();
        QVERIFY(!inviteCode.isEmpty());
        maybeShot(t, QStringLiteral("cloud-invites"));

        // Copy invite code to clipboard
        QVERIFY(t.click(QStringLiteral("copyInviteCode-0")));
        QCOMPARE(QGuiApplication::clipboard()->text(), inviteCode);
        QVERIFY(t.click(QStringLiteral("inviteCloseBtn")));
        t.settle();

        // Bob joins via the invite code in Join dialog
        t.cloud->signInAs(QStringLiteral("usr_bob"));
        t.settle();
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        t.settle();
        QVERIFY(t.click(QStringLiteral("joinGroupBtn")));
        QVERIFY(t.opened(QStringLiteral("createJoinGroupDialog")));
        QVERIFY(t.click(QStringLiteral("inviteCodeField")));
        t.type(inviteCode);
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
        const QVector<PenProfile> mine{{newId(), QStringLiteral("My own pen"), Texture::Ink, 7, 0xff107c41}};
        ISettings& prefs = *t.services.settings;
        prefs.setPenPresets(prefs.penPresets() << PenPreset{newId(), QStringLiteral("Mine"), mine});
        prefs.setDefaultPenPreset(prefs.penPresets().last().id);
        prefs.setBackgroundPresets(prefs.backgroundPresets() << BackgroundPreset{newId(), QStringLiteral("Black"), {0xff000000, Pattern::Lines, 20}});
        prefs.setDefaultBackgroundPreset(prefs.backgroundPresets().last().id);
        const int localBefore = int(t.library->boards().size());
        QVERIFY(t.click(QStringLiteral("copyToLocalBtn")));
        t.settle();
        QCOMPARE(int(t.library->boards().size()), localBefore + 1);
        QVERIFY(t.find(QStringLiteral("messageAction")));
        QVERIFY(!t.find(QStringLiteral("boardPresets")));               // a preview cannot be changed

        // Clicking "Open" in toast opens the new editable local copy
        QVERIFY(t.click(QStringLiteral("messageAction")));
        QTRY_VERIFY(board->property("isOpen").toBool() && !board->property("isCloudPreview").toBool());
        t.settle();
        QVERIFY(!board->property("readOnly").toBool());
        QVERIFY(t.find(QStringLiteral("toolbar")));
        QCOMPARE(t.session()->pens(), mine);                            // not those of the original
        QCOMPARE(t.doc().style(), sampleBoard(t.services, {}).style);   // but its background, not the default one

        // Return home cleanly
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        t.settle();

        NO_WARNINGS;
    }

    // "Update shared" can be pressed only if there is something new, and once.
    void updateButtonFollowsTheBoard() {
        UiTest t;
        const QString button = QStringLiteral("updateSharedBtn");
        QCOMPARE(openShared(t, 1).size(), 1);
        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(!isOn(t, button));                                      // just shared
        QCOMPARE(t.named(t.window->contentItem()), QString());

        draw(t, 120);
        QVERIFY(isOn(t, button));
        QVERIFY(t.find(QStringLiteral("unpushedDot")));
        t.cloud->holdTransfers();
        QVERIFY(t.click(button));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QVERIFY(isBusy(t, button));
        QVERIFY(!isOn(t, button));
        QVERIFY(!isOn(t, QStringLiteral("shareBoardIconBtn")));
        QVERIFY(!isBusy(t, QStringLiteral("shareBoardIconBtn")));           // only the one that was pressed
        QVERIFY(!t.find(QStringLiteral("unpushedDot")));
        QCOMPARE(t.layoutProblems(), QString());
        maybeShot(t, QStringLiteral("cloud-updating"));
        t.clickAt(t.rect(t.find(button)).center());                     // again
        QMetaObject::invokeMethod(cloud, "updateSharedBoards", Q_ARG(QString, t.session()->boardId().toString(QUuid::WithoutBraces)), Q_ARG(QStringList, {}));
        t.settle();
        QCOMPARE(t.cloud->heldTransfers(), 1);
        t.cloud->releaseTransfers();
        QTRY_VERIFY(!cloud->property("transferActive").toBool());
        t.settle();
        QCOMPARE(version(t, 0), 2);
        QVERIFY(!isBusy(t, button));
        QVERIFY(!isOn(t, button));                                      // nothing new any more
        QVERIFY(isOn(t, QStringLiteral("shareBoardIconBtn")));

        // Drawn while the update is running: that is new again.
        draw(t, 160);
        t.cloud->holdTransfers();
        QVERIFY(t.click(button));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QTest::qWait(5);
        draw(t, 200);
        t.cloud->releaseTransfers();
        QTRY_COMPARE(version(t, 0), 3);
        t.settle();
        QVERIFY(isOn(t, button));

        // Cancelled: still something to update, and it can be tried again.
        t.cloud->holdTransfers();
        QVERIFY(t.click(button));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QMetaObject::invokeMethod(cloud, "cancelTransfer");
        t.settle();
        QCOMPARE(version(t, 0), 3);
        QVERIFY(isOn(t, button));
        QVERIFY(!isBusy(t, button));
        t.cloud->releaseTransfers();
        QVERIFY(t.click(button));
        QTRY_COMPARE(version(t, 0), 4);
        t.settle();
        QVERIFY(!isOn(t, button));

        // It stays like this after closing and opening the board; a new name counts as something new.
        const auto reopen = [&] { return t.click(QStringLiteral("back")) && QTest::qWaitFor([&] { return t.find(QStringLiteral("home")) != nullptr; }, 3000) && t.openFirst(); };
        QVERIFY(reopen());
        QVERIFY(t.find(button));
        QVERIFY(!isOn(t, button));
        QVERIFY(t.library->rename(t.session()->boardId(), QStringLiteral("Another name")));
        t.settle();
        QVERIFY(isOn(t, button));
        QVERIFY(reopen());
        QVERIFY(isOn(t, button));
        QVERIFY(t.click(button));
        QTRY_COMPARE(version(t, 0), 5);
        t.settle();
        QVERIFY(!isOn(t, button));
        NO_WARNINGS;
    }

    // The buttons of a shared board fit beside those at the top right, also while updating.
    void sharedBoardInSmallWindow() {
        UiTest t({720, 480});
        QCOMPARE(openShared(t, 1).size(), 1);
        draw(t, 120);
        const auto inside = [&] {
            const QRectF bar = t.rect(t.find(QStringLiteral("titleBar")));
            for (const char* n : {"title", "updateSharedBtn", "shareBoardIconBtn"}) {
                auto* i = t.find(QLatin1String(n));
                if (!i || !bar.contains(t.rect(i))) return QString::fromLatin1(n);
            }
            return t.rect(t.find(QStringLiteral("title"))).right() <= t.rect(t.find(QStringLiteral("updateSharedBtn"))).left() ? t.layoutProblems() : QStringLiteral("title covers the button");
        };
        maybeShot(t, QStringLiteral("cloud-small-shared"));
        QCOMPARE(inside(), QString());
        t.cloud->holdTransfers();
        QVERIFY(t.click(QStringLiteral("updateSharedBtn")));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        maybeShot(t, QStringLiteral("cloud-small-updating"));
        QCOMPARE(inside(), QString());
        t.cloud->releaseTransfers();
        QTRY_COMPARE(version(t, 0), 2);
        NO_WARNINGS;
    }

    // The picture must show what is uploaded, also while the board is still open.
    void updateRenewsThumbnail() {
        UiTest t;
        const QStringList groups = openShared(t, 1);
        QCOMPARE(groups.size(), 1);
        const QString bid = singleton(t, "Board")->property("shareLinks").toList()[0].toMap().value(QStringLiteral("sharedBoardId")).toString();
        const QByteArray first = t.cloud->storedThumbnail(bid);
        QVERIFY(!QImage::fromData(first).isNull());

        draw(t, 60);
        QVERIFY(t.click(QStringLiteral("updateSharedBtn")));
        QTRY_COMPARE(version(t, 0), 2);
        const QByteArray second = t.cloud->storedThumbnail(bid);
        QVERIFY(!QImage::fromData(second).isNull());
        // The thick red stroke is in the new picture only (a thin ellipse of the same color is in both).
        const auto red = [](const QByteArray& png) {
            const QImage i = QImage::fromData(png).convertToFormat(QImage::Format_RGB32);
            int n = 0;
            for (int y = 0; y < i.height(); ++y) for (int x = 0; x < i.width(); ++x) {
                const QRgb c = i.pixel(x, y);
                n += qRed(c) > 180 && qGreen(c) < 90 && qBlue(c) < 90;
            }
            return n;
        };
        QVERIFY2(red(second) > red(first) + 2000, qPrintable(QStringLiteral("%1 -> %2").arg(red(first)).arg(red(second))));

        // The group shows the board.
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        t.settle(600);
        openGroupScreen(t, groups[0]);
        QTRY_VERIFY(t.find(QStringLiteral("sharedBoardCard")));
        NO_WARNINGS;
    }

    // A group that has the current version cannot be chosen again.
    void dialogsOfferOnlyWhatIsNew() {
        UiTest t;
        const QStringList groups = openShared(t, 2);
        QCOMPARE(groups.size(), 2);
        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(t.click(QStringLiteral("shareBoardIconBtn")));
        QVERIFY(t.opened(QStringLiteral("shareBoardDialog")));
        QVERIFY(!isOn(t, QStringLiteral("shareGroupCheck-0")));
        QVERIFY(!isOn(t, QStringLiteral("shareGroupCheck-1")));
        QVERIFY(!isOn(t, QStringLiteral("shareConfirmBtn")));
        maybeShot(t, QStringLiteral("cloud-share-uptodate"));
        QVERIFY(t.click(QStringLiteral("shareCancelBtn")));

        // One of the two gets the change through the share dialog.
        draw(t, 120);
        QVERIFY(t.click(QStringLiteral("shareBoardIconBtn")));
        QVERIFY(t.opened(QStringLiteral("shareBoardDialog")));
        QVERIFY(t.click(QStringLiteral("shareGroupCheck-0")));
        t.cloud->holdTransfers();
        QVERIFY(t.click(QStringLiteral("shareConfirmBtn")));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QVERIFY(isBusy(t, QStringLiteral("shareConfirmBtn")));
        QVERIFY(!isOn(t, QStringLiteral("shareConfirmBtn")));
        QCOMPARE(t.layoutProblems(), QString());
        maybeShot(t, QStringLiteral("cloud-sharing"));
        t.cloud->releaseTransfers();
        QTRY_VERIFY(!cloud->property("transferActive").toBool());
        t.settle();
        QVERIFY(!t.opened(QStringLiteral("shareBoardDialog")));

        // The other one is all that is left to update.
        QVERIFY(t.click(QStringLiteral("updateSharedBtn")));
        QVERIFY(t.opened(QStringLiteral("updateSharedDialog")));
        QVERIFY(isOn(t, QStringLiteral("updateGroupCheck-0")) != isOn(t, QStringLiteral("updateGroupCheck-1")));
        const int left = isOn(t, QStringLiteral("updateGroupCheck-0")) ? 0 : 1;
        maybeShot(t, QStringLiteral("cloud-update-one"));
        QVERIFY(t.click(QStringLiteral("updateGroupCheck-%1").arg(left)));
        QVERIFY(!isOn(t, QStringLiteral("confirmUpdateShared")));       // none chosen
        QVERIFY(t.click(QStringLiteral("updateGroupCheck-%1").arg(left)));
        t.cloud->holdTransfers();
        QVERIFY(t.click(QStringLiteral("confirmUpdateShared")));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QVERIFY(isBusy(t, QStringLiteral("confirmUpdateShared")));
        QVERIFY(!isOn(t, QStringLiteral("confirmUpdateShared")));
        t.cloud->releaseTransfers();
        QTRY_VERIFY(!cloud->property("transferActive").toBool());
        t.settle();
        QCOMPARE(version(t, 0), 2);
        QCOMPARE(version(t, 1), 2);
        QVERIFY(!isOn(t, QStringLiteral("updateSharedBtn")));

        // From inside a group: the only board is there already.
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        openGroupScreen(t, groups[0]);
        QVERIFY(t.click(QStringLiteral("groupShareBtn")));
        QVERIFY(t.opened(QStringLiteral("shareBoardDialog")));
        QVERIFY(t.find(QStringLiteral("sharePickedUpToDate")));
        QVERIFY(!isOn(t, QStringLiteral("shareConfirmBtn")));
        NO_WARNINGS;
    }

    void groupScreenDuringTransfers() {
        UiTest t;
        const QStringList groups = openShared(t, 1);
        QCOMPARE(groups.size(), 1);
        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(t.click(QStringLiteral("back")));
        QTRY_VERIFY(t.find(QStringLiteral("home")));
        openGroupScreen(t, groups[0]);
        const int boards = int(t.library->boards().size());

        t.cloud->holdTransfers();
        QVERIFY(t.click(QStringLiteral("sharedBoardCard")));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        QVERIFY(t.find(QStringLiteral("previewLoading")));
        QVERIFY(!isOn(t, QStringLiteral("groupShareBtn")));
        QCOMPARE(t.layoutProblems(), QString());
        maybeShot(t, QStringLiteral("cloud-preview-loading"));
        t.clickAt(t.rect(t.find(QStringLiteral("sharedBoardCard"))).center());
        QCOMPARE(t.cloud->heldTransfers(), 1);
        QMetaObject::invokeMethod(cloud, "cancelTransfer");
        t.settle();
        QVERIFY(!t.find(QStringLiteral("previewLoading")));
        QVERIFY(isOn(t, QStringLiteral("groupShareBtn")));
        QVERIFY(!singleton(t, "Board")->property("isOpen").toBool());

        const QString bid = [&] { QVariantMap row; QMetaObject::invokeMethod(cloud->property("sharedBoards").value<QObject*>(), "get", Q_RETURN_ARG(QVariantMap, row), Q_ARG(int, 0)); return row.value(QStringLiteral("id")).toString(); }();
        QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, groups[0]), Q_ARG(QString, bid));
        QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, groups[0]), Q_ARG(QString, bid));
        QTRY_COMPARE(t.cloud->heldTransfers(), 1);
        t.cloud->releaseTransfers();
        QTRY_COMPARE(int(t.library->boards().size()), boards + 1);      // one copy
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

    void copySharedBoardConflictPrompt() {
        UiTest t;
        QVERIFY(t.cloud != nullptr);
        t.cloud->seedUser(QStringLiteral("usr_copy"), QStringLiteral("Copy User"));
        t.cloud->signInAs(QStringLiteral("usr_copy"));
        const CloudGroup g = t.cloud->seedGroup(QStringLiteral("Copy Group"), QStringLiteral("usr_copy"));
        const auto srcId = t.library->add(sampleBoard(t.services, QStringLiteral("Shared Original")), {});
        QVERIFY(srcId);

        QObject* cloud = singleton(t, "Cloud");
        QVERIFY(QMetaObject::invokeMethod(cloud, "refreshGroups"));
        QVERIFY(QMetaObject::invokeMethod(cloud, "shareLocalBoard",
                                          Q_ARG(QString, srcId.value->toString(QUuid::WithoutBraces)),
                                          Q_ARG(QStringList, QStringList{g.id})));
        QTRY_VERIFY(!t.cloud->linksForBoard(*srcId.value).isEmpty());
        const QString sharedBid = t.cloud->linksForBoard(*srcId.value).first().sharedBoardId;

        const int boardsBefore = int(t.services.library->boards().size());
        // First copy proceeds directly
        QVERIFY(QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, g.id), Q_ARG(QString, sharedBid)));
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        const QUuid firstCopyId = t.services.library->boards().first().id;

        // Second copy prompts
        QVERIFY(QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, g.id), Q_ARG(QString, sharedBid)));
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QCOMPARE(t.layoutProblems(), QString());

        // Cancel
        QVERIFY(t.click(QStringLiteral("copyConflictCancel")));
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);

        // Replace keeps count & id
        QVERIFY(QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, g.id), Q_ARG(QString, sharedBid)));
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QVERIFY(t.click(QStringLiteral("copyConflictReplace")));
        t.settle(150);
        QCOMPARE(int(t.services.library->boards().size()), boardsBefore + 1);
        QCOMPARE(t.services.library->boards().first().id, firstCopyId);

        // Create another copy increments count
        QVERIFY(QMetaObject::invokeMethod(cloud, "copySharedBoard", Q_ARG(QString, g.id), Q_ARG(QString, sharedBid)));
        QVERIFY(t.opened(QStringLiteral("copyConflictDialog")));
        QVERIFY(t.click(QStringLiteral("copyConflictNew")));
        QTRY_COMPARE(int(t.services.library->boards().size()), boardsBefore + 2);
        NO_WARNINGS;
    }
#endif
};

WB_TEST_MAIN(CloudUiTest)
#include "test_cloud_ui.moc"
