#include "Settings.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <cmath>

namespace wb {
namespace {

constexpr int MaxColors = 8, MaxEmoji = 24, MaxPresets = 1000;

// Names instead of numbers, so the file can be read and survives reordering. In the order of the enums.
const QStringList Tools{"select", "draw", "erase", "pan", "text", "note", "emoji", "shape", "arrow"};
const QStringList Policies{"handwriting", "everything", "never"};
const QStringList EraseModes{"normal", "object"};
const QStringList Inputs{"automatic", "ink", "wintab"};
const QStringList Actions{"select", "erase", "pan", "undo", "none"};
const QStringList Themes{"system", "light", "dark"};
const QStringList Textures{"pen", "ink", "pencil", "highlighter"};
const QStringList Patterns{"none", "dots", "grid", "lines"};

template <class E> QString name(E v, const QStringList& names) { return names.value(int(v)); }
template <class E> void read(const QJsonValue& v, const QStringList& names, E& out) {
    if (const auto i = names.indexOf(v.toString()); i >= 0) out = E(i);
}
QString colorName(QRgb c) { return QColor::fromRgb(c).name(); }
std::optional<QRgb> toColor(const QJsonValue& v) {
    const QString s = v.toString();
    const QColor c = QColor::fromString(s);
    return s.startsWith(u'#') && c.isValid() ? std::optional(c.rgb() | 0xff000000) : std::nullopt;
}
QString idName(QUuid id) { return id.toString(QUuid::WithoutBraces); }
bool within(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

bool isValid(const Preset& p) {
    if (p.pens.isEmpty() || p.pens.size() > MaxPens || !within(p.style.spacing, 4, 1000)) return false;
    return std::all_of(p.pens.begin(), p.pens.end(), [](const PenProfile& x) { return within(x.thickness, 0.001, 10000); });
}
QJsonObject toJson(const Preset& p) {
    QJsonArray pens;
    for (const auto& x : p.pens)
        pens << QJsonObject{{"id", idName(x.id)}, {"name", x.name}, {"texture", name(x.texture, Textures)},
                            {"thickness", double(x.thickness)}, {"color", colorName(x.color)}};
    return {{"id", idName(p.id)}, {"name", p.name}, {"background", colorName(p.style.background)},
            {"pattern", name(p.style.pattern, Patterns)}, {"spacing", double(p.style.spacing)}, {"pens", pens}};
}
Preset toPreset(const QJsonObject& o) {
    Preset p;
    p.id = QUuid::fromString(o["id"].toString());
    p.name = o["name"].toString().left(200);
    p.style.background = toColor(o["background"]).value_or(p.style.background);
    read(o["pattern"], Patterns, p.style.pattern);
    p.style.spacing = float(o["spacing"].toDouble(32));
    for (const QJsonValue& v : o["pens"].toArray()) {
        const QJsonObject x = v.toObject();
        PenProfile pen;
        pen.id = QUuid::fromString(x["id"].toString());
        if (pen.id.isNull()) pen.id = newId();
        pen.name = x["name"].toString().left(200);
        read(x["texture"], Textures, pen.texture);
        pen.thickness = float(x["thickness"].toDouble(3));
        pen.color = toColor(x["color"]).value_or(pen.color);
        p.pens << pen;
    }
    return p;
}

QJsonObject toJson(const TextRun& r) {
    return {{"font", r.family}, {"size", double(r.size)}, {"bold", r.bold}, {"italic", r.italic}, {"underline", r.underline}};
}
TextRun toFormat(const QJsonValue& v) {
    TextRun r;
    if (!v.isObject()) return r;
    r.family = v["font"].toString().left(200);
    if (const double s = v["size"].toDouble(); within(s, 1, 1000)) r.size = float(s);
    r.bold = v["bold"].toBool(); r.italic = v["italic"].toBool(); r.underline = v["underline"].toBool();
    return r;
}

}  // namespace

Settings::Settings(const Paths& paths) : m_paths(paths) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(200);
    connect(&m_timer, &QTimer::timeout, this, [this] { save(); });
    load();
    if (m_presets.isEmpty()) {
        Preset p{newId(), tr("Default"), {}, {}};
        p.pens = {{newId(), tr("Pen"), Texture::Pen, 3, 0xff1f1f1f},
                  {newId(), tr("Pencil"), Texture::Pencil, 4, 0xff6b6b6b},
                  {newId(), tr("Highlighter"), Texture::Highlighter, 20, 0xffffe600}};
        m_presets = {p};
        m_unsaved = true;   // the ids must stay the same from now on; written with the first change or at the end
    }
    if (std::none_of(m_presets.begin(), m_presets.end(), [&](const Preset& p) { return p.id == m_defaultPreset; }))
        m_defaultPreset = m_presets.first().id;
}
Settings::~Settings() { if (m_unsaved) save(); }

void Settings::touched(const QString& key) {
    m_unsaved = true;
    m_timer.start();
    emit changed(key);
}

void Settings::load() {
    QFile f(m_paths.settingsFile);
    if (!f.exists()) return;
    if (!f.open(QIODevice::ReadOnly)) { m_blocked = true; qWarning("Settings not readable: %s", qPrintable(f.errorString())); return; }
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &e);
    f.close();
    if (e.error != QJsonParseError::NoError || !d.isObject()) {
        const QFileInfo i(m_paths.settingsFile);
        const QString kept = i.path() + QStringLiteral("/settings-damaged-%1.json")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
        if (!QFile::rename(m_paths.settingsFile, kept)) qWarning("Damaged settings could not be renamed");
        return;
    }
    m_file = d.object();
    m_folder = m_paths.fromStored(m_file["storageFolder"].toString());
    read(m_file["mouseTool"], Tools, m_mouseTool);
    read(m_file["tabletTool"], Tools, m_tabletTool);
    m_scribbleToErase = m_file["scribbleToErase"].toBool(m_scribbleToErase);
    m_exportPattern = m_file["exportPattern"].toBool(m_exportPattern);
    read(m_file["thicknessPolicy"], Policies, m_thicknessPolicy);
    read(m_file["theme"], Themes, m_theme);
    read(m_file["eraseMode"], EraseModes, m_eraseMode);
    read(m_file["tabletInput"], Inputs, m_tabletInput);
    read(m_file["penButton1"], Actions, m_penButton1);
    read(m_file["penButton2"], Actions, m_penButton2);
    m_eraser = std::clamp(float(m_file["eraserSizePx"].toDouble(m_eraser)), 4.f, 200.f);
    for (const QJsonValue& v : m_file["recentColors"].toArray())
        if (const auto c = toColor(v); c && m_colors.size() < MaxColors) m_colors << *c;
    for (const QJsonValue& v : m_file["recentEmoji"].toArray())
        if (const QString s = v.toString(); !s.isEmpty() && s.size() < 100 && m_emoji.size() < MaxEmoji) m_emoji << s;
    m_textFormat = toFormat(m_file["textFormat"]);
    m_noteFormat = toFormat(m_file["noteFormat"]);
    m_windowPlace = m_file["windowPlace"].toString().left(200);
    QSet<QUuid> ids;
    for (const QJsonValue& v : m_file["presets"].toArray()) {
        Preset p = toPreset(v.toObject());
        if (!isValid(p) || m_presets.size() >= MaxPresets) continue;
        if (p.id.isNull() || ids.contains(p.id)) p.id = newId();
        ids.insert(p.id);
        m_presets << p;
    }
    m_defaultPreset = QUuid::fromString(m_file["defaultPreset"].toString());
}

