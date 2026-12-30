#include "SettingsController.h"
#include <QRegularExpression>
#include <algorithm>
#include <array>

namespace wb {
namespace {
constexpr std::array<const char*, 9> toolNames{"select", "draw", "erase", "pan", "text", "note", "emoji", "shape", "arrow"};
template <size_t N> QVariantList colorList(const QRgb (&v)[N]) {
    QVariantList out;
    for (const QRgb c : v) out << QColor(c);
    return out;
}
}  // namespace
QString toolName(ToolId t) { return QLatin1StringView(toolNames[size_t(t)]); }
ToolId toolId(const QString& s) {
    for (size_t i = 0; i < toolNames.size(); ++i) if (s == QLatin1StringView(toolNames[i])) return ToolId(i);
    return ToolId::Select;
}

SettingsController::SettingsController(ISettings& s)
    : m_s(s),
      m_backgrounds(s, {&ISettings::backgroundPresets, &ISettings::setBackgroundPresets, &ISettings::defaultBackgroundPreset, &ISettings::setDefaultBackgroundPreset}),
      m_penPresets(s, {&ISettings::penPresets, &ISettings::setPenPresets, &ISettings::defaultPenPreset, &ISettings::setDefaultPenPreset}) {
    m_backgrounds.describe = [](const BackgroundPreset& p) -> QVariantMap {
        return {{QStringLiteral("background"), QColor(p.style.background)}, {QStringLiteral("pattern"), int(p.style.pattern)},
                {QStringLiteral("spacing"), p.style.spacing}, {QStringLiteral("opacity"), patternOpacity(p.style)}};
    };
    m_penPresets.describe = [](const PenPreset& p) -> QVariantMap {
        QVariantList pens;
        for (const auto& q : p.pens) pens << QVariantMap{{QStringLiteral("color"), QColor(q.color)}, {QStringLiteral("texture"), int(q.texture)}};
        return {{QStringLiteral("pens"), pens}};
    };
    m_penPresets.copied = [](PenPreset& p) { for (auto& q : p.pens) q.id = newId(); };
    m_pens.save = [this](const QVector<PenProfile>& v) { m_penPresets.edit([&](PenPreset& p) { p.pens = v; }); };
    const auto pens = [this] { const auto v = m_penPresets.list(); if (const int i = m_penPresets.index(); i < v.size()) m_pens.load(v[i].pens); };
    connect(&s, &ISettings::changed, this, [this](const QString& key) {
        if (key == u"recentColors") emit recentColorsChanged();
        else if (key == u"backgroundPresets" || key == u"defaultBackgroundPreset") emit m_backgrounds.changed();
        else if (key == u"penPresets" || key == u"defaultPenPreset") emit m_penPresets.changed();
        else emit changed();
    });
    connect(&m_penPresets, &PresetList::changed, this, pens);
    pens();
}

QString SettingsController::mouseTool() const { return toolName(m_s.mouseTool()); }
void SettingsController::setMouseTool(const QString& t) { m_s.setMouseTool(toolId(t)); }
QString SettingsController::tabletTool() const { return toolName(m_s.tabletTool()); }
void SettingsController::setTabletTool(const QString& t) { m_s.setTabletTool(toolId(t)); }

QVariantList SettingsController::recentColors() const {
    QVariantList out;
    for (const QRgb c : m_s.recentColors()) out << QColor(c);
    return out;
}
void SettingsController::useColor(const QColor& c) {
    if (!c.isValid()) return;
    QVector<QRgb> v = m_s.recentColors();
    const QRgb rgb = c.rgb() | 0xff000000;
    if (!v.isEmpty() && v.first() == rgb) return;
    v.removeAll(rgb);
    v.prepend(rgb);
    if (v.size() > 8) v.resize(8);
    m_s.setRecentColors(v);
}
QVariantList SettingsController::defaultColors() {
    return colorList({0xff1f1f1f, 0xff6b6b6b, 0xffb0b0b0, 0xffffffff, 0xffd13438, 0xffe07000, 0xffffc000, 0xffffe600,
                      0xff107c41, 0xff6bb700, 0xff0f8b8d, 0xff3a96dd, 0xff1f5fd0, 0xff8038b0, 0xffe3008c, 0xff8e562e});
}
QVariantList SettingsController::noteColors() {   // the first is the default of the note tool
    return colorList({0xfffff2a8, 0xffffd3a6, 0xffffc7d9, 0xffdfccf7, 0xffbfdcff, 0xffc9eec5, 0xffdde1e6, 0xffffffff});
}
QVariantList SettingsController::backgroundColors() {
    return colorList({0xffffffff, 0xfffaf6ea, 0xfff1f3f5, 0xffeaf3ff, 0xffeaf7ec, 0xff2b2f36, 0xff14213d, 0xff1f3a2d});
}
QColor SettingsController::parseColor(const QString& text) {
    static const QRegularExpression re(QStringLiteral("^#?([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$"));
    const auto m = re.match(text.trimmed());
    return m.hasMatch() ? QColor(QStringLiteral("#") + m.captured(1)) : QColor();
}

BoardStyle SettingsController::withStyle(BoardStyle s, const QVariantMap& v) {
    if (const auto it = v.find(QStringLiteral("background")); it != v.end())
        if (const QColor c = it->value<QColor>(); c.isValid()) s.background = c.rgb() | 0xff000000;
    if (const auto it = v.find(QStringLiteral("pattern")); it != v.end()) s.pattern = Pattern(std::clamp(it->toInt(), 0, 3));
    if (const auto it = v.find(QStringLiteral("spacing")); it != v.end()) s.spacing = std::clamp(it->toFloat(), 8.f, 200.f);
    if (const auto it = v.find(QStringLiteral("opacity")); it != v.end())     // what is shown already may stay automatic
        if (const double o = it->toDouble(); std::abs(o - patternOpacity(s)) > 0.005) s.opacity = float(std::clamp(o, 0.02, 1.0));
    return s;
}
void SettingsController::setBackground(const QVariantMap& v) {
    m_backgrounds.edit([&](BackgroundPreset& p) { p.style = withStyle(p.style, v); });
}
}  // namespace wb
