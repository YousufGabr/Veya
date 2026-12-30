#include "Actions.h"
#include "EditTools.h"
#include <QTextDocument>
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

constexpr double DuplicateOffset = 16, PastedTextWidth = 600;
constexpr qsizetype MaxPastedText = 100'000;
constexpr qint64 NudgeMs = 500;

bool finite(QPointF p) { return std::isfinite(p.x()) && std::isfinite(p.y()); }
bool drawnBefore(const ObjectPtr& a, const ObjectPtr& b) {
    const int c = a->z.compare(b->z);
    return c ? c < 0 : a->id < b->id;
}

}  // namespace

Actions::Actions(Services& s) : m_services(s) {
    if (s.textEditing) connect(s.textEditing, &ITextEditing::changed, this, [this] { if (m_context) updateFrame(); });
    if (s.import) {
        connect(s.import, &IContentImport::added, this, [this](const QVector<ObjectId>& ids) {
            if (!std::exchange(m_selectImported, false) || !m_context) return;
            QSet<ObjectId> known;
            for (const auto& id : ids) if (m_context->session.document().object(id)) known.insert(id);
            if (!known.isEmpty()) m_context->selection.set(known);
        });
        connect(s.import, &IContentImport::failed, this, [this] { m_selectImported = false; });
    }
}
Actions::~Actions() { if (m_clip) m_clip->finish(); }

void Actions::setContext(ToolContext* c) {
    if (m_context) {
        m_context->selection.disconnect(this);
        m_context->session.document().disconnect(this);
        m_context->canvas.setSelectionFrame({});
    }
    m_context = c;
    m_frame.reset(); m_pivot.reset();
    m_tool = nullptr;
    m_selectImported = false;
    m_nudged.invalidate();
    if (!c) return;
    connect(&c->selection, &Selection::changed, this, [this] { m_pivot.reset(); m_nudged.invalidate(); updateFrame(); });
    connect(&c->session.document(), &Document::changed, this, &Actions::documentChanged);
    connect(&c->session.document(), &Document::reset, this, [this] { ++m_version; m_pivot.reset(); prune(); updateFrame(); });
    updateFrame();
}

bool Actions::editable() const { return m_context && !m_context->session.readOnly(); }

QVector<ObjectPtr> Actions::selected() const {
    QVector<ObjectPtr> out;
    if (!m_context) return out;
    const auto ids = m_context->selection.ids();
    out.reserve(ids.size());
    for (const auto& id : ids) if (const auto o = m_context->session.document().object(id)) out << o;
    std::sort(out.begin(), out.end(), drawnBefore);
    return out;
}

void Actions::prune() {
    QSet<ObjectId> ids = m_context->selection.ids();
    ids.removeIf([this](const ObjectId& id) { return !m_context->session.document().object(id); });
    m_context->selection.set(ids);
}

void Actions::documentChanged(const Command& delta) {
    ++m_version;
    const QSet<ObjectId> ids = m_context->selection.ids();
    bool touched = false, removed = false;
    for (const Change& c : delta.changes) {
        if (!ids.contains(c.after ? c.after->id : c.before->id)) continue;
        touched = true;
        removed = removed || !c.after;
        // Turning around the pivot keeps every distance to it. Everything else needs a new pivot.
        if (m_pivot && c.before && c.after) {
            const QPointF a = c.before->origin - *m_pivot, b = c.after->origin - *m_pivot;
            const double da = std::hypot(a.x(), a.y());
            if (std::abs(da - std::hypot(b.x(), b.y())) > 1e-6 * (1 + da)) m_pivot.reset();
        } else {
            m_pivot.reset();
        }
    }
    if (removed) prune();
    if (touched) updateFrame();
}

void Actions::updateFrame() {
    const auto s = selected();
    if (s.isEmpty()) m_frame.reset();
    else {
        m_frame = frameOf(s);
        const ITextEditing* t = m_services.textEditing;
        m_frame->handles = editable() && !(t && t->active() && m_context->selection.ids().contains(t->current()));
    }
    showFrame();
}
void Actions::showFrame() { if (m_context) m_context->canvas.setSelectionFrame(m_frame); }

