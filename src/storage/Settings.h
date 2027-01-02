// Settings and presets, in one JSON file.
#pragma once
#include "Paths.h"
#include "Storage.h"
#include <QJsonObject>
#include <QTimer>

namespace wb {

class Settings final : public ISettings {
    Q_OBJECT
public:
    explicit Settings(const Paths&);
    ~Settings() override;
    bool save();            // at once; otherwise shortly after a change

#define WB_VALUE(Type, name, Name, initial)                      \
    Type name() const override { return m_##name; }              \
    void set##Name(Type v) override {                            \
        if (v == m_##name) return;                               \
        m_##name = v;                                            \
        touched(QStringLiteral(#name));                          \
    }                                                            \
    Type m_##name = initial;
    WB_VALUE(TextRun, textFormat, TextFormat, {})
    WB_VALUE(TextRun, noteFormat, NoteFormat, {})
    WB_VALUE(QString, windowPlace, WindowPlace, {})
    WB_VALUE(ToolId, mouseTool, MouseTool, ToolId::Select)
    WB_VALUE(ToolId, tabletTool, TabletTool, ToolId::Draw)
    WB_VALUE(bool, scribbleToErase, ScribbleToErase, true)
    WB_VALUE(ScribbleSensitivity, scribbleSensitivity, ScribbleSensitivity, wb::ScribbleSensitivity::Normal)
    WB_VALUE(ThemeMode, theme, Theme, ThemeMode::System)
    WB_VALUE(bool, startupAnimation, StartupAnimation, true)
    WB_VALUE(bool, exportPattern, ExportPattern, false)
    WB_VALUE(ThicknessPolicy, thicknessPolicy, ThicknessPolicy, wb::ThicknessPolicy::HandwritingOnly)
    WB_VALUE(EraseMode, eraseMode, EraseMode, wb::EraseMode::Normal)
    WB_VALUE(bool, adaptiveEraser, AdaptiveEraser, true)
    WB_VALUE(TabletInput, tabletInput, TabletInput, wb::TabletInput::Automatic)
    WB_VALUE(PenAction, penButton1, PenButton1, PenAction::Select)
    WB_VALUE(PenAction, penButton2, PenButton2, PenAction::Select)
    WB_VALUE(qint64, lastUpdateCheckMs, LastUpdateCheckMs, 0)
    WB_VALUE(QString, skippedUpdateVersion, SkippedUpdateVersion, {})
#undef WB_VALUE
    // Empty = the default folder. Set by IBoardLibrary::setFolder; changing it alone moves nothing.
    QString storageFolder() const override { return m_folder; }
    void setStorageFolder(QString) override;
    float eraserSizePx() const override { return m_eraser; }
    void setEraserSizePx(float) override;
    QVector<QRgb> recentColors() const override { return m_colors; }
    void setRecentColors(QVector<QRgb>) override;
    QStringList recentEmoji() const override { return m_emoji; }
    void setRecentEmoji(QStringList) override;
    // Lists are ignored if they are invalid or if the default preset is missing.
    QVector<BackgroundPreset> backgroundPresets() const override { return m_backgrounds; }
    void setBackgroundPresets(QVector<BackgroundPreset>) override;
    QUuid defaultBackgroundPreset() const override { return m_defaultBackground; }
    void setDefaultBackgroundPreset(QUuid) override;
    QVector<PenPreset> penPresets() const override { return m_penPresets; }
    void setPenPresets(QVector<PenPreset>) override;
    QUuid defaultPenPreset() const override { return m_defaultPenPreset; }
    void setDefaultPenPreset(QUuid) override;
    QVector<PenProfile> defaultPens() const;        // those of the default pen preset

private:
    void touched(const QString& key);
    void load();
    Paths m_paths;
    QJsonObject m_file;     // as read, so entries from newer versions survive
    QTimer m_timer;
    bool m_unsaved = false, m_blocked = false;   // blocked: could not be read, so it is not overwritten
    QString m_folder;
    float m_eraser = 24;
    QVector<QRgb> m_colors;
    QStringList m_emoji;
    QVector<BackgroundPreset> m_backgrounds;
    QVector<PenPreset> m_penPresets;
    QUuid m_defaultBackground, m_defaultPenPreset;
};

}  // namespace wb
