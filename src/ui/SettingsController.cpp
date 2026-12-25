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

SettingsController::SettingsController(ISettings& s) : m_s(s) {
    m_current = s.defaultPreset();
    m_pens.save = [this](const QVector<PenProfile>& v) { edit([&](Preset& p) { p.pens = v; }); };
    const auto pens = [this] { const auto v = m_s.presets(); if (const int i = presetIndex(); i < v.size()) m_pens.load(v[i].pens); };
    connect(&s, &ISettings::changed, this, [this](const QString& key) {
        if (key == u"recentColors") emit recentColorsChanged();
        else if (key == u"presets" || key == u"defaultPreset") emit presetsChanged();
        else emit changed();
    });
    connect(this, &SettingsController::presetsChanged, this, pens);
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

QVariantList SettingsController::presets() const {
    QVariantList out;
    for (const Preset& p : m_s.presets()) {
        QVariantList pens;
        for (const auto& q : p.pens) pens << QVariantMap{{QStringLiteral("color"), QColor(q.color)}, {QStringLiteral("texture"), int(q.texture)}};
        out << QVariantMap{{QStringLiteral("id"), p.id.toString(QUuid::WithoutBraces)}, {QStringLiteral("name"), p.name},
                           {QStringLiteral("isDefault"), p.id == m_s.defaultPreset()},
                           {QStringLiteral("background"), QColor(p.style.background)},
                           {QStringLiteral("pattern"), int(p.style.pattern)}, {QStringLiteral("spacing"), p.style.spacing},
                           {QStringLiteral("pens"), pens}};
    }
    return out;
}
int SettingsController::presetIndex() const {
    const auto v = m_s.presets();
    const auto it = std::find_if(v.begin(), v.end(), [&](const Preset& p) { return p.id == m_current; });
    return it == v.end() ? 0 : int(it - v.begin());
}
void SettingsController::setPresetIndex(int i) {
    const auto v = m_s.presets();
    if (i < 0 || i >= v.size() || v[i].id == m_current) return;
    m_current = v[i].id;
    emit presetsChanged();
}
template <class F> void SettingsController::edit(F f) {
    auto v = m_s.presets();
    const int i = presetIndex();
    if (i >= v.size()) return;
    f(v[i]);
    m_s.setPresets(v);
}
void SettingsController::insertPreset(Preset p) {
    auto v = m_s.presets();
    p.id = newId();
    for (auto& q : p.pens) q.id = newId();
    m_current = p.id;
    v << p;
    m_s.setPresets(v);
}
void SettingsController::addPreset() {
    Preset p = m_s.presets().first();
    for (const auto& q : m_s.presets()) if (q.id == m_s.defaultPreset()) p = q;
    p.name = tr("New preset");
    insertPreset(p);
}
void SettingsController::duplicatePreset() {
    Preset p = m_s.presets().value(presetIndex());
    p.name = tr("%1 (copy)").arg(p.name);
    insertPreset(p);
}
bool SettingsController::removePreset() {
    auto v = m_s.presets();
    const int i = presetIndex();
    if (v.size() < 2 || i >= v.size() || v[i].id == m_s.defaultPreset()) return false;
    v.removeAt(i);
    m_current = v[std::min(i, int(v.size()) - 1)].id;
    m_s.setPresets(v);
    return true;
}
void SettingsController::makeDefault() { m_s.setDefaultPreset(m_current); }
BoardStyle SettingsController::withStyle(BoardStyle s, const QVariantMap& v) {
    if (const auto it = v.find(QStringLiteral("background")); it != v.end())
        if (const QColor c = it->value<QColor>(); c.isValid()) s.background = c.rgb() | 0xff000000;
    if (const auto it = v.find(QStringLiteral("pattern")); it != v.end()) s.pattern = Pattern(std::clamp(it->toInt(), 0, 3));
    if (const auto it = v.find(QStringLiteral("spacing")); it != v.end()) s.spacing = std::clamp(it->toFloat(), 8.f, 200.f);
    return s;
}
void SettingsController::setPreset(const QVariantMap& v) {
    edit([&](Preset& p) {
        p.style = withStyle(p.style, v);
        if (const QString n = v.value(QStringLiteral("name")).toString().trimmed().left(60); !n.isEmpty()) p.name = n;
    });
}
}  // namespace wb
