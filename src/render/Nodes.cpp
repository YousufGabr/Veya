#include "Nodes.h"
#include <QFile>
#include <QTextDocument>

namespace wb::render {

Gpu::Gpu(QRhi* r, std::shared_ptr<Graveyard> g) : rhi(r), m_grave(std::move(g)) { m_grave->take(); }
Gpu::~Gpu() {
    for (const auto& m : std::as_const(m_meshes)) { delete m.vertices; delete m.indices; }
    qDeleteAll(m_textures);
    for (const auto& set : std::as_const(m_pipelines)) for (auto* p : set) delete p;
    delete m_corners;
    delete m_sampler;
}
void Gpu::collect() {
    for (const quint64 id : m_grave->take()) {
        if (const auto it = m_meshes.constFind(id); it != m_meshes.constEnd()) { it->vertices->deleteLater(); it->indices->deleteLater(); m_meshes.erase(it); }
        if (auto* t = m_textures.take(id)) t->deleteLater();
    }
}
Gpu::MeshBuffers Gpu::mesh(Mesh& m, QRhiResourceUpdateBatch* u) {
    if (const auto it = m_meshes.constFind(m.id); it != m_meshes.constEnd()) return *it;
    if (m.vertices.isEmpty() || m.indices.isEmpty()) return {};
    if (m.indices.size() % 4) m.indices.append(2, '\0');
    MeshBuffers b{rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(m.vertices.size())),
                  rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, quint32(m.indices.size()))};
    if (!b.vertices->create() || !b.indices->create()) { delete b.vertices; delete b.indices; return {}; }
    u->uploadStaticBuffer(b.vertices, std::move(m.vertices));
    u->uploadStaticBuffer(b.indices, std::move(m.indices));
    m.vertices = {}; m.indices = {};
    m.uploaded = true;
    m_meshes.insert(m.id, b);
    return b;
}
QRhiTexture* Gpu::texture(Texture2D& t, QRhiResourceUpdateBatch* u) {
    if (auto* x = m_textures.value(t.id)) return x;
    if (t.image.isNull()) return nullptr;
    const int limit = rhi->resourceLimit(QRhi::TextureSizeMax);
    if (t.image.width() > limit || t.image.height() > limit) t.image = t.image.scaled(limit, limit, Qt::KeepAspectRatio);
    const bool bgra = rhi->isTextureFormatSupported(QRhiTexture::BGRA8);
    if (!bgra) t.image = t.image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    auto* x = rhi->newTexture(bgra ? QRhiTexture::BGRA8 : QRhiTexture::RGBA8, t.image.size(), 1, QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips);
    if (!x->create()) { delete x; return nullptr; }
    u->uploadTexture(x, t.image);
    u->generateMips(x);
    t.image = {};
    t.uploaded = true;
    m_textures.insert(t.id, x);
    return x;
}
QRhiBuffer* Gpu::corners(QRhiResourceUpdateBatch* u) {
    if (!m_corners) {
        static const float v[] = {0, 0, 1, 0, 0, 1, 1, 1};
        m_corners = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof v);
        m_corners->create();
        u->uploadStaticBuffer(m_corners, v);
    }
    return m_corners;
}
QRhiSampler* Gpu::sampler() {
    if (!m_sampler) {
        m_sampler = rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        m_sampler->create();
    }
    return m_sampler;
}
QRhiGraphicsPipeline* Gpu::pipeline(PipelineKind kind, QRhiRenderTarget* target, QRhiShaderResourceBindings* bindings) {
    QVector<quint32> key = target->renderPassDescriptor()->serializedFormat();
    key << quint32(target->sampleCount());
    auto it = m_pipelines.find(key);
    if (it == m_pipelines.end()) { it = m_pipelines.insert(key, {}); it->fill(nullptr); }
    QRhiGraphicsPipeline*& p = (*it)[kind];
    if (p) return p;
    const auto shader = [](const char* name) {
        QFile f(QStringLiteral(":/wb/render/shaders/%1.qsb").arg(QLatin1String(name)));
        const bool ok = f.open(QIODevice::ReadOnly);
        const QShader s = ok ? QShader::fromSerialized(f.readAll()) : QShader();
        if (!s.isValid()) qWarning("Canvas: shader %s is missing", name);
        return s;
    };
    static const char* const vertex[] = {"ink.vert", "pencil.vert", "ink.vert", "ink.vert", "picture.vert", "paper.vert"};
    static const char* const fragment[] = {"ink.frag", "pencil.frag", "ink.frag", "ink.frag", "picture.frag", "paper.frag"};
    p = rhi->newGraphicsPipeline();
    p->setShaderStages({{QRhiShaderStage::Vertex, shader(vertex[kind])}, {QRhiShaderStage::Fragment, shader(fragment[kind])}});
    using A = QRhiVertexInputAttribute;
    QRhiVertexInputLayout layout;
    if (kind == PictureP || kind == PaperP) {
        layout.setBindings({{8}});
        layout.setAttributes({{0, 0, A::Float2, 0}});
        p->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    } else if (kind == PencilP) {
        layout.setBindings({{sizeof(PencilVertex)}});
        layout.setAttributes({{0, 0, A::Float2, 0}, {0, 1, A::Half4, 8}, {0, 2, A::UNormByte4, 16}, {0, 3, A::UNormByte4, 20}, {0, 4, A::Float2, 24}, {0, 5, A::Half2, 32}});
    } else {
        layout.setBindings({{sizeof(Vertex)}});
        layout.setAttributes({{0, 0, A::Float2, 0}, {0, 1, A::Half4, 8}, {0, 2, A::UNormByte4, 16}, {0, 3, A::UNormByte4, 20}});
    }
    p->setVertexInputLayout(layout);
    QRhiGraphicsPipeline::TargetBlend blend;                 // premultiplied "over"
    blend.enable = true;
    blend.srcColor = blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstColor = blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    if (kind == DarkenP || kind == LightenP) {
        blend.dstColor = blend.dstAlpha = QRhiGraphicsPipeline::One;
        blend.opColor = kind == DarkenP ? QRhiGraphicsPipeline::Min : QRhiGraphicsPipeline::Max;
        blend.opAlpha = QRhiGraphicsPipeline::Max;
    }
    p->setTargetBlends({blend});
    p->setDepthTest(true);                                   // opaque parts of the interface are drawn earlier, but lie above
    p->setDepthWrite(false);
    p->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
    p->setCullMode(QRhiGraphicsPipeline::None);
    p->setFlags(QRhiGraphicsPipeline::UsesScissor);
    p->setSampleCount(target->sampleCount());
    p->setShaderResourceBindings(bindings);
    p->setRenderPassDescriptor(target->renderPassDescriptor());
    if (!p->create()) qWarning("Canvas: cannot create pipeline %d", int(kind));
    return p;
}

