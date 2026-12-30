// A complete session: every kind of object, undo, redo, export, close, reopen, compare.
#include "Whole.h"
#include <QSignalSpy>
#include <QtMath>
using namespace wb;
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void completeSession() {
        Modules::clear();
        QTemporaryDir dir;
        const QString folder = dir.filePath("Boards");
        const auto a = std::make_unique<Whole>(folder);
        a->app->createBoard();
        QTRY_VERIFY(a->isOpen() && !a->app->loading());
        QTest::qWait(300);
        const QUuid id = a->board->session()->boardId();
        a->canvas().setView({{0, 0}, 1}, false);
        Document& d = a->doc();
        auto& s = *a->services;
        const auto last = [&] { return d.inOrder().last(); };
        const auto number = [&](ObjectType t) { int n = 0; for (const auto& o : d.inOrder()) n += o->type() == t; return n; };
        const auto line = [&](QPointF from, QPointF to, double wave = 0, int n = 40) {
            QList<QPointF> v;
            for (int i = 0; i <= n; ++i) { const double t = double(i) / n; v << a->at(from + (to - from) * t + QPointF(0, wave * std::sin(t * 18))); }
            return v;
        };

        // ---- the pen draws, although the mouse selects
        TabletSim pen(a->window);
        pen.proximity(true);
        pen.stroke(line({-500, -300}, {-250, -280}, 12), 0.2, 0.9);
        QCOMPARE(d.count(), 1);
        const auto* ink = last()->as<StrokeData>();
        QVERIFY(ink && ink->points.last().pressure > ink->points.first().pressure);

        // ---- holding still makes a circle
        pen.advance(2000);
        const auto round = [](double k) { return QPointF(-50 + 90 * std::cos(k), -220 + 88 * std::sin(k)); };
        pen.press(a->at(round(0)));
        for (int i = 1; i <= 90; ++i) pen.move(a->at(round(i / 90.0 * 2 * M_PI)));
        for (int i = 0; i < 160; ++i) pen.move(a->at(round(2 * M_PI)));
        pen.release(a->at(round(2 * M_PI)));
        QCOMPARE(last()->type(), ObjectType::Shape);
        QCOMPARE(last()->as<ShapeData>()->kind, ShapeKind::Ellipse);
        const ObjectId circle = last()->id;
        const int withCircle = int(d.count());
        QCOMPARE(withCircle, 2);

        // ---- the eraser end cuts the first line
        pen.advance(2000);
        pen.setEraser(true);
        pen.stroke({a->at({-380, -340}), a->at({-380, -300}), a->at({-380, -240})});
        pen.setEraser(false);
        QCOMPARE(d.count(), 3);
        QCOMPARE(number(ObjectType::InkFragment), 2);

        // ---- with its button the pen draws a lasso; then it moves the selection, and writing goes on beside it
        const auto lineAt = [&] { return d.object(circle)->origin; };
        const QPointF around = lineAt();
        pen.advance(2000);
        const auto ring = [&](int i) { return a->at(around + QPointF(130 * std::cos(i * M_PI / 20), 125 * std::sin(i * M_PI / 20))); };
        pen.press(ring(0), 0.5, Qt::RightButton);
        for (int i = 1; i <= 38; ++i) pen.move(ring(i));
        pen.release(ring(38));
        QCOMPARE(a->board->selection().value(QStringLiteral("count")).toInt(), 1);
        QCOMPARE(lineAt(), around);
        QCOMPARE(d.count(), 3);
        pen.advance(2000);
        pen.stroke({a->at(around), a->at(around + QPointF(10, 5)), a->at(around + QPointF(30, 20))});
        QCOMPARE(lineAt(), around + QPointF(30, 20));
        QCOMPARE(d.count(), 3);
        d.undo();
        QCOMPARE(lineAt(), around);
        QCOMPARE(a->board->selection().value(QStringLiteral("count")).toInt(), 1);
        pen.advance(2000);
        pen.stroke(line({200, -50}, {300, -50}, 10));
        QCOMPARE(d.count(), 4);
        QCOMPARE(a->board->selection().value(QStringLiteral("count")).toInt(), 0);
        pen.advance(2000);
        pen.stroke({a->at(around), a->at(around + QPointF(10, 5)), a->at(around + QPointF(30, 20))});   // nothing selected: it writes
        QCOMPARE(d.count(), 5);
        d.undo(); d.undo();
        QCOMPARE(d.count(), 3);

        // ---- scribbling over a word removes it
        pen.advance(3000);
        pen.stroke(line({150, -300}, {300, -300}, 10));
        const ObjectId word = last()->id;
        pen.advance(3000);
        QList<QPointF> scribble;
        for (int k = 0; k < 12; ++k) for (int i = 0; i < 14; ++i) {
            const double f = i / 14.0;
            scribble << a->at({k % 2 ? 320 - 190 * f : 130 + 190 * f, -325 + (k + f) * 4.2});
        }
        pen.stroke(scribble);
        QVERIFY(!d.object(word));
        QCOMPARE(d.count(), 3);
        d.undo();                                               // one step back: the scribble as ink, the word below
        QVERIFY(d.object(word));
        d.redo();
        QVERIFY(!d.object(word));

        // ---- text, note, emoji with the mouse
        s.router->setTool(Device::Mouse, ToolId::Text);
        a->click({-500, -80});
        QTRY_VERIFY(s.textEditing->active());
        a->type(QStringLiteral("hello space bar"));
        a->key(Qt::Key_B, Qt::ControlModifier);
        a->type(QStringLiteral(" bold"));
        pen.advance(1000);
        pen.press(a->at({500, 300})); pen.move(a->at({510, 310})); pen.release(a->at({540, 320}));   // the pen draws, which ends the text
        QVERIFY(!s.textEditing->active());
        const auto texts = [&] { QVector<ObjectPtr> v; for (const auto& o : d.inOrder()) if (o->type() == ObjectType::TextBox) v << o; return v; };
        QCOMPARE(texts().size(), 1);
        QString all;
        for (const auto& r : texts()[0]->as<TextBoxData>()->runs) all += r.text;
        QCOMPARE(all, QStringLiteral("hello space bar bold"));
        QVERIFY(texts()[0]->as<TextBoxData>()->runs.last().bold && !texts()[0]->as<TextBoxData>()->runs.first().bold);
        s.router->setTool(Device::Mouse, ToolId::Note, {{QStringLiteral("fill"), 0xffffd3a1u}});
        a->click({-100, 60});
        QTRY_VERIFY(s.textEditing->active());
        a->type(QStringLiteral("remember"));
        a->key(Qt::Key_Escape);
        s.router->setTool(Device::Mouse, ToolId::Emoji, {{QStringLiteral("code"), QStringLiteral("1f600")}});
        a->click({150, 0});
        QCOMPARE(last()->type(), ObjectType::Emoji);
        s.router->setTool(Device::Mouse, ToolId::Arrow, {});
        a->drag({200, 100}, {350, 160});
        QVERIFY(last()->as<ShapeData>() && last()->as<ShapeData>()->headEnd);

        // ---- picture and PDF
        QSignalSpy added(s.import, &IContentImport::added);
        QImage picture(160, 100, QImage::Format_RGB32);
        picture.fill(0xff3080c0);
        s.import->addImage(picture, {400, -200});
        QTRY_COMPARE(added.count(), 1);
        const QString pdf = dir.filePath("two.pdf");
        { QFile f(pdf); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(samplePdf(2)); }
        s.import->addPdf(pdf, {0, 1}, {}, {900, 200});
        QTRY_COMPARE(added.count(), 2);
        QCOMPARE(number(ObjectType::PdfPage), 2);

        // ---- rotate, recolor, move
        s.router->setTool(Device::Mouse, ToolId::Select);
        const QPointF rim = d.object(circle)->origin + QPointF(90, 0);
        a->click(rim);
        s.edit->rotateBy(30);
        s.edit->recolor(0xffd03030);
        s.edit->nudge({5, -5});
        QCOMPARE(d.object(circle)->as<ShapeData>()->color, 0xffd03030u);
        s.edit->selectAll();
        s.edit->rotateBy(10);
        s.edit->rotateBy(-10);
        a->key(Qt::Key_Escape);

        // ---- everything back and forth
        const auto full = contents(d);
        QVERIFY(full.size() >= 10);
        int undone = 0;
        while (d.canUndo()) { d.undo(); ++undone; }
        QCOMPARE(d.count(), 0);
        QVERIFY2(undone >= 14 && undone <= 24, qPrintable(QString::number(undone)));
        while (d.canRedo()) d.redo();
        QCOMPARE(contents(d), full);

        // ---- export
        for (const auto& [f, name] : {std::pair(ExportFormat::Png, "a.png"), {ExportFormat::Jpg, "a.jpg"}, {ExportFormat::Svg, "a.svg"}, {ExportFormat::Pdf, "a.pdf"}, {ExportFormat::Eps, "a.eps"}}) {
            QSignalSpy done(s.exporter, &IExporter::finished), failed(s.exporter, &IExporter::failed);
            s.exporter->start(a->board->session()->snapshot(), a->board->session()->assets(), {f, dir.filePath(QString::fromLatin1(name)), 1, false});
            QTRY_VERIFY_WITH_TIMEOUT(!done.isEmpty() || !failed.isEmpty(), 30000);
            QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed[0][0].toString()));
            QVERIFY(QFileInfo(dir.filePath(QString::fromLatin1(name))).size() > 3000);
            QFile::remove(QStringLiteral("session-") + QString::fromLatin1(name));
            QFile::copy(dir.filePath(QString::fromLatin1(name)), QStringLiteral("session-") + QString::fromLatin1(name));
        }

        // ---- the canvas agrees with the exported picture
        const auto plan = s.exporter->plan(a->board->session()->snapshot(), {ExportFormat::Png, {}, 1, false});
        const QImage png(dir.filePath("a.png"));
        QCOMPARE(png.size(), plan.pixels);
        a->canvas().setView({plan.area.center() + QPointF(-120, -60), 1}, false);
        const QImage seen = a->settled();
        seen.save(QStringLiteral("session-canvas.png"));
        const double scale = double(png.width()) / plan.area.width();
        qint64 compared = 0, wrong = 0;
        const QRect middle(200, 120, 700, 480);                 // no toolbars there
        for (int y = middle.top(); y < middle.bottom(); ++y) for (int x = middle.left(); x < middle.right(); ++x) {
            const QPointF p = (a->canvas().toBoard(QPointF(x + 0.5, y + 0.5)) - plan.area.topLeft()) * scale;
            const QPoint q(int(p.x()), int(p.y()));
            if (!png.rect().contains(q)) continue;
            ++compared;
            const QRgb u = seen.pixel(x, y), v = png.pixel(q);
            wrong += std::abs(qRed(u) - qRed(v)) > 60 || std::abs(qGreen(u) - qGreen(v)) > 60 || std::abs(qBlue(u) - qBlue(v)) > 60;
        }
        QVERIFY(compared > 200000);
        qInfo("canvas and PNG differ in %.2f %% of %lld pixels", 100.0 * wrong / compared, compared);
        QVERIFY(double(wrong) / compared < 0.02);

        // ---- close the app, start it again
        const auto exact = contents(d, true);
        const Viewport view = a->canvas().view();
        a->stop();
        Whole b(folder);
        QCOMPARE(b.services->library->boards().size(), 1);
        QVERIFY(!b.services->library->boards()[0].thumbnail.isEmpty());
        QVERIFY(b.open(id));
        QCOMPARE(contents(b.doc(), true), exact);
        QVERIFY(QLineF(b.canvas().view().center, view.center).length() < 0.01 && qFuzzyCompare(b.canvas().view().zoom, view.zoom));
        const QImage again = b.settled();
        again.save(QStringLiteral("session-reopened.png"));
        QVERIFY2(difference(seen.copy(middle), again.copy(middle)) < 0.0005, qPrintable(QString::number(difference(seen.copy(middle), again.copy(middle)))));
    }
    void fileDialogs() {                                        // they load when first needed; here without opening one
        Modules::clear();
        QTemporaryDir dir;
        Whole a(dir.filePath("Boards"));
        const auto check = [&](int least) {
            const auto all = a.window->findChildren<QQuickItem*>(QStringLiteral("files"));
            QVERIFY2(all.size() >= least, qPrintable(QString::number(all.size())));
            for (QQuickItem* f : all) {
                QVariant dialogs;
                QVERIFY(QMetaObject::invokeMethod(f, "ready", Q_RETURN_ARG(QVariant, dialogs)));
                QVERIFY2(dialogs.value<QObject*>(), qPrintable(qmlProblems().join(u'\n')));
            }
        };
        check(1);
        a.app->showSettings();
        QTest::qWait(500);
        check(2);
        a.app->showHome();
        QTest::qWait(300);
        a.app->createBoard();
        QTRY_VERIFY(a.isOpen() && !a.app->loading());
        check(2);
    }
    void cleanup() {
        QVERIFY2(qmlProblems().isEmpty(), qPrintable(qmlProblems().join(u'\n')));
    }
    void openedByFile() {                                       // a double-click in Explorer
        Modules::clear();
        QTemporaryDir dir;
        QUuid id;
        QString file;
        {
            Whole a(dir.filePath("Elsewhere"));
            AssetMap assets;
            const auto r = a.services->library->add(oneOfEach(assets), assets);
            QVERIFY(r);
            id = *r.value;
            file = a.services->library->boards()[0].path;
        }
        Whole b(dir.filePath("Boards"));
        QVERIFY(b.services->openFile);
        b.services->openFile(file);
        QTRY_VERIFY(b.isOpen() && !b.app->loading());
        QCOMPARE(b.board->session()->boardId(), id);
        QVERIFY(b.doc().count() > 10);
        QVERIFY(QFileInfo::exists(file));
    }
};
WB_TEST_MAIN(T)
#include "test_session.moc"
