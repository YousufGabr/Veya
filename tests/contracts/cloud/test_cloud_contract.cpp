#include "BoardFactory.h"
#include "Services.h"
#include "TestMain.h"
#ifndef WB_REAL_CLOUD
#include "FakeCloud.h"
#endif
#include <QSignalSpy>
using namespace wb;

class CloudContractTest : public QObject {
    Q_OBJECT

#ifndef WB_REAL_CLOUD
    static FakeCloudService* fake(wbtest::Modules& m) {
        return static_cast<FakeCloudService*>(m.services.cloud);
    }
#endif

private slots:
    void signedOutAndOfflineErrors() {
        wbtest::Modules m;
        QVERIFY(m.services.cloud != nullptr);
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#endif
        QVERIFY(!m.services.cloud->signedIn());
        QVERIFY(!m.services.cloud->currentUser().has_value());

        CloudError got;
        m.services.cloud->listGroups([&](QVector<CloudGroup>, CloudError e) { got = e; });
        QCOMPARE(got.code, CloudErrorCode::Unauthorized);

#ifndef WB_REAL_CLOUD
        auto* fc = fake(m);
        fc->signIn();
        QVERIFY(fc->signedIn());
        fc->setOffline(true);
        fc->listGroups([&](QVector<CloudGroup>, CloudError e) { got = e; });
        QCOMPARE(got.code, CloudErrorCode::Offline);

        fc->setOffline(false);
        fc->simulateTokenFailure(true);
        fc->listGroups([&](QVector<CloudGroup>, CloudError e) { got = e; });
        QCOMPARE(got.code, CloudErrorCode::Unauthorized);
#endif
    }

    void authAndProfile() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        QSignalSpy authSpy(fc, &ICloudService::authChanged);
        fc->signIn();
        QVERIFY(fc->signedIn());
        QCOMPARE(authSpy.count(), 1);

        CloudError err;
        fc->updateDisplayName(QStringLiteral("Alice"), [&](CloudError e) { err = e; });
        QVERIFY(!err);
        QCOMPARE(fc->currentUser()->displayName, QStringLiteral("Alice"));

        fc->updateDisplayName(QStringLiteral("   "), [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::InvalidData);

        fc->updateDisplayName(QString(81, u'A'), [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::InvalidData);

        fc->refreshProfile([&](CloudError e) { err = e; });
        QVERIFY(!err);

        fc->signOut();
        QVERIFY(!fc->signedIn());
        QCOMPARE(authSpy.count(), 3);
#endif
    }

    void groupsAndRbac() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("owner"), QStringLiteral("Owner"));
        fc->seedUser(QStringLiteral("admin"), QStringLiteral("Admin"));
        fc->seedUser(QStringLiteral("member"), QStringLiteral("Member"));
        fc->seedUser(QStringLiteral("member2"), QStringLiteral("Member Two"));

        fc->signInAs(QStringLiteral("owner"));
        CloudGroup group;
        CloudError err;
        fc->createGroup(QStringLiteral("Design Team"), [&](CloudGroup g, CloudError e) { group = g; err = e; });
        QVERIFY(!err);
        QCOMPARE(group.myRole, GroupRole::Owner);
        QCOMPARE(group.memberCount, 1);

        GroupInvite inv;
        fc->createInvite(group.id, 24, 10, [&](GroupInvite i, CloudError e) { inv = i; err = e; });
        QVERIFY(!err);

        for (const QString& uid : {QStringLiteral("admin"), QStringLiteral("member"), QStringLiteral("member2")}) {
            fc->signInAs(uid);
            fc->joinByInvite(inv.code, [&](CloudGroup, CloudError e) { err = e; });
            QVERIFY(!err);
        }

        // Promote "admin"
        fc->signInAs(QStringLiteral("owner"));
        fc->setMemberRole(group.id, QStringLiteral("admin"), GroupRole::Admin, [&](CloudError e) { err = e; });
        QVERIFY(!err);