void Layer::releaseResources() {
    qDeleteAll(m_withPicture);
    m_withPicture.clear();
    delete m_plain; m_plain = nullptr;
    delete m_blocks; m_blocks = nullptr;
}

void Layer::prepare() {
    m_ready.assign(m_draws.size(), {});
    if (m_draws.empty() || !commandBuffer() || !renderTarget()) return;
    QRhi* rhi = m_gpu->rhi;
    m_stride = quint32(rhi->ubufAligned(sizeof(Block)));
    const quint32 size = m_stride * quint32(m_draws.size());
    if (!m_blocks || m_blocks->size() < size) {
        qDeleteAll(m_withPicture);
        m_withPicture.clear();
        delete m_plain;
        delete m_blocks;
        m_blocks = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, std::max(size + size / 2, m_stride * 4));
        m_blocks->create();
        m_plain = rhi->newShaderResourceBindings();
        m_plain->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, m_blocks, sizeof(Block))});
        m_plain->create();
    }
    QRhiResourceUpdateBatch* u = rhi->nextResourceUpdateBatch();
    const QMatrix4x4 base = *projectionMatrix() * *matrix();
    const float opacity = float(inheritedOpacity());
    QByteArray data(qsizetype(size), Qt::Uninitialized);
    QHash<quint64, QRhiShaderResourceBindings*> used;
    for (size_t i = 0; i < m_draws.size(); ++i) {
        Draw& draw = m_draws[i];
        Ready& r = m_ready[i];
        auto* block = reinterpret_cast<Block*>(data.data() + qsizetype(i) * m_stride);
        const QMatrix4x4 m = base * draw.matrix;
        memcpy(block->matrix, m.constData(), 64);
        memcpy(block->a, draw.a, 16); memcpy(block->b, draw.b, 16); memcpy(block->c, draw.c, 16); memcpy(block->d, draw.d, 16);
        r.bindings = m_plain;
        Gpu::PipelineKind kind = Gpu::PaperP;
        if (draw.kind == Draw::Paper) {
            for (int k = 0; k < 4; ++k) { block->b[k] *= opacity; block->c[k] *= opacity; }
            r.mesh.vertices = m_gpu->corners(u);
        } else if (draw.kind == Draw::Image) {
            block->a[1] *= opacity;
            kind = Gpu::PictureP;
            QRhiTexture* t = m_gpu->texture(*draw.texture, u);
            if (!t) continue;
            r.bindings = m_withPicture.take(draw.texture->id);
            if (!r.bindings) r.bindings = used.take(draw.texture->id);
            if (!r.bindings) {
                r.bindings = rhi->newShaderResourceBindings();
                r.bindings->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, m_blocks, sizeof(Block)),
                                         QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, t, m_gpu->sampler())});
                r.bindings->create();
            }
            used.insert(draw.texture->id, r.bindings);
            r.mesh.vertices = m_gpu->corners(u);
        } else {
            block->a[1] *= opacity;
            r.mesh = m_gpu->mesh(*draw.mesh, u);
            if (!r.mesh.vertices) continue;
            const Pipe p = draw.mesh->parts[size_t(draw.part)].pipe;
            kind = p == Pipe::Pencil ? Gpu::PencilP : p == Pipe::Solid ? Gpu::SolidP : draw.lighten ? Gpu::LightenP : Gpu::DarkenP;
        }
        r.pipeline = m_gpu->pipeline(kind, renderTarget(), r.bindings);
    }
    for (auto* b : std::as_const(m_withPicture)) b->deleteLater();
    m_withPicture = std::move(used);
    u->updateDynamicBuffer(m_blocks, 0, size, data.constData());
    commandBuffer()->resourceUpdate(u);
}