QPointF Actions::pivot() {
    if (!m_pivot && m_frame) m_pivot = m_frame->center;
    return m_pivot.value_or(QPointF());
}
Resizer Actions::resizer(const QVector<ObjectPtr>& objects, const SelectionFrame& f) const {
    return {objects, f, m_context->settings.thicknessPolicy(), m_services.text};
}

bool Actions::begin(const void* tool) {
    if (m_tool && m_tool != tool) return false;
    m_tool = tool;
    return true;
}
void Actions::end(const void* tool) { if (m_tool == tool) m_tool = nullptr; }

void Actions::apply(const QString& label, QVector<Change> changes, const QString& mergeKey) {
    if (!editable() || changes.isEmpty()) return;
    if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
        const auto beforeCount = changes.size();
        changes.removeIf([live](const Change& ch) {
            const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
            return !id.isNull() && live->isLockedByOther(id);
        });
        if (changes.size() < beforeCount) {
            emit live->notice(tr("Skipped item currently being edited by another participant."));
        }
        if (changes.isEmpty()) return;
    }
    m_context->session.document().apply({label, std::move(changes), {}, mergeKey});
}

template <class F> void Actions::each(const QString& label, F f, const QString& mergeKey) {
    if (!editable()) return;
    QVector<Change> changes;
    for (const auto& o : selected()) if (const ObjectPtr n = f(o); n != o) changes << Change{o, n};
    apply(label, std::move(changes), mergeKey);
}

void Actions::add(const QString& label, const QVector<ObjectPtr>& objects, QPointF delta) {
    if (!editable() || objects.isEmpty()) return;
    QVector<Change> changes;
    QSet<ObjectId> ids;
    for (const auto& o : objects) {
        Object n = *o;
        n.id = newId();
        n.z.clear();           // on top, in the same order
        n.origin += delta;
        n.created = n.modified = 0;
        n.revision = 0;
        ids.insert(n.id);
        changes << Change{nullptr, makeObject(std::move(n))};
    }
    apply(label, std::move(changes));
    m_context->selection.set(ids);
}

// ---- clipboard

void Actions::copy() {
    Clip c{selected(), {}};
    if (c.objects.isEmpty()) return;
    const IAssetStore& store = m_context->session.assets();
    for (const auto& o : std::as_const(c.objects)) {
        const auto *i = o->as<ImageData>();
        const auto *p = o->as<PdfPageData>();
        const AssetHash h = i ? i->asset : p ? p->asset : AssetHash();
        if (h.isEmpty() || c.assets.contains(h)) continue;
        if (const QByteArray data = store.get(h); !data.isEmpty()) c.assets.insert(h, {data, store.mime(h)});
    }
    m_clip = new ClipData(std::move(c), m_context->session.document().style().background, m_services);
    setClipboardData(m_clip);
}
void Actions::cut() {
    if (!editable()) return;
    copy();
    each(tr("Cut"), [](const ObjectPtr&) { return ObjectPtr(); });
}

