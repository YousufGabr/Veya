// "Prefs" in QML: every setting as a property, recent colors, and editing of presets.
#pragma once
#include "PenList.h"
#include "PresetList.h"

namespace wb {
class SettingsController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mouseTool READ mouseTool WRITE setMouseTool NOTIFY changed)
    Q_PROPERTY(QString tabletTool READ tabletTool WRITE setTabletTool NOTIFY changed)
    Q_PROPERTY(bool scribbleToErase READ scribbleToErase WRITE setScribbleToErase NOTIFY changed)
    Q_PROPERTY(int scribbleSensitivity READ scribbleSensitivity WRITE setScribbleSensitivity NOTIFY changed)
    Q_PROPERTY(bool exportPattern READ exportPattern WRITE setExportPattern NOTIFY changed)
    Q_PROPERTY(int thicknessPolicy READ thicknessPolicy WRITE setThicknessPolicy NOTIFY changed)
    Q_PROPERTY(int theme READ theme WRITE setTheme NOTIFY changed)
    Q_PROPERTY(bool startupAnimation READ startupAnimation WRITE setStartupAnimation NOTIFY changed)
    Q_PROPERTY(int eraseMode READ eraseMode WRITE setEraseMode NOTIFY changed)
    Q_PROPERTY(double eraserSize READ eraserSize WRITE setEraserSize NOTIFY changed)
    Q_PROPERTY(bool adaptiveEraser READ adaptiveEraser WRITE setAdaptiveEraser NOTIFY changed)
    Q_PROPERTY(int tabletInput READ tabletInput WRITE setTabletInput NOTIFY changed)
    Q_PROPERTY(int penButton1 READ penButton1 WRITE setPenButton1 NOTIFY changed)
    Q_PROPERTY(int penButton2 READ penButton2 WRITE setPenButton2 NOTIFY changed)
    Q_PROPERTY(QVariantList recentColors READ recentColors NOTIFY recentColorsChanged)
    Q_PROPERTY(wb::PresetList* backgroundPresets READ backgroundPresets CONSTANT)  // background, pattern, spacing, opacity
    Q_PROPERTY(wb::PresetList* penPresets READ penPresets CONSTANT)                // pens: color, texture
    Q_PROPERTY(wb::PenList* presetPens READ presetPens CONSTANT)                   // of the pen preset being edited
public:
    explicit SettingsController(ISettings&);
    QString mouseTool() const;
    void setMouseTool(const QString&);
    QString tabletTool() const;
    void setTabletTool(const QString&);
    bool scribbleToErase() const { return m_s.scribbleToErase(); }
    void setScribbleToErase(bool v) { m_s.setScribbleToErase(v); }
    int scribbleSensitivity() const { return int(m_s.scribbleSensitivity()); }
    void setScribbleSensitivity(int v) { m_s.setScribbleSensitivity(ScribbleSensitivity(std::clamp(v, 0, 2))); }
    bool exportPattern() const { return m_s.exportPattern(); }
    void setExportPattern(bool v) { m_s.setExportPattern(v); }
    int thicknessPolicy() const { return int(m_s.thicknessPolicy()); }
    void setThicknessPolicy(int v) { m_s.setThicknessPolicy(ThicknessPolicy(v)); }
    int theme() const { return int(m_s.theme()); }
    void setTheme(int v) { m_s.setTheme(ThemeMode(v)); }
    bool startupAnimation() const { return m_s.startupAnimation(); }
    void setStartupAnimation(bool v) { m_s.setStartupAnimation(v); }
    int eraseMode() const { return int(m_s.eraseMode()); }
    void setEraseMode(int v) { m_s.setEraseMode(EraseMode(v)); }
    double eraserSize() const { return m_s.eraserSizePx(); }
    void setEraserSize(double v) { m_s.setEraserSizePx(float(v)); }
    bool adaptiveEraser() const { return m_s.adaptiveEraser(); }
    void setAdaptiveEraser(bool v) { m_s.setAdaptiveEraser(v); }
    int tabletInput() const { return int(m_s.tabletInput()); }
    void setTabletInput(int v) { m_s.setTabletInput(TabletInput(v)); }
    int penButton1() const { return int(m_s.penButton1()); }
    void setPenButton1(int v) { m_s.setPenButton1(PenAction(v)); }
    int penButton2() const { return int(m_s.penButton2()); }
    void setPenButton2(int v) { m_s.setPenButton2(PenAction(v)); }

    QVariantList recentColors() const;
    Q_INVOKABLE void useColor(const QColor&);      // puts it first in the recent colors
    Q_INVOKABLE static QVariantList defaultColors();
    Q_INVOKABLE static QVariantList noteColors();
    Q_INVOKABLE static QVariantList backgroundColors();
    Q_INVOKABLE static QColor parseColor(const QString& hex);  // "#abc", "aabbcc"; invalid otherwise

    PresetList* backgroundPresets() { return &m_backgrounds; }
    PresetList* penPresets() { return &m_penPresets; }
    PenList* presetPens() { return &m_pens; }
    Q_INVOKABLE void setBackground(const QVariantMap&);  // of the preset being edited: background, pattern, spacing, opacity
    static BoardStyle withStyle(BoardStyle, const QVariantMap&);
signals:
    void changed();
    void recentColorsChanged();
private:
    ISettings& m_s;
    PresetsOf<BackgroundPreset> m_backgrounds;
    PresetsOf<PenPreset> m_penPresets;
    PenList m_pens;
};
QString toolName(ToolId);
ToolId toolId(const QString&);
}  // namespace wb