void Layer::render(const RenderState* state) {
    if (m_ready.size() != m_draws.size() || !m_blocks) return;
    QRhiCommandBuffer* cb = commandBuffer();
    const QSize size = renderTarget()->pixelSize();
    const QRect clip = state->scissorEnabled() ? state->scissorRect() : QRect(QPoint(), size);
    QRhiGraphicsPipeline* last = nullptr;
    for (size_t i = 0; i < m_draws.size(); ++i) {
        const Draw& draw = m_draws[i];
        const Ready& r = m_ready[i];
        if (!r.pipeline) continue;
        if (r.pipeline != last) {
            cb->setGraphicsPipeline(r.pipeline);
            cb->setViewport({0, 0, float(size.width()), float(size.height())});
            cb->setScissor({clip.x(), clip.y(), clip.width(), clip.height()});
            last = r.pipeline;
        }
        const QRhiCommandBuffer::DynamicOffset offset(0, quint32(i) * m_stride);
        cb->setShaderResources(r.bindings, 1, &offset);
        if (draw.kind != Draw::Triangles) {
            const QRhiCommandBuffer::VertexInput in(r.mesh.vertices, 0);
            cb->setVertexInput(0, 1, &in);
            cb->draw(4);
            continue;
        }
        const Mesh::Part& p = draw.mesh->parts[size_t(draw.part)];
        const QRhiCommandBuffer::VertexInput in(r.mesh.vertices, p.vertexOffset);
        cb->setVertexInput(0, 1, &in, r.mesh.indices, 0, draw.mesh->shortIndices ? QRhiCommandBuffer::IndexUInt16 : QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(draw.count, 1, p.firstIndex + draw.first);
    }
}

Root::Root(QQuickWindow* w, std::shared_ptr<Graveyard> g) : m_gpu(std::make_shared<Gpu>(w->rhi(), std::move(g))) {}

void Root::apply(Frame&& f, QQuickWindow* window, QRectF area) {
    m_gpu->collect();
    bool same = f.steps.size() == m_children.size();
    for (size_t i = 0; same && i < m_children.size(); ++i)
        same = m_children[i].isText == f.steps[i].isText && (!f.steps[i].isText || m_children[i].key == f.steps[i].text.key);
    if (!same) {
        QHash<quint64, Child> texts;
        std::vector<Layer*> layers;
        removeAllChildNodes();
        for (const auto& c : m_children) { if (c.isText) texts.insert(c.key, c); else layers.push_back(c.layer); }
        m_children.clear();
        size_t nextLayer = 0;
        for (auto& s : f.steps) {
            Child c;
            c.isText = s.isText;
            if (!s.isText) {
                c.layer = nextLayer < layers.size() ? layers[nextLayer++] : new Layer(m_gpu);
            } else if (texts.contains(s.text.key)) {
                c = texts.take(s.text.key);
            } else {
                c.key = s.text.key;
                c.holder = new QSGOpacityNode;
                c.text = window->createTextNode();
                c.text->setRenderType(s.text.curves ? QSGTextNode::CurveRendering : QSGTextNode::QtRendering);
                c.text->setColor(Qt::black);
                c.text->addTextDocument({}, s.text.document.get());
                c.holder->appendChildNode(c.text);
            }
            appendChildNode(c.node());
            m_children.push_back(c);
        }
        for (const auto& c : std::as_const(texts)) delete c.holder;
        for (; nextLayer < layers.size(); ++nextLayer) delete layers[nextLayer];
    }
    for (size_t i = 0; i < m_children.size(); ++i) {
        if (!m_children[i].isText) { m_children[i].layer->set(std::move(f.steps[i].draws), area); continue; }
        const TextDraw& t = f.steps[i].text;
        if (m_children[i].text->matrix() != t.matrix) m_children[i].text->setMatrix(t.matrix);
        m_children[i].holder->setOpacity(t.opacity);
    }
}

}  // namespace wb::render