void Actions::paste(std::optional<QPointF> at) {
    if (!editable()) return;
    const QPointF to = at && finite(*at) ? *at : m_context->canvas.view().center;
    const QMimeData* data = clipboardData();
    if (!data) return;
    if (data->hasFormat(clipMime())) {
        if (auto clip = decodeClip(data->data(clipMime()))) {
            IAssetStore& store = m_context->session.assets();
            // A live room stores photos without their metadata, and so under another hash.
            QHash<AssetHash, AssetHash> renamed;
            for (auto it = clip.value->assets.cbegin(); it != clip.value->assets.cend(); ++it)
                if (const AssetHash h = store.put(it->first, it->second); h != it.key()) renamed.insert(it.key(), h);
            if (!renamed.isEmpty()) for (ObjectPtr& o : clip.value->objects) {
                Object n = *o;
                if (auto *i = std::get_if<ImageData>(&n.data)) i->asset = renamed.value(i->asset, i->asset);
                else if (auto *p = std::get_if<PdfPageData>(&n.data)) p->asset = renamed.value(p->asset, p->asset);
                else continue;
                o = std::make_shared<const Object>(std::move(n));
            }
            // A picture whose file is nowhere to be found would stay empty forever.
            clip.value->objects.removeIf([&](const ObjectPtr& o) {
                const auto *i = o->as<ImageData>();
                const auto *p = o->as<PdfPageData>();
                return (i || p) && store.mime(i ? i->asset : p->asset).isEmpty();
            });
            if (clip.value->objects.isEmpty()) return;
            QRectF area = worldBounds(*clip.value->objects.first());
            for (const auto& o : std::as_const(clip.value->objects)) area |= worldBounds(*o);
            add(tr("Paste"), clip.value->objects, to - area.center());
            return;
        }
    }
    if (data->hasImage()) {
        if (const QImage i = qvariant_cast<QImage>(data->imageData()); !i.isNull() && m_services.import) {
            m_selectImported = true;
            m_services.import->addImage(i, to);
            return;
        }
    }
    QStringList files;
    for (const QUrl& u : data->urls()) if (u.isLocalFile()) files << u.toLocalFile();
    if (!files.isEmpty() && m_services.import) {
        m_selectImported = true;
        m_services.import->addFiles(files, to);
        return;
    }
    if (data->hasText()) pasteText(data->text(), to);
}

void Actions::pasteText(QString text, QPointF at) {
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n').replace(u'\u2029', u'\n').replace(u'\u2028', u'\n');
    text.removeIf([](QChar c) { return c.category() == QChar::Other_Control && c != u'\n' && c != u'\t'; });
    while (text.endsWith(u'\n')) text.chop(1);
    if (text.size() > MaxPastedText) {
        text.truncate(MaxPastedText);
        if (text.back().isHighSurrogate()) text.chop(1);
    }
    if (text.trimmed().isEmpty()) return;
    // The last used format. Where it was mixed, the values are empty.
    TextRun run = m_services.textEditing ? m_services.textEditing->currentFormat() : TextRun();
    if (run.family.isEmpty()) run.family = QStringLiteral("Segoe UI");
    if (!(run.size > 0)) run.size = 20;
    if (run.color == 0) run.color = isDark(m_context->session.document().style().background) ? 0xffffffff : 0xff1f1f1f;
    run.text = text;
    Object o;
    TextBoxData box{float(PastedTextWidth), run.size * 1.4f, {run}, true};
    o.data = box;
    if (m_services.text) {
        const double natural = m_services.text->layout(o)->idealWidth() * m_services.text->textScale(o);
        box.autoWidth = natural <= PastedTextWidth;
        if (box.autoWidth) box.width = float(std::max(natural, MinObjectSize));
        o.data = box;
        box.height = float(std::max(m_services.text->layout(o)->size().height() * m_services.text->textScale(o), MinObjectSize));
        o.data = box;
    }
    add(tr("Paste"), {makeObject(std::move(o))}, at);
}

// ---- the other actions

void Actions::duplicate() { add(tr("Duplicate"), selected(), {DuplicateOffset, DuplicateOffset}); }

void Actions::deleteSelected() { each(tr("Delete"), [](const ObjectPtr&) { return ObjectPtr(); }); }

void Actions::selectAll() {
    if (!m_context) return;
    QSet<ObjectId> ids;
    for (const auto& o : m_context->session.document().inOrder()) ids.insert(o->id);
    m_context->selection.set(ids);
}

void Actions::recolor(QRgb color) {
    each(tr("Color"), [color](const ObjectPtr& o) {
        const ObjectPtr n = recolored(o, color);
        return n == o || encodeObject(*n) == encodeObject(*o) ? o : n;     // no undo step for the same color
    });
}

