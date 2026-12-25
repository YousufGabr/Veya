// What copying puts on the clipboard: the app's own format, a picture and plain text.
#pragma once
#include "Services.h"
#include <QMimeData>

namespace wb::edit {

struct Clip {
    QVector<ObjectPtr> objects;   // in drawing order
    AssetMap assets;              // everything the pictures need
};
QByteArray encodeClip(const Clip&);
Result<Clip> decodeClip(const QByteArray&);   // the data may come from any program: everything is checked
QString clipText(const QVector<ObjectPtr>&);  // of text boxes and notes, from top to bottom
QImage drawClip(const Clip&, QRgb background, Services&);
inline QString clipMime() { return QStringLiteral("application/x-whiteboard-objects"); }

class ClipData final : public QMimeData {     // draws the picture only when another program asks for it
    Q_OBJECT
public:
    ClipData(Clip, QRgb background, Services&);
    void finish();                            // draws it now, because the services are about to end
    QStringList formats() const override;
    bool hasFormat(const QString&) const override;
protected:
    QVariant retrieveData(const QString&, QMetaType) const override;
private:
    void draw() const;
    mutable Clip m_clip;
    mutable Services* m_services;             // nullptr once the picture is drawn
    mutable QImage m_image;
    QRgb m_background;
};

// The system clipboard. In Qt's test mode it is a private one instead, so tests neither disturb the user's
// clipboard nor each other. WB_SYSTEM_CLIPBOARD=1 turns that off.
const QMimeData* clipboardData();
void setClipboardData(QMimeData*);            // takes ownership

}  // namespace wb::edit
