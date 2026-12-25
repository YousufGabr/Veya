// The board, divided into slots in z order: chunks of ink, or single texts, notes and pictures.
// Slots never change. An edit replaces the slots it touches, so an old and a new state can exist side by side.
#pragma once
#include "Mesh.h"
#include "Services.h"
#include <QThreadPool>

namespace wb::render {

inline constexpr int Lods = 3;                      // far, normal, near
int lodFor(double scale);                           // scale: device pixels per board unit
double lodTolerance(int lod);

struct TextBlock {
    std::shared_ptr<QTextDocument> document;
    QPointF topLeft;
    double scale = 1;
    double largest = 0;                             // font size in board units
    MeshPtr bars;                                   // stands for very small text
};

struct Slot {
    enum Kind : quint8 { Ink, Text, Note, Picture } kind = Ink;
    QVector<ObjectPtr> objects;
    QPointF origin;                                 // of the meshes
    QRectF bounds;
    quint64 serial = 0;                             // state of the board in which it first appeared
    int weight = 0;                                 // estimated number of vertices
    MeshPtr mesh[Lods];                             // a note's paper is in mesh[0]
    std::shared_ptr<TextBlock> text;
    quint64 lastUsed = 0;
    bool has(int lod) const { return kind == Ink ? bool(mesh[lod]) : kind == Picture || (text && (kind == Text || mesh[0])); }
    bool any() const { return kind == Ink ? mesh[0] || mesh[1] || mesh[2] : has(0); }
    qint64 bytes() const;
};
using SlotPtr = std::shared_ptr<Slot>;
using Slots = std::vector<SlotPtr>;

bool before(const ObjectPtr&, const ObjectPtr&);    // the order of the board: z, then id
int weightOf(const Object&);
Slot::Kind kindOf(ObjectType);
// Divides objects (in z order) into slots. evenly: several half full chunks instead of full ones and a rest.
void divide(const QVector<ObjectPtr>&, quint64 serial, bool evenly, Slots& out);
// Updates slots after a change of the document.
void edit(Slots&, const QVector<Change>&, quint64 serial);

struct Task { SlotPtr slot; int lod = 1; MeshPtr mesh; std::shared_ptr<TextBlock> text; };
void build(Task&, const Services&, const std::shared_ptr<Graveyard>&);   // any thread
void attach(Task&);                                                      // main thread

// Builds tasks on a few threads. done runs on the last of these threads.
void runTasks(QThreadPool&, std::shared_ptr<std::vector<Task>>, const Services&, std::shared_ptr<Graveyard>, std::function<void()> done);

}  // namespace wb::render
