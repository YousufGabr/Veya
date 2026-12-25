// Finished pictures in memory, up to a limit; the ones not used for longest leave first. Thread-safe.
#pragma once
#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QRectF>
#include <optional>

namespace wb::content {

class PictureCache {
public:
    static constexpr qint64 Limit = 256ll * 1024 * 1024;
    struct Region {            // "part" as fractions of the whole picture
        QRectF part;
        QSize pixels;
        bool operator==(const Region&) const = default;
    };
    struct Best {
        QImage image;
        int level = 0;
    };
    // The smallest whole picture that is at least this level, otherwise the largest there is.
    std::optional<Best> whole(const QByteArray& content, int level);
    std::optional<QImage> region(const QByteArray& content, const Region&);
    // The sharpest picture that contains this part, for showing something at once.
    std::optional<std::pair<QImage, QRectF>> around(const QByteArray& content, const QRectF& part);

    void addWhole(const QByteArray& content, int level, const QImage&);
    void addRegion(const QByteArray& content, const Region&, const QImage&);
    void clear(const std::function<bool(const QByteArray&)>& which);
    qint64 bytes() const { const QMutexLocker l(&m_mutex); return m_bytes; }
    qint64 mostBytes() const { const QMutexLocker l(&m_mutex); return m_most; }
private:
    struct Entry {
        QImage image;
        int level = 0;
        std::optional<Region> region;
        quint64 used = 0;
    };
    void add(const QByteArray&, Entry);
    mutable QMutex m_mutex;
    QHash<QByteArray, QList<Entry>> m_entries;
    qint64 m_bytes = 0, m_most = 0;
    quint64 m_clock = 0;
};

}  // namespace wb::content
