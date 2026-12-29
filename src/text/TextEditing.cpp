#include "TextEditing.h"
#include "Services.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QInputMethod>
#include <QPointerEvent>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QTextBlock>
#include <QTextCursor>
#include <QUuid>

namespace wb {
namespace {

constexpr double LargestFieldText = 90;       // pixels; the canvas changes its way of drawing at the same size

// Same rule as the router: items with blocksCanvas take presses away from the canvas.
bool covered(QQuickItem* item, QPointF scene) {
    const auto children = item->childItems();
    for (auto it = children.crbegin(); it != children.crend(); ++it) {
        QQuickItem* c = *it;
        if (!c->isVisible()) continue;
        if (covered(c, scene)) return true;
        if (c->property("blocksCanvas").toBool() && c->contains(c->mapFromScene(scene))) return true;
    }
    return false;
}

}  // namespace

TextEditing::TextEditing(TextLayout& layout) : m_layout(layout) {
    // A word still being composed is not part of the document. Everything else is saved with every change.
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* w) {
        if (active() && !w) QGuiApplication::inputMethod()->commit();
    });
}
TextEditing::~TextEditing() = default;

QVariantList TextEditing::noteColors() {       // yellow, orange, pink, purple, blue, green, grey, white
    QVariantList out;
    for (const QRgb c : {0xfffff2a8u, 0xffffd3a1u, 0xffffc7dbu, 0xffdccbffu, 0xffbfe0ffu, 0xffc8efc0u, 0xffe2e4e8u, 0xffffffffu})
        out << QColor::fromRgb(c);
    return out;
}

void TextEditing::setContext(ToolContext* c) {
    if (c == m_context) return;
    if (m_context) finish(false);
    for (const auto& x : std::as_const(m_connections)) disconnect(x);
    m_connections.clear();
    m_context = c;
    if (c) {
        Document& d = c->session.document();
        m_connections << connect(&d, &Document::changed, this, &TextEditing::documentChanged)
                      << connect(&d, &Document::reset, this, [this] { m_applying = true; finish(false); m_applying = false; })
                      << connect(&c->selection, &Selection::changed, this, [this] {
                             if (active() && !m_context->selection.ids().contains(m_id)) finish(false);
                             else emit changed();
                         });
        const auto recall = [](TextRun saved, TextRun& format) {        // the color is not saved: it has to suit the board
            if (saved.family.isEmpty()) return;
            saved.color = format.color;
            format = saved;
        };
        recall(c->settings.textFormat(), m_textFormat);
        recall(c->settings.noteFormat(), m_noteFormat);
        if (c->services.router) m_connections << connect(c->services.router, &IPointerRouter::toolChanged, this, &TextEditing::toolChanged);
        if (auto* live = dynamic_cast<ILiveSession*>(&c->session)) {
            m_connections << connect(live, &ILiveSession::roomInfoChanged, this, [this] {
                if (active() && m_context && m_context->session.readOnly()) finish(false);
            });
            m_connections << connect(live, &ILiveSession::locksChanged, this, [this, live] {
                if (active() && live->isLockedByOther(m_id)) {
                    m_applying = true;
                    finish(false);
                    m_applying = false;
                }
            });
        }
        QQuickItem* item = c->canvas.item();
        m_connections << connect(item, SIGNAL(viewChanged()), this, SLOT(updateGeometry()))
                      << connect(item, &QQuickItem::widthChanged, this, &TextEditing::updateGeometry)
                      << connect(item, &QQuickItem::heightChanged, this, &TextEditing::updateGeometry);
    }
    emit changed();
}

void TextEditing::attach(QQuickItem* overlay, QQuickItem* edit) {
    m_overlay = overlay;
    m_edit = edit;
    QTextDocument* d = document();
    if (!d) return;
    connect(d, &QTextDocument::contentsChange, this, &TextEditing::contentsChange);
    connect(d, &QTextDocument::contentsChanged, this, &TextEditing::contentsChanged);
    connect(edit, SIGNAL(cursorPositionChanged()), this, SLOT(cursorChanged()));
    connect(edit, SIGNAL(selectedTextChanged()), this, SLOT(cursorChanged()));
    if (active()) { load(); updateGeometry(); focus(true); }   // the overlay was loaded late
}

