// What happens over time: nothing may flicker or jump, nothing is drawn without need, nothing is left behind.
#include "RenderBoard.h"
#include <windows.h>
#include <psapi.h>
using namespace wb;
static double privateMegabytes() {
    PROCESS_MEMORY_COUNTERS_EX c{};
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof c);
    return double(c.PrivateUsage) / (1 << 20);
}
// Takes every frame until the canvas rests, and compares each with the picture it should stay like.
static QString steady(wbtest::TestBoard& b, const QImage& want, const QString& name, double share = 0.0004, int tolerance = 40) {
    int frames = 0, rest = 0;
    for (; frames < 2000 && rest < 4; ++frames) {
        const QImage i = b.grab();
        const auto d = wbtest::compare(want, i, tolerance);
        if (d.changed > share) {
            want.save(name + QStringLiteral("-want.png")); i.save(name + QStringLiteral("-got.png")); d.picture.save(name + QStringLiteral("-difference.png"));
            return QStringLiteral("%1: frame %2 differs in %3 %").arg(name).arg(frames).arg(d.changed * 100);
        }
        rest = wbtest::real(b).settled() ? rest + 1 : 0;
    }
    return rest ? QString() : QStringLiteral("no rest");
}
class T : public QObject {
    Q_OBJECT
private slots:
    void finishedStrokeDoesNotJump_data() {
        QTest::addColumn<int>("texture"); QTest::addColumn<bool>("clearFirst"); QTest::addColumn<double>("zoom");
        const char* names[] = {"pen", "ink", "pencil", "highlighter"};
        for (int t = 0; t < 4; ++t) for (bool f : {false, true}) for (double z : {0.2, 1.0, 4.0})
            QTest::addRow("%s-%s-%d", names[t], f ? "cleared-first" : "applied-first", int(z * 100)) << t << f << z;
    }
    void finishedStrokeDoesNotJump() {
        QFETCH(int, texture); QFETCH(bool, clearFirst); QFETCH(double, zoom);
        wbtest::TestBoard b(wbtest::handwriting(60));
        b.canvas->setView({{150, 60}, zoom}, false);
        for (int round = 0; round < 3; ++round) {
            auto s = b.services.newStroke();
            s->begin({{}, {}, Texture(texture), texture == 3 ? 20.f : 7.f, texture == 3 ? 0xffffe600 : 0xff1040a0}, zoom);
            for (int i = 0; i < 160; ++i) {
                s->add({QPointF(20 + i * 1.7, 40 + 30 * round + std::sin(i * 0.1) * 25), 0.3 + 0.4 * std::abs(std::sin(i * 0.05)), true, i * 7000});
                b.canvas->setLive(&s->live());
                if (i % 40 == 0) b.grab();
            }
            const QImage live = wbtest::finished(b);
            if (clearFirst) b.canvas->setLive(nullptr);
            b.doc().apply({{}, {{nullptr, s->finish()}}, {}, {}});
            if (!clearFirst) b.canvas->setLive(nullptr);
            const QString e = steady(b, live, QString::fromLatin1(QTest::currentDataTag()));
            QVERIFY2(e.isEmpty(), qPrintable(e));
        }
    }
    void nextStrokeWhileTheLastIsBuilt() {
        wbtest::TestBoard b;
        for (int k = 0; k < 40; ++k) {
            auto s = b.services.newStroke();
            s->begin({{}, {}, Texture::Pen, 6, 0xff000000}, 1);
            for (int i = 0; i < 30; ++i) { s->add({QPointF(-200 + i * 4, -200 + k * 10), 0.5, false, i * 7000}); b.canvas->setLive(&s->live()); }
            b.doc().apply({{}, {{nullptr, s->finish()}}, {}, {}});
            b.canvas->setLive(nullptr);
            const QImage i = b.grab();
            for (int q = 0; q <= k; ++q) QVERIFY2(b.pixel(i, {-150, -200.0 + q * 10}).red() < 60, "a finished stroke is missing");
        }
    }
    void cancelledStrokeDisappears() {
        wbtest::TestBoard b;
        const QImage empty = wbtest::finished(b);
        LiveInk l;
        l.stroke = {Texture::Pen, 0xff000000, 10, {{0, 0, 0.5f}, {50, 0, 0.5f}}};
        b.canvas->setLive(&l);
        QVERIFY(b.grab() != empty);
        b.canvas->setLive(nullptr);
        QCOMPARE(b.grab(), empty);
    }
    void droppingDoesNotJump() {
        AssetMap a;
        wbtest::TestBoard b(wbtest::everything(a, false), a, {1000, 760});
        wbtest::finished(b);
        for (int round = 0; round < 6; ++round) {
            QSet<ObjectId> ids;
            QVector<Change> changes;
            const QPointF delta(12 + round, -7);
            const auto all = b.doc().inOrder();
            for (qsizetype i = round % 3; i < all.size(); i += 1 + round % 3) {
                ids << all[i]->id;
                changes << Change{nullptr, round % 2 ? moved(all[i], delta) : rotated(all[i], 5, {0, 0})};
            }
            b.canvas->lift(ids, round % 2 ? QTransform::fromTranslate(delta.x(), delta.y()) : QTransform().rotate(5));
            const QImage lifted = wbtest::finished(b);
            if (round % 4 < 2) { b.doc().apply({{}, changes, {}, {}}); b.canvas->drop(); }
            else { b.canvas->drop(); b.doc().apply({{}, changes, {}, {}}); }
            const QString e = steady(b, lifted, QStringLiteral("drop%1").arg(round), 0.004);   // texts and grain are placed anew
            QVERIFY2(e.isEmpty(), qPrintable(e));
        }
    }
    void resizingAndShapesDoNotJump() {
        wbtest::TestBoard b(wbtest::handwriting(300));
        b.canvas->setView({{400, 100}, 0.7}, false);
        wbtest::finished(b);
        QVector<ObjectPtr> big;
        QVector<Change> changes;
        for (const auto& o : b.doc().inOrder()) { big << resized(o, 1.3, 1.2, {0, 0}, ThicknessPolicy::Never); changes << Change{nullptr, big.last()}; }
        const auto shape = wbtest::shape(ShapeKind::Ellipse, {400, 100}, {200, 100}, 6, 0xffd02020);    // not in the document yet
        big << shape;
        changes << Change{nullptr, shape};
        b.canvas->setPreview(big);
        const QImage preview = wbtest::finished(b);
        QVERIFY(b.pixel(preview, {500, 100}).red() > 180 && b.pixel(preview, {500, 100}).green() < 90);
        b.doc().apply({{}, changes, {}, {}});
        b.canvas->setPreview({});
        const QString e = steady(b, preview, QStringLiteral("resize"));
        QVERIFY2(e.isEmpty(), qPrintable(e));
    }
    void previewsKeepTheirPlace() {                      // the eraser hides a stroke and previews its pieces, which have new ids
        wbtest::TestBoard b;
        const auto line = [&](double y, QRgb c) { return wbtest::stroke({-150, y}, {150, y}, Texture::Pen, 30, c); };
        const auto across = [&](double x, QRgb c) { return wbtest::stroke({x, -200}, {x, 200}, Texture::Pen, 30, c); };
        const auto under = across(-50, 0xff00a000), victim = line(0, 0xffc00000), over = across(50, 0xff0000c0);
        // All three in one chunk, and in different chunks with other things between them.
        for (int between : {0, 100}) {
            for (const auto& o : {under, victim, over}) {
                b.doc().apply({{}, {{nullptr, o}}, {}, {}});
                for (int i = 0; i < between; ++i) b.doc().apply({{}, {{nullptr, wbtest::stroke({i * 2.0, 250}, {i * 2.0 + 5, 260})}}, {}, {}});
            }
            wbtest::finished(b);
            FragmentData f;
            f.color = 0xffc00000;
            f.rings = {QPolygonF{{-65, -10}, {65, -10}, {65, 10}, {-65, 10}}};
            QVector<ObjectPtr> pieces;
            for (double x : {-70.0, 70.0}) { Object p; p.origin = {x, 0}; p.data = f; p.z = b.doc().object(victim->id)->z; pieces << makeObject(p); }
            std::swap(pieces[0], pieces[1]);             // the order they are given in does not matter
            b.canvas->setHidden({victim->id});
            b.canvas->setPreview(pieces);
            const QImage i = wbtest::finished(b);
            QCOMPARE(b.pixel(i, {-50, 0}), QColor(0xffc00000));
            QCOMPARE(b.pixel(i, {50, 0}), QColor(0xff0000c0));
            QCOMPARE(b.pixel(i, {100, 0}), QColor(0xffc00000));
            QCOMPARE(b.pixel(i, {0, 0}), QColor(Qt::white));
            b.doc().apply({{}, {{victim, nullptr}, {nullptr, pieces[0]}, {nullptr, pieces[1]}}, {}, {}});
            b.canvas->setPreview({});
            b.canvas->setHidden({});
            const QString e = steady(b, i, QStringLiteral("pieces%1").arg(between));
            QVERIFY2(e.isEmpty(), qPrintable(e));

            Object top;                                  // without z: a new shape, above everything
            top.origin = {50, 0}; top.data = f;
            b.canvas->setPreview({makeObject(top)});
            QCOMPARE(b.pixel(wbtest::finished(b), {50, 0}), QColor(0xffc00000));
            // A known object keeps its place, even if it comes from outside the view, or without z.
            Object known = *b.doc().object(under->id);
            for (bool z : {true, false}) {
                if (!z) known.z.clear();
                known.origin = {100, 0};
                b.canvas->setPreview({makeObject(known)});
                const QImage k = wbtest::finished(b);
                QCOMPARE(b.pixel(k, {100, 0}), QColor(0xffc00000));
                QCOMPARE(b.pixel(k, {100, 100}), QColor(0xff00a000));
            }
            b.canvas->setPreview({});
            QVector<Change> all;
            for (const auto& o : b.doc().inOrder()) all << Change{o, nullptr};
            b.doc().apply({{}, all, {}, {}});
        }
    }
    void erasingDoesNotFlicker() {                       // the pieces appear in the same frame in which the stroke goes
        wbtest::TestBoard b(wbtest::handwriting(200));
        const auto line = wbtest::stroke({-150, -100}, {150, -100}, Texture::Pen, 30, 0xffc00000);
        b.doc().apply({{}, {{nullptr, line}}, {}, {}});
        wbtest::finished(b);
        FragmentData f;
        f.color = 0xffc00000;
        f.rings = {QPolygonF{{-60, -10}, {60, -10}, {60, 10}, {-60, 10}}};
        Object left, right;
        left.origin = {-85, -100}; right.origin = {85, -100}; left.data = right.data = f; left.z = right.z = b.doc().object(line->id)->z;
        b.canvas->setFaded({line->id});
        wbtest::finished(b);
        b.doc().apply({{}, {{line, nullptr}, {nullptr, makeObject(left)}, {nullptr, makeObject(right)}}, {}, {}});
        b.canvas->setFaded({});
        bool sawNew = false;
        for (int k = 0; k < 300 && !(sawNew && wbtest::real(b).settled()); ++k) {
            const QImage i = b.grab();
            const int side = b.pixel(i, {85, -100}).green(), middle = b.pixel(i, {0, -100}).green();
            const bool old = side > 150 && side < 200 && std::abs(side - middle) < 3, now = side < 20 && middle > 250;
            QVERIFY2(old || now, qPrintable(QStringLiteral("frame %1: %2 %3").arg(k).arg(side).arg(middle)));
            QVERIFY(!(sawNew && old));
            sawNew = sawNew || now;
        }
        QVERIFY(sawNew);
    }
    void animation() {
        wbtest::TestBoard b(wbtest::handwriting(50));
        QVector<double> zooms;
        connect(b.canvas->item(), SIGNAL(viewChanged()), this, SLOT(count()));
        m_count = 0;
        const QPointF fixed = b.canvas->toBoard({100, 100});
        BOOL allowed = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &allowed, 0);
        const double z = 4;
        const Viewport to{fixed - (QPointF(100, 100) - QPointF(400, 300)) / z, z};
        QElapsedTimer clock;
        clock.start();
        b.canvas->setView(to, true);
        while (b.canvas->view().zoom < z && clock.elapsed() < 2000) {
            QCoreApplication::processEvents();
            QVERIFY(QLineF(b.canvas->toScreen(fixed), QPointF(100, 100)).length() < 1e-6);   // the point under the cursor stays
        }
        qInfo() << "animation" << clock.elapsed() << "ms," << m_count << "steps; Windows allows animations:" << bool(allowed);
        QCOMPARE(b.canvas->view().center, to.center);
        QVERIFY(clock.elapsed() < 400);
        if (allowed) QVERIFY(clock.elapsed() > 80 && m_count > 3); else QCOMPARE(m_count, 1);
        b.canvas->setView({{0, 0}, 1}, true);
        QTest::qWait(40);
        b.canvas->zoomAt({400, 300}, 1.1);               // input stops the animation
        const Viewport now = b.canvas->view();
        QTest::qWait(200);
        QCOMPARE(b.canvas->view().center, now.center);
        QCOMPARE(b.canvas->view().zoom, now.zoom);
    }
    void idle() {
        AssetMap a;
        wbtest::TestBoard b(wbtest::everything(a, false, Pattern::Dots), a);
        b.canvas->setSelectionFrame(SelectionFrame{{0, 0}, {100, 100}, 0, true, {}});
        wbtest::finished(b);
        QTest::qWait(500);
        std::atomic<int> frames = 0;
        connect(&b.view, &QQuickWindow::afterRendering, &b.view, [&] { ++frames; }, Qt::DirectConnection);
        QTest::qWait(10000);
        QCOMPARE(frames.load(), 0);
        b.canvas->setView(b.canvas->view(), false);      // asking for the same again draws nothing either
        b.canvas->setHidden({}); b.canvas->setFaded({}); b.canvas->drop(); b.canvas->setPreview({}); b.canvas->setLive(nullptr); b.canvas->setMarquee({}); b.canvas->setEraserCircle({});
        QTest::qWait(300);
        QCOMPARE(frames.load(), 0);
        b.canvas->setMarquee(QRectF(0, 0, 10, 10));
        QTRY_VERIFY(frames.load() > 0);
        QTest::qWait(300);
        QVERIFY(frames.load() <= 3);
    }
    void sceneGraphIsLost() {                            // for example when the graphics driver restarts
        AssetMap a;
        wbtest::TestBoard b(wbtest::everything(a, false), a, {1000, 760});
        const QImage before = wbtest::finished(b);
        b.view.setPersistentSceneGraph(false);
        b.view.setPersistentGraphics(false);
        b.view.hide();
        b.view.releaseResources();
        QTest::qWait(200);
        QVERIFY(wbtest::showTestWindow(b.view));
        const QString e = [&] { wbtest::finished(b); return steady(b, before, QStringLiteral("lost")); }();
        QVERIFY2(e.isEmpty(), qPrintable(e));
    }
    void hundredBoards() {
        wbtest::TestBoard b;
        const auto session = b.session;
        // The same few boards again and again, because the stand-in for storage keeps every board it ever had.
        std::vector<std::shared_ptr<IBoardSession>> open;
        for (int i = 0; i < 4; ++i) {
            AssetMap a;
            auto s = i % 2 ? wbtest::handwriting(1500, quint32(i)) : wbtest::everything(a, i == 0);
            s.boardId = newId();
            open.push_back(b.modules.board(s, a));
            QVERIFY(open.back());
        }
        const auto boards = [&](int count) {
            for (int i = 0; i < count; ++i) {
                IBoardSession& s = *open[size_t(i) % open.size()];
                b.canvas->setSession(&s);
                b.canvas->setView({{0, 0}, 0.3 + (i % 5) * 0.4}, false);
                for (int k = 0; k < 4; ++k) { b.grab(); QTest::qWait(5); }
                b.canvas->setSession(nullptr);
                b.services.content->release(s.assets());
                b.grab();
            }
        };
        boards(100);                                     // fills caches of Qt and the graphics driver
        // The number swings by up to 8 MB in both directions, so the middle of six is compared with the middle of six.
        // WB_MEMORY_ROUNDS=80 shows that it does not climb over 4,000 boards.
        QVector<double> rounds;
        for (int i = 0, n = std::max(12, qEnvironmentVariableIntValue("WB_MEMORY_ROUNDS")); i < n; ++i) { boards(50); rounds << privateMegabytes(); }
        qInfo() << "memory after every 50 boards, MB:" << rounds;
        const auto middle = [](QVector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
        QVERIFY2(middle(rounds.last(6)) - middle(rounds.first(6)) < 4, "memory grows with every board");
        b.canvas->setSession(session.get());
    }
public slots:
    void count() { ++m_count; }
private:
    int m_count = 0;
};
WB_TEST_MAIN(T)
#include "test_motion.moc"
