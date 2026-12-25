#include "TestBoard.h"
#include <QPainter>
#include <QTextCursor>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void layout() {
        wbtest::Modules m;
        auto* t = m.services.text;
        for (const auto& o : {wbtest::textBox({0, 0}, QStringLiteral("Hello world")), wbtest::note({0, 0}, QStringLiteral("Hello"))}) {
            const auto d = t->layout(*o);
            QVERIFY(d && !d->toPlainText().isEmpty());
            QVERIFY(d != t->layout(*o));
            QVERIFY(t->textScale(*o) > 0 && t->textScale(*o) <= 1);
            const QPointF p = t->topLeft(*o);
            QVERIFY(localBounds(*o).adjusted(-1, -1, 1, 1).contains(p));
            QImage i(400, 300, QImage::Format_ARGB32_Premultiplied);
            i.fill(Qt::white);
            QPainter q(&i);
            q.translate(200, 150); q.translate(p); q.scale(t->textScale(*o), t->textScale(*o));
            d->drawContents(&q);
            q.end();
            int dark = 0;
            for (int y = 0; y < 300; ++y) for (int x = 0; x < 400; ++x) dark += qGray(i.pixel(x, y)) < 128;
            QVERIFY(dark > 50);
        }
        TextBoxData d{300, 40, {TextRun{QStringLiteral("ab"), {}, 20, false}, TextRun{QStringLiteral("cd"), {}, 20, true}}, false};
        Object o; o.data = d;
        const auto doc = t->layout(*makeObject(o));
        QCOMPARE(doc->toPlainText(), QStringLiteral("abcd"));
        QTextCursor c(doc.get());
        c.setPosition(1); QVERIFY(!c.charFormat().font().bold());
        c.setPosition(4); QVERIFY(c.charFormat().font().bold());
    }
    void editingWithoutBoard() {
        wbtest::Modules m;
        QVERIFY(!m.services.textEditing->active());
        m.services.textEditing->commit();
        m.services.textEditing->begin(newId());
        QVERIFY(!m.services.textEditing->active());
    }
    void toolsExist() {
        wbtest::Modules m;
        QVERIFY(m.services.newTool(ToolId::Text));
        QVERIFY(m.services.newTool(ToolId::Note));
    }
};
WB_TEST_MAIN(T)
#include "test_text.moc"