QTextDocument* TextEditing::document() const {
    const auto* d = m_edit ? m_edit->property("textDocument").value<QQuickTextDocument*>() : nullptr;
    return d ? d->textDocument() : nullptr;
}

// ---- beginning and ending

void TextEditing::create(const Object& given) {
    if (!m_context || m_context->session.readOnly()) return;
    finish(true);
    const ObjectPtr o = makeObject(given);
    m_mergeKey = QStringLiteral("text-") + QUuid::createUuid().toString(QUuid::Id128);
    m_context->session.document().apply({o->as<NoteData>() ? tr("Add note") : tr("Add text"), {{nullptr, o}}, {}, m_mergeKey});
    start(o->id, {});
}

void TextEditing::start(ObjectId id, std::optional<QPointF> cursorAt) {
    if (!m_context || m_context->session.readOnly() || id == m_id) return;
    if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
        if (live->isLockedByOther(id)) {
            if (const auto lock = live->lockFor(id)) {
                emit live->notice(tr("%1 is editing this item.").arg(lock->ownerName));
            }
            return;
        }
    }
    const QString key = std::exchange(m_mergeKey, {});
    finish(false);
    const ObjectPtr o = m_context->session.document().object(id);
    if (!o || !isText(o->type())) return;
    m_mergeKey = key.isEmpty() ? QStringLiteral("text-") + QUuid::createUuid().toString(QUuid::Id128) : key;
    m_id = id;
    if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
        live->acquireLock(id);
    }
    m_object = o;
    m_noteHeight = o->as<NoteData>() ? o->as<NoteData>()->size.height() : 0;
    m_mouseTool = m_context->services.router ? m_context->services.router->tool(Device::Mouse) : ToolId::Select;
    m_penTool = m_context->services.router ? m_context->services.router->tool(Device::Pen) : ToolId::Select;
    m_window = m_context->canvas.item()->window();
    // The router takes presses in a filter of the whole program. Only a newer one of the same kind sees them first.
    if (m_window) qApp->installEventFilter(this);
    showOnCanvas();
    load();
    updateGeometry();
    m_context->selection.set({id});
    emit changed();
    focus(true);
    if (m_edit && cursorAt) {
        QPointF p = worldTransform(*m_object).inverted().map(*cursorAt) - m_layout.topLeft(*m_object);
        p *= m_unit / m_layout.noteScale(*m_object);
        int at = 0;
        QMetaObject::invokeMethod(m_edit, "positionAt", Q_RETURN_ARG(int, at), Q_ARG(qreal, p.x()), Q_ARG(qreal, p.y()));
        m_edit->setProperty("cursorPosition", at);
    }
}

void TextEditing::finish(bool clearSelection) {
    if (!active() || m_finishing) return;
    m_finishing = true;
    if (m_edit && m_edit->hasActiveFocus()) QGuiApplication::inputMethod()->commit();   // a word still being composed
    const bool hadFocus = m_edit && m_edit->hasActiveFocus();
    if (m_object->as<TextBoxData>() && isBlank(*runsOf(*m_object)) && !m_applying) {
        m_applying = true;
        m_context->session.document().apply({tr("Delete text"), {{m_context->session.document().object(m_id), nullptr}}, {}, m_mergeKey});
        m_applying = false;
    } else save();
    if (m_window) qApp->removeEventFilter(this);
    m_window = nullptr;
    const ObjectId id = std::exchange(m_id, {});
    if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
        live->releaseLock(id);
    }
    const bool note = m_object->as<NoteData>() != nullptr;
    m_object.reset();
    m_mergeKey.clear();
    m_next.reset();
    if (note) m_context->canvas.setPreview({}); else m_context->canvas.setHidden({});
    if (QTextDocument* d = document()) {
        m_loading = true;
        d->setUndoRedoEnabled(false);
        d->clear();
        m_loading = false;
    }
    m_finishing = false;
    if (clearSelection && m_context->selection.ids() == QSet<ObjectId>{id}) m_context->selection.clear();
    emit changed();
    if (hadFocus) m_context->canvas.item()->forceActiveFocus();
}

