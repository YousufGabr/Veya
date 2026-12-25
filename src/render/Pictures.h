// Chooses and keeps the pictures of emojis, images and PDF pages. Main thread.
#pragma once
#include "Mesh.h"
#include "Services.h"
#include <QHash>

namespace wb::render {

struct Texture2D {
    explicit Texture2D(std::shared_ptr<Graveyard> g) : id(nextResourceId()), grave(std::move(g)) {}
    ~Texture2D() { if (grave) grave->bury(id); }
    Texture2D(const Texture2D&) = delete;
    const quint64 id;
    std::shared_ptr<Graveyard> grave;
    QImage image;                       // emptied by the render thread after the upload
    qint64 bytes = 0;
    std::atomic<bool> uploaded{false};
};
using TexturePtr = std::shared_ptr<Texture2D>;

class Pictures {
public:
    explicit Pictures(std::shared_ptr<Graveyard> g) : m_grave(std::move(g)) {}
    struct Wanted { ObjectPtr object; double scale; QRectF visible; };   // device pixels per unit; local coordinates
    struct Shown { TexturePtr whole, region; QRectF regionRect; };
    // Asks for what is missing and forgets what is over the limit.
    void refresh(const QVector<Wanted>&, IContentSource&, IAssetStore&);
    Shown shown(const ObjectId& id) const;
    bool ready(const ObjectId& id);     // a better picture can be fetched. False if nobody needs it
    void clear() { m_items.clear(); }
    void lost();                        // graphics memory is gone
    qint64 bytes() const;
    static constexpr qint64 Limit = 256ll << 20;
private:
    struct Item {
        TexturePtr whole, region;
        QSize wholeSize, regionSize;    // as asked for
        QRectF regionRect, askedRect;
        bool stale = false;
        quint64 used = 0;
        qint64 bytes() const { return (whole ? whole->bytes : 0) + (region ? region->bytes : 0); }
    };
    TexturePtr make(const QImage&) const;
    std::shared_ptr<Graveyard> m_grave;
    QHash<ObjectId, Item> m_items;
    quint64 m_round = 0;
};
}  // namespace wb::render
