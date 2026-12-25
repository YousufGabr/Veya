// Uses the app at random: pen, eraser, mouse, keys. The same seed makes the same actions.
#pragma once
#include "Whole.h"
#include <QtMath>

namespace wbtest {
using wb::Device, wb::ToolId, wb::EraseMode;

class RandomUse {
public:
    RandomUse(Whole& whole, quint32 seed) : w(whole), r(seed), pen(whole.window) { pen.proximity(true); }
    ~RandomUse() { pen.proximity(false); }           // also hides the eraser's circle
    std::pair<int, int> kinds{0, 100};              // smaller: only some kinds of actions, to find the cause of a problem
    int pictures = 0;                               // at most a few per board, they are large

    void step() {
        const int k = r.bounded(kinds.first, kinds.second);
        if (k < 34) write();
        else if (k < 38) scribble();
        else if (k < 41) hold();
        else if (k < 48) erase();
        else if (k < 53) text();
        else if (k < 56) note();
        else if (k < 58) emoji();
        else if (k < 63) shape();
        else if (k < 65) picture();
        else if (k < 80) select();
        else if (k < 88) history();
        else if (k < 95) move();
        else if (k < 97) style();
        else interrupted();
        QCoreApplication::processEvents();
        if (r.bounded(6) == 0) QTest::qWait(r.bounded(25));
    }

private:
    Whole& w;
    QRandomGenerator r;
    TabletSim pen;

