// How modules find each other. Each module fills in its own part in its install function.
#pragma once
#include "Cloud.h"
#include "Content.h"
#include "Edit.h"
#include "Export.h"
#include "Ink.h"
#include "Recognize.h"
#include "Storage.h"
#include "Text.h"
#include "Tools.h"
#include <QHash>
#include <functional>
#include <vector>

namespace wb {

struct Services {
    ISettings* settings = nullptr;
    IBoardLibrary* library = nullptr;
    IInkGeometry* ink = nullptr;
    IShapeRecognizer* shapes = nullptr;
    IScribbleDetector* scribble = nullptr;
    ITextLayout* text = nullptr;
    ITextEditing* textEditing = nullptr;
    IContentSource* content = nullptr;
    IContentImport* import = nullptr;
    IEditActions* edit = nullptr;
    IExporter* exporter = nullptr;
    IPointerRouter* router = nullptr;
    ICloudService* cloud = nullptr;
    std::function<void(const QString& path)> openFile;   // by ui: opens a board file given on the command line
    std::function<std::unique_ptr<IStrokeBuilder>()> newStroke;
    std::function<std::unique_ptr<IHoldDetector>()> newHold;
    QHash<ToolId, std::function<std::unique_ptr<ITool>()>> tools;  // each module adds its own

    std::unique_ptr<ITool> newTool(ToolId id) const {
        const auto f = tools.value(id);
        return f ? f() : nullptr;
    }

    // Owns the objects above; destroyed newest first.
    std::vector<std::shared_ptr<void>> keep;
    template <class T, class... A> T* make(A&&... a) {
        auto p = std::make_shared<T>(std::forward<A>(a)...);
        keep.push_back(p);
        return p.get();
    }
    Services() = default;
    Services(const Services&) = delete;
    ~Services() { while (!keep.empty()) keep.pop_back(); }
};

inline size_t qHash(ToolId t, size_t seed = 0) noexcept { return ::qHash(quint8(t), seed); }

// Called in this order. Later modules may use what earlier ones installed; others only when running.
void installStorage(Services&);
void installInk(Services&);
void installRecognize(Services&);
void installText(Services&);
void installContent(Services&);
void installRender(Services&);
void installEdit(Services&);
void installExport(Services&);
void installInput(Services&);
void installCloud(Services&);
void installUi(Services&);     // registers what qrc:/wb/ui/Main.qml needs
void installAll(Services&);

}  // namespace wb
