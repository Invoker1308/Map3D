#include "OsmParser.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <cmath>

namespace {

Tags tagsOf(const QJsonObject &o)
{
    Tags t;
    const QJsonObject j = o.value(QLatin1String("tags")).toObject();
    for (auto it = j.begin(); it != j.end(); ++it) t.insert(it.key(), it.value().toString());
    return t;
}

struct LL { double lat, lon; };

std::vector<LL> geomLL(const QJsonArray &g)
{
    std::vector<LL> v;
    v.reserve(size_t(g.size()));
    for (const QJsonValue &p : g) {
        const QJsonObject o = p.toObject();
        if (o.isEmpty()) continue;
        v.push_back({ o.value(QLatin1String("lat")).toDouble(), o.value(QLatin1String("lon")).toDouble() });
    }
    return v;
}

bool sameLL(const LL &a, const LL &b) { return std::abs(a.lat - b.lat) < 1e-8 && std::abs(a.lon - b.lon) < 1e-8; }

Ring toLocal(const std::vector<LL> &pts, const Region &r, bool dropClosing)
{
    Ring out;
    out.reserve(pts.size());
    for (const LL &p : pts) {
        double x, z;
        r.toLocal(p.lat, p.lon, x, z);
        out.emplace_back(x, z);
    }
    if (dropClosing && out.size() > 1 && pts.size() > 1 && sameLL(pts.front(), pts.back())) out.pop_back();
    return out;
}

// ghép các way thành viên của multipolygon thành vòng kín
std::vector<std::vector<LL>> stitch(std::vector<std::vector<LL>> lines)
{
    std::vector<std::vector<LL>> rings;
    while (!lines.empty()) {
        std::vector<LL> ring = std::move(lines.back());
        lines.pop_back();
        int guard = 0;
        while (!ring.empty() && !sameLL(ring.front(), ring.back()) && guard++ < 100000) {
            bool found = false;
            for (size_t i = 0; i < lines.size(); ++i) {
                std::vector<LL> &l = lines[i];
                if (l.empty()) continue;
                if (sameLL(l.front(), ring.back())) {
                    ring.insert(ring.end(), l.begin() + 1, l.end());
                } else if (sameLL(l.back(), ring.back())) {
                    ring.insert(ring.end(), l.rbegin() + 1, l.rend());
                } else continue;
                lines.erase(lines.begin() + long(i));
                found = true;
                break;
            }
            if (!found) break;
        }
        if (ring.size() >= 4) rings.push_back(std::move(ring));
    }
    return rings;
}

const QSet<QString> &railTypes()
{
    static const QSet<QString> s = { "rail", "light_rail", "subway", "tram", "narrow_gauge", "monorail" };
    return s;
}
const QSet<QString> &waterwayTypes()
{
    static const QSet<QString> s = { "river", "stream", "canal", "drain", "ditch" };
    return s;
}

} // namespace

