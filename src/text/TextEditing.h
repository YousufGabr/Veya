// Editing of one text or note. TextEditorOverlay.qml shows the TextEdit; this class fills it, reads it
// back into runs and applies them to the board. In QML it is TextEditor from Whiteboard.Text.
#pragma once
#include "TextModel.h"
#include <QColor>
#include <QMetaObject>
#include <QPointer>
#include <QQuickItem>

namespace wb {

class TextEditing final : public ITextEditing {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QPointF position READ position NOTIFY geometryChanged)          // top left corner of the box
    Q_PROPERTY(double rotation READ rotation NOTIFY geometryChanged)           // around that corner
    Q_PROPERTY(QSizeF boxSize READ boxSize NOTIFY geometryChanged)             // screen pixels
    Q_PROPERTY(QPointF textPosition READ textPosition NOTIFY geometryChanged)  // inside the box, screen pixels
    Q_PROPERTY(double textScale READ textScale NOTIFY geometryChanged)         // text units to screen pixels
    Q_PROPERTY(double textWidth READ textWidth NOTIFY geometryChanged)         // text units
    Q_PROPERTY(double unit READ unit NOTIFY geometryChanged)                   // see fontUnit
    Q_PROPERTY(bool curves READ curves NOTIFY geometryChanged)                 // large letters, as on the canvas
    Q_PROPERTY(bool wraps READ wraps NOTIFY geometryChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY changed)                 // at the cursor
    Q_PROPERTY(QVariantList noteColors READ noteColors CONSTANT)
public:
    explicit TextEditing(TextLayout& layout);
    ~TextEditing() override;

    void setContext(ToolContext*) override;
    void begin(ObjectId id) override { start(id, {}); }
    void commit() override { finish(false); }
    bool active() const override { return !m_id.isNull(); }
    ObjectId current() const override { return m_id; }
    TextRun currentFormat() const override;
    void applyFormat(const QVariantMap&) override;

    // For the tools
    void start(ObjectId, std::optional<QPointF> cursorAt);
    void create(const Object&);                // adds it and starts editing, all one undo step
    bool pressEndedEditing() const { return m_pressEnded; }  // the press being handled only closed the editor
    void finish(bool clearSelection);
    void save();                               // what is written so far, without ending
    TextRun newTextFormat(bool note) const;
    const TextLayout& layout() const { return m_layout; }
    static QVariantList noteColors();

    // For the overlay
    Q_INVOKABLE void attach(QQuickItem* overlay, QQuickItem* edit);
    Q_INVOKABLE bool key(int key, int modifiers);                              // true if handled
    Q_INVOKABLE bool wantsKey(int key, int modifiers, const QString& text) const;  // not a shortcut of the window
    void paste(const QMimeData*);

    QPointF position() const { return m_position; }
    double rotation() const { return m_object ? m_object->rotation : 0; }
    QSizeF boxSize() const { return m_boxSize; }
    QPointF textPosition() const { return m_textPosition; }
    double textScale() const { return m_textScale; }
    double textWidth() const { return m_textWidth; }
    double unit() const { return m_unit; }
    bool curves() const { return m_curves; }
    bool wraps() const;
    QColor textColor() const;

signals:
    void geometryChanged();

private slots:                                 // connected by name to QML items
    void cursorChanged();
    void updateGeometry();

private:
    bool eventFilter(QObject*, QEvent*) override;
    void documentChanged(const Command&);
    void contentsChange(int position, int removed, int added);
    void contentsChanged();
    void toolChanged();
    void load();                               // object to TextEdit
    void showOnCanvas();
    void focus(bool force);
    QTextDocument* document() const;
    int cursorPosition() const { return m_edit->property("cursorPosition").toInt(); }
    int selectionStart() const { return m_edit->property("selectionStart").toInt(); }
    int selectionEnd() const { return m_edit->property("selectionEnd").toInt(); }
    TextRun formatAtCursor() const;
    void remember(const QVariantMap&, bool texts, bool notes);
    QVector<ObjectPtr> selectedTexts() const;

    TextLayout& m_layout;
    ToolContext* m_context = nullptr;
    QVector<QMetaObject::Connection> m_connections;
    QPointer<QQuickItem> m_overlay, m_edit;
    QPointer<QObject> m_window;                // carries the event filter while editing

    ObjectId m_id;                             // null = not editing
    ObjectPtr m_object;                        // as shown in the editor
    QString m_mergeKey;
    double m_noteHeight = 0;                   // before it grew
    ToolId m_mouseTool{}, m_penTool{};
    std::optional<TextRun> m_next;             // format for the next typed character
    int m_nextPosition = 0, m_inserted = 0, m_insertedLength = 0;
    bool m_loading = false, m_applying = false, m_finishing = false, m_pressEnded = false;

    TextRun m_textFormat = defaultRun(), m_noteFormat = defaultRun();  // last used
    bool m_colorChosen = false;

    QPointF m_position, m_textPosition;
    QSizeF m_boxSize;
    bool m_curves = false;
    double m_textScale = 1, m_textWidth = 100, m_unit = 1;
};

}  // namespace wb
