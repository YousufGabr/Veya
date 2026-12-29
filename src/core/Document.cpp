#include "Document.h"
#include <QDateTime>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wb {
namespace {

constexpr int UndoLimit = 500;
constexpr double Cell = 1024;
constexpr qint64 MaxCells = 64;

bool before(const ObjectPtr& a, const ObjectPtr& b) {
    const int c = a->z.compare(b->z);
    return c ? c < 0 : a->id < b->id;
}

// ---- order keys: "fractional indexing" with an integer part, so appending keeps keys short ----
constexpr char Digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
int digit(char c) {
    const char* p = std::strchr(Digits, c);
    return c && p ? int(p - Digits) : 0;
}
int integerLength(char head) {
    if (head >= 'a' && head <= 'z') return head - 'a' + 2;
    if (head >= 'A' && head <= 'Z') return 'Z' - head + 2;
    return 0;
}
bool wellFormed(const QByteArray& k) {
    const int n = k.isEmpty() ? 0 : integerLength(k[0]);
    return n && k.size() >= n && !(k.size() > n && k.endsWith('0'));
}
QByteArray midpoint(const QByteArray& a, const QByteArray& b, bool open) {   // open: no upper end
    if (!open) {
        qsizetype n = 0;
        while (n < b.size() && (n < a.size() ? a[n] : '0') == b[n]) ++n;
        if (n > 0 && n < b.size()) return b.left(n) + midpoint(a.mid(n), b.mid(n), false);
    }
    const int lo = a.isEmpty() ? 0 : digit(a[0]), hi = open ? 62 : digit(b.isEmpty() ? '0' : b[0]);
    if (hi - lo > 1) return QByteArray(1, Digits[(lo + hi + 1) / 2]);
    if (!open && b.size() > 1) return b.left(1);
    return Digits[lo] + midpoint(a.mid(1), {}, true);
}
QByteArray increment(QByteArray x) {      // empty = no larger integer part
    bool carry = true;
    for (qsizetype i = x.size() - 1; carry && i >= 1; --i) {
        const int d = digit(x[i]) + 1;
        if (d == 62) x[i] = '0'; else { x[i] = Digits[d]; carry = false; }
    }
    if (!carry) return x;
    if (x[0] == 'Z') return "a0";
    if (x[0] == 'z') return {};
    const char h = char(x[0] + 1);
    if (h > 'a') x.append('0'); else x.chop(1);
    x[0] = h;
    return x;
}
QByteArray decrement(QByteArray x) {
    bool borrow = true;
    for (qsizetype i = x.size() - 1; borrow && i >= 1; --i) {
        const int d = digit(x[i]) - 1;
        if (d < 0) x[i] = 'z'; else { x[i] = Digits[d]; borrow = false; }
    }
    if (!borrow) return x;
    if (x[0] == 'a') return "Zz";
    if (x[0] == 'A') return {};
    const char h = char(x[0] - 1);
    if (h < 'Z') x.append('z'); else x.chop(1);
    x[0] = h;
    return x;
}

}  // namespace

struct Document::Private {
    BoardSnapshot meta;                        // objects unused
    QHash<ObjectId, ObjectPtr> byId;
    QVector<ObjectPtr> order;
    QHash<QPair<qint64, qint64>, QVector<ObjectId>> grid;
    QSet<ObjectId> large;                      // covers more than MaxCells cells
    QVector<Command> undo, redo;
    bool inRemote = false;

    template <class F> static bool cells(const QRectF& r, F f) {
        const qint64 x0 = qint64(std::floor(r.left() / Cell)), x1 = qint64(std::floor(r.right() / Cell));
        const qint64 y0 = qint64(std::floor(r.top() / Cell)), y1 = qint64(std::floor(r.bottom() / Cell));
        if (x1 - x0 >= MaxCells || y1 - y0 >= MaxCells || (x1 - x0 + 1) * (y1 - y0 + 1) > MaxCells) return false;
        for (qint64 y = y0; y <= y1; ++y) for (qint64 x = x0; x <= x1; ++x) f(qMakePair(x, y));
        return true;
    }
    void index(const ObjectPtr& o) {
        if (!cells(worldBounds(*o), [&](auto c) { grid[c].append(o->id); })) large.insert(o->id);
    }
    void unindex(const ObjectPtr& o) {
        if (large.remove(o->id)) return;
        cells(worldBounds(*o), [&](auto c) {
            const auto it = grid.find(c);
            if (it == grid.end()) return;
            it->removeOne(o->id);
            if (it->isEmpty()) grid.erase(it);
        });
    }
    // Makes the "after" state of every change current.
    void put(const QVector<Change>& changes) {
        const bool many = changes.size() > 32;
        for (const Change& c : changes) {
            const ObjectPtr old = c.before ? byId.value(c.before->id) : c.after ? byId.value(c.after->id) : nullptr;
            if (old) {
                unindex(old);
                byId.remove(old->id);
                if (!many) {
                    const auto it = std::lower_bound(order.begin(), order.end(), old, before);
                    if (it != order.end() && (*it)->id == old->id) order.erase(it);
                }
            }
            if (c.after) {
                byId.insert(c.after->id, c.after);
                index(c.after);
                if (!many) order.insert(std::lower_bound(order.begin(), order.end(), c.after, before), c.after);
            }
        }
        if (many) {
            order = QVector<ObjectPtr>(byId.cbegin(), byId.cend());
            std::sort(order.begin(), order.end(), before);
        }
    }
};

