// Does BlendOp::Min work in a QSGMaterialShader? Does the pencil grain agree between processor and graphics card?
#include "Grain.h"
#include "TestMain.h"
#include <QQuickItem>
#include <QQuickView>
#include <QSGGeometryNode>
#include <QSGMaterial>
class Material : public QSGMaterial {
public:
    QColor color; float mode = 0, pressure = 0.5f; bool min = false;
    Material() { setFlag(Blending); }
    QSGMaterialType* type() const override { static QSGMaterialType a, b; return min ? &a : &b; }
    int compare(const QSGMaterial* o) const override { return this == o ? 0 : this < o ? -1 : 1; }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
};
class Shader : public QSGMaterialShader {
public:
    bool min;
    explicit Shader(bool m) : min(m) {
        setShaderFileName(VertexStage, QStringLiteral(":/spike/spike.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/spike/spike.frag.qsb"));
        setFlag(UpdatesGraphicsPipelineState);
    }
    bool updateUniformData(RenderState& s, QSGMaterial* n, QSGMaterial*) override {
        auto* m = static_cast<Material*>(n);
        char* d = s.uniformData()->data();
        const QMatrix4x4 x = s.combinedMatrix();
        memcpy(d, x.constData(), 64);
        const float c[4] = {m->color.redF(), m->color.greenF(), m->color.blueF(), 1};
        memcpy(d + 64, c, 16); memcpy(d + 80, &m->mode, 4); memcpy(d + 84, &m->pressure, 4);
        return true;
    }
    bool updateGraphicsPipelineState(RenderState&, GraphicsPipelineState* p, QSGMaterial*, QSGMaterial*) override {
        if (!min) return false;
        using P = GraphicsPipelineState;
        p->blendEnable = true;
        p->srcColor = p->dstColor = p->srcAlpha = p->dstAlpha = P::One;
        p->separateBlendFactors = true;
        p->opColor = P::BlendOp::Min;
        p->opAlpha = P::BlendOp::Max;
        return true;
    }
};
QSGMaterialShader* Material::createShader(QSGRendererInterface::RenderMode) const { return new Shader(min); }
class Item : public QQuickItem {
public:
    Item() { setFlag(ItemHasContents); }
    static QSGGeometryNode* quad(QRectF r, QColor c, bool min, float mode, float pressure = 0.5f) {
        auto* n = new QSGGeometryNode;
        auto* g = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4);
        QSGGeometry::updateTexturedRectGeometry(g, r, QRectF(0, 0, r.width() * 0.25, r.height() * 0.25));
        auto* m = new Material;
        m->color = c; m->min = min; m->mode = mode; m->pressure = pressure;
        n->setGeometry(g); n->setMaterial(m);
        n->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
        return n;
    }
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override {
        if (old) return old;
        auto* root = new QSGNode;
        root->appendChildNode(quad({50, 0, 20, 200}, Qt::black, false, 0));
        root->appendChildNode(quad({0, 50, 150, 40}, QColor(255, 230, 0), true, 0));
        root->appendChildNode(quad({0, 60, 150, 40}, QColor(255, 230, 0), true, 0));
        root->appendChildNode(quad({200, 0, 200, 200}, Qt::black, false, 1, 0.3f));
        return root;
    }
};
class T : public QObject {
    Q_OBJECT
private slots:
    void blendAndGrain() {
        QQuickView v;
        v.setColor(Qt::white);
        v.resize(400, 200);
        Item item;
        item.setParentItem(v.contentItem());
        item.setSize({400, 200});
        QVERIFY(wbtest::showTestWindow(v));
        const QImage i = v.grabWindow();
        i.save(QStringLiteral("spike-blend.png"));
        qInfo() << "api" << v.rendererInterface()->graphicsApi() << "size" << i.size();
        QCOMPARE(i.pixelColor(60, 75), QColor(Qt::black));
        QCOMPARE(i.pixelColor(20, 55), QColor(255, 230, 0));
        QCOMPARE(i.pixelColor(20, 75), QColor(255, 230, 0));     // overlap does not darken
        double worst = 0;
        const double r = i.devicePixelRatio();
        for (int y = 0; y < 200; ++y) for (int x = 0; x < 200; ++x) {
            const float cpu = wb::grain({(x + 0.5) / r * 0.25, (y + 0.5) / r * 0.25}, 0.3f);
            worst = std::max(worst, std::abs(cpu * 255.0 - i.pixelColor(int(200 * r) + x, y).red()));
        }
        qInfo() << "largest grain difference (of 255):" << worst;
        QVERIFY(worst < 6);
    }
};
WB_TEST_MAIN(T)
#include "spike_blend.moc"
