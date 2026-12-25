#include "Drawings.h"
#include "HoldDetector.h"
#include <QTest>
#include <cmath>
using namespace wb;
class T : public QObject {
    Q_OBJECT
    static void move(IHoldDetector& h, qint64& t, double length, double speed = 400) {   // pixels per second
        for (double x = 0; x <= length; x += speed / 200, t += 5000) h.add({x, 0}, t);
    }
private slots:
    void triggersAfterHalfASecond() {
        HoldDetector h;
        qint64 t = 0;
        move(h, t, 100);
        const qint64 stopped = t;
        h.add({100, 0}, t);
        QVERIFY(h.holdAtUs() >= stopped + 470'000 && h.holdAtUs() <= stopped + 500'000);
        QCOMPARE(h.holdAtUs(), h.holdAtUs());          // no events: the time does not move
    }
    void tremblingDoesNotPostpone() {
        QRandomGenerator r(wbtest::MeasuringSeed);
        for (int run = 0; run < 200; ++run) {
            HoldDetector h;
            qint64 t = 0;
            move(h, t, 100);
            const qint64 stopped = t;
            for (int i = 0; i < 200; ++i, t += 5000)
                h.add({100 + wbtest::uniform(r, -1.4, 1.4), wbtest::uniform(r, -1.4, 1.4)}, t);
            QVERIFY(h.holdAtUs() <= stopped + 520'000);
        }
    }
    void movingPostpones() {
        HoldDetector h;
        qint64 t = 0;
        for (double x = 0; x < 200; x += .15, t += 5000) {   // slow drawing, 30 pixels per second
            h.add({x, 0}, t);
            QVERIFY(h.holdAtUs() < 0 || h.holdAtUs() > t);
        }
        // Still, then moving again: the time starts over
        for (int i = 0; i < 80; ++i, t += 5000) h.add({200, 0}, t);
        h.add({215, 0}, t);
        QCOMPARE(h.holdAtUs(), t + 500'000);
    }
    void needsALine() {
        HoldDetector h;
        qint64 t = 0;
        for (int i = 0; i < 400; ++i, t += 5000) h.add({(i % 2) * 1.0, 0}, t);   // only trembling
        QCOMPARE(h.holdAtUs(), -1);
        move(h, t, 20);
        QCOMPARE(h.holdAtUs(), -1);
        h.reset();
        move(h, t, 30);
        QVERIFY(h.holdAtUs() > 0);
        h.reset();
        QCOMPARE(h.holdAtUs(), -1);
    }
    void ignoresNonsense() {
        HoldDetector h;
        qint64 t = 0;
        move(h, t, 50);
        h.add({NAN, INFINITY}, t);
        QVERIFY(h.holdAtUs() > 0);
    }
};
QTEST_APPLESS_MAIN(T)
#include "test_hold.moc"