void TextEditing::save() {
    if (!active() || m_applying) return;
    const ObjectPtr old = m_context->session.document().object(m_id);
    if (!old) return;
    const auto& runs = *runsOf(*m_object);
    const auto size = [](const Object& o) { return localBounds(o).size(); };
    if (runs == *runsOf(*old) && size(*old) == size(*m_object)) return;
    Object n = *old;
    n.data = m_object->data;
    n.origin = m_object->origin;
    m_applying = true;
    m_context->session.document().apply({tr("Edit text"), {{old, makeObject(std::move(n))}}, {}, m_mergeKey});
    m_applying = false;
    if (m_object->as<NoteData>()) showOnCanvas();
}

bool TextEditing::eventFilter(QObject* o, QEvent* e) {
    if (!active() || o != m_window) return false;
    Device device = Device::Mouse;
    switch (e->type()) {
    case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: break;
    case QEvent::TabletPress: device = Device::Pen; break;
    default: return false;
    }
    const auto* p = static_cast<QSinglePointEvent*>(e);
    const bool pen = e->type() == QEvent::TabletPress;
    if (p->button() != Qt::LeftButton && !(pen && p->button() == Qt::RightButton)) return false;   // the mouse's other buttons pan
    if (covered(static_cast<QQuickWindow*>(o)->contentItem(), p->scenePosition())) return false;
    // With the selection tool, the same press may take hold of a handle of this text.
    const bool selects = m_context->services.router && m_context->services.router->tool(device) == ToolId::Select;
    m_pressEnded = true;
    QTimer::singleShot(0, this, [this] { m_pressEnded = false; });
    finish(!selects);
    return false;
}

void TextEditing::toolChanged() {
    if (!active()) return;
    const auto* r = m_context->services.router;
    if (r->tool(Device::Mouse) != m_mouseTool || r->tool(Device::Pen) != m_penTool) finish(true);
}

// ---- between the board and the TextEdit

void TextEditing::showOnCanvas() {
    // A note keeps its paper on the canvas, so that its shadow and place in the order stay as they are.
    if (const auto* n = m_object->as<NoteData>()) {
        Object paper = *m_object;
        NoteData d = *n;
        d.runs.clear();
        paper.data = d;
        m_context->canvas.setPreview({makeObject(std::move(paper))});
    } else m_context->canvas.setHidden({m_id});
}

void TextEditing::load() {
    QTextDocument* d = document();
    if (!d) return;
    m_loading = true;
    m_next.reset();
    d->setUndoRedoEnabled(false);
    const bool note = m_object->as<NoteData>() != nullptr;
    m_unit = fontUnit(*runsOf(*m_object));     // stays until the next load; line breaks do not depend on it
    write(*d, *runsOf(*m_object), note, newTextFormat(note), m_unit);
    d->setUndoRedoEnabled(true);
    m_edit->setProperty("cursorPosition", d->characterCount() - 1);
    m_loading = false;
}

void TextEditing::documentChanged(const Command& c) {
    if (m_applying) return;
    if (!active()) {
        for (const auto& x : c.changes) if (x.after && m_context->selection.ids().contains(x.after->id)) { emit changed(); break; }
        return;
    }
    for (const Change& x : c.changes) {
        if ((x.after ? x.after->id : x.before->id) != m_id) continue;
        if (!x.after) {                        // deleted elsewhere, for example by undo
            m_applying = true;
            finish(false);
            m_applying = false;
            return;
        }
        const bool sameText = *runsOf(*x.after) == *runsOf(*m_object);
        Object n = *x.after;
        if (n.as<NoteData>()) m_noteHeight = n.as<NoteData>()->size.height();
        m_object = makeObject(m_layout.fitted(std::move(n), m_noteHeight));
        if (!sameText) {
            const int at = m_edit ? cursorPosition() : 0;
            load();
            if (m_edit) m_edit->setProperty("cursorPosition", std::min(at, document()->characterCount() - 1));
        }
        showOnCanvas();
        updateGeometry();
        emit changed();
        return;
    }
}

