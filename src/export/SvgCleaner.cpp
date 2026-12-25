#include "SvgCleaner.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace wb::exporting {
namespace {

const QString SvgNs = QStringLiteral("http://www.w3.org/2000/svg");
const QString XlinkNs = QStringLiteral("http://www.w3.org/1999/xlink");

double number(QStringView s) {
    qsizetype n = 0;
    while (n < s.size() && (s[n].isDigit() || s[n] == u'.' || s[n] == u'-')) ++n;
    return s.endsWith(u'%') ? 0 : s.left(n).toDouble();
}

// url(#name) gets the prefix; every other url() is removed. Style text may also hide links in escapes and imports.
QString cleanStyle(QString v, const QString& prefix) {
    if (v.contains(u'\\') || v.contains(QLatin1String("@import"), Qt::CaseInsensitive)) return {};
    static const QRegularExpression url(QStringLiteral(R"(url\(\s*(['"]?)\s*([^)]*?)\1\s*\))"), QRegularExpression::CaseInsensitiveOption);
    QString out;
    qsizetype last = 0;
    for (auto i = url.globalMatch(v); i.hasNext();) {
        const auto m = i.next();
        out += QStringView(v).mid(last, m.capturedStart() - last);
        const QString target = m.captured(2);
        out += target.startsWith(u'#') ? QStringLiteral("url(#%1%2)").arg(prefix, target.mid(1)) : QStringLiteral("none");
        last = m.capturedEnd();
    }
    return out + QStringView(v).mid(last);
}

CleanSvg clean(const QByteArray& data, const QString& prefix, bool whole, bool flat) {
    static const QSet<QString> banned{QStringLiteral("script"), QStringLiteral("foreignObject"), QStringLiteral("iframe"),
        QStringLiteral("audio"), QStringLiteral("video"), QStringLiteral("object"), QStringLiteral("embed"), QStringLiteral("a"),
        QStringLiteral("handler"), QStringLiteral("listener"), QStringLiteral("set"), QStringLiteral("animate"),
        QStringLiteral("animateMotion"), QStringLiteral("animateTransform"), QStringLiteral("metadata")};
    CleanSvg r;
    QXmlStreamReader in(data);
    QXmlStreamWriter out(&r.content);
    if (whole) {
        out.writeStartDocument();
        out.writeDefaultNamespace(SvgNs);
        out.writeNamespace(XlinkNs, QStringLiteral("xlink"));
    }
    int depth = 0;
    QVector<double> clear{1};               // transparency collected from the groups around, if flat
    bool inStyle = false;
    while (!in.atEnd()) {
        switch (in.readNext()) {
        case QXmlStreamReader::StartElement: {
            const QString name = in.name().toString();
            const auto space = in.namespaceUri();
            const bool link = name == QLatin1String("a");   // keeps its content
            if ((!space.isEmpty() && space != SvgNs) || (banned.contains(name) && !link)
                || (!whole && name == QLatin1String("style"))) {   // would apply to the whole outer document
                in.skipCurrentElement(); break; }
            const auto attributes = in.attributes();
            if (depth++ == 0) {
                if (name != QLatin1String("svg")) return {};
                const auto box = attributes.value(QLatin1String("viewBox")).toString().split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
                if (box.size() == 4) r.viewBox = {box[0].toDouble(), box[1].toDouble(), box[2].toDouble(), box[3].toDouble()};
                else r.viewBox = {0, 0, number(attributes.value(QLatin1String("width"))), number(attributes.value(QLatin1String("height")))};
                if (!whole) {
                    // Presentation attributes of the root apply to everything inside.
                    out.writeStartElement(QStringLiteral("g"));
                    for (const auto& a : attributes)
                        if (a.name().startsWith(QLatin1String("fill")) || a.name().startsWith(QLatin1String("stroke")))
                            out.writeAttribute(a.name().toString(), cleanStyle(a.value().toString(), prefix));
                    break;
                }
            }
            out.writeStartElement(link ? QStringLiteral("g") : name);
            if (flat) {
                static const QSet<QString> shapes{QStringLiteral("path"), QStringLiteral("rect"), QStringLiteral("circle"), QStringLiteral("ellipse"),
                                                  QStringLiteral("line"), QStringLiteral("polyline"), QStringLiteral("polygon")};
                const auto value = [&](const char* key) { const auto v = attributes.value(QLatin1String(key)); return v.isEmpty() ? 1.0 : v.toDouble(); };
                clear << clear.last() * value("opacity");
                if (shapes.contains(name) && clear.last() < 1)
                    for (const char* key : {"fill-opacity", "stroke-opacity"}) out.writeAttribute(QLatin1String(key), QString::number(clear.last() * value(key)));
            }
            inStyle = name == QLatin1String("style");
            for (const auto& a : attributes) {
                const QString key = a.name().toString(), value = a.value().toString();
                if (flat && (key == QLatin1String("opacity") || key == QLatin1String("filter")
                             || (clear.last() < 1 && (key == QLatin1String("fill-opacity") || key == QLatin1String("stroke-opacity"))))) continue;
                if (key.startsWith(QLatin1String("on"), Qt::CaseInsensitive)) continue;
                if (key == QLatin1String("href") || key == QLatin1String("src")) {
                    const QString v = value.trimmed();
                    if (link) continue;
                    if (v.startsWith(u'#')) out.writeAttribute(QStringLiteral("xlink:href"), u'#' + prefix + v.mid(1));
                    else if (v.startsWith(QLatin1String("data:image/")) && !v.startsWith(QLatin1String("data:image/svg")))
                        out.writeAttribute(QStringLiteral("xlink:href"), v);
                    continue;
                }
                if (!a.namespaceUri().isEmpty() && a.prefix() != QLatin1String("xml")) continue;
                if (key == QLatin1String("base")) continue;
                if (key == QLatin1String("id")) out.writeAttribute(key, prefix + value);
                else out.writeAttribute(a.qualifiedName().toString(), cleanStyle(value, prefix));
            }
            break;
        }
        case QXmlStreamReader::EndElement:
            out.writeEndElement();
            inStyle = false;
            --depth;
            if (flat && clear.size() > 1) clear.removeLast();
            break;
        case QXmlStreamReader::Characters:
            if (depth > 0) out.writeCharacters(inStyle ? cleanStyle(in.text().toString(), prefix) : in.text().toString());
            break;
        default: break;                  // comments, processing instructions and entities are dropped
        }
    }
    r.ok = !in.hasError() && !r.viewBox.isEmpty();
    if (!r.ok) r.content.clear();
    return r;
}

}  // namespace

CleanSvg cleanSvg(const QByteArray& data, const QString& prefix, bool whole) { return clean(data, prefix, whole, false); }
QByteArray vectorOnly(const QByteArray& data) { return clean(data, {}, true, true).content; }

}  // namespace wb::exporting
