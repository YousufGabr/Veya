// A small picture of a whole board, drawn with QPainter on a worker thread.
#pragma once
#include "Services.h"
#include <atomic>

namespace wb::render {
// Null if cancelled.
QImage thumbnail(const QVector<ObjectPtr>&, const BoardStyle&, QSize max, const Services&, IAssetStore*, const std::atomic<bool>& cancelled);
}