void TextEditing::contentsChange(int position, int removed, int added) {
    if (m_loading || !active() || !m_next || added <= removed || position != m_nextPosition || m_insertedLength) return;
    m_inserted = position;
    m_insertedLength = added - removed;
}

void TextEditing::contentsChanged() {
    if (m_loading || !active()) return;
    QTextDocument* d = document();
    if (m_insertedLength) {                    // the first character after choosing a format
        QTextCursor c(d);
        c.setPosition(m_inserted);
        c.setPosition(std::min(m_inserted + std::exchange(m_insertedLength, 0), d->characterCount() - 1), QTextCursor::KeepAnchor);
        const QTextCharFormat f = formatOf(*std::exchange(m_next, {}), m_unit);
        c.joinPreviousEditBlock();
        c.setCharFormat(f);
        c.endEditBlock();                      // calls this function again
        return;
    }
    Object n = *m_object;
    const auto runs = read(*d);
    if (!runs.isEmpty() || !runsOf(n)->isEmpty()) {
        if (runs.isEmpty()) {                  // everything deleted: go on with the format used last
            const TextRun last = m_next.value_or(runsOf(n)->last());
            m_loading = true;
            QTextCursor c(d);
            c.joinPreviousEditBlock();
            c.setBlockCharFormat(formatOf(last, m_unit));
            c.endEditBlock();
            m_loading = false;
        }
    }
    if (runs == *runsOf(n)) return;
    *runsOf(n) = runs;
    n = m_layout.fitted(std::move(n), m_noteHeight);
    m_object = makeObject(std::move(n));
    updateGeometry();
    save();                                    // every change: nothing is lost, and the selection frame follows
    emit changed();
}

void TextEditing::cursorChanged() {
    if (m_loading || !active()) return;
    if (m_next && !m_insertedLength && (cursorPosition() != m_nextPosition || selectionStart() != selectionEnd())) m_next.reset();
    emit changed();
}

void TextEditing::updateGeometry() {
    if (!active()) return;
    const Object& o = *m_object;
    const ICanvas& canvas = m_context->canvas;
    const double zoom = canvas.view().zoom, scale = m_layout.noteScale(o);
    const QRectF r = localBounds(o);
    m_position = canvas.toScreen(worldTransform(o).map(r.topLeft()));
    if (m_overlay) m_position = m_overlay->mapFromItem(m_context->canvas.item(), m_position);
    m_boxSize = r.size() * zoom;
    m_textPosition = (m_layout.topLeft(o) - r.topLeft()) * zoom;
    m_textScale = zoom * scale / m_unit;
    m_textWidth = m_layout.textWidth(o) * m_unit;
    double largest = 0;
    for (const auto& run : *runsOf(o)) largest = std::max(largest, double(run.size));
    m_curves = largest * scale * zoom > LargestFieldText;
    emit geometryChanged();
}

bool TextEditing::wraps() const {
    const auto* t = m_object ? m_object->as<TextBoxData>() : nullptr;
    return !(t && t->autoWidth);
}

void TextEditing::focus(bool force) {
    if (!m_edit) return;
    // A size or color being typed into the toolbar keeps the focus.
    const auto* w = m_edit->window();
    const QQuickItem* other = w ? w->activeFocusItem() : nullptr;
    if (!force && other && other != m_edit && (other->flags() & QQuickItem::ItemAcceptsInputMethod)) return;
    m_edit->forceActiveFocus();
}

// ---- formats