void Actions::setNoteFill(QRgb color) {
    color |= 0xff000000;
    each(tr("Note color"), [color](const ObjectPtr& o) {
        const auto* note = o->as<NoteData>();
        if (!note || note->fill == color) return o;
        Object n = *o;
        std::get<NoteData>(n.data).fill = color;
        return makeObject(std::move(n));
    });
}

void Actions::setLineStyle(LineStyle style) {
    each(tr("Line style"), [style](const ObjectPtr& o) {
        const auto* shape = o->as<ShapeData>();
        if (!shape || shape->style == style) return o;
        Object n = *o;
        std::get<ShapeData>(n.data).style = style;
        return makeObject(std::move(n));
    });
}

void Actions::reorder(const QString& label, bool front) {
    const auto s = selected();
    if (!editable() || s.isEmpty()) return;
    Document& doc = m_context->session.document();
    const auto all = doc.inOrder();
    if (front ? all.last(s.size()) == s : all.first(s.size()) == s) return;
    QVector<QByteArray> keys(s.size());
    QByteArray z = front ? doc.zTop() : doc.zBottom();
    for (qsizetype i = 0; i < s.size(); ++i) {
        keys[front ? i : s.size() - 1 - i] = z;
        z = front ? Document::zBetween(z, {}) : Document::zBetween({}, z);
    }
    qsizetype i = 0;
    each(label, [&](const ObjectPtr& o) {
        Object n = *o;
        n.z = keys[i++];
        return makeObject(std::move(n));
    });
}
void Actions::toFront() { reorder(tr("To front"), true); }
void Actions::toBack() { reorder(tr("To back"), false); }

void Actions::rotateBy(double degrees) {
    if (!m_frame || !std::isfinite(degrees)) return;
    const QPointF centre = pivot();
    each(tr("Rotate"), [&](const ObjectPtr& o) { return rotated(o, degrees, centre); });
}

void Actions::nudge(QPointF delta) {
    if (!finite(delta) || delta.isNull()) return;
    if (!m_nudged.isValid() || m_nudged.elapsed() > NudgeMs) ++m_nudge;
    each(tr("Move"), [&](const ObjectPtr& o) { return moved(o, delta); }, QStringLiteral("nudge-%1").arg(m_nudge));
    m_nudged.start();
}

void Actions::resizeBy(double factor) {
    const auto s = selected();
    if (!editable() || !m_frame || !std::isfinite(factor) || factor <= 0 || factor == 1) return;
    const auto out = resizer(s, boxOf(s)).by(factor);
    QVector<Change> changes;
    for (qsizetype i = 0; i < s.size(); ++i) changes << Change{s[i], out.objects[i]};
    apply(tr("Resize"), std::move(changes));
}

bool Actions::holds(QPointF screen) const {
    if (!editable() || !m_frame || !m_frame->handles) return false;
    const ICanvas& canvas = m_context->canvas;
    const QPointF board = canvas.toBoard(screen);
    if (handleAt(*m_frame, canvas, screen) || contains(*m_frame, board)) return true;
    const ObjectPtr hit = topmost(m_context->session.document(), *m_services.ink, board, HitTolerancePx / canvas.view().zoom);
    return hit && m_context->selection.ids().contains(hit->id);
}

}  // namespace wb::edit

namespace wb {
void installEdit(Services& s) {
    auto* actions = s.make<edit::Actions>(s);
    s.edit = actions;
    s.tools.insert(ToolId::Select, [actions] { return edit::makeSelectTool(*actions); });
    s.tools.insert(ToolId::Erase, [actions] { return edit::makeEraseTool(*actions); });
    s.tools.insert(ToolId::Shape, [actions] { return edit::makeShapeTool(*actions, false); });
    s.tools.insert(ToolId::Arrow, [actions] { return edit::makeShapeTool(*actions, true); });
}
}  // namespace wb
