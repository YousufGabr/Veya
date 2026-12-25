// Pictures of every object type at five zoom levels, on light and dark boards, compared twice:
// with an independent drawing by QPainter, and with stored pictures in reference/.
#include "RenderBoard.h"
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void everything_data() {
        QTest::addColumn<bool>("dark");
        QTest::addColumn<double>("zoom");
        QTest::addColumn<QPointF>("center");
        for (bool dark : {false, true}) {
            const char* n = dark ? "dark" : "light";
            QTest::addRow("%s-005", n) << dark << 0.05 << QPointF(0, 0);
            QTest::addRow("%s-025", n) << dark << 0.25 << QPointF(0, 0);
            QTest::addRow("%s-100", n) << dark << 1.0 << QPointF(0, 0);
            QTest::addRow("%s-300-ink", n) << dark << 3.0 << QPointF(-100, -230);
            QTest::addRow("%s-300-text", n) << dark << 3.0 << QPointF(330, -270);
            QTest::addRow("%s-1000-text", n) << dark << 10.0 << QPointF(330, -300);
            QTest::addRow("%s-1000-pencil", n) << dark << 10.0 << QPointF(-60, -185);
            QTest::addRow("%s-1000-shapes", n) << dark << 10.0 << QPointF(-240, 40);
        }
    }
    void everything() {
        QFETCH(bool, dark); QFETCH(double, zoom); QFETCH(QPointF, center);
        AssetMap a;
        const auto s = wbtest::everything(a, dark);
        wbtest::TestBoard b(s, a, {1000, 760});
        b.canvas->setView({center, zoom}, false);
        const QImage i = wbtest::finished(b);
        const QString name = QString::fromLatin1(QTest::currentDataTag());
        i.save(name + QStringLiteral(".png"));
        const QImage p = wbtest::painted(b);
        p.save(name + QStringLiteral("-painter.png"));
        const auto d = wbtest::compare(i, p, 48);
        d.picture.save(name + QStringLiteral("-against-painter.png"));
        qInfo("%s: %.3f %% of the pixels differ from QPainter, mean %.3f", QTest::currentDataTag(), d.changed * 100, d.mean);
        // Edges of letters: Qt Quick and QPainter smooth them differently, which counts where text fills the picture.
        QVERIFY2(d.changed < (name.endsWith(QStringLiteral("text")) ? 0.01 : 0.005), "differs from the drawing by QPainter");
        const QString e = wbtest::matchesReference(i, QStringLiteral(WB_REFERENCES "/%1.png").arg(name));
        QVERIFY2(e.isEmpty(), qPrintable(e));
    }
    void patterns_data() {
        QTest::addColumn<int>("pattern"); QTest::addColumn<bool>("dark"); QTest::addColumn<double>("zoom");
        const char* names[] = {"none", "dots", "grid", "lines"};
        for (int p = 1; p < 4; ++p) for (double z : {0.4, 1.0, 2.5}) QTest::addRow("pattern-%s-%d", names[p], int(z * 100)) << p << (p == 2) << z;
    }
    void patterns() {
        QFETCH(int, pattern); QFETCH(bool, dark); QFETCH(double, zoom);
        BoardSnapshot s;
        s.style = {dark ? 0xff20242c : 0xfffffef8, Pattern(pattern), 32};
        wbtest::TestBoard b(s, {}, {300, 200});
        b.canvas->setView({{5, 9}, zoom}, false);
        const QImage i = wbtest::finished(b);
        i.save(QString::fromLatin1(QTest::currentDataTag()) + QStringLiteral(".png"));
        const QPoint at = b.at({0, 0}).toPoint(), off = b.at({16, 16}).toPoint();
        bool found = false;                              // lines sit on whole pixels, up to one beside the exact place
        for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) found = found || i.pixelColor(at + QPoint(x, y)) != QColor(s.style.background);
        QVERIFY(found);
        QCOMPARE(i.pixelColor(off), QColor(s.style.background));
        const QString e = wbtest::matchesReference(i, QStringLiteral(WB_REFERENCES "/%1.png").arg(QString::fromLatin1(QTest::currentDataTag())));
        QVERIFY2(e.isEmpty(), qPrintable(e));
    }
    void overlay() {
        for (bool dark : {false, true}) {
            BoardSnapshot s;
            s.style.background = dark ? 0xff20242c : 0xffffffff;
            wbtest::TestBoard b(s, {}, {600, 400});
            b.canvas->setSelectionFrame(SelectionFrame{{-80, -10}, {180, 100}, 25, true, QStringLiteral("25\u00b0")});
            b.canvas->setMarquee(QRectF(100, -100, 120, 80));
            b.canvas->setEraserCircle(EraserCircle{{470, 280}, 24});
            const QImage i = wbtest::finished(b);
            const QString name = dark ? QStringLiteral("overlay-dark") : QStringLiteral("overlay-light");
            i.save(name + QStringLiteral(".png"));
            // Handles are where Canvas.h says.
            QTransform t;
            t.translate(b.canvas->toScreen({-80, -10}).x(), b.canvas->toScreen({-80, -10}).y());
            t.rotate(25);
            for (QPointF p : {QPointF(-90, -50), QPointF(90, 0), QPointF(0, 50), QPointF(0, -50 - RotateHandleOffsetPx)}) QCOMPARE(i.pixelColor(t.map(p).toPoint()), QColor(Qt::white));
            const QString e = wbtest::matchesReference(i, QStringLiteral(WB_REFERENCES "/%1.png").arg(name));
            QVERIFY2(e.isEmpty(), qPrintable(e));
        }
    }
    void lassoAndLines() {
        wbtest::TestBoard b({}, {}, {600, 400});
        QVector<Change> all;
        int i = 0;
        for (const LineStyle s : {LineStyle::Solid, LineStyle::Dashed, LineStyle::Dotted}) for (const float w : {2.f, 5.f, 12.f}) {
            const QPointF at(-240 + i % 3 * 190, -150 + i / 3 * 95);
            const auto put = [&](ShapeKind k, QPointF p, QSizeF size, bool head = false) {
                Object o = *wbtest::shape(k, p, size, w);
                std::get<ShapeData>(o.data).style = s;
                std::get<ShapeData>(o.data).headEnd = head;
                all << Change{nullptr, makeObject(std::move(o))};
            };
            put(ShapeKind::Polygon, at, {70, 50});
            put(ShapeKind::Ellipse, at + QPointF(85, 0), {60, 50});
            put(ShapeKind::Line, at + QPointF(40, 45), {150, 6}, true);
            ++i;
        }
        b.doc().apply({{}, all, {}, {}});
        SelectionFrame f{{0, 150}, {200, 5}, -10, true, {}};
        f.line = true;
        b.canvas->setSelectionFrame(f);
        QPolygonF p;                                  // crosses itself; the middle still counts as inside
        for (int k = 0; k <= 60; ++k) p << QPointF(-200 + (60 + 25 * std::cos(k * M_PI / 15)) * std::cos(k * M_PI / 27), 130 + 40 * std::sin(k * M_PI / 27));
        b.canvas->setLasso(p);
        const QImage image = wbtest::finished(b);
        image.save(QStringLiteral("lasso-and-lines.png"));
        const auto seen = [&](QPointF at) { return image.pixelColor(b.canvas->toScreen(at).toPoint()); };
        QVERIFY(seen({-200, 130}).blue() > seen({-200, 130}).red() + 20);
        const QTransform turn = QTransform().rotate(-10);
        for (const double x : {-100.0, 100.0}) QCOMPARE(seen(QPointF(0, 150) + turn.map(QPointF(x, 0))), QColor(Qt::white));
        QCOMPARE(seen(QPointF(0, 150) + turn.map(QPointF(0, -2.5 - RotateHandleOffsetPx))), QColor(Qt::white));
        b.canvas->setLasso({});
        QCOMPARE(wbtest::finished(b).pixelColor(b.canvas->toScreen({-200, 130}).toPoint()), QColor(Qt::white));
    }
    void noteShadow() {
        wbtest::TestBoard b;
        const auto n = wbtest::note({0, 0}, {});
        const QRectF bounds = worldBounds(*n);
        b.doc().apply({{}, {{nullptr, n}}, {}, {}});
        QCOMPARE(worldBounds(*b.doc().object(n->id)), bounds);
        for (double turn : {0.0, 90.0}) {
            if (turn > 0) b.doc().apply({{}, {{nullptr, rotated(n, turn, {0, 0})}}, {}, {}});
            const QImage i = wbtest::finished(b);
            i.save(QStringLiteral("shadow-%1.png").arg(turn));
            const auto grey = [&](double x, double y) { return i.pixelColor(b.canvas->toScreen(QTransform().rotate(turn).map(QPointF(x, y))).toPoint()).red(); };
            // Distance from the lower edge of the paper: the shadow is dark for 3 units and fades over 8.
            QVERIFY(std::abs(grey(0, 101.5) - 199) < 4);
            QVERIFY(std::abs(grey(0, 107) - 227) < 6);
            QVERIFY(grey(0, 112) > 252 && grey(0, -106) > 252);
            QVERIFY(std::abs(grey(104, 0) - 227) < 6);
        }
        // A strip of shadow at the edge of the view is drawn, although the note itself is outside.
        b.doc().apply({{}, {{nullptr, moved(n, {0, -100 - 300 - 2})}}, {}, {}});
        QVERIFY(wbtest::finished(b).pixelColor(400, 1).red() < 235);
    }
    void smallTextWithScale() {                          // bars only below 4 pixels, however the layout stores its fonts
        wbtest::TestBoard b;
        struct Large : ITextLayout {
            ITextLayout* base;
            std::shared_ptr<QTextDocument> layout(const Object& o) const override {
                Object big = o;
                auto t = *o.as<TextBoxData>();
                t.width *= 8; t.height *= 8;
                for (auto& r : t.runs) r.size *= 8;
                big.data = t;
                return base->layout(big);
            }
            QPointF topLeft(const Object& o) const override { return base->topLeft(o); }
            double textScale(const Object&) const override { return 1.0 / 8; }
        } large;
        large.base = b.services.text;
        QImage shown[2];
        for (int k = 0; k < 2; ++k) {
            if (k) b.services.text = &large;
            const auto t = wbtest::textBox({0, 0}, QStringLiteral("HHHHHHHHHHHHHHHHHHHH"), 10);
            b.doc().apply({{}, {{nullptr, t}}, {}, {}});
            shown[k] = wbtest::finished(b);
            b.doc().undo();
        }
        wbtest::finished(b);
        b.services.text = large.base;
        QVERIFY2(wbtest::compare(shown[0], shown[1], 60).changed < 0.0005, "drawn as bars");
    }
    void highlighterDoesNotAddUp() {
        for (bool dark : {false, true}) {
            BoardSnapshot s;
            s.style.background = dark ? 0xff101010 : 0xffffffff;
            wbtest::TestBoard b(s);
            const QRgb text = dark ? 0xffffffff : 0xff000000;
            b.doc().apply({{}, {{nullptr, wbtest::stroke({0, -100}, {0, 100}, Texture::Pen, 20, text)}}, {}, {}});
            QColor once;
            for (int k = 0; k < 5; ++k) {
                b.doc().apply({{}, {{nullptr, wbtest::stroke({-100, 0}, {100, 0}, Texture::Highlighter, 40, 0xff806020)}}, {}, {}});
                const QImage i = wbtest::finished(b);
                if (k == 0) once = b.pixel(i, {60, 0});
                QCOMPARE(b.pixel(i, {60, 0}), once);
                QCOMPARE(b.pixel(i, {0, 0}), QColor(text));
            }
        }
    }
    void farFromTheCentre() {                            // the same picture at 10 million units
        QImage near[2];
        for (double zoom : {1.0, 10.0}) {
            for (int far = 0; far < 2; ++far) {
                const QPointF at = far ? QPointF(1e7, -1e7) : QPointF();
                AssetMap a;
                auto s = wbtest::everything(a, false, Pattern::Grid);
                for (auto& o : s.objects) o = moved(o, at);
                wbtest::TestBoard b(s, a, {800, 600});
                b.canvas->setView({at + QPointF(-60, -185), zoom}, false);
                near[far] = wbtest::finished(b);
            }
            near[1].save(QStringLiteral("far-away.png"));
            const auto d = wbtest::compare(near[0], near[1], 8);
            QVERIFY2(d.changed < 0.0002, qPrintable(QString::number(d.changed)));
        }
    }
    void thumbnails() {
        AssetMap a;
        wbtest::TestBoard b(wbtest::everything(a, true), a);
        QImage t;
        b.canvas->requestThumbnail({2000, 2000}, [&](QImage i) { t = i; });
        QTRY_VERIFY(!t.isNull());
        t.save(QStringLiteral("thumbnail.png"));
        QVERIFY(t.width() <= 640 && t.width() > 300);
        QCOMPARE(t.pixelColor(1, 1), QColor(0xff20242c));
        const QString e = wbtest::matchesReference(t, QStringLiteral(WB_REFERENCES "/thumbnail.png"));
        QVERIFY2(e.isEmpty(), qPrintable(e));
        // Closing while many are still being drawn neither waits long nor crashes.
        for (int i = 0; i < 20; ++i) b.canvas->requestThumbnail({640, 400}, [](QImage) { QFAIL("answered after closing"); });
        QElapsedTimer clock;
        clock.start();
        b.canvas->setSession(nullptr);
        QVERIFY(clock.elapsed() < 500);
        QTest::qWait(50);
    }
};
WB_TEST_MAIN(T)
#include "test_pictures.moc"