        // Member cannot rename, promote, create invites, or delete group
        fc->signInAs(QStringLiteral("member"));
        fc->renameGroup(group.id, QStringLiteral("Nope"), [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);
        fc->setMemberRole(group.id, QStringLiteral("member2"), GroupRole::Admin, [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);
        fc->createInvite(group.id, 24, 1, [&](GroupInvite, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);
        fc->deleteGroup(group.id, [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);

        // Admin can rename and remove regular member, but cannot remove owner or delete group
        fc->signInAs(QStringLiteral("admin"));
        fc->renameGroup(group.id, QStringLiteral("Core Design"), [&](CloudError e) { err = e; });
        QVERIFY(!err);
        fc->removeMember(group.id, QStringLiteral("owner"), [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);
        fc->removeMember(group.id, QStringLiteral("member2"), [&](CloudError e) { err = e; });
        QVERIFY(!err);
        fc->deleteGroup(group.id, [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);

        // Owner cannot leave directly
        fc->signInAs(QStringLiteral("owner"));
        fc->leaveGroup(group.id, [&](CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);

        // Member can leave
        fc->signInAs(QStringLiteral("member"));
        fc->leaveGroup(group.id, [&](CloudError e) { err = e; });
        QVERIFY(!err);

        // Owner deletes group
        fc->signInAs(QStringLiteral("owner"));
        fc->deleteGroup(group.id, [&](CloudError e) { err = e; });
        QVERIFY(!err);
        QVector<CloudGroup> groups;
        fc->listGroups([&](QVector<CloudGroup> list, CloudError e) { groups = list; err = e; });
        QVERIFY(!err);
        QVERIFY(groups.isEmpty());
#endif
    }

    void invitesAndMemberCap() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("owner"), QStringLiteral("Owner"));
        fc->signInAs(QStringLiteral("owner"));
        CloudGroup group;
        CloudError err;
        fc->createGroup(QStringLiteral("Big Class"), [&](CloudGroup g, CloudError e) { group = g; err = e; });
        QVERIFY(!err);

        // Limited-use invite
        GroupInvite limited;
        fc->createInvite(group.id, 12, 1, [&](GroupInvite i, CloudError e) { limited = i; err = e; });
        QVERIFY(!err);
        QVERIFY(limited.joinUrl.startsWith(QLatin1String("whiteboard://join/")));

        fc->seedUser(QStringLiteral("u1"), QStringLiteral("U1"));
        fc->signInAs(QStringLiteral("u1"));
        fc->joinByInvite(limited.code.toLower(), [&](CloudGroup, CloudError e) { err = e; });
        QVERIFY(!err);
        // Joining again returns Conflict (or limited reached)
        fc->seedUser(QStringLiteral("u2"), QStringLiteral("U2"));
        fc->signInAs(QStringLiteral("u2"));
        fc->joinByInvite(limited.code, [&](CloudGroup, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);

        // Revoked invite fails
        fc->signInAs(QStringLiteral("owner"));
        GroupInvite revoked;
        fc->createInvite(group.id, 12, 0, [&](GroupInvite i, CloudError e) { revoked = i; err = e; });
        QVERIFY(!err);
        fc->revokeInvite(group.id, revoked.code, [&](CloudError e) { err = e; });
        QVERIFY(!err);
        fc->signInAs(QStringLiteral("u2"));
        fc->joinByInvite(revoked.code, [&](CloudGroup, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::NotFound);

        // Expired invite fails
        fc->signInAs(QStringLiteral("owner"));
        GroupInvite expired;
        fc->createInvite(group.id, 1, 0, [&](GroupInvite i, CloudError e) { expired = i; err = e; });
        QVERIFY(!err);
        fc->expireInvite(expired.code);
        fc->signInAs(QStringLiteral("u2"));
        fc->joinByInvite(expired.code, [&](CloudGroup, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::Forbidden);

        // 100-member cap
        fc->signInAs(QStringLiteral("owner"));
        GroupInvite open;
        fc->createInvite(group.id, 24, 0, [&](GroupInvite i, CloudError e) { open = i; err = e; });
        QVERIFY(!err);
        for (int i = 3; i <= 100; ++i) {
            const QString uid = QStringLiteral("u%1").arg(i);
            fc->seedUser(uid, uid);
            fc->signInAs(uid);
            fc->joinByInvite(open.code, [&](CloudGroup, CloudError e) { err = e; });
            QVERIFY2(!err, qPrintable(err.message));
        }
        // Member #101 must be rejected with QuotaExceeded
        fc->seedUser(QStringLiteral("u101"), QStringLiteral("Overflow"));
        fc->signInAs(QStringLiteral("u101"));
        fc->joinByInvite(open.code, [&](CloudGroup, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::QuotaExceeded);
#endif
    }

    void multiGroupShareUpdatePreviewAndCopy() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("alice"), QStringLiteral("Alice"));
        fc->seedUser(QStringLiteral("bob"), QStringLiteral("Bob"));
        fc->signInAs(QStringLiteral("alice"));

        CloudGroup g1, g2;
        CloudError err;
        fc->createGroup(QStringLiteral("Group One"), [&](CloudGroup g, CloudError e) { g1 = g; err = e; });
        QVERIFY(!err);
        fc->createGroup(QStringLiteral("Group Two"), [&](CloudGroup g, CloudError e) { g2 = g; err = e; });
        QVERIFY(!err);

        GroupInvite inv;
        fc->createInvite(g1.id, 24, 5, [&](GroupInvite i, CloudError e) { inv = i; err = e; });
        QVERIFY(!err);
        fc->signInAs(QStringLiteral("bob"));
        fc->joinByInvite(inv.code, [&](CloudGroup, CloudError e) { err = e; });
        QVERIFY(!err);

        // Alice creates and shares one board to both groups
        fc->signInAs(QStringLiteral("alice"));
        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.boardId = newId();
        snap.title = QStringLiteral("Shared Lecture");
        snap.pens = m.services.settings->penPresets().first().pens;
        snap.modified = 1000;

        QImage thumb(16, 16, QImage::Format_ARGB32);
        thumb.fill(Qt::blue);

        QSignalSpy linksSpy(fc, &ICloudService::linksChanged);
        SharedBoard sb1, sb2;
        fc->shareBoard(g1.id, snap, assets, thumb, nullptr, [&](SharedBoard b, CloudError e) { sb1 = b; err = e; });
        QVERIFY2(!err, qPrintable(err.message));
        fc->shareBoard(g2.id, snap, assets, thumb, nullptr, [&](SharedBoard b, CloudError e) { sb2 = b; err = e; });
        QVERIFY2(!err, qPrintable(err.message));

        const auto links = fc->linksForBoard(snap.boardId);
        QCOMPARE(links.size(), 2);
        QCOMPARE(linksSpy.count(), 2);

        // Update both shared links with a new version
        snap.title = QStringLiteral("Shared Lecture v2");
        snap.modified = 2000;
        for (const auto& link : links) {
            SharedBoard updated;
            fc->updateSharedBoard(link, snap, assets, thumb, nullptr,
                                  [&](SharedBoard b, CloudError e) { updated = b; err = e; });
            QVERIFY2(!err, qPrintable(err.message));
            QCOMPARE(updated.version, 2);
            QCOMPARE(updated.title, QStringLiteral("Shared Lecture v2"));
        }

        // Bob opens a read-only preview of the updated board
        fc->signInAs(QStringLiteral("bob"));
        std::shared_ptr<IBoardSession> preview;
        SharedBoard meta;
        fc->openPreview(g1.id, sb1.id, nullptr,
                        [&](std::shared_ptr<IBoardSession> s, SharedBoard b, CloudError e) {
                            preview = std::move(s);
                            meta = b;
                            err = e;
                        });
        QVERIFY2(!err, qPrintable(err.message));
        QVERIFY(preview != nullptr);
        QVERIFY(preview->readOnly());
        QCOMPARE(preview->title(), QStringLiteral("Shared Lecture v2"));
        QCOMPARE(preview->document().count(), snap.objects.size());
        QCOMPARE(preview->saveState(), SaveState::Saved);
        QVERIFY(preview->flush(100));
        QCOMPARE(meta.version, 2);

        // Bob copies the preview to his local library
        const QVector<PenProfile> mine{{newId(), QStringLiteral("My own pen"), Texture::Ink, 7, 0xff107c41}};
        m.services.settings->setPenPresets(m.services.settings->penPresets() << PenPreset{newId(), QStringLiteral("Mine"), mine});
        m.services.settings->setDefaultPenPreset(m.services.settings->penPresets().last().id);
        QVERIFY(snap.pens != mine);
        QUuid copiedId;
        fc->copyToLocal(g1.id, sb1.id, *m.services.library, nullptr,
                        [&](QUuid id, CloudError e) { copiedId = id; err = e; });
        QVERIFY2(!err, qPrintable(err.message));
        QVERIFY(!copiedId.isNull());
        QVERIFY(copiedId != snap.boardId);
        const auto opened = m.services.library->open(copiedId);
        QVERIFY(opened.session != nullptr);
        QCOMPARE(opened.session->title(), QStringLiteral("Shared Lecture v2"));
        QCOMPARE(opened.session->document().count(), snap.objects.size());
        QCOMPARE(opened.session->document().style(), snap.style);        // of the original
        QCOMPARE(opened.session->pens(), mine);                          // of this user
#endif
    }

    void likesLikersAndSorting() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("a"), QStringLiteral("Alice"));
        fc->seedUser(QStringLiteral("b"), QStringLiteral("Bob"));
        fc->seedUser(QStringLiteral("c"), QStringLiteral("Carol"));
        fc->signInAs(QStringLiteral("a"));

        CloudGroup group;
        CloudError err;
        fc->createGroup(QStringLiteral("Math"), [&](CloudGroup g, CloudError e) { group = g; err = e; });
        QVERIFY(!err);
        GroupInvite inv;
        fc->createInvite(group.id, 24, 10, [&](GroupInvite i, CloudError e) { inv = i; err = e; });
        QVERIFY(!err);
        fc->signInAs(QStringLiteral("b"));
        fc->joinByInvite(inv.code, [&](CloudGroup, CloudError e) { err = e; });
        QVERIFY(!err);
        fc->signInAs(QStringLiteral("c"));
        fc->joinByInvite(inv.code, [&](CloudGroup, CloudError e) { err = e; });
        QVERIFY(!err);

        fc->signInAs(QStringLiteral("a"));
        const auto makeSnap = [&](const QString& title) {
            BoardSnapshot s;
            s.boardId = newId();
            s.title = title;
            s.pens = m.services.settings->penPresets().first().pens;
            return s;
        };
        SharedBoard sAlpha, sBeta, sGamma;
        fc->shareBoard(group.id, makeSnap(QStringLiteral("Gamma")), {}, {}, nullptr,
                       [&](SharedBoard b, CloudError e) { sGamma = b; err = e; });
        QVERIFY(!err);
        fc->shareBoard(group.id, makeSnap(QStringLiteral("Alpha")), {}, {}, nullptr,
                       [&](SharedBoard b, CloudError e) { sAlpha = b; err = e; });
        QVERIFY(!err);
        fc->shareBoard(group.id, makeSnap(QStringLiteral("Beta")), {}, {}, nullptr,
                       [&](SharedBoard b, CloudError e) { sBeta = b; err = e; });
        QVERIFY(!err);

        // Idempotent like & unlike
        bool liked = false;
        int count = -1;
        fc->setBoardLiked(group.id, sAlpha.id, true, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && liked && count == 1);
        fc->setBoardLiked(group.id, sAlpha.id, true, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && liked && count == 1);

        fc->signInAs(QStringLiteral("b"));
        fc->setBoardLiked(group.id, sAlpha.id, true, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && liked && count == 2);
        fc->setBoardLiked(group.id, sGamma.id, true, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && liked && count == 1);

        fc->signInAs(QStringLiteral("c"));
        fc->setBoardLiked(group.id, sAlpha.id, true, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && liked && count == 3);

        // Liked-by list is newest first
        QVector<BoardLiker> likers;
        fc->listLikers(group.id, sAlpha.id, [&](QVector<BoardLiker> l, CloudError e) { likers = l; err = e; });
        QVERIFY(!err);
        QCOMPARE(likers.size(), 3);
        QCOMPARE(likers[0].displayName, QStringLiteral("Carol"));
        QCOMPARE(likers[1].displayName, QStringLiteral("Bob"));
        QCOMPARE(likers[2].displayName, QStringLiteral("Alice"));

        // Sort by Most Liked
        QVector<SharedBoard> boards;
        fc->listBoards(group.id, BoardSort::Likes, {}, [&](QVector<SharedBoard> l, CloudError e) { boards = l; err = e; });
        QVERIFY(!err);
        QCOMPARE(boards[0].title, QStringLiteral("Alpha"));
        QCOMPARE(boards[0].likeCount, 3);
        QCOMPARE(boards[1].title, QStringLiteral("Gamma"));
        QCOMPARE(boards[2].title, QStringLiteral("Beta"));

        // Sort by Name
        fc->listBoards(group.id, BoardSort::Name, {}, [&](QVector<SharedBoard> l, CloudError e) { boards = l; err = e; });
        QCOMPARE(boards[0].title, QStringLiteral("Alpha"));
        QCOMPARE(boards[1].title, QStringLiteral("Beta"));
        QCOMPARE(boards[2].title, QStringLiteral("Gamma"));

        // Search filter
        fc->listBoards(group.id, BoardSort::Updated, QStringLiteral("gam"),
                       [&](QVector<SharedBoard> l, CloudError e) { boards = l; err = e; });
        QCOMPARE(boards.size(), 1);
        QCOMPARE(boards[0].title, QStringLiteral("Gamma"));

        // Idempotent unlike
        fc->setBoardLiked(group.id, sAlpha.id, false, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && !liked && count == 2);
        fc->setBoardLiked(group.id, sAlpha.id, false, [&](bool l, int c, CloudError e) { liked = l; count = c; err = e; });
        QVERIFY(!err && !liked && count == 2);
#endif
    }

    void corruptedBundleAndAssetRejected() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("alice"), QStringLiteral("Alice"));
        fc->signInAs(QStringLiteral("alice"));
        CloudGroup g;
        CloudError err;
        fc->createGroup(QStringLiteral("Security"), [&](CloudGroup grp, CloudError e) { g = grp; err = e; });
        QVERIFY(!err);

        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.boardId = newId();
        snap.title = QStringLiteral("With Assets");
        snap.pens = m.services.settings->penPresets().first().pens;
        SharedBoard sb;
        fc->shareBoard(g.id, snap, assets, {}, nullptr, [&](SharedBoard b, CloudError e) { sb = b; err = e; });
        QVERIFY(!err);

        // Corrupt an asset
        const AssetHash firstHash = assets.keys().first();
        fc->corruptStoredBoardAsset(g.id, sb.id, firstHash, QByteArrayLiteral("tampered"));
        fc->openPreview(g.id, sb.id, nullptr,
                        [&](std::shared_ptr<IBoardSession>, SharedBoard, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::InvalidData);

        // Corrupt the bundle itself
        fc->corruptStoredBoardBundle(g.id, sb.id, QByteArrayLiteral("not a share bundle"));
        fc->copyToLocal(g.id, sb.id, *m.services.library, nullptr, [&](QUuid, CloudError e) { err = e; });
        QCOMPARE(err.code, CloudErrorCode::InvalidData);
#endif
    }

    void deleteAccountCleansUp() {
        wbtest::Modules m;
#ifdef WB_REAL_CLOUD
        if (!m.services.cloud->configured()) QSKIP("Real cloud service is not configured in this build.");
#else
        auto* fc = fake(m);
        fc->seedUser(QStringLiteral("alice"), QStringLiteral("Alice"));
        fc->seedUser(QStringLiteral("bob"), QStringLiteral("Bob"));
        fc->signInAs(QStringLiteral("alice"));
        CloudGroup g;
        CloudError err;
        fc->createGroup(QStringLiteral("Temp"), [&](CloudGroup grp, CloudError e) { g = grp; err = e; });
        QVERIFY(!err);

        BoardSnapshot snap;
        snap.boardId = newId();
        snap.title = QStringLiteral("Will Vanish");
        snap.pens = m.services.settings->penPresets().first().pens;
        fc->shareBoard(g.id, snap, {}, {}, nullptr, [&](SharedBoard, CloudError e) { err = e; });
        QVERIFY(!err);
        QCOMPARE(fc->linksForBoard(snap.boardId).size(), 1);

        fc->deleteAccount([&](CloudError e) { err = e; });
        QVERIFY(!err);
        QVERIFY(!fc->signedIn());
        QVERIFY(fc->linksForBoard(snap.boardId).isEmpty());
#endif
    }
};

WB_TEST_MAIN(CloudContractTest)
#include "test_cloud_contract.moc"
