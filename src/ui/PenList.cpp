#include "PenList.h"
#include <algorithm>

namespace wb {
void PenList::load(const QVector<PenProfile>& v) {
    if (v == m_pens) return;
    if (v.size() == m_pens.size()) {
        m_pens = v;
        emit dataChanged(index(0), index(count() - 1));
    } else {
        beginResetModel();
        m_pens = v;
        endResetModel();
    }
    emit edited();
}

QVariant PenList::data(const QModelIndex& i, int role) const {
    if (i.row() < 0 || i.row() >= count()) return {};
    const PenProfile& p = m_pens[i.row()];
    switch (role) {
    case Qt::DisplayRole:
    case Name: return p.name;
    case TextureRole: return int(p.texture);
    case Thickness: return p.thickness;
    case Color: return QColor(p.color);
    default: return {};
    }
}
QHash<int, QByteArray> PenList::roleNames() const {
    return {{Name, "name"}, {TextureRole, "texture"}, {Thickness, "thickness"}, {Color, "penColor"}};
}

QVariantMap PenList::get(int i) const {
    if (i < 0 || i >= count()) return {};
    const PenProfile& p = m_pens[i];
    return {{QStringLiteral("name"), p.name}, {QStringLiteral("texture"), int(p.texture)},
            {QStringLiteral("thickness"), p.thickness}, {QStringLiteral("color"), QColor(p.color)}};
}

void PenList::set(int i, const QVariantMap& v) {
    if (i < 0 || i >= count()) return;
    PenProfile p = m_pens[i];
    if (const auto it = v.find(QStringLiteral("name")); it != v.end()) {
        const QString n = it->toString().trimmed().left(60);
        if (!n.isEmpty()) p.name = n;
    }
    if (const auto it = v.find(QStringLiteral("texture")); it != v.end()) p.texture = Texture(std::clamp(it->toInt(), 0, 3));
    if (const auto it = v.find(QStringLiteral("thickness")); it != v.end()) p.thickness = std::clamp(it->toFloat(), 0.5f, 100.f);
    if (const auto it = v.find(QStringLiteral("color")); it != v.end())
        if (const QColor c = it->value<QColor>(); c.isValid()) p.color = c.rgb() | 0xff000000;
    if (p == m_pens[i]) return;
    m_pens[i] = p;
    emit dataChanged(index(i), index(i));
    emit edited();
    if (save) save(m_pens);
}

int PenList::insert(int at, PenProfile p) {
    if (!canAdd()) return -1;
    p.id = newId();
    beginInsertRows({}, at, at);
    m_pens.insert(at, std::move(p));
    endInsertRows();
    emit edited();
    if (save) save(m_pens);
    return at;
}
int PenList::add() {
    static constexpr QRgb colors[]{0xff1f5fd0, 0xffd13438, 0xff107c41, 0xff8038b0, 0xffe07000, 0xff0f8b8d, 0xffc2185b, 0xff1f1f1f};
    for (const QRgb c : colors)   // the first color no pen has yet
        if (std::none_of(m_pens.begin(), m_pens.end(), [c](const PenProfile& p) { return p.color == c; }))
            return insert(count(), {{}, tr("Pen"), Texture::Pen, 3, c});
    return insert(count(), {{}, tr("Pen"), Texture::Pen, 3, colors[0]});
}
int PenList::duplicate(int i) { return i < 0 || i >= count() ? -1 : insert(i + 1, m_pens[i]); }
bool PenList::remove(int i) {
    if (!canRemove() || i < 0 || i >= count()) return false;
    beginRemoveRows({}, i, i);
    m_pens.removeAt(i);
    endRemoveRows();
    emit edited();
    if (save) save(m_pens);
    return true;
}
QVariantMap PenList::thicknessRange(int texture) {
    const bool wide = Texture(texture) == Texture::Highlighter;
    return {{QStringLiteral("from"), wide ? 5.0 : 0.5}, {QStringLiteral("to"), wide ? 60.0 : 24.0}};
}
}  // namespace wb
