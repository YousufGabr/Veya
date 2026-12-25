// The editor must look exactly like the text on the canvas. Pictures go to the working folder.
#include "EditorBoard.h"
#include "ImageCompare.h"
#include <QAbstractTextDocumentLayout>
#include <QPainter>
using namespace wb;
class T : public QObject {
    Q_OBJECT
    static ObjectPtr sample(bool note) {
        const QVector<TextRun> runs{{QStringLiteral("The quick brown fox "), QStringLiteral("Segoe UI"), 20, false, false, false, 0xff202020},
            {QStringLiteral("jumps over مرحبا بالعالم "), QStringLiteral("Arial"), 27.4f, true, false, true, 0xffc02020},
            {QStringLiteral("the lazy dog 😀\nsecond line"), QStringLiteral("Times New Roman"), 16, false, true, false, 0xff2040c0}};
        Object o;
        if (note) o.data = NoteData{{200, 200}, 0xfffff2a8, runs}; else o.data = TextBoxData{230, 100, runs, false};
        return makeObject(TextLayout().fitted(o, 200));
    }
private slots:
    void sameLinesAsLayout_data() {
        QTest::addColumn<bool>("note");
        QTest::addColumn<double>("zoom");
        for (bool note : {false, true}) for (double z : {0.05, 1.0, 10.0}) QTest::addRow("%s %g", note ? "note" : "text", z) << note << z;
    }
    void sameLinesAsLayout() {
        QFETCH(bool, note); QFETCH(double, zoom);
        EditorBoard b;
        const auto o = sample(note);
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.canvas->setView({{0, 0}, zoom}, false);
        b.editing->begin(o->id);
        b.grab();
        const auto expected = b.services.text->layout(*o);
        QVERIFY(b.lines(*expected).size() > 3);
        QCOMPARE(b.lines(*b.textDocument()), b.lines(*expected));
        QCOMPARE(b.textDocument()->size(), expected->size());
        QCOMPARE(b.edit->scale(), zoom * b.services.text->textScale(*o));
        for (double z : {0.05, 10.0, 1.0}) {               // also when zooming while editing
            b.canvas->setView({{3, 4}, z}, false);
            b.grab();
            QCOMPARE(b.lines(*b.textDocument()), b.lines(*expected));
            const QPointF corner = b.edit->mapToScene({0, 0}), want = b.at(worldTransform(*o).map(b.services.text->topLeft(*o)));
            QVERIFY2(QLineF(corner, want).length() < 0.01, qPrintable(QStringLiteral("%1 %2 wanted %3 %4").arg(corner.x()).arg(corner.y()).arg(want.x()).arg(want.y())));
        }
    }
    void looksLikeTheCanvas_data() { sameLinesAsLayout_data(); }
    void looksLikeTheCanvas() {
        QFETCH(bool, note); QFETCH(double, zoom);
        EditorBoard b;
        const auto o = sample(note);
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.canvas->setView({zoom > 5 ? QPointF(-70, -60) : QPointF(), zoom}, false);
        const QImage before = b.settled();
        b.editing->begin(o->id);
        b.selection.disconnect();
        b.canvas->setSelectionFrame({});
        b.edit->setProperty("focus", false);
        const QImage during = b.settled();
        const QString name = QString::fromLatin1(QTest::currentDataTag()).replace(u' ', u'-');
        before.save(QStringLiteral("text-%1-canvas.png").arg(name));
        during.save(QStringLiteral("text-%1-editor.png").arg(name));
        const auto diff = wbtest::compare(before, during, 90);
        QVERIFY2(diff.changed < 0.012, qPrintable(QString::number(diff.changed)));
    }
    void rotatedBox() {
        EditorBoard b;
        const auto o = rotated(sample(false), 30, {0, 0});
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        const QImage before = b.settled();
        b.editing->begin(o->id);
        QCOMPARE(b.lines(*b.textDocument()), b.lines(*b.services.text->layout(*o)));
        b.canvas->setSelectionFrame({});
        QVERIFY(wbtest::compare(before, b.settled(), 90).changed < 0.012);
        // A click in the middle of the second line's third letter puts the cursor there.
        const QPointF doc(24 / b.services.text->textScale(*o), b.textDocument()->documentLayout()->blockBoundingRect(b.textDocument()->lastBlock()).center().y());
        const QPointF board = worldTransform(*o).map(b.services.text->topLeft(*o) + doc * b.services.text->textScale(*o));
        b.click(board);
        QVERIFY(b.editing->active());
        const int start = b.textDocument()->lastBlock().position(), at = b.edit->property("cursorPosition").toInt();
        QVERIFY2(at > start && at < start + 6, qPrintable(QString::number(at - start)));
        b.type(QStringLiteral("NEW\nLINE"));
        b.settled().save(QStringLiteral("text-rotated.png"));
        const QPointF corner = worldTransform(*o).map(localBounds(*o).topLeft());
        b.editing->commit();
        const auto n = b.only();
        QVERIFY(b.text(n).contains(QStringLiteral("NEW\nLINE")));
        QVERIFY(localBounds(*n).height() > localBounds(*o).height() + 10);
        QVERIFY(QLineF(worldTransform(*n).map(localBounds(*n).topLeft()), corner).length() < 0.01);   // does not wander
        QCOMPARE(n->rotation, o->rotation);
    }
    void emojiPicture() {
        EditorBoard b;
        QVector<TextRun> runs;
        for (float size : {24.f, 27.4f}) for (bool italic : {false, true}) for (const char* f : {"Segoe UI", "Times New Roman"})
            runs << TextRun{QStringLiteral("a😀b👩‍💻 "), QString::fromLatin1(f), size, false, italic, false, 0xff202020};
        for (int i = 0; i < 2; ++i) {
            Object o; o.data = TextBoxData{360, 100, i ? runs : runs.first(4), false}; o.origin = {0, i * 130.0 - 70};
            const auto p = makeObject(TextLayout().fitted(o, 0));
            b.d().apply({{}, {{nullptr, p}}, {}, {}});
        }
        b.canvas->setView({{0, 0}, 2}, false);
        b.settled().save(QStringLiteral("text-emoji-canvas.png"));
        b.editing->begin(b.d().inOrder().last()->id);
        b.settled().save(QStringLiteral("text-emoji-editor.png"));
    }
    void selectionPicture() {
        EditorBoard b;
        const auto o = sample(false);
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.canvas->setView({{0, 0}, 2}, false);
        b.editing->begin(o->id);
        b.select(4, 26);
        b.settled().save(QStringLiteral("text-selection.png"));
        QVERIFY(b.edit->property("selectedText").toString().size() == 22);
    }
};
WB_TEST_MAIN(T)
#include "test_overlay.moc"
