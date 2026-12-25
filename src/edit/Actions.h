// The actions on the selection, and what the tools of this module share.
#pragma once
#include "Clip.h"
#include "EditGeometry.h"
#include <QElapsedTimer>
#include <QPointer>

namespace wb::edit {

class Actions final : public QObject, public IEditActions {
    Q_OBJECT
public:
    explicit Actions(Services&);
    ~Actions() override;

    void setContext(ToolContext*) override;
    void copy() override;
    void cut() override;
    void paste(std::optional<QPointF> at) override;
    void duplicate() override;
    void deleteSelected() override;
    void selectAll() override;
    void recolor(QRgb) override;
    void setNoteFill(QRgb) override;
    void setLineStyle(LineStyle) override;
    void toFront() override;
    void toBack() override;
    void rotateBy(double degrees) override;
    void nudge(QPointF delta) override;
    void resizeBy(double factor) override;
    bool holds(QPointF screen) const override;

    // For the tools
    ToolContext* context() const { return m_context; }
    bool editable() const;                             // a board is open and not read-only
    QVector<ObjectPtr> selected() const;               // in drawing order
    const std::optional<SelectionFrame>& frame() const { return m_frame; }
    void showFrame();                                  // puts the real frame back on the canvas
    QPointF pivot();                                   // for rotating; stays the same while only rotating
    Resizer resizer(const QVector<ObjectPtr>&, const SelectionFrame&) const;
    void apply(const QString& label, QVector<Change>, const QString& mergeKey = {});
    quint64 version() const { return m_version; }      // changes with every change of the document
    bool begin(const void* tool);                      // only one gesture at a time may use the canvas
    void end(const void* tool);

private:
    template <class F> void each(const QString& label, F, const QString& mergeKey = {});
    void documentChanged(const Command&);
    void updateFrame();
    void prune();
    void reorder(const QString& label, bool front);
    void add(const QString& label, const QVector<ObjectPtr>&, QPointF delta);
    void pasteText(QString, QPointF at);

    Services& m_services;
    ToolContext* m_context = nullptr;
    std::optional<SelectionFrame> m_frame;
    std::optional<QPointF> m_pivot;
    QPointer<ClipData> m_clip;                         // what was copied last, while it is on the clipboard
    QElapsedTimer m_nudged;
    int m_nudge = 0;
    bool m_selectImported = false;
    quint64 m_version = 0;
    const void* m_tool = nullptr;
};

}  // namespace wb::edit
