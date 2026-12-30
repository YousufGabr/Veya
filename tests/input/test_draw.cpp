#include "DrawTool.h"
#include "Recorder.h"
#include <QTimer>
using namespace wb;
using namespace wbtest;

// Still for 100 ms = holding, a shape on request, and a scribble on request.
struct Plan {
    std::optional<RecognizedShape> shape;
    int asked = 0, adjusted = 0;
    qint64 endUs = 0;
    QPointF holdPos;
    std::optional<PreviousLine> previous;
    bool keepProportions = false;
    std::optional<QVector<ObjectId>> scribble;
    ScribbleSensitivity sensitivity = ScribbleSensitivity::Low;    // asked for last
};
struct Hold final : IHoldDetector {
    void reset() override { at = -1; }
    void add(QPointF p, qint64 t) override { if (at < 0 || std::hypot(p.x() - last.x(), p.y() - last.y()) > 3) { last = p; at = t + 100'000; } }
    qint64 holdAtUs() const override { return at; }
    QPointF last;
    qint64 at = -1;
};
struct Shapes final : IShapeRecognizer {
    explicit Shapes(Plan& x) : p(x) {}
    std::optional<RecognizedShape> recognize(const QVector<QPointF>&, const PenProfile& pen, qint64 endUs, const std::optional<PreviousLine>& prev) const override {
        ++p.asked;
        p.endUs = endUs;
        p.previous = prev;
        auto s = p.shape;
        if (s) { s->shape.color = pen.color; s->shape.thickness = pen.thickness; }
        return s;
    }
    RecognizedShape adjust(const RecognizedShape& s, QPointF from, QPointF to, bool keep) const override {
        p.keepProportions = keep;
        p.holdPos = from;
        ++p.adjusted;
        RecognizedShape r = s;
        if (r.shape.kind == ShapeKind::Line) r.shape.vertices.last() += to - from;
        return r;
    }
    Plan& p;
};
struct Scribble final : IScribbleDetector {
    explicit Scribble(Plan& x) : p(x) {}
    std::optional<QVector<ObjectId>> detect(const Object&, const Document&, ScribbleSensitivity s) const override { p.sensitivity = s; return p.scribble; }
    Plan& p;
};
struct Board : TestBoard {
    Plan plan;
    Shapes shapes{plan};
    Scribble scribble{plan};
    TabletSim pen{&view};
    Board() {
        services.shapes = &shapes;
        services.scribble = &scribble;
        services.newHold = [] { return std::make_unique<Hold>(); };
        services.router->setTool(Device::Mouse, ToolId::Draw);
    }
    static RecognizedShape line(QPointF a, QPointF b) { return {{ShapeKind::Line, {a, b}}, {0, 0}, 0, false}; }
    void draw(QPointF a, QPointF b, int n = 10) { QList<QPointF> v; for (int i = 0; i <= n; ++i) v << at(a + (b - a) * i / n); pen.stroke(v); }
    // Draws and stays down at the end.
    void drawAndHold(QPointF a, QPointF b, int n = 10) { pen.press(at(a)); for (int i = 1; i <= n; ++i) pen.move(at(a + (b - a) * i / n)); }
    QVector<ObjectType> types() { QVector<ObjectType> t; for (const auto& o : doc().inOrder()) t << o->type(); return t; }
};

class T : public QObject {
    Q_OBJECT
private slots:
    void shapeUndoSteps() {
        Board b;
        b.draw({-100, -100}, {100, -100});
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.drawAndHold({-100, 0}, {100, 5});
        QCOMPARE(b.plan.asked, 0);
        QTRY_COMPARE(b.plan.asked, 1);                            // no event is needed
        QTest::qWait(150);
        QCOMPARE(b.plan.asked, 1);
        QCOMPARE(b.doc().count(), 1);                             // only a preview so far
        const QImage shown = b.grab();
        QVERIFY(b.pixel(shown, {0, 0}).lightness() < 128);
        QVERIFY(b.pixel(shown, {99, 5}).lightness() > 128);       // the drawn line is gone
        b.pen.move(b.at({120, 45}));                              // adjusting: the end follows by (20, 40)
        b.pen.release(b.at({120, 45}));
        QCOMPARE(b.types(), (QVector{ObjectType::Stroke, ObjectType::Shape}));
        const ObjectPtr shape = b.doc().inOrder().last();
        const QTransform t = worldTransform(*shape);
        QCOMPARE(t.map(shape->as<ShapeData>()->vertices.first()), QPointF(-100, 0));
        QCOMPARE(t.map(shape->as<ShapeData>()->vertices.last()), QPointF(120, 40));
        b.doc().undo();                                           // first the drawn line returns
        QCOMPARE(b.types(), (QVector{ObjectType::Stroke, ObjectType::Stroke}));
        b.doc().undo();                                           // then it goes
        QCOMPARE(b.doc().count(), 1);
        b.doc().redo(); b.doc().redo();
        QCOMPARE(b.types(), (QVector{ObjectType::Stroke, ObjectType::Shape}));
        b.doc().undo(); b.doc().undo(); b.doc().undo();
        QCOMPARE(b.doc().count(), 0);
        QVERIFY(!b.doc().canUndo());
    }
    void dotAsCursor() {
        Board b;
        const auto cursor = [&] { return b.canvas->item()->cursor(); };
        const auto hover = [&] { b.pen.hover(b.at({0, 0})); };
        b.context->pen.color = 0xffd13438;
        b.context->pen.thickness = 20;
        hover();
        QCOMPARE(cursor().shape(), Qt::BitmapCursor);
        const QPixmap p = cursor().pixmap();
        const QImage i = p.toImage();
        const double k = p.devicePixelRatio();
        const QPointF middle(cursor().hotSpot());
        QCOMPARE(middle, QRectF({}, p.deviceIndependentSize()).center());
        const auto at = [&](double x) { return i.pixelColor(int((middle.x() + x) * k), int(middle.y() * k)); };
        QCOMPARE(at(0).rgb(), 0xffd13438u);
        QCOMPARE(at(8.5).rgb(), 0xffd13438u);                     // as wide as the line
        QVERIFY(at(10.6).lightness() > 180);                       // white ring
        QCOMPARE(i.pixelColor(0, 0).alpha(), 0);
        const qint64 key = p.cacheKey();
        hover();
        QCOMPARE(cursor().pixmap().cacheKey(), key);               // not made again
        b.pen.press(b.at({0, 0}));
        QCOMPARE(cursor().shape(), Qt::BlankCursor);
        b.pen.move(b.at({40, 0}));
        QCOMPARE(cursor().shape(), Qt::BlankCursor);
        b.pen.release(b.at({40, 0}));
        QCOMPARE(cursor().shape(), Qt::BitmapCursor);
        b.canvas->setView({{0, 0}, 2}, false);                     // follows zoom and pen
        hover();
        QVERIFY(cursor().pixmap().deviceIndependentSize().width() >= 44);
        b.context->pen.thickness = 0.5;
        hover();
        const double least = cursor().pixmap().deviceIndependentSize().width();
        QVERIFY(least >= 10 && least < 16);
    }
    void shiftDrawsStraight() {
        Board b;
        const RecognizedShape none;
        b.pen.press(b.at({-100, 0}));
        b.pen.release(b.at({-100, 0}));
        b.doc().undo();
        QTest::mousePress(&b.view, Qt::LeftButton, Qt::ShiftModifier, b.at({-100, 0}).toPoint());
        QTest::mouseMove(&b.view, b.at({0, 30}).toPoint());
        QTest::mouseMove(&b.view, b.at({100, 40}).toPoint());
        QTest::mouseRelease(&b.view, Qt::LeftButton, Qt::ShiftModifier, b.at({100, 40}).toPoint());
        QCOMPARE(b.types(), QVector{ObjectType::Shape});
        QCOMPARE(b.plan.asked, 0);
        b.doc().undo();
        b.doc().undo();
        QCOMPARE(b.doc().count(), 0);
    }
    void shiftKeepsProportions() {
        Board b;
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.drawAndHold({-100, 0}, {100, 0});
        QTRY_COMPARE(b.plan.asked, 1);
        b.pen.move(b.at({110, 0}));
        key(b, QEvent::KeyPress, Qt::Key_Shift, Qt::ShiftModifier);
        QVERIFY(b.plan.keepProportions);
        key(b, QEvent::KeyRelease, Qt::Key_Shift);
        QVERIFY(!b.plan.keepProportions);
        QVERIFY(b.services.router->cancelGesture());
        b.pen.release(b.at({100, 0}));
        QCOMPARE(b.doc().count(), 0);
        QCOMPARE(b.grab().pixelColor(400, 300), QColor(Qt::white));
    }
    void holdWithoutShape() {
        Board b;
        b.drawAndHold({-100, 0}, {100, 0});
        for (int i = 0; i < 60; ++i) b.pen.move(b.at({100 + (i % 2) * 0.5, 0}));    // trembling, 300 ms
        QCOMPARE(b.plan.asked, 1);                                // tried once, not for every event
        b.pen.move(b.at({150, 0}));
        for (int i = 0; i < 60; ++i) b.pen.move(b.at({150, 0}));
        QCOMPARE(b.plan.asked, 2);                                // again after moving on
        b.pen.release(b.at({150, 0}));
        QCOMPARE(b.types(), QVector{ObjectType::Stroke});
        QVERIFY(std::abs(worldBounds(*b.doc().inOrder().first()).width() - 250) < 12);
    }
    void programPauseIsNoHold() {
        // The program was busy; the movements are still in the queue when the time is over.
        Board b;
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.drawAndHold({-100, 0}, {0, 0});
        QTimer::singleShot(105, &b.view, [&] { QTest::qSleep(60); b.pen.move(b.at({50, 0})); });
        QTest::qWait(140);
        b.pen.release(b.at({50, 0}));
        QCOMPARE(b.types(), QVector{ObjectType::Stroke});
    }
    void scribbleUndoSteps() {
        Board b;
        for (int i = 0; i < 3; ++i) b.draw({-50, i * 20.0}, {50, i * 20.0});
        const auto before = b.doc().inOrder();
        b.plan.scribble = QVector{before[0]->id, before[2]->id};
        b.draw({-60, -10}, {60, 50});
        QCOMPARE(b.doc().count(), 1);
        QCOMPARE(b.doc().inOrder().first()->id, before[1]->id);
        b.doc().undo();                                           // one step: the objects and the scribble
        QCOMPARE(b.doc().count(), 4);
        for (const auto& o : before) QVERIFY(b.doc().object(o->id));
        b.doc().undo();                                           // then the scribble
        QCOMPARE(b.doc().count(), 3);
        QCOMPARE(b.plan.sensitivity, ScribbleSensitivity::Normal);
        b.services.settings->setScribbleToErase(false);
        b.draw({-60, -10}, {60, 50});
        QCOMPARE(b.doc().count(), 4);
        b.services.settings->setScribbleToErase(true);
        b.context->pen.texture = Texture::Highlighter;
        b.draw({-60, -10}, {60, 50});
        QCOMPARE(b.doc().count(), 5);
        b.context->pen.texture = Texture::Pen;
        b.plan.scribble = QVector<ObjectId>{};
        b.draw({-60, -10}, {60, 50});
        QCOMPARE(b.doc().count(), 6);
    }
    void arrowInTwoStrokes() {
        Board b;
        b.draw({-100, 0}, {100, 0}, 40);
        const ObjectId shaft = b.doc().inOrder().last()->id;
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.plan.shape->shape.headEnd = true;
        b.plan.shape->usesPreviousLine = true;
        b.drawAndHold({80, -20}, {100, 0});
        QTRY_COMPARE(b.plan.asked, 1);
        QVERIFY(b.plan.previous);
        QCOMPARE(b.plan.previous->id, shaft);
        QVERIFY(QLineF(b.plan.previous->from, {-100, 0}).length() < 1 && QLineF(b.plan.previous->to, {100, 0}).length() < 1);
        b.pen.release(b.at({100, 0}));
        QCOMPARE(b.types(), QVector{ObjectType::Shape});
        b.doc().undo();
        QCOMPARE(b.types(), (QVector{ObjectType::Stroke, ObjectType::Stroke}));
        QVERIFY(b.doc().object(shaft));
        b.doc().undo();
        QCOMPARE(b.doc().inOrder().size(), 1);
        // Not after 1.5 seconds, not after a bent stroke, not when the line is gone.
        const auto previousAfter = [&](auto between) {
            b.plan.shape.reset();
            b.plan.asked = 0;
            b.draw({-100, 50}, {100, 50}, 40);
            between();
            b.drawAndHold({80, 30}, {100, 50});
            [&] { QTRY_COMPARE(b.plan.asked, 1); }();
            b.pen.release(b.at({100, 50}));
            return b.plan.previous.has_value();
        };
        QVERIFY(previousAfter([&] { b.pen.advance(1200); }));
        QVERIFY(!previousAfter([&] { b.pen.advance(1700); }));
        QVERIFY(!previousAfter([&] { b.doc().undo(); }));
        QVERIFY(!previousAfter([&] { b.pen.stroke({b.at({0, 0}), b.at({50, 80}), b.at({100, 0})}); }));
    }
    void secondHeadKeepsTheFirst() {
        Board b;
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.plan.shape->shape.headEnd = true;
        b.drawAndHold({-100, 0}, {100, 0});
        QTRY_COMPARE(b.plan.asked, 1);
        b.pen.release(b.at({100, 0}));
        const ObjectId first = b.doc().inOrder().last()->id;
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.plan.shape->shape.headStart = true;
        b.plan.shape->usesPreviousLine = true;
        b.drawAndHold({-80, -20}, {-100, 0});
        QTRY_COMPARE(b.plan.asked, 2);
        QVERIFY(b.plan.previous && b.plan.previous->id == first);
        b.pen.move(b.at({-120, 0}));                              // adjusting keeps both as well
        b.pen.release(b.at({-120, 0}));
        QCOMPARE(b.types(), QVector{ObjectType::Shape});
        const auto* arrow = b.doc().inOrder().last()->as<ShapeData>();
        QVERIFY(arrow->headStart && arrow->headEnd);
        b.doc().undo();
        QCOMPARE(b.types(), (QVector{ObjectType::Shape, ObjectType::Stroke}));
        QVERIFY(!b.doc().object(first)->as<ShapeData>()->headStart);
    }
    void holdTimeAndPosition() {
        // The time is when the hold was complete, even if the next event comes later.
        struct Watch final : ITool {
            explicit Watch(Services& s) : t(s) {}
            void event(const PointerEvent& e, ToolContext& c) override { t.event(e, c); }
            void cancel(ToolContext& c) override { t.cancel(c); }
            QCursor cursor() const override { return {}; }
            DrawTool t;
        };
        Board b;
        Watch w(b.services);
        b.plan.shape = Board::line({0, 0}, {100, 0});
        const auto send = [&](Phase p, QPointF at, qint64 us) {
            w.event({Device::Pen, p, b.canvas->toScreen(at), at, 0.5, true, Qt::LeftButton, {}, 1, us}, *b.context);
        };
        send(Phase::Press, {0, 0}, 1'000'000);
        send(Phase::Move, {100, 0}, 1'010'000);
        send(Phase::Move, {101, 0}, 1'400'000);
        QCOMPARE(b.plan.asked, 1);
        QCOMPARE(b.plan.endUs, 1'110'000);
        send(Phase::Move, {120, 0}, 1'410'000);
        QCOMPARE(b.plan.holdPos, QPointF(101, 0));
        w.cancel(*b.context);
        // Without another event.
        send(Phase::Press, {0, 0}, 2'000'000);
        send(Phase::Move, {100, 0}, 2'010'000);
        QTRY_COMPARE(b.plan.asked, 2);
        QCOMPARE(b.plan.endUs, 2'110'000);
        w.cancel(*b.context);
    }
    void tremblingDoesNotAdjust() {
        for (const double zoom : {0.1, 1.0, 8.0}) {
            Board b;
            b.canvas->setView({{0, 0}, zoom}, false);
            const auto px = [&](double x, double y) { return QPointF(x, y) / zoom; };
            b.plan.shape = Board::line(px(-100, 0), px(100, 0));
            b.drawAndHold(px(-100, 0), px(100, 0));
            QTRY_COMPARE(b.plan.asked, 1);
            b.pen.move(b.at(px(102, 1)));
            b.pen.move(b.at(px(99, -2)));
            QCOMPARE(b.plan.adjusted, 0);
            b.pen.move(b.at(px(104, 0)));
            QCOMPARE(b.plan.adjusted, 1);
            b.pen.move(b.at(px(101, 0)));                         // and back again
            QCOMPARE(b.plan.adjusted, 2);
            b.pen.release(b.at(px(101, 0)));
            // Lifting with a tremble leaves the shape as it was recognized.
            b.pen.advance(3000);
            b.plan.asked = b.plan.adjusted = 0;
            b.drawAndHold(px(-100, 50), px(100, 50));
            QTRY_COMPARE(b.plan.asked, 1);
            b.pen.release(b.at(px(102, 50)));
            QCOMPARE(b.plan.adjusted, 0);
        }
    }
    void focusLossKeepsTheStroke() {
        Board b;
        for (int way = 0; way < 3; ++way) {
            const int before = b.doc().count();
            if (way < 2) b.drawAndHold({-100, way * 30.0}, {100, way * 30.0});
            else { b.mouse(QEvent::MouseButtonPress, {-100, 90}); b.mouse(QEvent::MouseMove, {100, 90}); }
            if (way == 1) b.pen.proximity(false);
            else { QFocusEvent out(QEvent::FocusOut); QCoreApplication::sendEvent(&b.view, &out); }
            QCOMPARE(b.doc().count(), before + 1);
            QVERIFY(worldBounds(*b.doc().inOrder().last()).width() > 195);
            // The rest until lifting belongs to nothing.
            if (way == 0) { b.pen.move(b.at({120, 100})); b.pen.release(b.at({140, 100})); }
            if (way == 2) { b.mouse(QEvent::MouseMove, {120, 100}); b.mouse(QEvent::MouseButtonRelease, {120, 100}); }
            QCOMPARE(b.doc().count(), before + 1);
            b.draw({-100, 200}, {100, 200});
            QCOMPARE(b.doc().count(), before + 2);
        }
        // A shape being adjusted is kept too. A selection being dragged is put back.
        b.plan.shape = Board::line({-100, 0}, {100, 0});
        b.drawAndHold({-100, 0}, {100, 5});
        QTRY_VERIFY(b.plan.asked > 0);
        QFocusEvent out(QEvent::FocusOut);
        QCoreApplication::sendEvent(&b.view, &out);
        QCOMPARE(b.doc().inOrder().last()->type(), ObjectType::Shape);
        b.pen.release(b.at({100, 5}));
        b.services.router->setTool(Device::Mouse, ToolId::Select);
        const ObjectPtr o = b.doc().inOrder().last();
        b.mouse(QEvent::MouseButtonPress, {0, 0});
        QCOMPARE(b.selection.ids().size(), 1);
        b.mouse(QEvent::MouseMove, {0, 60});
        QCoreApplication::sendEvent(&b.view, &out);
        b.mouse(QEvent::MouseButtonRelease, {0, 60});
        QCOMPARE(b.doc().object(o->id)->origin, o->origin);
    }
    void pressureOfTheEnd() {
        Board b;
        b.pen.stroke({b.at({0, 0}), b.at({50, 0}), b.at({100, 0})}, 0.8, 0.8);
        for (const auto& p : b.doc().inOrder().last()->as<StrokeData>()->points) QVERIFY(std::abs(p.pressure - 0.8f) < 0.01f);
        b.pen.press(b.at({0, 50}), 0.8);
        b.pen.release(b.at({100, 50}));                           // lifting reports no pressure
        QVERIFY(b.doc().inOrder().last()->as<StrokeData>()->points.last().pressure > 0.7f);
        b.pen.press(b.at({0, 90}), 0.5);                          // a dot
        b.pen.release(b.at({0, 90}));
        QCOMPARE(b.doc().count(), 3);
    }
};
WB_TEST_MAIN(T)
#include "test_draw.moc"
