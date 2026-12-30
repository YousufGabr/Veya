// Delivers pictures of emojis, images and PDF pages: the best one in memory at once, better ones from worker threads.
#pragma once
#include "Content.h"
#include "PdfReader.h"
#include "PictureCache.h"
#include "StoreUse.h"
#include <QSet>
#include <QThreadPool>
#include <map>

namespace wb::content {

class ContentSource final : public IContentSource {
    Q_OBJECT
public:
    ContentSource();
    ~ContentSource() override;
    QImage picture(const Object&, QSize pixels, QRectF localRegion, IAssetStore&) override;
    void paint(QPainter&, const Object&, IAssetStore&) override;
    QByteArray emojiSvg(const QString& code) const override;
    void release(IAssetStore&) override;
    void assetChanged(const AssetHash&) override;

    const PictureCache& cache() const { return m_cache; }
    int jobsStarted() const { return m_started; }
private:
    struct What {              // what an object shows, without its place on the board
        ObjectType type = ObjectType::Emoji;
        QString emoji;
        AssetHash asset;
        int page = 0;
        QSizeF size;           // in the board, for the proportions of vector pictures
        QSize pixels;          // of the original
        bool vector = false;
        QByteArray key;
    };
    struct Job {
        What what;
        int level = 0;
        std::optional<PictureCache::Region> region;
        std::shared_ptr<StoreUse> store;
        QSet<ObjectId> waiting, started;                    // started: those waiting when it began
        quint64 order = 0;
        bool running = false;
    };
    What describe(const Object&, IAssetStore&);
    static int levelFor(const What&, QSize pixels);
    static QSize sizeOf(const What&, int level);
    std::shared_ptr<StoreUse> use(IAssetStore&);
    void want(ObjectId, Job);
    void forget(ObjectId);
    void pump();
    void start(const QByteArray& key, Job&);
    void done(const QByteArray& key);                       // from any thread
    void finished(const QByteArray& key);
    QImage make(const What&, int level, StoreUse&);         // from memory or decoded; whole picture
    void work(const Job&);
    // Pictures made from a file that has arrived since "was" are not kept: they may show that it was missing.
    quint64 changes(const What&) const;
    void keep(const What&, quint64 was, StoreUse&, const std::function<void()>& add);
    static QImage standIn(const What&, StoreUse&);
    static bool drop(StoreUse& s, const What& w) { return w.type != ObjectType::Emoji && s.closed(); }

    PictureCache m_cache;
    PdfReader m_pdf;
    QMutex m_storesMutex;
    QHash<IAssetStore*, std::shared_ptr<StoreUse>> m_stores;
    QHash<AssetHash, bool> m_svg;                           // which assets are SVG files
    mutable QMutex m_changedMutex;
    QHash<AssetHash, quint64> m_changed;                    // how often assetChanged() was called
    // Main thread only
    QHash<QByteArray, Job> m_jobs;
    std::map<quint64, QByteArray> m_queue;                  // newest last
    QHash<ObjectId, QByteArray> m_wanted;                   // the one version each object waits for
    QHash<ObjectId, int> m_busy;                            // objects with a version being made
    quint64 m_order = 0;
    int m_running = 0, m_runningPdf = 0, m_started = 0;
    QThreadPool m_pool;
};

}  // namespace wb::content