    double u(double lo, double hi) { return lo + r.generateDouble() * (hi - lo); }
    QPointF spot() { return {u(220, 1060), u(130, 640)}; }      // on the canvas, beside the toolbars
    QPointF board(QPointF screen) { return w.canvas().toBoard(screen); }
    void tool(ToolId t, const QVariantMap& o = {}) { w.services->router->setTool(Device::Mouse, t, o); }
    QList<QPointF> wave(int n) {
        const QPointF a = spot(), b = a + QPointF(u(-160, 160), u(-60, 60));
        const double high = u(2, 25), fast = u(5, 40);
        QList<QPointF> v;
        for (int i = 0; i <= n; ++i) { const double t = double(i) / n; v << a + (b - a) * t + QPointF(0, high * std::sin(t * fast)); }
        return v;
    }
    void write() {
        if (r.bounded(5) == 0) w.board->usePen(r.bounded(w.board->pens()->rowCount()));
        pen.advance(r.bounded(200, 3000));
        pen.stroke(wave(r.bounded(3, 60)), u(0.05, 1), u(0.05, 1));
    }
    void scribble() {
        const QPointF c = spot();
        QList<QPointF> v;
        for (int k = 0; k < 11; ++k) for (int i = 0; i < 12; ++i) v << c + QPointF((k % 2 ? 1 - i / 6.0 : i / 6.0 - 1) * 70, (k + i / 12.0) * 4 - 22);
        pen.advance(2000);
        pen.stroke(v);
    }
    void hold() {
        const QPointF c = spot();
        const double a = u(25, 90), b = u(25, 90);
        const int corners = r.bounded(2) ? 60 : 4;
        const auto at = [&](double t) {
            const double f = t * corners, k = std::floor(f);
            const auto p = [&](double n) { return c + QPointF(a * std::cos(n * 2 * M_PI / corners), b * std::sin(n * 2 * M_PI / corners)); };
            return p(k) + (p(k + 1) - p(k)) * (f - k);
        };
        pen.advance(2000);
        pen.press(at(0));
        for (int i = 1; i <= 80; ++i) pen.move(at(i / 80.0));
        for (int i = 0; i < 160; ++i) pen.move(at(1));
        for (int i = r.bounded(6); i > 0; --i) pen.move(at(1) + QPointF(i * 9, 0));
        pen.release(at(1));
    }
    void erase() {
        w.services->settings->setEraseMode(EraseMode(r.bounded(2)));
        pen.advance(1000);
        pen.setEraser(true);
        pen.stroke(wave(r.bounded(3, 30)));
        pen.setEraser(false);
    }
    void typed() {
        if (!QTest::qWaitFor([&] { return w.services->textEditing->active(); }, 200)) return;
        for (int i = r.bounded(1, 5); i > 0; --i) {
            if (r.bounded(4) == 0) w.key(r.bounded(2) ? Qt::Key_B : Qt::Key_I, Qt::ControlModifier);
            w.type(QStringLiteral("word %1 ").arg(r.bounded(1000)));
            if (r.bounded(5) == 0) w.key(Qt::Key_Z, Qt::ControlModifier);
        }
        if (r.bounded(3)) w.key(Qt::Key_Escape);            // otherwise something else ends it
    }
    void text() { tool(ToolId::Text); w.click(board(spot())); typed(); }
    void note() { tool(ToolId::Note, {{QStringLiteral("fill"), 0xffffd3a1u}}); w.click(board(spot())); typed(); }
    void emoji() { tool(ToolId::Emoji, {{QStringLiteral("code"), r.bounded(2) ? QStringLiteral("1f600") : QStringLiteral("2764")}}); w.click(board(spot())); }
    void shape() {
        if (r.bounded(4) == 0) tool(ToolId::Arrow, {{QStringLiteral("double"), bool(r.bounded(2))}});
        else tool(ToolId::Shape, {{QStringLiteral("shape"), QStringList{"line", "rectangle", "ellipse", "triangle", "diamond"}[r.bounded(5)]}});
        const QPointF a = spot();
        w.drag(board(a), board(a + QPointF(u(-200, 200), u(-150, 150))), r.bounded(4) ? Qt::NoModifier : Qt::ShiftModifier);
    }
    void picture() {
        if (pictures >= 6) return;
        ++pictures;
        QImage i(r.bounded(40, 700), r.bounded(40, 500), QImage::Format_RGB32);
        i.fill(QColor::fromHsv(r.bounded(360), 120, 200));
        w.services->import->addImage(i, board(spot()));
        QTest::qWait(30);
    }
    void select() {
        tool(ToolId::Select);
        switch (r.bounded(4)) {
        case 0: w.click(board(spot())); break;
        case 1: w.key(Qt::Key_A, Qt::ControlModifier); break;
        default: w.drag(board(spot()), board(spot())); break;
        }
        auto& e = *w.services->edit;
        for (int i = r.bounded(4); i > 0; --i) switch (r.bounded(16)) {
        case 0: e.rotateBy(u(-90, 90)); break;
        case 1: e.recolor(0xff000000u | r.bounded(0x1000000)); break;
        case 2: e.nudge({u(-40, 40), u(-40, 40)}); break;
        case 3: e.resizeBy(u(0.6, 1.5)); break;
        case 4: if (w.doc().count() < 400) e.duplicate(); break;
        case 5: w.key(Qt::Key_Delete); break;
        case 6: e.toFront(); break;
        case 7: e.toBack(); break;
        case 8: e.copy(); if (w.doc().count() < 400) e.paste(board(spot())); break;
        case 9: e.cut(); if (r.bounded(4)) e.paste({}); break;
        case 10: e.setNoteFill(0xffc8e6c9); break;
        case 11: w.services->textEditing->applyFormat({{QStringLiteral("size"), u(10, 40)}, {QStringLiteral("bold"), true}}); break;
        case 12: w.key(Qt::Key_Right, Qt::AltModifier); break;
        default: {                                          // take hold somewhere inside and move it, or a handle
            const QRectF b = w.board->selectionRect();
            const QPointF at = r.bounded(3) ? b.center() : b.bottomRight();
            if (b.isEmpty() || !QRectF(200, 110, 880, 540).contains(at)) break;
            w.drag(board(at), board(at + QPointF(u(-150, 150), u(-100, 100))));
        }
        }
    }
    void history() {
        const bool back = r.bounded(3);
        for (int i = r.bounded(1, 8); i > 0; --i) w.key(back ? Qt::Key_Z : Qt::Key_Y, Qt::ControlModifier);
    }
    void move() {
        auto& c = w.canvas();
        switch (r.bounded(5)) {
        case 0: c.zoomAt(spot(), u(0.6, 1.7)); break;
        case 1: w.board->fit(); break;
        case 2: c.setView({c.view().center + QPointF(u(-200, 200), u(-200, 200)), c.view().zoom}, r.bounded(2)); break;
        default: c.setView({{u(-300, 300), u(-200, 200)}, u(0.5, 2)}, false); break;     // back to where the drawings are
        }
    }
    void style() {
        const QRgb colors[] = {0xffffffff, 0xff1e1e1e, 0xfffff8e1, 0xff0d2b1d};
        w.board->setStyle({{QStringLiteral("background"), QColor(colors[r.bounded(4)])}, {QStringLiteral("pattern"), r.bounded(3)}, {QStringLiteral("spacing"), u(16, 64)}});
        if (r.bounded(4) == 0) w.board->rename(QStringLiteral("Board %1").arg(r.bounded(1000)));
    }
    void interrupted() {                                    // things that happen during a stroke
        const auto v = wave(20);
        pen.advance(1000);
        pen.press(v[0]);
        for (int i = 1; i < 12; ++i) pen.move(v[i]);
        switch (r.bounded(5)) {
        case 0: w.key(Qt::Key_Escape); break;
        case 1: w.key(Qt::Key_Z, Qt::ControlModifier); break;
        case 2: w.click(board(spot())); break;
        case 3: w.key(Qt::Key_X, Qt::AltModifier); break;
        case 4: pen.proximity(false); pen.proximity(true); break;
        }
        for (int i = 12; i < 20; ++i) pen.move(v[i]);
        pen.release(v.last());
        w.services->router->setTool(Device::Pen, ToolId::Draw);
    }
};
}  // namespace wbtest
