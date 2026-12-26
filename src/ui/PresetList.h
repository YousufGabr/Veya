// One kind of preset as QML sees it: all of them, the one being edited, and what can be done with it.
#pragma once
#include "Storage.h"
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <functional>

namespace wb {
class PresetList : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)               // id, name, isDefault and the content
    Q_PROPERTY(int index READ index WRITE setIndex NOTIFY changed)     // of the one being edited
    Q_PROPERTY(int defaultIndex READ defaultIndex NOTIFY changed)
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)        // the one being edited
public:
    using QObject::QObject;
    virtual QVariantList all() const = 0;
    virtual int index() const = 0;
    virtual void setIndex(int) = 0;
    virtual int defaultIndex() const = 0;
    QVariantMap current() const { return all().value(index()).toMap(); }
    Q_INVOKABLE virtual void add() = 0;                                // starts as a copy of the default one
    Q_INVOKABLE virtual void duplicate() = 0;
    Q_INVOKABLE virtual bool remove() = 0;                             // not the default one
    Q_INVOKABLE virtual void makeDefault() = 0;
    Q_INVOKABLE virtual void rename(const QString&) = 0;
signals:
    void changed();
};

// P: BackgroundPreset or PenPreset.
template <class P> class PresetsOf final : public PresetList {
public:
    struct Access {                                                    // of this kind in the settings
        QVector<P> (ISettings::*all)() const;
        void (ISettings::*setAll)(QVector<P>);
        QUuid (ISettings::*standard)() const;
        void (ISettings::*setStandard)(QUuid);
    };
    std::function<QVariantMap(const P&)> describe;                     // the content for QML
    std::function<void(P&)> copied = [](P&) {};                        // called for a copy before it is added

    PresetsOf(ISettings& s, Access a) : m_s(s), m_a(a), m_current((s.*a.standard)()) {}

    QVector<P> list() const { return (m_s.*m_a.all)(); }
    template <class F> void edit(F f) {
        auto v = list();
        const int i = index();
        if (i >= v.size()) return;
        f(v[i]);
        (m_s.*m_a.setAll)(v);
    }

    QVariantList all() const override {
        const QUuid standard = (m_s.*m_a.standard)();
        QVariantList out;
        for (const P& p : list()) {
            QVariantMap m = describe(p);
            m.insert(QStringLiteral("id"), p.id.toString(QUuid::WithoutBraces));
            m.insert(QStringLiteral("name"), p.name);
            m.insert(QStringLiteral("isDefault"), p.id == standard);
            out << m;
        }
        return out;
    }
    int index() const override { return indexOf(m_current); }
    void setIndex(int i) override {
        const auto v = list();
        if (i < 0 || i >= v.size() || v[i].id == m_current) return;
        m_current = v[i].id;
        emit changed();
    }
    int defaultIndex() const override { return indexOf((m_s.*m_a.standard)()); }
    void add() override {
        P p = list().value(defaultIndex());
        p.name = tr("New preset");
        insert(std::move(p));
    }
    void duplicate() override {
        P p = list().value(index());
        p.name = tr("%1 (copy)").arg(p.name);
        insert(std::move(p));
    }
    bool remove() override {
        auto v = list();
        const int i = index();
        if (v.size() < 2 || i >= v.size() || i == defaultIndex()) return false;
        v.removeAt(i);
        m_current = v[std::min(i, int(v.size()) - 1)].id;
        (m_s.*m_a.setAll)(v);
        return true;
    }
    void makeDefault() override { (m_s.*m_a.setStandard)(m_current); }
    void rename(const QString& text) override {
        const QString name = text.trimmed().left(60);
        if (!name.isEmpty()) edit([&](P& p) { p.name = name; });
    }

private:
    int indexOf(QUuid id) const {
        const auto v = list();
        const auto it = std::find_if(v.begin(), v.end(), [&](const P& p) { return p.id == id; });
        return it == v.end() ? 0 : int(it - v.begin());
    }
    void insert(P p) {
        auto v = list();
        p.id = newId();
        copied(p);
        m_current = p.id;
        v << p;
        (m_s.*m_a.setAll)(v);
    }
    ISettings& m_s;
    const Access m_a;
    QUuid m_current;
};
}  // namespace wb
