#include "TestBoard.h"
#include "TextModel.h"
#include <QMimeData>
#include <QPainter>
#include <QTextCursor>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QtConcurrentMap>
#include <QTextLayout>
#include <QTextBlock>
using namespace wb;
namespace {
TextRun run(const QString& t, float size = 20, bool bold = false) { return {t, QStringLiteral("Segoe UI"), size, bold, false, false, 0xff202020}; }
QVector<TextRun> randomRuns(QRandomGenerator& r) {
    static const QStringList words{QStringLiteral("hello"), QStringLiteral(" "), QStringLiteral("\n"), QStringLiteral("مرحبا"), QStringLiteral("بالعالم "),
        QStringLiteral("👩‍💻"), QStringLiteral("😀"), QStringLiteral("e\u0301"), QStringLiteral("\n\n"), QStringLiteral("日本"), QStringLiteral("\t"), QStringLiteral("a\u00a0b"), QStringLiteral("🇪🇬")};
    static const QStringList families{QStringLiteral("Segoe UI"), QStringLiteral("Arial"), QStringLiteral("No Such Font, really"), QString(), QStringLiteral("Times New Roman")};
    QVector<TextRun> v;
    for (int i = 0, n = r.bounded(12); i < n; ++i) {
        TextRun t;
        for (int k = 0, m = 1 + r.bounded(4); k < m; ++k) t.text += words[r.bounded(words.size())];
        t.family = families[r.bounded(families.size())];
        t.size = r.bounded(2) ? float(8 + r.bounded(60)) : float(1 + r.generateDouble() * 200);
        t.bold = r.bounded(2); t.italic = r.bounded(2); t.underline = r.bounded(2);
        t.color = r.bounded(3) ? 0xff000000 | r.generate() : 0xff000000;
        v << t;
    }
    return v;
}
Object boxOf(const QVector<TextRun>& runs, float width, bool automatic = false) {
    Object o; o.data = TextBoxData{width, 30, runs, automatic}; return o;
}
Object noteOf(const QVector<TextRun>& runs, QSizeF size = {200, 200}) {
    Object o; o.data = NoteData{size, 0xfffff2a8, runs}; return o;
}
}  // namespace

