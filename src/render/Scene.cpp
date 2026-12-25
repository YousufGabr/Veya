#include "Scene.h"
#include <QCoreApplication>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>

namespace wb::render {
namespace {
constexpr int MaxObjects = 64, MaxWeight = 32000;
constexpr double MaxExtent = 8192;                  // keeps positions exact in 32 bits, and helps skipping what is off the screen
QRectF joined(const QRectF& a, const QRectF& b) {   // unlike united(), keeps rectangles without area
    if (a.isNull()) return b;
    const double x0 = std::min(a.left(), b.left()), y0 = std::min(a.top(), b.top());
    return {x0, y0, std::max(a.right(), b.right()) - x0, std::max(a.bottom(), b.bottom()) - y0};
}
}  // namespace

bool before(const ObjectPtr& a, const ObjectPtr& b) {
    const int c = a->z.compare(b->z);
    return c ? c < 0 : a->id < b->id;
}
int lodFor(double scale) { return scale < 0.3 ? 0 : scale <= 2.6 ? 1 : 2; }
double lodTolerance(int lod) { return lod == 0 ? 0.7 : lod == 1 ? 0.05 : 0.008; }

qint64 Slot::bytes() const {
    qint64 b = 0;
    for (const auto& m : mesh) if (m) b += m->bytes;
    if (text) b += 20000 + (text->bars ? text->bars->bytes : 0);
    return b;
}
int weightOf(const Object& o) {
    if (const auto* s = o.as<StrokeData>()) return int(std::min<qsizetype>(s->points.size(), 1000000)) * 3 + 16;
    if (const auto* f = o.as<FragmentData>()) { qsizetype n = 0; for (const auto& r : f->rings) n += r.size(); return int(std::min<qsizetype>(n, 1000000)) * 2; }
    return 200;
}
Slot::Kind kindOf(ObjectType t) {
    if (isInk(t)) return Slot::Ink;
    return t == ObjectType::TextBox ? Slot::Text : t == ObjectType::Note ? Slot::Note : Slot::Picture;
}

void divide(const QVector<ObjectPtr>& objects, quint64 serial, bool evenly, Slots& out) {
    int limit = MaxObjects;
    if (evenly && objects.size() > MaxObjects) limit = int(objects.size() / ((objects.size() + 47) / 48)) + 1;
    SlotPtr now;
    const auto close = [&] {
        if (!now) return;
        now->origin = now->objects.size() == 1 ? now->objects[0]->origin : now->bounds.center();
        out.push_back(std::move(now));
        now.reset();
    };
    for (const auto& o : objects) {
        const Slot::Kind kind = kindOf(o->type());
        QRectF box = worldBounds(*o);
        if (kind == Slot::Note) { const double m = ShadowBlur + ShadowDown; box.adjust(-m, -m, m, m); }
        const int weight = weightOf(*o);
        if (now) {
            const QRectF all = joined(now->bounds, box);
            if (kind != Slot::Ink || now->kind != Slot::Ink || now->objects.size() >= limit || now->weight + weight > MaxWeight
                || all.width() > MaxExtent || all.height() > MaxExtent) close();
        }
        if (!now) { now = std::make_shared<Slot>(); now->kind = kind; now->serial = serial; now->bounds = box; }
        now->objects << o;
        now->weight += weight;
        now->bounds = joined(now->bounds, box);
    }
    close();
}

void edit(Slots& list, const QVector<Change>& changes, quint64 serial) {
    // The last slot that starts at or before the object.
    const auto find = [&](const ObjectPtr& o) {
        const auto it = std::upper_bound(list.begin(), list.end(), o, [](const ObjectPtr& a, const SlotPtr& s) { return before(a, s->objects.first()); });
        return size_t(it == list.begin() ? 0 : it - list.begin() - 1);
    };
    struct Edit { QSet<ObjectId> gone; QVector<ObjectPtr> added; };
    std::map<size_t, Edit> edits;
    for (const auto& c : changes) {
        if (c.before) edits[find(c.before)].gone.insert(c.before->id);
        if (c.after) edits[find(c.after)].added << c.after;
    }
    Slots out;
    out.reserve(list.size() + 4);
    size_t next = 0;
    const auto roomy = [](const SlotPtr& a, const SlotPtr& b) {   // small neighbours are joined
        return a->kind == Slot::Ink && b->kind == Slot::Ink && a->objects.size() + b->objects.size() <= MaxObjects / 2
            && a->weight + b->weight <= MaxWeight / 2;
    };
    for (auto& [at, e] : edits) {
        for (; next < at; ++next) out.push_back(list[next]);
        QVector<ObjectPtr> objects;
        if (at < list.size()) {
            for (const auto& o : list[at]->objects) if (!e.gone.contains(o->id)) objects << o;
            next = at + 1;
        }
        std::sort(e.added.begin(), e.added.end(), before);
        const bool atEnd = objects.isEmpty() || e.added.isEmpty() || before(objects.last(), e.added.first());
        const qsizetype middle = objects.size();
        objects << e.added;
        std::inplace_merge(objects.begin(), objects.begin() + middle, objects.end(), before);
        Slots made;
        divide(objects, serial, !atEnd, made);
        if (made.size() == 1 && !out.empty() && roomy(out.back(), made[0])) {
            const auto both = out.back()->objects + made[0]->objects;
            Slots one;
            divide(both, serial, false, one);
            if (one.size() == 1) { out.pop_back(); made = std::move(one); }
        }
        for (auto& s : made) out.push_back(std::move(s));
    }
    for (; next < list.size(); ++next) out.push_back(list[next]);
    list = std::move(out);
}

void build(Task& t, const Services& services, const std::shared_ptr<Graveyard>& grave) {
    const Slot& s = *t.slot;
    if (s.kind == Slot::Picture) return;
    if (s.kind == Slot::Ink) {
        MeshBuilder b(lodTolerance(t.lod));
        for (qsizetype i = 0; i < s.objects.size(); ++i) b.object(*s.objects[i], *services.ink, s.origin);
        t.mesh = b.finish(grave);
        return;
    }
    const Object& o = *s.objects.first();
    const Placement place = Placement::of(o, s.origin);
    if (const auto* n = o.as<NoteData>()) {
        MeshBuilder b;
        const QRectF paper(-n->size.width() / 2, -n->size.height() / 2, n->size.width(), n->size.height());
        b.shadow(paper, place);
        b.rect(paper, n->fill, place);
        b.endObject();
        t.mesh = b.finish(grave);
    }
    auto text = std::make_shared<TextBlock>();
    text->document = services.text->layout(o);
    text->topLeft = services.text->topLeft(o);
    text->scale = services.text->textScale(o);
    if (auto* d = text->document.get()) {
        d->size();                                                       // calculates the layout
        MeshBuilder b(lodTolerance(0));
        for (QTextBlock k = d->begin(); k.isValid(); k = k.next()) {
            const QTextLayout* l = k.layout();
            QColor color = Qt::black;
            if (const auto it = k.begin(); !it.atEnd() && it.fragment().charFormat().foreground().style() != Qt::NoBrush)
                color = it.fragment().charFormat().foreground().color();
            color.setAlphaF(0.45f);
            // From the document, because its fonts may be larger than the object's, with textScale making up for it.
            for (auto it = k.begin(); !it.atEnd(); ++it) text->largest = std::max(text->largest, it.fragment().charFormat().font().pixelSize() * text->scale);
            for (int i = 0; l && i < l->lineCount(); ++i) {
                QRectF r = l->lineAt(i).naturalTextRect().translated(l->position());
                if (r.width() < 0.5) continue;
                r = {r.left(), r.top() + r.height() * 0.3, r.width(), r.height() * 0.45};
                b.rect({text->topLeft + r.topLeft() * text->scale, r.size() * text->scale}, color.rgba(), place);
            }
        }
        b.endObject();
        text->bars = b.finish(grave);
        d->moveToThread(QCoreApplication::instance()->thread());
    }
    t.text = std::move(text);
}

void attach(Task& t) {
    if (t.slot->kind == Slot::Ink) t.slot->mesh[t.lod] = std::move(t.mesh);
    else { t.slot->mesh[0] = std::move(t.mesh); t.slot->text = std::move(t.text); }
}

void runTasks(QThreadPool& pool, std::shared_ptr<std::vector<Task>> tasks, const Services& s, std::shared_ptr<Graveyard> grave, std::function<void()> done) {
    struct Shared { std::atomic<size_t> next{0}; std::atomic<int> threads; std::function<void()> done; };
    auto shared = std::make_shared<Shared>();
    const int threads = std::clamp(int(tasks->size()), 1, pool.maxThreadCount());
    shared->threads = threads;
    shared->done = std::move(done);
    for (int i = 0; i < threads; ++i) pool.start([tasks, shared, &s, grave]() mutable {
        for (size_t k; (k = shared->next++) < tasks->size();) build((*tasks)[k], s, grave);
        tasks.reset();                              // the last reference has to end on the main thread
        if (--shared->threads == 0) shared->done();
    });
}

}  // namespace wb::render
