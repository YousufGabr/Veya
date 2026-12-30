// Draws a board's objects into any QPainter: pictures directly, PDF through QPdfWriter, EPS through its own paint engine.
#pragma once
#include "ExportJob.h"
#include <QPainter>
#include <QPainterPath>

namespace wb::exporting {

struct InkLook { QRgb color; Texture texture; };
std::optional<InkLook> inkLook(const Object&);        // nothing for objects that are not ink
bool isHighlighter(const Object&);
QRectF paperRect(const NoteData&);                    // local coordinates
QRectF drawnBounds(const Object&);                    // worldBounds and a note's shadow

// A note's soft shadow: black, strongest at the edge of the (moved) paper and nothing ShadowBlur further out. It is built
// from rounded shapes on top of each other, which is a gradient to the eye, but exact and vector in every format.
inline constexpr double ShadowDown = 3, ShadowBlur = 8, ShadowOpacity = 0.22;
inline constexpr int ShadowSteps = 16;
struct ShadowStep { QRectF rect; double radius; };
QVector<ShadowStep> shadowOf(const NoteData&);        // local coordinates, largest first
double shadowStepOpacity();

// Lines and dots of the board's pattern, also used by the SVG writer.
struct PatternLook {
    QColor color;
    double lineWidth = 1, dotRadius = 1;
};
PatternLook patternLook(const BoardStyle&);
inline constexpr double MinPatternPixels = 4;         // closer lines would only be a grey area

class BoardPainter {                                  // thread-safe after construction
public:
    // tolerance: board units an outline may differ from the true edge.
    BoardPainter(const Services&, IAssetStore&, const BoardSnapshot&, double tolerance);
    // For PDF and EPS: no emoji becomes a picture, neither objects nor those typed inside text. svg: files by code.
    void setVectorEmoji(EmojiTable typed, const QHash<QString, QByteArray>& svg);

    void background(QPainter&, const QRectF& area, bool pattern) const;
    QVector<QPolygonF> inkRings(const Object&) const; // local coordinates; odd-even
    QPainterPath inkPath(const Object& o) const { return pathOf(inkRings(o)); }
    // visible: leaves out rings that lie completely elsewhere. Empty = everything.
    static QPainterPath pathOf(const QVector<QPolygonF>&, const QRectF& visible = {});
    qsizetype grainPoints(const Object&) const;       // this object's share of the file's budget
    // blend: highlighter with Darken or Lighten; otherwise the caller takes care of that. The same goes for a note's shadow.
    void draw(QPainter&, const Object&, const QPainterPath& ink, bool blend, bool shadow = true) const;
    void draw(QPainter& p, const Object& o, bool blend) const { draw(p, o, inkPath(o), blend); }

private:
    void drawText(QPainter&, const Object&) const;
    void drawContent(QPainter&, const Object&) const;
    const Services& m_services;
    IAssetStore& m_assets;
    BoardStyle m_style;
    double m_tolerance;
    QHash<ObjectId, qsizetype> m_grain;
    bool m_vectorEmoji = false;
    EmojiTable m_textEmoji;
    QHash<QString, QByteArray> m_emojiSvg;
};

}  // namespace wb::exporting