TextRun TextEditing::newTextFormat(bool note) const {
    TextRun r = note ? m_noteFormat : m_textFormat;
    if (!note && !m_colorChosen && m_context && isDark(m_context->session.document().style().background)) r.color = 0xfff2f2f2;
    return r;
}

void TextEditing::remember(const QVariantMap& f, bool texts, bool notes) {
    const auto kept = [](TextRun r) { r.color = TextRun().color; return r; };
    if (texts) {
        m_textFormat = wb::changed(m_textFormat, f);
        m_colorChosen |= f.contains(QStringLiteral("color"));
        if (m_context) m_context->settings.setTextFormat(kept(m_textFormat));
    }
    if (notes) {
        m_noteFormat = wb::changed(m_noteFormat, f);
        if (m_context) m_context->settings.setNoteFormat(kept(m_noteFormat));
    }
}

QVector<ObjectPtr> TextEditing::selectedTexts() const {
    QVector<ObjectPtr> out;
    if (!m_context) return out;
    for (const ObjectId& id : m_context->selection.ids())
        if (const auto o = m_context->session.document().object(id); o && isText(o->type())) out << o;
    return out;
}

TextRun TextEditing::formatAtCursor() const {
    if (m_next) return *m_next;
    QTextCursor c(document());
    c.setPosition(cursorPosition());
    return runOf(c.charFormat());
}

TextRun TextEditing::currentFormat() const {
    QVector<TextRun> runs;
    if (active() && m_edit) {
        const int from = selectionStart(), to = selectionEnd();
        if (from == to) return formatAtCursor();
        eachPiece(*document(), from, to, [&](int, int, const QTextCharFormat& f) { runs << runOf(f); });
        return common(runs);
    }
    const auto texts = active() ? QVector<ObjectPtr>{m_object} : selectedTexts();
    for (const auto& o : texts) {
        if (runsOf(*o)->isEmpty()) runs << newTextFormat(o->as<NoteData>() != nullptr);
        else runs << *runsOf(*o);
    }
    return runs.isEmpty() ? newTextFormat(false) : common(runs);
}

QColor TextEditing::textColor() const {
    const TextRun r = active() ? currentFormat() : defaultRun();
    return QColor::fromRgb(r.color ? r.color : defaultRun().color);
}

void TextEditing::applyFormat(const QVariantMap& f) {
    if (active() && m_edit) {
        const bool note = m_object->as<NoteData>() != nullptr;
        remember(f, !note, note);
        QTextDocument* d = document();
        const int from = selectionStart(), to = selectionEnd();
        if (from == to) {
            m_next = wb::changed(formatAtCursor(), f);
            m_nextPosition = from;
            if (d->isEmpty()) {                // shows the height of the cursor at once
                const TextRun next = *m_next;
                m_loading = true;
                QTextCursor c(d);
                c.setBlockCharFormat(formatOf(next, m_unit));
                m_loading = false;
                m_next = next;
            }
        } else {
            struct Piece { int from, length; QTextCharFormat format; };
            QVector<Piece> pieces;
            eachPiece(*d, from, to, [&](int a, int n, const QTextCharFormat& c) { pieces << Piece{a, n, formatOf(wb::changed(runOf(c), f), m_unit)}; });
            QTextCursor c(d);
            c.beginEditBlock();
            for (const auto& p : std::as_const(pieces)) {
                c.setPosition(p.from);
                c.setPosition(p.from + p.length, QTextCursor::KeepAnchor);
                c.setCharFormat(p.format);
            }
            if (from == 0) c.setPosition(0), c.setBlockCharFormat(pieces.first().format);
            c.endEditBlock();
        }
        focus(false);
        emit changed();
        return;
    }
    const auto texts = selectedTexts();
    auto* live = m_context ? dynamic_cast<ILiveSession*>(&m_context->session) : nullptr;
    bool anyText = texts.isEmpty(), anyNote = texts.isEmpty();
    Command command{tr("Text format"), {}, {}, {}};
    for (const auto& o : texts) {
        if (live && live->isLockedByOther(o->id)) continue;
        (o->as<NoteData>() ? anyNote : anyText) = true;
        Object n = *o;
        for (auto& r : *runsOf(n)) r = [&] { TextRun c = wb::changed(r, f); c.text = r.text; return c; }();
        *runsOf(n) = tidied(*runsOf(n));
        if (*runsOf(n) == *runsOf(*o)) continue;
        n = m_layout.fitted(std::move(n), n.as<NoteData>() ? n.as<NoteData>()->size.height() : 0);
        command.changes << Change{o, makeObject(std::move(n))};
    }
    remember(f, anyText, anyNote);
    if (!command.changes.isEmpty() && !m_context->session.readOnly()) m_context->session.document().apply(command);
    emit changed();
}