bool Settings::save() {
    m_timer.stop();
    if (m_blocked) return false;
    QJsonObject o = m_file;
    o["storageFolder"] = m_paths.toStored(m_folder);
    o["mouseTool"] = name(m_mouseTool, Tools);
    o["tabletTool"] = name(m_tabletTool, Tools);
    o["scribbleToErase"] = m_scribbleToErase;
    o["exportPattern"] = m_exportPattern;
    o["thicknessPolicy"] = name(m_thicknessPolicy, Policies);
    o["theme"] = name(m_theme, Themes);
    o["eraseMode"] = name(m_eraseMode, EraseModes);
    o["tabletInput"] = name(m_tabletInput, Inputs);
    o["penButton1"] = name(m_penButton1, Actions);
    o["penButton2"] = name(m_penButton2, Actions);
    o["eraserSizePx"] = double(m_eraser);
    o["textFormat"] = toJson(m_textFormat);
    o["noteFormat"] = toJson(m_noteFormat);
    o["windowPlace"] = m_windowPlace;
    QJsonArray colors, presets;
    for (QRgb c : m_colors) colors << colorName(c);
    for (const auto& p : m_presets) presets << toJson(p);
    o["recentColors"] = colors;
    o["recentEmoji"] = QJsonArray::fromStringList(m_emoji);
    o["presets"] = presets;
    o["defaultPreset"] = idName(m_defaultPreset);

    QDir().mkpath(QFileInfo(m_paths.settingsFile).path());
    QSaveFile f(m_paths.settingsFile);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        qWarning("Settings not saved: %s", qPrintable(f.errorString()));
        return false;   // tried again with the next change and at the end
    }
    m_file = o;
    m_unsaved = false;
    return true;
}

void Settings::setStorageFolder(QString v) {
    v = normalized(v);
    if (v == m_folder) return;
    m_folder = v;
    touched(QStringLiteral("storageFolder"));
}
void Settings::setEraserSizePx(float v) {
    if (!std::isfinite(v)) return;
    v = std::clamp(v, 4.f, 200.f);
    if (v == m_eraser) return;
    m_eraser = v;
    touched(QStringLiteral("eraserSizePx"));
}
void Settings::setRecentColors(QVector<QRgb> v) {
    v = v.first(std::min<qsizetype>(MaxColors, v.size()));
    if (v == m_colors) return;
    m_colors = v;
    touched(QStringLiteral("recentColors"));
}
void Settings::setRecentEmoji(QStringList v) {
    v = v.first(std::min<qsizetype>(MaxEmoji, v.size()));
    if (v == m_emoji) return;
    m_emoji = v;
    touched(QStringLiteral("recentEmoji"));
}
void Settings::setPresets(QVector<Preset> v) {
    QSet<QUuid> ids;
    for (Preset& p : v) {
        if (p.id.isNull()) p.id = newId();
        if (!isValid(p) || ids.contains(p.id)) return;
        ids.insert(p.id);
    }
    if (!ids.contains(m_defaultPreset)) return;   // choose another default first
    m_presets = std::move(v);
    touched(QStringLiteral("presets"));
}
void Settings::setDefaultPreset(QUuid id) {
    if (id == m_defaultPreset || std::none_of(m_presets.begin(), m_presets.end(), [&](const Preset& p) { return p.id == id; })) return;
    m_defaultPreset = id;
    touched(QStringLiteral("defaultPreset"));
}
Preset Settings::defaultPresetValue() const {
    for (const auto& p : m_presets) if (p.id == m_defaultPreset) return p;
    return m_presets.first();
}

}  // namespace wb
