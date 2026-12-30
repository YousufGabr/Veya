// Data model shared by all modules. Units: board units (1 px at 100 % zoom); angles: degrees clockwise.
#pragma once
#include <QByteArray>
#include <QCborMap>
#include <QList>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QRgb>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTransform>
#include <QUuid>
#include <QVector>
#include <memory>
#include <optional>
#include <variant>

namespace wb {

using ObjectId = QUuid;        // version 7, permanent
using AssetHash = QByteArray;  // 32 bytes, SHA-256 of the content

template <class T> struct Result {
    std::optional<T> value;
    QString error;
    explicit operator bool() const { return value.has_value(); }
};

enum class ObjectType : quint8 { Stroke = 1, Shape = 2, InkFragment = 3, TextBox = 4,
                                 Note = 5, Emoji = 6, Image = 7, PdfPage = 8 };
enum class Texture : quint8 { Pen = 0, Ink = 1, Pencil = 2, Highlighter = 3 };
enum class ShapeKind : quint8 { Line = 0, Polygon = 1, Ellipse = 2 };
enum class LineStyle : quint8 { Solid = 0, Dashed = 1, Dotted = 2 };
enum class Pattern : quint8 { None = 0, Dots = 1, Grid = 2, Lines = 3 };
enum class EraseMode : quint8 { Normal, Object };
enum class ThicknessPolicy : quint8 { HandwritingOnly, Everything, Never };
enum class ToolId : quint8 { Select, Draw, Erase, Pan, Text, Note, Emoji, Shape, Arrow };
enum class PenAction : quint8 { Select, Erase, Pan, Undo, None };
enum class ScribbleSensitivity : quint8 { Low, Normal, High };   // how easily a scribble erases
enum class ThemeMode : quint8 { System, Light, Dark };   // colors of the interface
enum class TabletInput : quint8 { Automatic, WindowsInk, WinTab };

struct InkPoint {
    float x = 0, y = 0, pressure = 0.5f;  // pressure already includes speed effects
    bool operator==(const InkPoint&) const = default;
};

struct StrokeData {
    Texture texture = Texture::Pen;
    QRgb color = 0xff000000;
    float thickness = 3;
    QVector<InkPoint> points;
    QPointF grainOffset;       // grain is evaluated at (local + grainOffset), so it stays where it was drawn
};
struct ShapeData {
    ShapeKind kind = ShapeKind::Line;
    QVector<QPointF> vertices;  // Line: 2 points. Polygon: 3 or more. Ellipse: one entry = radii
    bool headStart = false, headEnd = false;  // arrows are lines with heads
    Texture texture = Texture::Pen;
    QRgb color = 0xff000000;
    float thickness = 3;
    LineStyle style = LineStyle::Solid;  // arrow heads are always solid
};
struct FragmentData {
    QVector<QPolygonF> rings;  // outer ring first, then holes; filled odd-even. What is left of a dashed line has several outer rings
    Texture texture = Texture::Pen;
    QRgb color = 0xff000000;
    QPointF grainOffset;       // as for strokes
    float grainPressure = 0.5f;  // of the piece of the stroke this was, for the density of the grain
};
struct TextRun {
    QString text, family;
    float size = 20;           // board units (pixels at 100 %)
    bool bold = false, italic = false, underline = false;
    QRgb color = 0xff000000;
    bool operator==(const TextRun&) const = default;
};
struct TextBoxData {
    float width = 200, height = 30;
    QVector<TextRun> runs;     // line breaks are '\n' inside text
    bool autoWidth = false;    // the box grows with the text; false = fixed width, text wraps
};
struct NoteData {
    QSizeF size{200, 200};
    QRgb fill = 0xfffff2a8;
    QVector<TextRun> runs;
};
struct EmojiData {
    QString code;              // "1f600", "1f468-200d-1f4bb"
    float size = 64;
};
struct ImageData {
    AssetHash asset;
    QSizeF size;
    QSize pixels;
};
struct PdfPageData {
    AssetHash asset;
    int page = 0;              // from 0
    QSizeF size;
};

struct Object {
    ObjectId id;
    QByteArray z;              // sortable text key; order = (z, id). Empty: apply() puts it on top
    QPointF origin;            // centre of the unrotated bounds on the board
    double rotation = 0;       // around origin
    qint64 created = 0, modified = 0;  // ms since 1970, set by Document::apply
    quint32 revision = 0;              // set by Document::apply
    std::variant<StrokeData, ShapeData, FragmentData, TextBoxData,
                 NoteData, EmojiData, ImageData, PdfPageData> data;
    QCborMap unknown;          // fields from newer versions, preserved

