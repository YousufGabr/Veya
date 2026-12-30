// Plays what the others in a live room do at screen rate. The network brings about 10 updates a second; between
// two of them the pointer (following its buffered path), the ink and moved objects glide to the newest known state. Nothing is guessed ahead.
#pragma once
#include "Cloud.h"
#include <QHash>
#include <QStringList>

namespace wb {

class LiveMotion {
public:
    struct Frame {                                      // what changed since the last one
        bool cursors = false;
        QStringList inks, lifts;                        // user ids
    };

    // News from the network. "now" is in ms, from any steady clock.
    void cursor(const LiveCursor&, qint64 now);
    void ink(const LiveInkChunk&, qint64 now);          // not "done"
    void endInk(const QString& userId, qint64 now);     // the pointer stays at the end of the stroke
    void lift(const QString& userId, const QSet<ObjectId>&, const QTransform&, qint64 now);
    void endLift(const QString& userId);
    void remove(const QString& userId);
    void clear();

    Frame step(qint64 now);
    bool moving() const;                                // another step will change something

    QVector<LiveCursor> cursors() const;
    bool hasInk(const QString& userId) const;
    std::optional<LiveInk> ink(const QString& userId) const;
    QTransform lifted(const QString& userId) const;
    QSet<ObjectId> liftedIds(const QString& userId) const;

private:
    // Takes about as long as the updates are apart, so that one ends when the next begins.
    struct Glide {
        qint64 start = 0, arrived = -1;
        double apart = 100, length = 0;                 // ms
        bool running = false;
        void restart(qint64 now);
        double at(qint64 now);                          // 0 to 1
    };
    struct Peer {
        std::optional<LiveCursor> cursor;               // as shown
        QVector<QPointF> cursorPath;
        Glide cursorGlide;
        std::optional<LiveInk> ink;                     // as received
        qsizetype inkBase = 0;                          // index in the sender's stroke of the first point here
        double inkFrom = 0, inkShown = 0;               // index of the last point shown, with a fraction
        bool inkNew = false;
        Glide inkGlide;
        QSet<ObjectId> ids;
        QTransform liftFrom, liftTo, liftShown;
        bool liftNew = false;
        Glide liftGlide;
    };
    static QPointF tip(const LiveInk&, double index);
    static QPointF alongPath(const QVector<QPointF>& path, double t);
    QHash<QString, Peer> m_peers;
};

}  // namespace wb
