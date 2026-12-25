// Render thread: draws what the canvas has put together, directly with QRhi.
// Texts are Qt's own text nodes; everything between two texts is one Layer.
#pragma once
#include "Pictures.h"
#include <QMatrix4x4>
#include <QQuickWindow>
#include <QSGRenderNode>
#include <QSGTextNode>
#include <rhi/qrhi.h>

namespace wb::render {

struct Block { float matrix[16]; float a[4], b[4], c[4], d[4]; };   // see common.glsl

struct Draw {
    enum Kind : quint8 { Paper, Triangles, Image } kind = Triangles;
    MeshPtr mesh;
    int part = 0;
    quint32 first = 0, count = 0;
    TexturePtr texture;
    bool lighten = false;                // highlighter on dark boards
    QMatrix4x4 matrix;                   // to item coordinates
    float a[4]{}, b[4]{}, c[4]{}, d[4]{};
};
struct TextDraw {
    quint64 key = 0;                     // same key: the text node can be used again
    std::shared_ptr<QTextDocument> document;   // used only while the main thread waits
    bool curves = false;
    QMatrix4x4 matrix;
    float opacity = 1;
};
struct Frame {
    struct Step { bool isText = false; std::vector<Draw> draws; TextDraw text; };
    std::vector<Step> steps;
    std::vector<Draw>& draws() { if (steps.empty() || steps.back().isText) steps.emplace_back(); return steps.back().draws; }
    void add(TextDraw t) { steps.emplace_back(); steps.back().isText = true; steps.back().text = std::move(t); }
};

// Buffers, textures and pipelines of one canvas.
class Gpu {
public:
    Gpu(QRhi*, std::shared_ptr<Graveyard>);
    ~Gpu();
    enum PipelineKind { SolidP, PencilP, DarkenP, LightenP, PictureP, PaperP, PipelineKinds };
    struct MeshBuffers { QRhiBuffer *vertices = nullptr, *indices = nullptr; };
    MeshBuffers mesh(Mesh&, QRhiResourceUpdateBatch*);
    QRhiTexture* texture(Texture2D&, QRhiResourceUpdateBatch*);
    QRhiBuffer* corners(QRhiResourceUpdateBatch*);
    QRhiGraphicsPipeline* pipeline(PipelineKind, QRhiRenderTarget*, QRhiShaderResourceBindings*);
    QRhiSampler* sampler();
    void collect();                      // frees what is no longer used
    QRhi* const rhi;
private:
    std::shared_ptr<Graveyard> m_grave;
    QHash<quint64, MeshBuffers> m_meshes;
    QHash<quint64, QRhiTexture*> m_textures;
    QHash<QVector<quint32>, std::array<QRhiGraphicsPipeline*, PipelineKinds>> m_pipelines;
    QRhiBuffer* m_corners = nullptr;
    QRhiSampler* m_sampler = nullptr;
};

class Layer final : public QSGRenderNode {
public:
    explicit Layer(std::shared_ptr<Gpu> g) : m_gpu(std::move(g)) {}
    ~Layer() override { releaseResources(); }
    void set(std::vector<Draw> draws, QRectF area) { m_draws = std::move(draws); m_area = area; markDirty(DirtyMaterial); }
    void prepare() override;
    void render(const RenderState*) override;
    void releaseResources() override;
    StateFlags changedStates() const override { return DepthState | StencilState | ScissorState | ColorState | BlendState | CullState | ViewportState; }
    RenderingFlags flags() const override { return BoundedRectRendering | DepthAwareRendering | NoExternalRendering; }
    QRectF rect() const override { return m_area; }
private:
    std::shared_ptr<Gpu> m_gpu;
    std::vector<Draw> m_draws;
    QRectF m_area;
    QRhiBuffer* m_blocks = nullptr;
    QRhiShaderResourceBindings* m_plain = nullptr;
    QHash<quint64, QRhiShaderResourceBindings*> m_withPicture;
    struct Ready { QRhiGraphicsPipeline* pipeline = nullptr; QRhiShaderResourceBindings* bindings = nullptr; Gpu::MeshBuffers mesh; };
    std::vector<Ready> m_ready;
    quint32 m_stride = 0;
};

class Root final : public QSGNode {
public:
    Root(QQuickWindow*, std::shared_ptr<Graveyard>);
    void apply(Frame&&, QQuickWindow*, QRectF area);
private:
    struct Child { bool isText = false; quint64 key = 0; QSGOpacityNode* holder = nullptr; QSGTextNode* text = nullptr; Layer* layer = nullptr;
                   QSGNode* node() const { return isText ? static_cast<QSGNode*>(holder) : layer; } };
    std::shared_ptr<Gpu> m_gpu;
    std::vector<Child> m_children;
};

}  // namespace wb::render