    ObjectType type() const { return ObjectType(data.index() + 1); }
    template <class T> const T* as() const { return std::get_if<T>(&data); }
};
using ObjectPtr = std::shared_ptr<const Object>;  // immutable once shared

struct PenProfile {
    QUuid id;
    QString name;
    Texture texture = Texture::Pen;
    float thickness = 3;
    QRgb color = 0xff000000;
    bool operator==(const PenProfile&) const = default;
};
struct BoardStyle {
    QRgb background = 0xffffffff;
    Pattern pattern = Pattern::None;
    float spacing = 32;
    float opacity = 0;         // of the pattern, up to 1. 0 = automatic: faint, depending on background and pattern
    bool operator==(const BoardStyle&) const = default;
};
struct Viewport {
    QPointF center;
    double zoom = 1;           // MinZoom to MaxZoom
};
// What a new board starts with. Background and pens are chosen independently of each other.
struct BackgroundPreset {
    QUuid id;
    QString name;
    BoardStyle style;
};
struct PenPreset {
    QUuid id;
    QString name;
    QVector<PenProfile> pens;  // 1 to MaxPens
};
struct BoardSnapshot {
    QUuid boardId;
    QString title;
    qint64 created = 0, modified = 0;
    BoardStyle style;
    QVector<PenProfile> pens;
    Viewport view;
    QVector<ObjectPtr> objects;  // in z order
};

inline constexpr double MinZoom = 0.05, MaxZoom = 10.0;
inline constexpr int MaxPens = 10;
inline constexpr double MinObjectSize = 4;

ObjectId newId();                                    // UUID version 7, increasing within the process
ObjectPtr makeObject(Object);                        // gives it an id if it has none

QTransform worldTransform(const Object&);            // local to board
QRectF localBounds(const Object&);                   // includes the widest possible line
QRectF worldBounds(const Object&);                   // upright box around the rotated object
bool isInk(ObjectType);                              // Stroke, Shape, InkFragment
bool isErasable(ObjectType, EraseMode);              // Image and PdfPage: always false
QVector<QPolygonF> arrowHeads(const ShapeData&);     // filled outlines, local coordinates; the first point is the tip
double maxWidthFactor(Texture);                      // widest line = thickness * this
bool isDark(QRgb background);                        // highlighter: lighten instead of darken
double patternOpacity(const BoardStyle&);             // above 0 to 1, with "automatic" worked out
// The color a highlighter is drawn with. On dark boards bright colors are toned down, or light writing under them could
// not be read. The canvas does the same in cover.glsl.
QRgb highlighterOn(QRgb color, bool darkBoard);

ObjectPtr recentred(Object);                         // moves origin to the centre of its data
ObjectPtr moved(const ObjectPtr&, QPointF delta);
ObjectPtr rotated(const ObjectPtr&, double degrees, QPointF pivot);
// sx, sy act along the object's own axes; pivot is a board position that stays in place.
ObjectPtr resized(const ObjectPtr&, double sx, double sy, QPointF pivot, ThicknessPolicy);
ObjectPtr recolored(const ObjectPtr&, QRgb);         // same pointer if color does not apply

QByteArray encodeObject(const Object&);              // CBOR with integer keys
Result<ObjectPtr> decodeObject(const QByteArray&);   // validates every range and count
QByteArray encodeStyle(const BoardStyle&);
Result<BoardStyle> decodeStyle(const QByteArray&);
QByteArray encodePens(const QVector<PenProfile>&);
Result<QVector<PenProfile>> decodePens(const QByteArray&);

}  // namespace wb
Q_DECLARE_METATYPE(wb::ObjectPtr)