Document::Document(QObject* parent) : QObject(parent), d(std::make_unique<Private>()) {}
Document::~Document() = default;

void Document::load(const BoardSnapshot& s) {
    d->meta = s;
    d->meta.objects.clear();
    d->byId.clear(); d->order.clear(); d->grid.clear(); d->large.clear(); d->undo.clear(); d->redo.clear();
    d->byId.reserve(s.objects.size());
    for (const auto& o : s.objects) if (o && !d->byId.contains(o->id)) { d->byId.insert(o->id, o); d->index(o); }
    d->order = QVector<ObjectPtr>(d->byId.cbegin(), d->byId.cend());
    std::sort(d->order.begin(), d->order.end(), before);
    emit reset();
    emit historyChanged();
}

BoardSnapshot Document::snapshot() const { BoardSnapshot s = d->meta; s.objects = d->order; return s; }
QUuid Document::boardId() const { return d->meta.boardId; }
ObjectPtr Document::object(ObjectId id) const { return d->byId.value(id); }
int Document::count() const { return int(d->order.size()); }
QVector<ObjectPtr> Document::inOrder() const { return d->order; }
BoardStyle Document::style() const { return d->meta.style; }

QVector<ObjectPtr> Document::query(const QRectF& world) const {
    QVector<ObjectPtr> out;
    const QRectF w = world.normalized();
    // Closed comparison, so that areas and objects without width or height count as touching.
    const auto test = [&](const ObjectPtr& o) {
        const QRectF b = worldBounds(*o);
        if (b.left() <= w.right() && b.right() >= w.left() && b.top() <= w.bottom() && b.bottom() >= w.top()) out << o;
    };
    QSet<ObjectId> seen;
    const bool small = Private::cells(w, [&](auto c) {
        for (const ObjectId& id : d->grid.value(c)) if (!seen.contains(id)) { seen.insert(id); test(d->byId.value(id)); }
    });
    if (!small) { for (const auto& o : d->order) test(o); return out; }
    for (const ObjectId& id : d->large) test(d->byId.value(id));
    std::sort(out.begin(), out.end(), before);
    return out;
}

QRectF Document::contentBounds() const {
    QRectF r;
    for (const auto& o : d->order) r = r.isNull() ? worldBounds(*o) : r.united(worldBounds(*o));
    return r;
}

void Document::apply(Command c) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QVector<Change> real;
    QHash<ObjectId, qsizetype> index;   // an id may appear once; later entries win
    QByteArray top;
    for (Change& ch : c.changes) {
        const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
        if (id.isNull()) continue;
        const ObjectPtr old = d->byId.value(id);
        if (!ch.after && !old) continue;
        if (ch.after && ch.after == old) continue;
        ObjectPtr next;
        if (ch.after) {
            Object o = *ch.after;
            if (o.z.isEmpty()) { top = top.isEmpty() ? zTop() : zBetween(top, {}); o.z = top; }
            o.created = old ? old->created : o.created ? o.created : now;
            o.modified = now;
            o.revision = old ? old->revision + 1 : std::max(1u, o.revision);
            next = std::make_shared<const Object>(std::move(o));
        }
        if (const auto it = index.constFind(id); it != index.constEnd()) real[*it].after = next;
        else { index.insert(id, real.size()); real << Change{old, next}; }
    }
    real.removeIf([](const Change& x) { return !x.before && !x.after; });
    if (c.style && c.style->second == d->meta.style) c.style.reset();
    if (c.style) c.style->first = d->meta.style;
    if (real.isEmpty() && !c.style) return;
    c.changes = real;
    d->put(c.changes);
    if (c.style) d->meta.style = c.style->second;
    d->redo.clear();

    if (!c.mergeKey.isEmpty() && !d->undo.isEmpty() && d->undo.last().mergeKey == c.mergeKey) {
        Command& last = d->undo.last();
        QHash<ObjectId, qsizetype> at;
        const auto idOf = [](const Change& x) { return x.after ? x.after->id : x.before->id; };
        for (qsizetype i = 0; i < last.changes.size(); ++i) at.insert(idOf(last.changes[i]), i);
        for (const Change& ch : c.changes) {
            const auto it = at.constFind(idOf(ch));
            if (it != at.constEnd()) last.changes[*it].after = ch.after; else last.changes << ch;
        }
        last.changes.removeIf([](const Change& x) { return !x.before && !x.after; });
        if (c.style) last.style = last.style ? std::make_pair(last.style->first, c.style->second) : *c.style;
        if (last.changes.isEmpty() && !last.style) d->undo.removeLast();
    } else {
        d->undo << c;
        if (d->undo.size() > UndoLimit) d->undo.removeFirst();
    }
    emit changed(c);
    emit localChanged(c);
    emit historyChanged();
}

