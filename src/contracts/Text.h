// Implemented by module "text" (P08).
#pragma once
#include "Tools.h"
#include <QTextDocument>

namespace wb {

class ITextLayout {            // one layout for canvas, editor and export; thread-safe
public:
    virtual ~ITextLayout() = default;
    virtual std::shared_ptr<QTextDocument> layout(const Object&) const = 0;  // new document per call
    virtual QPointF topLeft(const Object&) const = 0;                        // local coordinates
    virtual double textScale(const Object&) const = 0;                       // below 1 in full notes, and when font sizes are not whole
};
// Drawing: translate(topLeft), scale(textScale), then draw the document. The note's paper is drawn by the caller.

class ITextEditing : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void setContext(ToolContext*) = 0;   // nullptr when the board closes; commits first
    virtual void begin(ObjectId) = 0;
    virtual void commit() = 0;
    virtual bool active() const = 0;
    virtual ObjectId current() const = 0;
    virtual TextRun currentFormat() const = 0;   // mixed values: empty family, size 0, color 0
    // Keys: family, size, bold, italic, underline, color (uint). While not editing: applies to selected texts.
    virtual void applyFormat(const QVariantMap&) = 0;
signals:
    void changed();
};

}  // namespace wb