// ---- keys and clipboard

bool TextEditing::wantsKey(int key, int modifiers, const QString& text) const {
    if (!active()) return false;
    const auto m = Qt::KeyboardModifiers(modifiers) & ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
    if (!text.isEmpty() && text.front().isPrint() && !(m & Qt::AltModifier) == !(m & Qt::ControlModifier)) return true;  // also AltGr
    switch (key) {
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Home: case Qt::Key_End:
    case Qt::Key_PageUp: case Qt::Key_PageDown: case Qt::Key_Backspace: case Qt::Key_Delete: case Qt::Key_Insert:
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Tab: case Qt::Key_Escape:
        return !(m & Qt::AltModifier);
    case Qt::Key_B: case Qt::Key_I: case Qt::Key_U: case Qt::Key_A: case Qt::Key_C: case Qt::Key_X: case Qt::Key_V:
    case Qt::Key_Z: case Qt::Key_Y: case Qt::Key_D:
        return (m & Qt::ControlModifier) && !(m & Qt::AltModifier);
    default: return false;
    }
}

bool TextEditing::key(int key, int modifiers) {
    if (!active()) return false;
    const auto m = Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier;
    const bool ctrl = m == Qt::ControlModifier;
    const auto toggle = [&](const char* name, bool now) { applyFormat({{QLatin1String(name), !now}}); return true; };
    if (key == Qt::Key_Escape && !m) { commit(); return true; }
    if (key == Qt::Key_B && ctrl) return toggle("bold", currentFormat().bold);
    if (key == Qt::Key_I && ctrl) return toggle("italic", currentFormat().italic);
    if (key == Qt::Key_U && ctrl) return toggle("underline", currentFormat().underline);
    if (key == Qt::Key_D && ctrl) return true;             // would duplicate the text being written
    if ((key == Qt::Key_V && (ctrl || m == (Qt::ControlModifier | Qt::ShiftModifier))) || (key == Qt::Key_Insert && m == Qt::ShiftModifier)) {
        paste(QGuiApplication::clipboard()->mimeData());
        return true;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && m == Qt::ShiftModifier && m_edit) {   // same as Enter
        QTextCursor c(document());
        c.setPosition(selectionStart());
        c.setPosition(selectionEnd(), QTextCursor::KeepAnchor);
        TextRun r = formatAtCursor();
        r.text = u'\n';
        c.beginEditBlock();
        c.removeSelectedText();
        insertRuns(c, {r}, m_unit);
        c.endEditBlock();
        return true;
    }
    return false;
}

void TextEditing::paste(const QMimeData* m) {
    if (!active() || !m_edit || !m) return;
    const auto* note = m_object->as<NoteData>();
    const QRgb paper = note ? note->fill : m_context->session.document().style().background;
    const auto runs = runsFromMime(*m, formatAtCursor(), paper);
    if (runs.isEmpty()) return;
    m_next.reset();
    QTextCursor c(document());
    c.setPosition(selectionStart());
    c.setPosition(selectionEnd(), QTextCursor::KeepAnchor);
    c.beginEditBlock();
    c.removeSelectedText();
    insertRuns(c, runs, m_unit);
    c.endEditBlock();
    m_edit->setProperty("cursorPosition", c.position());
}

}  // namespace wb