bool Document::applyingRemote() const { return d->inRemote; }

void Document::applyRemote(Command c) {
    QVector<Change> real;
    QHash<ObjectId, qsizetype> index;
    QByteArray top;
    for (Change& ch : c.changes) {
        const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
        if (id.isNull()) continue;
        const ObjectPtr old = d->byId.value(id);
        if (!ch.after && !old) continue;
        if (ch.after && ch.after == old) continue;
        ObjectPtr next = ch.after;
        if (next && next->z.isEmpty()) {
            Object o = *next;
            top = top.isEmpty() ? zTop() : zBetween(top, {});
            o.z = top;
            next = std::make_shared<const Object>(std::move(o));
        }
        if (const auto it = index.constFind(id); it != index.constEnd()) real[*it].after = next;
        else { index.insert(id, real.size()); real << Change{old, next}; }
    }
    real.removeIf([](const Change& x) { return !x.before && !x.after; });
    if (c.style && c.style->second == d->meta.style) c.style.reset();
    if (c.style) c.style->first = d->meta.style;
    if (real.isEmpty() && !c.style) return;
    c.changes = real;
    d->put(c.changes);
    if (c.style) d->meta.style = c.style->second;
    d->inRemote = true;
    emit changed(c);
    emit remoteChanged(c);
    d->inRemote = false;
}

bool Document::canUndo() const { return !d->undo.isEmpty(); }
bool Document::canRedo() const { return !d->redo.isEmpty(); }
QString Document::undoLabel() const { return d->undo.isEmpty() ? QString() : d->undo.last().label; }

void Document::undo() {
    if (d->undo.isEmpty()) return;
    Command c = d->undo.takeLast();
    d->redo << c;
    for (Change& ch : c.changes) std::swap(ch.before, ch.after);
    std::reverse(c.changes.begin(), c.changes.end());
    if (c.style) { std::swap(c.style->first, c.style->second); d->meta.style = c.style->second; }
    d->put(c.changes);
    emit changed(c);
    emit localChanged(c);
    emit historyChanged();
}

void Document::redo() {
    if (d->redo.isEmpty()) return;
    Command c = d->redo.takeLast();
    d->undo << c;
    d->put(c.changes);
    if (c.style) d->meta.style = c.style->second;
    emit changed(c);
    emit localChanged(c);
    emit historyChanged();
}

QByteArray Document::zTop() const { return zBetween(d->order.isEmpty() ? QByteArray() : d->order.last()->z, {}); }
QByteArray Document::zBottom() const { return zBetween({}, d->order.isEmpty() ? QByteArray() : d->order.first()->z); }

QByteArray Document::zBetween(const QByteArray& lower, const QByteArray& upper) {
    // Keys from foreign files may be malformed. Falling back to an open end keeps the result usable.
    QByteArray a = lower, b = upper;
    if (!b.isEmpty() && (!wellFormed(b) || (!a.isEmpty() && a >= b))) b.clear();
    if (!a.isEmpty() && !wellFormed(a)) return a + 'V';
    if (a.isEmpty() && b.isEmpty()) return "a0";
    if (a.isEmpty()) {
        const int n = integerLength(b[0]);
        const QByteArray ib = b.left(n), fb = b.mid(n);
        if (!fb.isEmpty()) return ib;
        const QByteArray x = decrement(ib);
        return x.isEmpty() ? ib + midpoint({}, fb, false) : x;
    }
    const int na = integerLength(a[0]);
    const QByteArray ia = a.left(na), fa = a.mid(na);
    if (b.isEmpty()) {
        const QByteArray i = increment(ia);
        return i.isEmpty() ? ia + midpoint(fa, {}, true) : i;
    }
    const int nb = integerLength(b[0]);
    const QByteArray ib = b.left(nb), fb = b.mid(nb);
    if (ia == ib) return ia + midpoint(fa, fb, false);
    const QByteArray i = increment(ia);
    if (!i.isEmpty() && i < b) return i;
    return ia + midpoint(fa, {}, true);
}

}  // namespace wb