namespace osm {

QString overpassQuery(const Region &r)
{
    const QString bb = QString("%1,%2,%3,%4")
                           .arg(r.south(), 0, 'f', 6).arg(r.west(), 0, 'f', 6)
                           .arg(r.north(), 0, 'f', 6).arg(r.east(), 0, 'f', 6);
    return QString(
               "[out:json][timeout:180][maxsize:536870912];("
               "way[\"building\"](%1);relation[\"building\"][\"type\"=\"multipolygon\"](%1);"
               "way[\"building:part\"](%1);relation[\"building:part\"](%1);"
               "way[\"highway\"](%1);way[\"railway\"](%1);way[\"waterway\"](%1);"
               "way[\"natural\"](%1);relation[\"natural\"][\"type\"=\"multipolygon\"](%1);"
               "way[\"landuse\"](%1);relation[\"landuse\"][\"type\"=\"multipolygon\"](%1);"
               "way[\"leisure\"](%1);relation[\"leisure\"][\"type\"=\"multipolygon\"](%1);"
               "way[\"amenity\"](%1);node[\"natural\"=\"tree\"](%1);"
               ");out geom;")
        .arg(bb);
}

bool parse(const QByteArray &json, const Region &region, OsmData &out, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (doc.isNull()) {
        if (error)
            *error = QStringLiteral("Lỗi đọc dữ liệu OSM (%1 MB): %2. Nếu vùng quá lớn, hãy giảm bán kính.")
                         .arg(json.size() / 1048576).arg(pe.errorString());
        return false;
    }
    const QJsonArray elems = doc.object().value(QLatin1String("elements")).toArray();
    for (const QJsonValue &ev : elems) {
        const QJsonObject e = ev.toObject();
        const QString type = e.value(QLatin1String("type")).toString();
        const Tags tags = tagsOf(e);
        const qint64 id = qint64(e.value(QLatin1String("id")).toDouble());

        if (type == QLatin1String("node")) {
            if (tags.value("natural") == QLatin1String("tree")) {
                double x, z;
                region.toLocal(e.value("lat").toDouble(), e.value("lon").toDouble(), x, z);
                out.trees.emplace_back(x, z);
            }
            continue;
        }

        if (type == QLatin1String("way")) {
            const std::vector<LL> g = geomLL(e.value(QLatin1String("geometry")).toArray());
            if (g.size() < 2) continue;
            const bool closed = g.size() >= 4 && sameLL(g.front(), g.back());
            Feature f;
            f.id = id;
            f.tags = tags;
            if (tags.contains("building:part")) {
                if (!closed) continue;
                f.rings.push_back(toLocal(g, region, true));
                out.parts.push_back(std::move(f));
            } else if (tags.contains("building") && tags.value("building") != QLatin1String("no")) {
                if (!closed) continue;
                f.rings.push_back(toLocal(g, region, true));
                out.buildings.push_back(std::move(f));
            } else if (tags.contains("highway") && tags.value("area") != QLatin1String("yes")) {
                f.rings.push_back(toLocal(g, region, false));
                out.roads.push_back(std::move(f));
            } else if (railTypes().contains(tags.value("railway"))) {
                f.rings.push_back(toLocal(g, region, false));
                out.rails.push_back(std::move(f));
            } else if (waterwayTypes().contains(tags.value("waterway")) && !closed) {
                f.rings.push_back(toLocal(g, region, false));
                out.waterways.push_back(std::move(f));
            } else if (tags.value("natural") == QLatin1String("tree_row")) {
                f.rings.push_back(toLocal(g, region, false));
                out.treeRows.push_back(std::move(f));
            } else if (closed) {
                f.rings.push_back(toLocal(g, region, true));
                out.areas.push_back(std::move(f));
            }
            continue;
        }

        if (type == QLatin1String("relation")) {
            std::vector<std::vector<LL>> outerL, innerL;
            for (const QJsonValue &mv : e.value(QLatin1String("members")).toArray()) {
                const QJsonObject m = mv.toObject();
                if (m.value("type").toString() != QLatin1String("way")) continue;
                std::vector<LL> g = geomLL(m.value(QLatin1String("geometry")).toArray());
                if (g.size() < 2) continue;
                (m.value("role").toString() == QLatin1String("inner") ? innerL : outerL).push_back(std::move(g));
            }
            const auto outers = stitch(std::move(outerL));
            const auto inners = stitch(std::move(innerL));
            std::vector<Ring> innerRings;
            for (const auto &r : inners) innerRings.push_back(toLocal(r, region, true));
            for (const auto &o : outers) {
                Feature f;
                f.id = id;
                f.tags = tags;
                f.rings.push_back(toLocal(o, region, true));
                for (const Ring &ir : innerRings)
                    if (!ir.empty() && poly::pointInRing(ir[0], f.rings[0])) f.rings.push_back(ir);
                if (tags.contains("building:part")) out.parts.push_back(std::move(f));
                else if (tags.contains("building")) out.buildings.push_back(std::move(f));
                else out.areas.push_back(std::move(f));
            }
        }
    }
    return true;
}

} // namespace osm
