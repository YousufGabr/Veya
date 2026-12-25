// Every bundled emoji draws, the list is complete, and search finds what people type.
#include "ContentBackend.h"
#include "Reading.h"
#include "TestMain.h"
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QPdfWriter>
#include <QBuffer>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QSvgRenderer>
using namespace wb;
using namespace wb::content;
class T : public QObject {
    Q_OBJECT
private slots:
    void all() {
        const auto& set = EmojiSet::instance();
        QCOMPARE(set.all().size(), 1595);
        QCOMPARE(set.groups().size(), 9);
        constexpr int S = 48, Columns = 45;
        QImage overview(Columns * S, (1595 + Columns - 1) / Columns * S, QImage::Format_RGB32);
        overview.fill(Qt::white);
        QPainter all(&overview);
        QStringList bad;
        for (int n = 0; n < set.all().size(); ++n) {
            const Emoji& e = set.all()[n];
            const QByteArray svg = EmojiSet::svg(e.code);
            QImage i(S, S, QImage::Format_ARGB32_Premultiplied);
            i.fill(Qt::transparent);
            QPainter p(&i);
            const bool ok = QSvgRenderer(svg).isValid() && paintSvg(p, svg, i.rect(), Qt::KeepAspectRatio);
            p.end();
            int filled = 0;
            QHash<QRgb, int> colors;
            for (int y = 0; y < S; ++y) for (int x = 0; x < S; ++x)
                if (const QRgb c = i.pixel(x, y); qAlpha(c) == 255) { ++filled; ++colors[c & 0xfff0f0f0]; }
            // Signs with a single color in the file may have a single color in the picture, nothing else.
            QSet<QString> inFile;
            for (const auto& m : QRegularExpression(QStringLiteral("(?:fill|stroke|stop-color)=\"([^\"]+)\"")).globalMatch(QString::fromUtf8(svg).section(QStringLiteral("<defs>"), 0, 0)))
                if (m.captured(1) != u"none") inFile << m.captured(1);
            const bool mayBePlain = inFile.size() < 2;
            if (!ok || filled < 60 || (colors.size() < 2 && !mayBePlain) || e.name.isEmpty() || e.group < 0 || e.group > 8) bad << e.code + u' ' + e.name;
            all.drawImage(n % Columns * S, n / Columns * S, i);
        }
        all.end();
        overview.save(QStringLiteral("emoji-overview.png"));
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join(u'\n')));
    }
    void vectorInPdf() {
        QStringList bad;
        for (const Emoji& e : EmojiSet::instance().all()) {
            QByteArray d;
            QBuffer b(&d);
            b.open(QIODevice::WriteOnly);
            QPdfWriter w(&b);
            QPainter p(&w);
            paintSvg(p, EmojiSet::svg(e.code), {0, 0, 4000, 4000}, Qt::KeepAspectRatio);
            p.end();
            if (d.contains("/Subtype /Image")) bad << e.code;
        }
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join(u' ')));
    }
    void unknown() {
        QVERIFY(EmojiSet::svg(QStringLiteral("../index")).isEmpty());
        QVERIFY(EmojiSet::svg(QStringLiteral("1f9999")).isEmpty());
        QVERIFY(EmojiSet::svg({}).isEmpty());
    }
    void search() {
        const auto& set = EmojiSet::instance();
        const auto first = [&](const char* s) { const auto r = set.search(QString::fromUtf8(s)); return r.isEmpty() ? QString() : set.all()[r.first()].name; };
        QCOMPARE(first("dog"), QStringLiteral("dog face"));
        QVERIFY(first("red hea").contains(u"red heart"));
        QCOMPARE(first("  Thumbs UP "), QStringLiteral("thumbs up"));
        QCOMPARE(first("pizza"), QStringLiteral("pizza"));
        QVERIFY(set.search(QStringLiteral("xyzzy")).isEmpty());
        QVERIFY(set.search(QStringLiteral("  ")).isEmpty());
        QElapsedTimer t;
        t.start();
        for (const char* s : {"f", "fa", "face", "smi"}) QVERIFY(set.search(QString::fromLatin1(s)).size() > 10);
        qInfo("four searches: %.1f ms", t.nsecsElapsed() / 1e6);
        QVERIFY(t.elapsed() < 60);
    }
    void model() {
        wbtest::Modules m;
        auto& settings = *m.services.settings;
        ContentImport import;
        ContentBackend b(import, settings);
        EmojiModel& list = *b.emoji();
        list.setGroup(-1);
        QCOMPARE(list.count(), 0);
        for (int i = 0; i < 30; ++i) b.remember(EmojiSet::instance().all()[i].code);
        b.remember(EmojiSet::instance().all()[20].code);
        QCOMPARE(settings.recentEmoji().size(), 24);
        list.refresh();
        QCOMPARE(list.count(), 24);
        QCOMPARE(list.data(list.index(0), EmojiModel::Code).toString(), EmojiSet::instance().all()[20].code);
        int sum = 0;
        for (int g = 0; g < 9; ++g) { list.setGroup(g); QVERIFY(list.count() > 0); sum += list.count(); }
        QCOMPARE(sum, 1595);
        list.setSearch(QStringLiteral("cat"));
        QVERIFY(list.count() > 5 && list.count() < 60);
        for (const QString& c : b.groupIcons()) QVERIFY(!EmojiSet::svg(c).isEmpty());
    }
};
WB_TEST_MAIN(T)
#include "test_emoji.moc"