class T : public QObject {
    Q_OBJECT
private slots:
    void runsSurviveConversion() {
        QRandomGenerator r(7);
        for (int i = 0; i < 1000; ++i) {
            const auto runs = tidied(randomRuns(r));
            for (qsizetype k = 1; k < runs.size(); ++k) { TextRun a = runs[k - 1], b = runs[k]; a.text = b.text = {}; QVERIFY(!(a == b)); }
            QTextDocument d;
            write(d, runs, i % 2, defaultRun());
            QCOMPARE(read(d), runs);
        }
    }
    void unusualCharacters() {
        const auto v = tidied({run(QStringLiteral("a\r\nb\rc\u2028d\u2029e")), run(QString(QChar(0xfffc)) + QChar(0) + QStringLiteral("f")), run({})});
        QCOMPARE(v.size(), 1);
        QCOMPARE(v[0].text, QStringLiteral("a\nb\nc\nd\nef"));
        QVERIFY(isBlank({run(QStringLiteral(" \n\t"))}));
    }
    void fractionalSizes() {   // resizing makes sizes like 27.4
        TextLayout l;
        const QString text = QStringLiteral("The quick brown fox jumps over it");
        const auto width = [&](float size) { const Object o = boxOf({run(text, size)}, 9000, true); return l.layout(o)->idealWidth() * l.textScale(o); };
        const double w20 = width(20);
        for (float s : {20.3f, 27.4f, 33.5f, 40.f, 11.7f}) QVERIFY2(std::abs(width(s) / w20 - s / 20) < 0.01 * s / 20, qPrintable(QString::number(width(s) / w20 * 20) + u' ' + QString::number(s)));
    }
    void missingFontUsesReplacement() {
        TextLayout l;
        TextRun a = run(QStringLiteral("Hello wide World")), b = a;
        b.family = QStringLiteral("No Such Font, really");
        const auto da = l.layout(boxOf({a}, 500)), db = l.layout(boxOf({b}, 500));
        QCOMPARE(db->idealWidth(), da->idealWidth());
        QCOMPARE(read(*db)[0].family, b.family);
    }
    void rightToLeft() {
        TextLayout l;
        const auto d = l.layout(boxOf({run(QStringLiteral("مرحبا بالعالم\nleft"))}, 400));
        QVERIFY(d->size().height() > 0);                   // documents are laid out when first asked
        const QTextLine a = d->begin().layout()->lineAt(0), b = d->begin().next().layout()->lineAt(0);
        QVERIFY2(a.naturalTextRect().right() > 398, qPrintable(QString::number(a.naturalTextRect().right())));
        QVERIFY(b.naturalTextRect().left() < 2);
    }
    void automaticWidth() {
        TextLayout l;
        for (const QString& s : {QStringLiteral("one"), QStringLiteral("a much longer line of text\nand a second"), QStringLiteral("مرحبا بالعالم")}) {
            Object o = boxOf({run(s)}, 10, true);
            o.origin = {100, 50}; o.rotation = 30;
            const Object n = l.fitted(o, 0);
            const auto* t = n.as<TextBoxData>();
            const auto d = l.layout(n);
            QVERIFY(d->idealWidth() <= t->width && d->idealWidth() > t->width - 3);
            QCOMPARE(float(d->size().height()), t->height);
            for (auto b = d->begin(); b.isValid(); b = b.next()) QCOMPARE(b.layout()->lineCount(), 1);
            const bool rtl = s[0].direction() == QChar::DirAL;   // the starting edge stays in place
            const auto corner = [&](const Object& x) { const QRectF r = localBounds(x); return worldTransform(x).map(rtl ? r.topRight() : r.topLeft()); };
            QVERIFY(QLineF(corner(o), corner(n)).length() < 1e-4);
        }
    }
    void noteNeverOverflows() {
        TextLayout l;
        QRandomGenerator r(3);
        for (int i = 0; i < 300; ++i) {
            QVector<TextRun> runs = randomRuns(r);
            if (i % 3 == 0) runs << run(QStringLiteral("Donaudampfschifffahrtsgesellschaft ").repeated(1 + r.bounded(40)), float(10 + r.bounded(40)));
            const Object given = noteOf(runs, {double(20 + r.bounded(400)), double(20 + r.bounded(400))});
            const double height = given.as<NoteData>()->size.height();
            const Object grown = l.fitted(given, height);
            for (const Object* o : {&given, &grown}) {
                const auto d = l.layout(*o);
                const double s = l.textScale(*o);
                QVERIFY(s > 0 && s <= 1);
                const QRectF area(l.topLeft(*o), QSizeF(std::max(1.0, d->idealWidth()), d->size().height()) * s), note = localBounds(*o);
                QVERIFY2(note.adjusted(-0.6, -0.6, 0.6, 0.6).contains(area), qPrintable(QStringLiteral("%1 scale %2").arg(i).arg(s)));
                QVERIFY(d->idealWidth() * s <= note.width());
            }
            const double g = l.noteScale(grown);   // only letters wider than the note go below the smallest scale
            const auto d = l.layout(grown);
            QVERIFY(g >= MinNoteScale - 1e-6 || d->idealWidth() / d->textWidth() > 0.5);
            QVERIFY(grown.as<NoteData>()->size.height() >= height);
        }
        QCOMPARE(l.textScale(noteOf({run(QStringLiteral("Short"))})), 1.0);
        const Object large = noteOf({run(QStringLiteral("word ").repeated(60))});
        QVERIFY(l.textScale(large) < 0.95 && l.textScale(large) >= MinNoteScale);
        QCOMPARE(l.fitted(large, 200).as<NoteData>()->size.height(), 200.0);
        const Object huge = l.fitted(noteOf({run(QStringLiteral("word ").repeated(600))}), 200);
        QVERIFY(huge.as<NoteData>()->size.height() > 250);
        QVERIFY(std::abs(l.textScale(huge) - MinNoteScale) < 0.03);
    }
    void sameLinesInEveryDrawing() {
        TextLayout l;
        const Object o = boxOf({run(QStringLiteral("The quick brown fox jumps over the lazy dog and ")), run(QStringLiteral("runs away مرحبا بالعالم from everyone ")
                               , 27.4f, true), run(QStringLiteral("who watches it closely 😀 today."), 13)}, 263);
        const auto lines = [](const QTextDocument& d) {
            d.size();
            QList<int> v;
            for (auto b = d.begin(); b.isValid(); b = b.next()) for (int i = 0; i < b.layout()->lineCount(); ++i) v << b.position() + b.layout()->lineAt(i).textStart();
            return v;
        };
        const auto expected = lines(*l.layout(o));
        QVERIFY(expected.size() > 3);
        for (double zoom : {0.05, 1.0, 10.0}) {
            const auto d = l.layout(o);
            QImage i(QSize(int(300 * zoom) + 2, int(300 * zoom) + 2), QImage::Format_ARGB32_Premultiplied);
            i.fill(Qt::white);
            QPainter p(&i);
            p.scale(zoom, zoom);
            d->drawContents(&p);
            QCOMPARE(lines(*d), expected);
        }
    }
    void proportionalResizeKeepsLines() {
        TextLayout l;
        const Object o = l.fitted(boxOf({run(QStringLiteral("The quick brown fox jumps over the lazy dog and runs away from everyone"))}, 263), 0);
        for (double f : {0.31, 0.77, 1.37, 3.1}) {
            const auto n = resized(makeObject(o), f, f, {0, 0}, ThicknessPolicy::HandwritingOnly);
            const double h = l.layout(*n)->size().height() * l.textScale(*n);
            QVERIFY2(std::abs(h / n->as<TextBoxData>()->height - 1) < 0.02, qPrintable(QString::number(h)));
        }
    }
    void otherThreads() {
        TextLayout l;
        const QList<int> all = [] { QList<int> v; for (int i = 0; i < 400; ++i) v << i; return v; }();
        const auto work = [&](int i) { const Object o = noteOf({run(QStringLiteral("word مرحبا ").repeated(5 + i % 80))}); return l.textScale(o) + l.layout(o)->size().height() + l.topLeft(o).y(); };
        const auto a = QtConcurrent::blockingMapped<QList<double>>(all, work);
        for (int i : all) QCOMPARE(a[i], work(i));
    }
    void pasteFromWebPage() {
        QMimeData m;
        m.setHtml(QStringLiteral("<html><head><style type='text/css'>p{color:#c00000}</style><title>No</title></head><body><!--StartFragment-->"
            "<h2 style='font-family:Arial;font-size:30px;background:#ff0'>Head</h2><p>Red <b>bold</b> <i>it</i> <u>un</u> <a href='http://x.y'>link</a><img src='http://x.y/a.png'></p>"
            "<table border=1><tr><td>1</td><td>2</td></tr><tr><td>3</td><td>4</td></tr></table>"
            "<ul><li>item</li></ul><p style='color:white'>pale</p><script>alert(1)</script><!--EndFragment--></body></html>"));
        const auto v = runsFromMime(m, defaultRun(), 0xffffffff);
        const QString s = plainText(v);
        QCOMPARE(s, QStringLiteral("Head\nRed bold it un link\n1\t2\n3\t4\n• item\npale"));
        const auto find = [&](const QString& t) { for (const auto& r : v) if (r.text.contains(t)) return r; return TextRun{}; };
        QCOMPARE(find(QStringLiteral("Head")).family, QStringLiteral("Arial"));
        QCOMPARE(find(QStringLiteral("Head")).size, 30.f);
        QVERIFY(find(QStringLiteral("bold")).bold && !find(QStringLiteral("Red")).bold);
        QCOMPARE(find(QStringLiteral("Red")).color, 0xffc00000);
        QVERIFY(find(QStringLiteral("it")).italic && find(QStringLiteral("un")).underline);
        QVERIFY(!find(QStringLiteral("link")).underline);
        QCOMPARE(find(QStringLiteral("link")).color, defaultRun().color);
        QCOMPARE(find(QStringLiteral("pale")).color, defaultRun().color);
        QCOMPARE(find(QStringLiteral("item")).size, 20.f);
    }
    void pasteFromWord() {
        QMimeData m;
        m.setHtml(QStringLiteral("<html xmlns:o='urn:schemas-microsoft-com:office:office' xmlns:w='urn:schemas-microsoft-com:office:word'><head><meta name=Generator content='Microsoft Word 15'>"
            "<!--[if gte mso 9]><xml><w:WordDocument><w:View>Normal</w:View></w:WordDocument></xml><![endif]--><style><!-- p.MsoNormal {margin:0cm; font-size:11.0pt; font-family:\"Calibri\",sans-serif; mso-fareast-language:EN-US;} @page WordSection1 {size:612.0pt 792.0pt;} --></style></head>"
            "<body lang=EN-US><!--StartFragment--><![if !supportLists]><![endif]><p class=MsoNormal><b><span style='font-size:16.0pt;color:#2F5496'>Title</span></b><o:p></o:p></p>"
            "<p class=MsoNormal>Plain&nbsp;text <span style='background:yellow;mso-highlight:yellow'>marked</span><o:p></o:p></p><!--EndFragment--></body></html>"));
        const auto v = runsFromMime(m, defaultRun(), 0xffffffff);
        QCOMPARE(plainText(v), QStringLiteral("Title\nPlain text marked"));
        QVERIFY(v[0].bold);
        QCOMPARE(v[0].color, 0xff2f5496);
        QVERIFY(std::abs(v[0].size - 16 * 96 / 72.0) <= 0.5);
        QVERIFY2(std::abs(v.last().size - 11 * 96 / 72.0) <= 0.5, qPrintable(QString::number(v.last().size)));
        if (QFontDatabase::hasFamily(QStringLiteral("Calibri"))) QCOMPARE(v.last().family, QStringLiteral("Calibri"));
        QCOMPARE(v.last().color, defaultRun().color);
    }
    void speed() {
        TextLayout l;
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 100; ++i) l.fitted(noteOf({run(QStringLiteral("some words in a note ").repeated(20) + QString::number(i))}), 200);
        qInfo("fitting a note with 420 characters: %.2f ms", t.nsecsElapsed() / 1e8);
    }
};
WB_TEST_MAIN(T)
#include "test_model.moc"
