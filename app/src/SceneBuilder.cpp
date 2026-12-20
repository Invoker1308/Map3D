#include "SceneBuilder.h"
#include "OsmParser.h"
#include "Triangulate.h"
#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

namespace {

// =====================================================================  tiện ích
inline float rand01(uint64_t x)
{
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33;
    return float(x & 0xffffff) / float(0x1000000);
}

float parseNum(const QString &s, bool *ok)
{
    QString t = s.trimmed();
    t.replace(',', '.');
    int i = 0;
    while (i < t.size() && (t[i].isDigit() || t[i] == '.' || (i == 0 && t[i] == '-'))) ++i;
    return t.left(i).toFloat(ok);
}

QColor parseColour(const QString &s)
{
    if (s.isEmpty()) return QColor();
    QColor c(s.trimmed());
    if (!c.isValid()) c = QColor(s.toLower().remove('_').remove(' ').remove('-'));
    return c;
}

struct Grid {
    double x0 = 0, z0 = 0, size = 400;
    int n = 1;
    int cell(double x, double z) const
    {
        const int i = std::clamp(int((x - x0) / size), 0, n - 1);
        const int j = std::clamp(int((z - z0) / size), 0, n - 1);
        return j * n + i;
    }
};

inline QPointF norm2(const QPointF &p)
{
    const double l = std::hypot(p.x(), p.y());
    return l > 1e-12 ? p / l : QPointF(0, 0);
}

// =====================================================================  mặt đất (texture)
QImage noiseTile(QColor base, int amp, uint64_t seed)
{
    const int S = 64;
    QImage img(S, S, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            const float n = rand01(seed + uint64_t(y * S + x)) - 0.5f;
            const float b = rand01(seed * 7 + uint64_t((y / 4) * S + x / 4)) - 0.5f;   // vệt lớn hơn
            const int d = int((n * 0.6f + b * 0.8f) * amp);
            img.setPixelColor(x, y, QColor(std::clamp(base.red() + d, 0, 255),
                                           std::clamp(base.green() + d, 0, 255),
                                           std::clamp(base.blue() + d / 2, 0, 255)));
        }
    return img;
}

struct AreaStyle { QBrush brush; int order; bool outline = false; };

bool areaStyle(const Tags &t, AreaStyle &s)
{
    static const QBrush grass(noiseTile(QColor(0xa7, 0xbf, 0x7c), 26, 11));
    static const QBrush wood(noiseTile(QColor(0x86, 0xa6, 0x64), 34, 23));
    static const QBrush scrub(noiseTile(QColor(0x9d, 0xb3, 0x73), 30, 37));
    static const QBrush farm(noiseTile(QColor(0xd6, 0xda, 0xa8), 18, 41));
    static const QBrush sand(noiseTile(QColor(0xe8, 0xda, 0xae), 14, 53));
    const QString lu = t.value("landuse"), nat = t.value("natural"), le = t.value("leisure"), am = t.value("amenity");
    if (nat == "water" || lu == "reservoir" || lu == "basin" || t.value("waterway") == "riverbank" || le == "swimming_pool")
        { s = { QBrush(QColor(0x8c, 0xb2, 0xd6)), 6 }; return true; }
    if (nat == "wood" || lu == "forest") { s = { wood, 4 }; return true; }
    if (nat == "scrub" || nat == "heath") { s = { scrub, 3 }; return true; }
    if (le == "park" || le == "garden" || le == "golf_course" || lu == "grass" || lu == "meadow" || lu == "village_green" ||
        lu == "recreation_ground" || nat == "grassland")
        { s = { grass, 3 }; return true; }
    if (le == "pitch" || le == "stadium" || le == "track") { s = { QBrush(QColor(0x8e, 0xbd, 0x78)), 3, true }; return true; }
    if (nat == "beach" || nat == "sand") { s = { sand, 2 }; return true; }
    if (lu == "farmland" || lu == "orchard" || lu == "plant_nursery" || lu == "allotments" || nat == "wetland" || lu == "farmyard")
        { s = { farm, 1 }; return true; }
    if (lu == "cemetery") { s = { QBrush(QColor(0xb9, 0xc8, 0xa6)), 2 }; return true; }
    if (am == "parking" || t.value("highway") == "pedestrian" || am == "marketplace" || le == "playground")
        { s = { QBrush(QColor(0xcf, 0xcc, 0xd1)), 5 }; return true; }
    if (am == "school" || am == "university" || am == "college" || am == "hospital" || am == "kindergarten")
        { s = { QBrush(QColor(0xe6, 0xdf, 0xcd)), 0 }; return true; }
    if (lu == "residential") { s = { QBrush(QColor(0xe0, 0xdc, 0xd8)), 0 }; return true; }
    if (lu == "commercial" || lu == "retail") { s = { QBrush(QColor(0xe4, 0xd9, 0xd5)), 0 }; return true; }
    if (lu == "industrial" || lu == "railway" || lu == "port" || lu == "garages")
        { s = { QBrush(QColor(0xda, 0xd6, 0xdd)), 0 }; return true; }
    if (lu == "construction" || lu == "brownfield" || lu == "military") { s = { QBrush(QColor(0xdd, 0xd6, 0xc8)), 0 }; return true; }
    return false;
}

QPainterPath ringsPath(const std::vector<Ring> &rings, const std::function<QPointF(const QPointF &)> &P)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const Ring &r : rings) {
        if (r.size() < 3) continue;
        path.moveTo(P(r[0]));
        for (size_t i = 1; i < r.size(); ++i) path.lineTo(P(r[i]));
        path.closeSubpath();
    }
    return path;
}

QPainterPath linePath(const Ring &r, const std::function<QPointF(const QPointF &)> &P)
{
    QPainterPath path;
    if (r.empty()) return path;
    path.moveTo(P(r[0]));
    for (size_t i = 1; i < r.size(); ++i) path.lineTo(P(r[i]));
    return path;
}

// =====================================================================  đường: định nghĩa
struct RoadDef { int style = RS_RESIDENTIAL; float width = 7; bool sidewalk = false; bool oneway = false; };

bool roadDef(const Tags &t, RoadDef &d)
{
    QString hw = t.value("highway");
    const bool link = hw.endsWith("_link");
    if (link) hw.chop(5);
    if (hw == "motorway") d = { RS_MOTORWAY, 20, false };
    else if (hw == "trunk") d = { RS_MOTORWAY, 16, true };
    else if (hw == "primary") d = { RS_PRIMARY, 14, true };
    else if (hw == "secondary") d = { RS_SECONDARY, 11, true };
    else if (hw == "tertiary") d = { RS_SECONDARY, 9, true };
    else if (hw == "residential" || hw == "unclassified" || hw == "living_street" || hw == "road") d = { RS_RESIDENTIAL, 7, true };
    else if (hw == "service") d = { RS_SERVICE, t.value("service") == "parking_aisle" ? 4.f : 4.5f, false };
    else if (hw == "pedestrian") d = { RS_PEDESTRIAN, 6, false };
    else if (hw == "footway" || hw == "path" || hw == "bridleway" || hw == "corridor") d = { RS_FOOTWAY, 2, false };
    else if (hw == "cycleway") d = { RS_CYCLEWAY, 2.2f, false };
    else if (hw == "steps") d = { RS_STEPS, 2.5f, false };
    else if (hw == "track") d = { RS_TRACK, 3.5f, false };
    else return false;
    if (link) { d.width *= 0.55f; d.sidewalk = false; }
    bool ok = false;
    const float lanes = parseNum(t.value("lanes"), &ok);
    if (ok && lanes > 0 && lanes < 12 && d.style <= RS_SERVICE) d.width = std::max(d.width, lanes * 3.3f);
    const float w = parseNum(t.value("width"), &ok);
    if (ok && w >= 1 && w <= 60) d.width = w;
    const QString sw = t.value("sidewalk");
    if (sw == "no" || sw == "none" || sw == "separate") d.sidewalk = false;
    d.oneway = t.value("oneway") == "yes" || t.value("oneway") == "1" || link || hw == "motorway";
    return true;
}

// =====================================================================  dựng cảnh
class Builder {
public:
    Builder(const BuildInput &in, SceneData &sd) : in(in), sd(sd), T(sd.terrain), R(sd.region) {}
    void run();

private:
    const BuildInput &in;
    SceneData &sd;
    const Terrain &T;
    const Region &R;
    OsmData osm;
    bool haveOsm = false;
    Grid cellGrid;

    void buildTerrain();
    void paintGround();
    void buildBuildings();
    void buildRoads();
    void buildTrees();
    void buildLabels();

    // ---- nhà
    struct Bld {
        const Feature *f = nullptr;
        bool isPart = false;
        Ring outer;
        std::vector<Ring> holes;
        QPointF c;
        double area = 0;
        float seed = 0;
        int dens = 0;
    };
    std::vector<Bld> blds;
    std::vector<std::vector<int>> bldGrid;   // lưới 60 m → chỉ số nhà, để loại cây mọc trong nhà
    Grid bGrid;
    void emitBuilding(const Bld &b);

    // ---- đường
    void ribbon(const Ring &line, float width, int style, float yOff, float lift, bool caps);
};

void Builder::run()
{
    sd.terrain.build(R, in.dem);
    if (!in.osmJson.isEmpty()) {
        QString err;
        haveOsm = osm::parse(in.osmJson, R, osm, &err);
        if (!haveOsm) sd.warning = err;
    }
    const double W = R.W;
    cellGrid.x0 = R.minX(); cellGrid.z0 = R.minZ(); cellGrid.size = sd.cellSize;
    cellGrid.n = std::max(1, int(std::ceil(W / sd.cellSize)));
    sd.cellsPerSide = cellGrid.n;
    sd.cells.resize(size_t(cellGrid.n) * cellGrid.n);
    for (int j = 0; j < cellGrid.n; ++j)
        for (int i = 0; i < cellGrid.n; ++i) {
            Cell &c = sd.cells[size_t(j * cellGrid.n + i)];
            c.minX = float(cellGrid.x0 + i * cellGrid.size); c.maxX = c.minX + float(cellGrid.size);
            c.minZ = float(cellGrid.z0 + j * cellGrid.size); c.maxZ = c.minZ + float(cellGrid.size);
            c.minH = 1e9f; c.maxH = -1e9f;
            for (int sj = 0; sj <= 8; ++sj)
                for (int si = 0; si <= 8; ++si) {
                    const float h = T.at(c.minX + (c.maxX - c.minX) * si / 8.f, c.minZ + (c.maxZ - c.minZ) * sj / 8.f);
                    c.minH = std::min(c.minH, h); c.maxH = std::max(c.maxH, h);
                }
        }

    buildTerrain();
    if (haveOsm) {
        buildBuildings();
        buildRoads();
        buildTrees();
        buildLabels();
    }
    paintGround();
}

// ---------------------------------------------------------------------  địa hình
void Builder::buildTerrain()
{
    const double W = R.W;
    const int C = std::clamp(int(std::round(W / 450.0)), 4, 32);
    const double cs = W / C;
    static const int RES[4] = { 32, 16, 8, 4 };
    const float SKIRT = 25.f;
    sd.chunksPerSide = C;
    sd.chunkSize = float(cs);
    sd.chunks.resize(size_t(C) * C);
    for (int cy = 0; cy < C; ++cy)
        for (int cx = 0; cx < C; ++cx) {
            TerrainChunk &ch = sd.chunks[size_t(cy * C + cx)];
            const double x0 = R.minX() + cx * cs, z0 = R.minZ() + cy * cs;
            ch.minX = float(x0); ch.maxX = float(x0 + cs); ch.minZ = float(z0); ch.maxZ = float(z0 + cs);
            ch.minH = 1e9f; ch.maxH = -1e9f;
            for (int l = 0; l < 4; ++l) {
                const int r = RES[l], row = r + 1;
                auto &V = ch.verts[l];
                auto &I = ch.idx[l];
                V.reserve(size_t(row * row + 4 * row));
                for (int j = 0; j <= r; ++j)
                    for (int i = 0; i <= r; ++i) {
                        const double x = x0 + cs * i / r, z = z0 + cs * j / r;
                        const float h = T.at(x, z);
                        float gx, gz;
                        T.gradient(x, z, gx, gz);
                        V.push_back({ float(x), float(z), h, gx, gz, float(R.u(x)), float(R.v(z)) });
                        ch.minH = std::min(ch.minH, h); ch.maxH = std::max(ch.maxH, h);
                    }
                for (int j = 0; j < r; ++j)
                    for (int i = 0; i < r; ++i) {
                        const uint32_t a = uint32_t(j * row + i), b = a + 1, c = a + uint32_t(row), d = c + 1;
                        I.insert(I.end(), { a, c, b, c, d, b });
                    }
                // skirt 4 cạnh che khe nứt giữa các chunk khác LOD
                std::vector<uint32_t> edges[4];
                for (int t = 0; t <= r; ++t) {
                    edges[0].push_back(uint32_t(t));
                    edges[1].push_back(uint32_t(r * row + t));
                    edges[2].push_back(uint32_t(t * row));
                    edges[3].push_back(uint32_t(t * row + r));
                }
                for (auto &e : edges) {
                    std::vector<uint32_t> low;
                    for (uint32_t id : e) {
                        TerrainVert v = V[id];
                        v.h -= SKIRT;
                        V.push_back(v);
                        low.push_back(uint32_t(V.size() - 1));
                    }
                    for (int t = 0; t < r; ++t) I.insert(I.end(), { e[t], low[t], e[t + 1], low[t], low[t + 1], e[t + 1] });
                }
            }
        }
}

// ---------------------------------------------------------------------  texture mặt đất
void Builder::paintGround()
{
    // ~0.6 m/pixel là đủ nét; vùng nhỏ không cần texture 8192
    int Tsz = 1024;
    while (Tsz < in.texSize && R.W / Tsz > 0.6) Tsz *= 2;
    QImage img(Tsz, Tsz, QImage::Format_RGBA8888_Premultiplied);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double k = Tsz / R.W;
    const double mx = R.minX(), mz = R.minZ();
    const auto P = [&](const QPointF &q) { return QPointF((q.x() - mx) * k, (q.y() - mz) * k); };

    if (!in.imagery.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(QRectF(0, 0, Tsz, Tsz), in.imagery);
    } else {
        p.fillRect(img.rect(), QColor(0xe6, 0xe3, 0xdf));
        // biển: từ dữ liệu độ cao gốc < 0
        if (!T.sea.empty()) {
            QImage seaImg(T.S, T.S, QImage::Format_ARGB32_Premultiplied);
            seaImg.fill(Qt::transparent);
            const QRgb water = qRgb(0x8c, 0xb2, 0xd6);
            bool any = false;
            for (int y = 0; y < T.S; ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(seaImg.scanLine(y));
                for (int x = 0; x < T.S; ++x)
                    if (T.sea[size_t(y) * T.S + x]) { line[x] = water; any = true; }
            }
            if (any) {
                p.setRenderHint(QPainter::SmoothPixmapTransform, true);
                p.drawImage(QRectF(0, 0, Tsz, Tsz), seaImg);
            }
        }
        if (haveOsm) {
            std::vector<std::pair<AreaStyle, const Feature *>> areas;
            for (const Feature &f : osm.areas) {
                AreaStyle s;
                if (areaStyle(f.tags, s)) areas.push_back({ s, &f });
            }
            std::stable_sort(areas.begin(), areas.end(), [](const auto &a, const auto &b) { return a.first.order < b.first.order; });
            p.setPen(Qt::NoPen);
            for (const auto &a : areas) {
                const QPainterPath path = ringsPath(a.second->rings, P);
                p.setBrush(a.first.brush);
                p.drawPath(path);
                if (a.first.outline) {
                    p.setPen(QPen(QColor(255, 255, 255, 200), std::max(1.0, 0.15 * k)));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(path);
                    p.setPen(Qt::NoPen);
                }
            }
            // sông, kênh
            p.setBrush(Qt::NoBrush);
            for (const Feature &f : osm.waterways) {
                const QString w = f.tags.value("waterway");
                const double wm = w == "river" ? 22 : w == "canal" ? 10 : w == "stream" ? 4 : 2;
                p.setPen(QPen(QColor(0x8c, 0xb2, 0xd6), std::max(1.0, wm * k), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPath(linePath(f.rings[0], P));
            }
            // đường vẽ phẳng (nhìn từ xa, khi đường 3D đã bị cull theo khoảng cách)
            const RoadStyleDef *st = roadStyles();
            for (int pass = 0; pass < 2; ++pass)
                for (const Feature &f : osm.roads) {
                    RoadDef d;
                    if (!roadDef(f.tags, d)) continue;
                    if (f.tags.contains("tunnel") && f.tags.value("tunnel") != "no") continue;
                    const bool minor = d.style >= RS_PEDESTRIAN;
                    if ((pass == 0) != minor) continue;   // đường nhỏ vẽ trước, đường lớn đè lên
                    const double w = (d.width + (d.sidewalk ? 4.4 : 0)) * k;
                    if (d.sidewalk) {
                        p.setPen(QPen(QColor(st[RS_SIDEWALK].color), std::max(1.0, w), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                        p.drawPath(linePath(f.rings[0], P));
                    }
                    p.setPen(QPen(QColor(st[d.style].color), std::max(1.0, d.width * k), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.drawPath(linePath(f.rings[0], P));
                }
            // chân nhà: vệt tối nhẹ (giả ambient occlusion dưới chân tường)
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xa9, 0xa5, 0xa8));
            for (const Feature &f : osm.buildings) p.drawPath(ringsPath(f.rings, P));
        }
    }
    p.end();
    // ảnh phủ kín (alpha = 255) nên premultiplied trùng byte với RGBA thường → upload thẳng, khỏi copy 256 MB
    sd.ground = img;
}

// ---------------------------------------------------------------------  nhà
float estimateHeight(const QString &type, double area, int dens, float seed, bool &plain, QString &roofShape)
{
    static const QSet<QString> tiny = { "garage", "garages", "shed", "roof", "hut", "kiosk", "carport", "toilets", "cabin", "bunker", "container" };
    static const QSet<QString> industrial = { "industrial", "warehouse", "factory", "manufacture", "hangar", "barn", "greenhouse" };
    static const QSet<QString> tall = { "apartments", "dormitory", "hotel", "office", "commercial", "hospital", "university",
                                        "college", "school", "public", "government", "civic", "retail", "train_station" };
    static const QSet<QString> worship = { "temple", "pagoda", "church", "cathedral", "chapel", "shrine", "religious", "mosque" };
    int floors;
    if (tiny.contains(type)) { plain = true; return 3.2f; }
    if (industrial.contains(type)) { plain = true; return 8.f + seed * 5.f; }
    if (worship.contains(type)) { plain = true; if (roofShape.isEmpty()) roofShape = "hipped"; return 6.f + seed * 4.f; }
    if (tall.contains(type)) floors = area > 800 ? 4 + int(seed * 4) : 3 + int(seed * 3);
    else if (area < 30) floors = 1;
    else if (area > 1500) { plain = true; return 8.f + seed * 5.f; }          // nhà xưởng, kho
    else if (area > 400) floors = 2 + int(seed * 3);
    else if (dens >= 35) floors = area < 120 ? 3 + int(seed * 3) : 3 + int(seed * 2);   // nhà ống khu đông
    else floors = 1 + int(seed * 2);
    return 0.6f + floors * 3.3f;
}

QString normalizeShape(const QString &s)
{
    const QString v = s.toLower();
    if (v == "gabled" || v == "pitched" || v == "saltbox" || v == "round" || v == "gambrel") return "gabled";
    if (v == "hipped" || v == "hip" || v == "half-hipped" || v == "half_hipped" || v == "mansard" || v == "side_hipped") return "hipped";
    if (v == "pyramidal" || v == "pyramid" || v == "cone" || v == "conical") return "pyramidal";
    if (v == "dome") return "dome";
    if (v == "onion") return "onion";
    if (v == "skillion" || v == "lean_to" || v == "monopitch") return "skillion";
    return QString();   // flat / không rõ
}

QColor defaultWall(const QString &type, float seed)
{
    static const QColor res[] = { QColor(0xee, 0xe9, 0xe0), QColor(0xe9, 0xe1, 0xd3), QColor(0xf2, 0xee, 0xe7),
                                  QColor(0xe4, 0xdf, 0xd9), QColor(0xef, 0xe5, 0xd2), QColor(0xe7, 0xe4, 0xe6) };
    if (type == "industrial" || type == "warehouse" || type == "factory") return QColor(0xd6, 0xd5, 0xd2);
    if (type == "office" || type == "commercial" || type == "hotel") return QColor(0xdc, 0xe1, 0xe7);
    if (type == "temple" || type == "pagoda" || type == "shrine") return QColor(0xf0, 0xd6, 0xa4);
    return res[int(seed * 5.999f)];
}

QColor defaultRoof(bool pitched, const QColor &wall, float seed)
{
    if (pitched) {
        static const QColor tiles[] = { QColor(0xb2, 0x58, 0x3f), QColor(0x9e, 0x4c, 0x3a), QColor(0xa8, 0x6a, 0x4e), QColor(0x7b, 0x82, 0x8c) };
        return tiles[int(seed * 3.999f)];
    }
    const int g = (wall.red() + wall.green() + wall.blue()) / 3;
    return QColor(std::clamp(g - 38, 0, 255), std::clamp(g - 40, 0, 255), std::clamp(g - 34, 0, 255));
}

struct Emitter {
    std::vector<BuildingVert> *out;
    float base;
    void vert(const QVector3D &p, const QVector3D &n, const QColor &c, int kind, float wu, float wv)
    {
        BuildingVert v;
        v.x = p.x(); v.y = p.y(); v.z = p.z();
        v.baseH = base;
        v.nx = int8_t(std::lround(n.x() * 127)); v.ny = int8_t(std::lround(n.y() * 127)); v.nz = int8_t(std::lround(n.z() * 127));
        v.pad = 0;
        v.r = uint8_t(c.red()); v.g = uint8_t(c.green()); v.b = uint8_t(c.blue()); v.kind = uint8_t(kind);
        v.wu = wu; v.wv = wv;
        out->push_back(v);
    }
    // mặt phẳng nghiêng/mái: pháp tuyến tự tính, luôn hướng lên
    void roofTri(QVector3D a, QVector3D b, QVector3D c, const QColor &col, int kind = 0)
    {
        QVector3D n = QVector3D::crossProduct(b - a, c - a);
        if (n.lengthSquared() < 1e-12f) return;
        n.normalize();
        if (n.y() < 0) n = -n;
        vert(a, n, col, kind, 0, a.y()); vert(b, n, col, kind, 0, b.y()); vert(c, n, col, kind, 0, c.y());
    }
    void roofQuad(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d, const QColor &col)
    {
        roofTri(a, b, c, col); roofTri(a, c, d, col);
    }
    // mặt tường đứng từ y0 tới y1 theo cạnh a→b (vòng CCW ⇒ pháp tuyến hướng ra ngoài)
    void wall(const QPointF &a, const QPointF &b, float y0, float y1, float u0, const QColor &col, int kind)
    {
        const QPointF d = b - a;
        const float len = float(std::hypot(d.x(), d.y()));
        if (len < 0.01f) return;
        const QVector3D n(float(d.y() / len), 0.f, float(-d.x() / len));
        const QVector3D A(float(a.x()), y0, float(a.y())), B(float(b.x()), y0, float(b.y()));
        const QVector3D C(float(b.x()), y1, float(b.y())), D(float(a.x()), y1, float(a.y()));
        vert(A, n, col, kind, u0, y0); vert(B, n, col, kind, u0 + len, y0); vert(C, n, col, kind, u0 + len, y1);
        vert(A, n, col, kind, u0, y0); vert(C, n, col, kind, u0 + len, y1); vert(D, n, col, kind, u0, y1);
    }
    // tam giác đứng (đầu hồi)
    void gable(const QVector3D &a, const QVector3D &b, const QVector3D &top, const QColor &col)
    {
        QVector3D n = QVector3D::crossProduct(b - a, top - a);
        if (n.lengthSquared() < 1e-12f) return;
        n.setY(0);
        n.normalize();
        const QVector3D mid = (a + b) * 0.5f;
        // pháp tuyến phải hướng ra khỏi tâm mái (đỉnh nằm phía trong)
        const QVector3D inward(top.x() - mid.x(), 0, top.z() - mid.z());
        if (QVector3D::dotProduct(n, inward) > 0) n = -n;
        vert(a, n, col, 2, 0, a.y()); vert(b, n, col, 2, 0, b.y()); vert(top, n, col, 2, 0, top.y());
    }
};

void Builder::emitBuilding(const Bld &b)
{
    const Tags &t = b.f->tags;
    bool ok = false;
    const QString type = t.value(b.isPart ? "building:part" : "building");
    QString shape = normalizeShape(t.value("roof:shape"));

    float minH = 0;
    if (t.contains("min_height")) { minH = parseNum(t.value("min_height"), &ok); if (!ok) minH = 0; }
    else if (t.contains("building:min_level")) { const float ml = parseNum(t.value("building:min_level"), &ok); if (ok) minH = ml * 3.2f; }

    QPointF rc[4];
    double rl = 0, rs = 0;
    const bool rectOk = poly::minAreaRect(b.outer, rc, rl, rs);
    const double rectness = rectOk ? std::abs(b.area) / std::max(rl * rs, 1e-6) : 0;

    float roofH = -1, wallTop = -1, total = -1;
    bool real = false, plain = false;
    { const float v = parseNum(t.value("height"), &ok); if (ok && v > 0) { total = v; real = true; } }
    float levels = -1;
    { const float v = parseNum(t.value("building:levels"), &ok); if (ok && v > 0) levels = v; }
    { const float v = parseNum(t.value("roof:height"), &ok); if (ok && v >= 0) roofH = v; }
    if (roofH < 0) { const float v = parseNum(t.value("roof:levels"), &ok); if (ok && v >= 0) roofH = v * 2.8f; }

    if (total <= 0 && levels <= 0 && !b.isPart) {
        const float est = estimateHeight(type, std::abs(b.area), b.dens, b.seed, plain, shape);
        wallTop = est;
    }
    const bool pitched = !shape.isEmpty();
    const float defRoof = shape == "dome" || shape == "onion" ? float(std::min(rs * 0.5, 15.0))
                                                               : float(std::clamp(rs * 0.35, 1.2, 8.0));
    if (roofH < 0) roofH = pitched ? defRoof : 0.f;
    if (total > 0) wallTop = std::max(total - roofH, minH + 0.5f);
    else if (levels > 0) { wallTop = levels * 3.2f; real = true; }
    else if (wallTop < 0) wallTop = minH + 3.2f;
    if (wallTop < minH + 0.3f) wallTop = minH + 0.3f;
    if (real) sd.nRealHeight++;

    const float seed = b.seed;
    QColor wallC = parseColour(t.value("building:colour", t.value("colour")));
    if (!wallC.isValid()) wallC = defaultWall(type, seed);
    QColor roofC = parseColour(t.value("roof:colour"));
    if (!roofC.isValid()) roofC = defaultRoof(pitched, wallC, rand01(uint64_t(b.f->id) * 31 + 7));
    if (wallTop - minH < 2.6f) plain = true;
    const int wallKind = plain ? 2 : 1;

    // mái cần hình chữ nhật: nếu footprint không đủ "vuông vức" thì hạ cấp
    const bool rectRoof = shape == "gabled" || shape == "hipped" || shape == "skillion";
    if (rectRoof && (!rectOk || rectness < 0.75)) shape = rectness > 0.6 ? "pyramidal" : QString();

    Cell &cell = sd.cells[size_t(cellGrid.cell(b.c.x(), b.c.y()))];
    float base = 1e9f;
    for (const QPointF &p : b.outer) base = std::min(base, T.at(p.x(), p.y()));
    Emitter E{ &cell.bverts, base };
    const float y0 = minH > 0 ? minH : -4.f;   // chân tường chìm xuống đất để không hở trên dốc

    const bool useRect = (shape == "gabled" || shape == "hipped" || shape == "skillion");
    Ring outer = b.outer;
    if (useRect) {
        QPointF c[4] = { rc[0], rc[1], rc[2], rc[3] };
        if (poly::signedArea(Ring(c, c + 4)) < 0) { std::swap(c[0], c[1]); std::swap(c[2], c[3]); }
        if (t.value("roof:orientation") == "across") { const QPointF c0 = c[0]; c[0] = c[1]; c[1] = c[2]; c[2] = c[3]; c[3] = c0; }
        outer.assign(c, c + 4);
    }

    // ---- tường
    auto walls = [&](const Ring &ring) {
        float u = 0;
        for (size_t i = 0; i < ring.size(); ++i) {
            const QPointF &a = ring[i], &c = ring[(i + 1) % ring.size()];
            E.wall(a, c, y0, wallTop, u, wallC, wallKind);
            u += float(std::hypot(c.x() - a.x(), c.y() - a.y()));
        }
    };
    walls(outer);
    if (!useRect) for (const Ring &h : b.holes) walls(h);

    // ---- mái
    const auto V3 = [](const QPointF &p, float y) { return QVector3D(float(p.x()), y, float(p.y())); };
    const float top = wallTop, rh = std::max(roofH, 0.f);
    if (shape == "gabled" || shape == "hipped") {
        const QPointF m30 = (outer[3] + outer[0]) * 0.5, m12 = (outer[1] + outer[2]) * 0.5;
        QPointF r30 = m30, r12 = m12;
        const double L = std::hypot(outer[1].x() - outer[0].x(), outer[1].y() - outer[0].y());
        const double S = std::hypot(outer[2].x() - outer[1].x(), outer[2].y() - outer[1].y());
        if (shape == "hipped") {
            const QPointF e = norm2(outer[1] - outer[0]);
            const double inset = std::min(S * 0.5, L * 0.5 - 0.01);
            r30 = m30 + e * inset; r12 = m12 - e * inset;
        }
        const QVector3D R30 = V3(r30, top + rh), R12 = V3(r12, top + rh);
        E.roofQuad(V3(outer[0], top), V3(outer[1], top), R12, R30, roofC);
        E.roofQuad(V3(outer[2], top), V3(outer[3], top), R30, R12, roofC);
        if (shape == "gabled") {
            E.gable(V3(outer[1], top), V3(outer[2], top), R12, wallC);
            E.gable(V3(outer[3], top), V3(outer[0], top), R30, wallC);
        } else {
            E.roofTri(V3(outer[1], top), V3(outer[2], top), R12, roofC);
            E.roofTri(V3(outer[3], top), V3(outer[0], top), R30, roofC);
        }
    } else if (shape == "skillion") {
        // cạnh c0-c1 thấp, cạnh c2-c3 cao
        const QVector3D a = V3(outer[0], top), bb = V3(outer[1], top);
        const QVector3D c = V3(outer[2], top + rh), d = V3(outer[3], top + rh);
        E.roofQuad(a, bb, c, d, roofC);
        E.gable(V3(outer[1], top), V3(outer[2], top), c, wallC);
        E.gable(V3(outer[3], top), V3(outer[0], top), d, wallC);
        E.wall(outer[2], outer[3], top, top + rh, 0, wallC, 2);
    } else if (shape == "pyramidal") {
        const QVector3D apex = V3(poly::centroid(outer), top + rh);
        for (size_t i = 0; i < outer.size(); ++i) E.roofTri(V3(outer[i], top), V3(outer[(i + 1) % outer.size()], top), apex, roofC);
    } else if (shape == "dome" || shape == "onion") {
        const QPointF c = poly::centroid(outer);
        const int K = shape == "onion" ? 8 : 6;
        const float H = shape == "onion" ? rh * 1.4f : rh;
        std::vector<std::vector<QVector3D>> rings(size_t(K + 1));
        for (int k = 0; k <= K; ++k) {
            const double tt = double(k) / K;
            double s = std::cos(tt * geo::PI / 2);
            if (shape == "onion") s *= 1.0 + 0.45 * std::sin(tt * geo::PI);
            const float y = top + H * float(shape == "onion" ? tt : std::sin(tt * geo::PI / 2));
            for (const QPointF &p : outer) rings[size_t(k)].push_back(V3(c + (p - c) * s, y));
        }
        for (int k = 0; k < K; ++k)
            for (size_t i = 0; i < outer.size(); ++i) {
                const size_t j = (i + 1) % outer.size();
                E.roofQuad(rings[size_t(k)][i], rings[size_t(k)][j], rings[size_t(k + 1)][j], rings[size_t(k + 1)][i], roofC);
            }
    } else {
        // mái bằng (kể cả sân trong)
        std::vector<Ring> rr{ outer };
        for (const Ring &h : b.holes) rr.push_back(h);
        const std::vector<QPointF> tris = poly::triangulate(rr);
        const QVector3D up(0, 1, 0);
        for (const QPointF &p : tris) E.vert(V3(p, top), up, roofC, 0, 0, top);
    }

    cell.maxBase = std::max(cell.maxBase, base);
    cell.maxRel = std::max(cell.maxRel, top + rh * 1.5f);
    sd.nBuildings++;
}

void Builder::buildBuildings()
{
    auto collect = [&](const std::vector<Feature> &src, bool isPart) {
        for (const Feature &f : src) {
            if (f.rings.empty() || f.rings[0].size() < 3) continue;
            Bld b;
            b.f = &f;
            b.isPart = isPart;
            b.outer = f.rings[0];
            if (poly::signedArea(b.outer) < 0) std::reverse(b.outer.begin(), b.outer.end());
            for (size_t i = 1; i < f.rings.size(); ++i) {
                Ring h = f.rings[i];
                if (h.size() < 3) continue;
                if (poly::signedArea(h) > 0) std::reverse(h.begin(), h.end());
                b.holes.push_back(std::move(h));
            }
            b.area = poly::signedArea(b.outer);
            b.c = poly::centroid(b.outer);
            if (b.c.x() < R.minX() || b.c.y() < R.minZ() || b.c.x() > R.minX() + R.W || b.c.y() > R.minZ() + R.W) continue;
            b.seed = rand01(uint64_t(f.id) * 2654435761ULL + (isPart ? 99 : 0));
            blds.push_back(std::move(b));
        }
    };
    collect(osm.parts, true);
    const size_t nParts = blds.size();
    collect(osm.buildings, false);

    // Simple 3D Buildings: nhà có building:part bên trong thì chỉ vẽ các part
    Grid pg; pg.x0 = R.minX(); pg.z0 = R.minZ(); pg.size = 50; pg.n = std::max(1, int(std::ceil(R.W / 50)));
    std::vector<std::vector<int>> partGrid(size_t(pg.n) * pg.n);
    for (size_t i = 0; i < nParts; ++i) partGrid[size_t(pg.cell(blds[i].c.x(), blds[i].c.y()))].push_back(int(i));
    std::vector<char> skip(blds.size(), 0);
    if (nParts > 0)
        for (size_t i = nParts; i < blds.size(); ++i) {
            const Bld &b = blds[i];
            double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
            for (const QPointF &p : b.outer) { x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x()); z0 = std::min(z0, p.y()); z1 = std::max(z1, p.y()); }
            for (double z = z0; z <= z1 + pg.size && !skip[i]; z += pg.size)
                for (double x = x0; x <= x1 + pg.size && !skip[i]; x += pg.size)
                    for (int pi : partGrid[size_t(pg.cell(std::min(x, x1), std::min(z, z1)))])
                        if (poly::pointInRing(blds[size_t(pi)].c, b.outer)) { skip[i] = 1; break; }
        }

    // mật độ nhà trong bán kính 100 m (để ước lượng chiều cao)
    Grid dg; dg.x0 = R.minX(); dg.z0 = R.minZ(); dg.size = 100; dg.n = std::max(1, int(std::ceil(R.W / 100)));
    std::vector<std::vector<int>> dgrid(size_t(dg.n) * dg.n);
    for (size_t i = nParts; i < blds.size(); ++i) dgrid[size_t(dg.cell(blds[i].c.x(), blds[i].c.y()))].push_back(int(i));
    for (size_t i = nParts; i < blds.size(); ++i) {
        Bld &b = blds[i];
        const int ci = int((b.c.x() - dg.x0) / dg.size), cj = int((b.c.y() - dg.z0) / dg.size);
        int n = 0;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                const int x = ci + di, z = cj + dj;
                if (x < 0 || z < 0 || x >= dg.n || z >= dg.n) continue;
                for (int o : dgrid[size_t(z * dg.n + x)]) {
                    const QPointF d = blds[size_t(o)].c - b.c;
                    if (d.x() * d.x() + d.y() * d.y() < 100.0 * 100.0) ++n;
                }
            }
        b.dens = n;
    }

    // lưới 60 m dùng để loại cây mọc trong nhà
    bGrid.x0 = R.minX(); bGrid.z0 = R.minZ(); bGrid.size = 60; bGrid.n = std::max(1, int(std::ceil(R.W / 60)));
    bldGrid.assign(size_t(bGrid.n) * bGrid.n, {});
    for (size_t i = 0; i < blds.size(); ++i) {
        if (skip[i]) continue;
        emitBuilding(blds[i]);
        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (const QPointF &p : blds[i].outer) { x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x()); z0 = std::min(z0, p.y()); z1 = std::max(z1, p.y()); }
        const int i0 = std::clamp(int((x0 - bGrid.x0) / bGrid.size), 0, bGrid.n - 1), i1 = std::clamp(int((x1 - bGrid.x0) / bGrid.size), 0, bGrid.n - 1);
        const int j0 = std::clamp(int((z0 - bGrid.z0) / bGrid.size), 0, bGrid.n - 1), j1 = std::clamp(int((z1 - bGrid.z0) / bGrid.size), 0, bGrid.n - 1);
        for (int j = j0; j <= j1; ++j)
            for (int ii = i0; ii <= i1; ++ii) bldGrid[size_t(j * bGrid.n + ii)].push_back(int(i));
    }
}

// ---------------------------------------------------------------------  đường 3D
void Builder::ribbon(const Ring &line, float width, int style, float yOff, float lift, bool caps)
{
    if (line.size() < 2) return;
    // chia nhỏ đoạn ≤ 8 m để bám địa hình
    std::vector<QPointF> p;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const QPointF a = line[i], b = line[i + 1];
        const double len = std::hypot(b.x() - a.x(), b.y() - a.y());
        const int n = std::max(1, int(std::ceil(len / 8.0)));
        for (int k = 0; k < n; ++k) p.push_back(a + (b - a) * (double(k) / n));
    }
    p.push_back(line.back());
    std::vector<QPointF> q;
    for (const QPointF &x : p) if (q.empty() || std::hypot(x.x() - q.back().x(), x.y() - q.back().y()) > 0.05) q.push_back(x);
    if (q.size() < 2) return;
    const size_t n = q.size();
    std::vector<double> dist(n, 0.0);
    for (size_t i = 1; i < n; ++i) dist[i] = dist[i - 1] + std::hypot(q[i].x() - q[i - 1].x(), q[i].y() - q[i - 1].y());
    const double total = dist.back();
    const float hw = width * 0.5f;

    std::vector<QPointF> L(n), Rr(n);
    for (size_t i = 0; i < n; ++i) {
        QPointF dirIn = i > 0 ? norm2(q[i] - q[i - 1]) : norm2(q[1] - q[0]);
        QPointF dirOut = i + 1 < n ? norm2(q[i + 1] - q[i]) : dirIn;
        QPointF tng = norm2(dirIn + dirOut);
        if (tng.isNull()) tng = dirOut;
        const QPointF nrm(-tng.y(), tng.x());
        const QPointF nOut(-dirOut.y(), dirOut.x());
        double s = 1.0 / std::max(0.5, nrm.x() * nOut.x() + nrm.y() * nOut.y());   // miter, giới hạn ×2
        L[i] = q[i] + nrm * (hw * s);
        Rr[i] = q[i] - nrm * (hw * s);
    }
    const bool bridge = lift > 0.f;
    const float h0 = T.at(q.front().x(), q.front().y()), h1 = T.at(q.back().x(), q.back().y());
    const double ramp = std::min(40.0, total * 0.3);
    auto heightAt = [&](const QPointF &pt, double d) { return bridge ? float(h0 + (h1 - h0) * (d / std::max(total, 1e-6))) : T.at(pt.x(), pt.y()); };
    auto liftAt = [&](double d) { return bridge ? lift * float(std::clamp(std::min(d, total - d) / std::max(ramp, 1e-6), 0.0, 1.0)) : 0.f; };
    const float st = float(style);
    auto V = [&](const QPointF &pt, double d, float across) {
        return RoadVert{ float(pt.x()), float(pt.y()), heightAt(pt, d), yOff + liftAt(d), float(d), across, st };
    };
    for (size_t i = 0; i + 1 < n; ++i) {
        const QPointF mid = (q[i] + q[i + 1]) * 0.5;
        auto &out = sd.cells[size_t(cellGrid.cell(mid.x(), mid.y()))].rverts;
        const RoadVert a = V(L[i], dist[i], 1.f), b = V(Rr[i], dist[i], -1.f);
        const RoadVert c = V(L[i + 1], dist[i + 1], 1.f), d = V(Rr[i + 1], dist[i + 1], -1.f);
        out.insert(out.end(), { a, b, c, b, d, c });
    }
    if (caps && !bridge) {
        // nắp tròn ở hai đầu để lấp khe tại nút giao
        for (int e = 0; e < 2; ++e) {
            const QPointF c = e == 0 ? q.front() : q.back();
            auto &out = sd.cells[size_t(cellGrid.cell(c.x(), c.y()))].rverts;
            const int SEG = 8;
            for (int k = 0; k < SEG; ++k) {
                const double a0 = 2 * geo::PI * k / SEG, a1 = 2 * geo::PI * (k + 1) / SEG;
                const QPointF p0 = c + QPointF(std::cos(a0), std::sin(a0)) * hw, p1 = c + QPointF(std::cos(a1), std::sin(a1)) * hw;
                out.push_back(RoadVert{ float(c.x()), float(c.y()), T.at(c.x(), c.y()), yOff, -100.f, 0.5f, st });
                out.push_back(RoadVert{ float(p0.x()), float(p0.y()), T.at(p0.x(), p0.y()), yOff, -100.f, 0.5f, st });
                out.push_back(RoadVert{ float(p1.x()), float(p1.y()), T.at(p1.x(), p1.y()), yOff, -100.f, 0.5f, st });
            }
        }
    }
}

void Builder::buildRoads()
{
    auto isYes = [](const Tags &t, const char *k) { const QString v = t.value(k); return !v.isEmpty() && v != "no"; };
    for (const Feature &f : osm.roads) {
        RoadDef d;
        if (!roadDef(f.tags, d) || f.rings.empty()) continue;
        if (isYes(f.tags, "tunnel") || f.tags.value("covered") == "yes") continue;
        bool ok = false;
        int layer = int(parseNum(f.tags.value("layer"), &ok));
        if (!ok) layer = 0;
        const float lift = isYes(f.tags, "bridge") ? 5.5f * std::max(layer, 1) : 0.f;
        if (d.sidewalk) ribbon(f.rings[0], d.width + 4.4f, RS_SIDEWALK, 0.22f, lift, true);
        const int style = d.style + (d.oneway ? RS_NO_CENTER : 0);
        ribbon(f.rings[0], d.width, style, d.style >= RS_PEDESTRIAN ? 0.3f : 0.4f, lift, true);
        sd.nRoads++;
    }
    for (const Feature &f : osm.rails) {
        if (f.rings.empty() || isYes(f.tags, "tunnel")) continue;
        bool ok = false;
        int layer = int(parseNum(f.tags.value("layer"), &ok));
        if (!ok) layer = 0;
        const float lift = isYes(f.tags, "bridge") ? 6.f * std::max(layer, 1) : 0.f;
        const float w = f.tags.value("railway") == "tram" ? 2.4f : 3.2f;
        ribbon(f.rings[0], w, RS_RAIL, 0.45f, lift, false);
    }
}

// ---------------------------------------------------------------------  cây
void makeTreeMeshes(SceneData &sd)
{
    auto push = [](std::vector<TreeVert> &v, const QVector3D &p, const QVector3D &n, const QColor &c) {
        v.push_back({ p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), float(c.redF()), float(c.greenF()), float(c.blueF()) });
    };
    auto tri = [&](std::vector<TreeVert> &v, QVector3D a, QVector3D b, QVector3D c, const QColor &col) {
        QVector3D n = QVector3D::crossProduct(b - a, c - a).normalized();
        const QVector3D ctr = (a + b + c) / 3.f;
        if (QVector3D::dotProduct(n, QVector3D(ctr.x(), 0, ctr.z())) < 0 && std::abs(n.y()) < 0.9f) n = -n;
        push(v, a, n, col); push(v, b, n, col); push(v, c, n, col);
    };
    auto prism = [&](std::vector<TreeVert> &v, float r0, float r1, float y0, float y1, int seg, const QColor &col, bool cap) {
        for (int i = 0; i < seg; ++i) {
            const float a0 = float(2 * geo::PI * i / seg), a1 = float(2 * geo::PI * (i + 1) / seg);
            const QVector3D b0(r0 * std::cos(a0), y0, r0 * std::sin(a0)), b1(r0 * std::cos(a1), y0, r0 * std::sin(a1));
            const QVector3D t0(r1 * std::cos(a0), y1, r1 * std::sin(a0)), t1(r1 * std::cos(a1), y1, r1 * std::sin(a1));
            tri(v, b0, b1, t1, col);
            if (r1 > 0.001f) tri(v, b0, t1, t0, col);
            if (cap) tri(v, b0, QVector3D(0, y0, 0), b1, col);
        }
    };
    const QColor trunk(0x6b, 0x52, 0x3d);
    // cây lá rộng: thân + tán đa diện (icosphere 1 lần chia)
    {
        auto &v = sd.treeMesh[0];
        prism(v, 0.22f, 0.16f, -1.f, 3.0f, 6, trunk, false);
        const float t = float((1 + std::sqrt(5.0)) / 2);
        std::vector<QVector3D> P = { {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                                     {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1} };
        const int F[20][3] = { {0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},{1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
                               {3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},{4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1} };
        const QVector3D ctr(0, 4.6f, 0);
        int k = 0;
        for (auto &f : F) {
            const QVector3D a = P[size_t(f[0])].normalized(), b = P[size_t(f[1])].normalized(), c = P[size_t(f[2])].normalized();
            const QVector3D ab = (a + b).normalized(), bc = (b + c).normalized(), ca = (c + a).normalized();
            const QVector3D sub[4][3] = { {a, ab, ca}, {ab, b, bc}, {ca, bc, c}, {ab, bc, ca} };
            for (auto &s : sub) {
                const float shade = 0.85f + 0.3f * rand01(uint64_t(k++) * 977);
                const QColor col = QColor::fromRgbF(std::min(1.0, 0.36 * shade), std::min(1.0, 0.55 * shade), std::min(1.0, 0.25 * shade));
                const QVector3D sc(2.5f, 2.2f, 2.5f);
                tri(v, ctr + s[0] * sc, ctr + s[1] * sc, ctr + s[2] * sc, col);
            }
        }
    }
    // cây lá kim: thân + 2 tầng nón
    {
        auto &v = sd.treeMesh[1];
        prism(v, 0.2f, 0.14f, -1.f, 1.8f, 6, trunk, false);
        prism(v, 2.1f, 0.0f, 1.5f, 6.2f, 8, QColor(0x3e, 0x6a, 0x3c), true);
        prism(v, 1.5f, 0.0f, 4.2f, 8.6f, 8, QColor(0x44, 0x74, 0x40), true);
    }
}

void Builder::buildTrees()
{
    makeTreeMeshes(sd);
    std::vector<TreeInst> all[2];
    const size_t CAP = 150000;
    auto insideBuilding = [&](const QPointF &p) {
        if (bldGrid.empty()) return false;
        for (int bi : bldGrid[size_t(bGrid.cell(p.x(), p.y()))])
            if (poly::pointInRing(p, blds[size_t(bi)].outer)) return true;
        return false;
    };
    auto add = [&](const QPointF &p, int type, float scale, uint64_t seed) {
        if (all[0].size() + all[1].size() >= CAP) return;
        if (p.x() < R.minX() || p.y() < R.minZ() || p.x() > R.minX() + R.W || p.y() > R.minZ() + R.W) return;
        all[type].push_back({ float(p.x()), float(p.y()), T.at(p.x(), p.y()), scale * (0.75f + 0.6f * rand01(seed)), rand01(seed * 3 + 1) });
    };
    for (size_t i = 0; i < osm.trees.size(); ++i) add(osm.trees[i], 0, 1.0f, i * 7919 + 1);
    for (const Feature &f : osm.treeRows) {
        const Ring &l = f.rings[0];
        for (size_t i = 0; i + 1 < l.size(); ++i) {
            const double len = std::hypot(l[i + 1].x() - l[i].x(), l[i + 1].y() - l[i].y());
            for (double d = 0; d < len; d += 7) add(l[i] + (l[i + 1] - l[i]) * (d / len), 0, 0.9f, uint64_t(f.id) * 131 + uint64_t(d));
        }
    }
    // rải cây trong rừng, công viên
    for (const Feature &f : osm.areas) {
        const QString lu = f.tags.value("landuse"), nat = f.tags.value("natural"), le = f.tags.value("leisure");
        double perTree = 0;
        float scale = 1.0f, conifer = 0.15f;
        if (nat == "wood" || lu == "forest") { perTree = 70; conifer = f.tags.value("leaf_type") == "needleleaved" ? 1.f : 0.25f; }
        else if (nat == "scrub") { perTree = 140; scale = 0.55f; }
        else if (le == "park" || le == "garden") perTree = 260;
        else if (lu == "orchard") { perTree = 40; scale = 0.6f; conifer = 0; }
        else if (lu == "cemetery" || lu == "village_green" || lu == "recreation_ground") perTree = 400;
        else continue;
        const Ring &o = f.rings[0];
        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (const QPointF &p : o) { x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x()); z0 = std::min(z0, p.y()); z1 = std::max(z1, p.y()); }
        x0 = std::max(x0, R.minX()); z0 = std::max(z0, R.minZ());
        x1 = std::min(x1, R.minX() + R.W); z1 = std::min(z1, R.minZ() + R.W);
        if (x1 <= x0 || z1 <= z0) continue;
        const double area = std::abs(poly::signedArea(o));
        const double tries = std::min((x1 - x0) * (z1 - z0) / perTree, area / perTree * 1.5 + 4);
        std::mt19937 rng(uint32_t(f.id));
        std::uniform_real_distribution<double> ux(x0, x1), uz(z0, z1), u01(0, 1);
        for (int i = 0; i < int(tries); ++i) {
            if (all[0].size() + all[1].size() >= CAP) break;
            const QPointF p(ux(rng), uz(rng));
            if (!poly::pointInRings(p, f.rings) || insideBuilding(p)) continue;
            add(p, u01(rng) < conifer ? 1 : 0, scale, uint64_t(f.id) * 1000003 + uint64_t(i));
        }
    }
    // sắp theo ô lưới để cull + vẽ instancing theo từng ô
    for (int t = 0; t < 2; ++t) {
        auto &v = all[t];
        std::sort(v.begin(), v.end(), [&](const TreeInst &a, const TreeInst &b) { return cellGrid.cell(a.x, a.z) < cellGrid.cell(b.x, b.z); });
        sd.treeRange[t].assign(sd.cells.size(), { 0, 0 });
        for (size_t i = 0; i < v.size(); ++i) {
            const int c = cellGrid.cell(v[i].x, v[i].z);
            auto &r = sd.treeRange[t][size_t(c)];
            if (r.second == 0) r.first = int(i);
            r.second++;
            Cell &cell = sd.cells[size_t(c)];
            cell.maxBase = std::max(cell.maxBase, v[i].h);
            cell.maxRel = std::max(cell.maxRel, 10.f * v[i].scale);
        }
        sd.treeInst[t] = std::move(v);
    }
    sd.nTrees = int(sd.treeInst[0].size() + sd.treeInst[1].size());
}

// ---------------------------------------------------------------------  tên đường (chữ nằm trên mặt đường)
void Builder::buildLabels()
{
    auto isYes = [](const Tags &t, const char *k) { const QString v = t.value(k); return !v.isEmpty() && v != "no"; };
    struct Cand { QString name; const Ring *line; float width; };
    std::vector<Cand> cands;
    for (const Feature &f : osm.roads) {
        const QString name = f.tags.value("name").trimmed();
        if (name.isEmpty() || f.rings.empty()) continue;
        RoadDef d;
        if (!roadDef(f.tags, d)) continue;
        if (d.style == RS_FOOTWAY || d.style == RS_STEPS || d.style == RS_CYCLEWAY || d.style == RS_TRACK) continue;
        if (isYes(f.tags, "tunnel") || isYes(f.tags, "bridge")) continue;
        cands.push_back({ name.normalized(QString::NormalizationForm_C), &f.rings[0], d.width });
    }
    if (cands.empty()) return;
    // đường lớn được ưu tiên đặt tên trước
    std::stable_sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.width > b.width; });

    // ---- atlas ký tự: chữ tối, viền trắng (đọc được trên cả bản đồ lẫn ảnh vệ tinh)
    QFont font("Segoe UI");
    font.setPixelSize(44);
    font.setWeight(QFont::DemiBold);
    const QFontMetricsF fm(font);
    const int pad = 7, topPad = 12;
    const double lineH = fm.ascent() + fm.descent();
    const int cellH = int(std::ceil(lineH + pad + topPad));
    struct Glyph { float u0, v0, u1, v1; double adv; };
    QHash<QChar, Glyph> glyphs;
    QVector<QChar> chars;
    for (const Cand &c : cands)
        for (const QChar ch : c.name)
            if (!glyphs.contains(ch)) { glyphs.insert(ch, Glyph{}); chars.push_back(ch); }
    const int AW = 2048;
    int x = 0, y = 0;
    QHash<QChar, QPoint> pos;
    for (const QChar ch : chars) {
        const int cw = int(std::ceil(fm.horizontalAdvance(ch))) + 2 * pad;
        if (x + cw > AW) { x = 0; y += cellH; }
        pos.insert(ch, QPoint(x, y));
        x += cw;
    }
    int AH = 64;
    while (AH < y + cellH) AH *= 2;
    QImage atlas(AW, AH, QImage::Format_RGBA8888_Premultiplied);
    atlas.fill(Qt::transparent);
    {
        QPainter p(&atlas);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        for (const QChar ch : chars) {
            const QPoint o = pos.value(ch);
            const double adv = fm.horizontalAdvance(ch);
            QPainterPath path;
            path.addText(o.x() + pad, o.y() + topPad + fm.ascent(), font, QString(ch));
            p.strokePath(path, QPen(QColor(255, 255, 255, 235), 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.fillPath(path, QColor(0x2a, 0x2c, 0x33));
            const int cw = int(std::ceil(adv)) + 2 * pad;
            glyphs[ch] = Glyph{ float(o.x()) / AW, float(o.y()) / AH, float(o.x() + cw) / AW, float(o.y() + cellH) / AH, adv };
        }
    }
    sd.labelAtlas = atlas;

    // ---- đặt chữ dọc theo đường
    QHash<QString, std::vector<QPointF>> placed;   // tránh lặp cùng tên quá gần nhau
    const size_t MAX_LABELS = 4000;
    for (const Cand &c : cands) {
        if (size_t(sd.nLabels) >= MAX_LABELS) break;
        const Ring &L = *c.line;
        if (L.size() < 2) continue;
        std::vector<double> cum(L.size(), 0.0);
        for (size_t i = 1; i < L.size(); ++i) cum[i] = cum[i - 1] + std::hypot(L[i].x() - L[i - 1].x(), L[i].y() - L[i - 1].y());
        const double total = cum.back();
        auto at = [&](double s, QPointF &p, QPointF &t) {
            s = std::clamp(s, 0.0, total);
            size_t i = size_t(std::upper_bound(cum.begin(), cum.end(), s) - cum.begin());
            i = std::clamp<size_t>(i, 1, L.size() - 1);
            const double seg = std::max(cum[i] - cum[i - 1], 1e-9);
            p = L[i - 1] + (L[i] - L[i - 1]) * ((s - cum[i - 1]) / seg);
            t = norm2(L[i] - L[i - 1]);
        };
        const double textH = std::clamp(c.width * 0.55, 3.5, 8.0);   // chiều cao chữ (m)
        const double mpp = textH / lineH;                             // mét / pixel atlas
        double textLen = 0;
        for (const QChar ch : c.name) textLen += glyphs.value(ch).adv * mpp;
        if (total < textLen + 6) continue;

        std::vector<double> centers;
        if (total < 450) centers.push_back(total / 2);
        else for (double s = 175; s + textLen / 2 < total - 3; s += 350) centers.push_back(s);

        for (double sc : centers) {
            const double s0 = sc - textLen / 2;
            if (s0 < 2 || s0 + textLen > total - 2) continue;
            QPointF mid, tm;
            at(sc, mid, tm);
            auto &list = placed[c.name];
            bool tooClose = false;
            for (const QPointF &q : list) if (std::hypot(q.x() - mid.x(), q.y() - mid.y()) < 200) { tooClose = true; break; }
            if (tooClose) continue;
            list.push_back(mid);

            // chiều đọc: ưu tiên từ Tây sang Đông, đường Bắc–Nam thì đọc từ dưới lên
            QPointF pa, pb, tt;
            at(s0, pa, tt);
            at(s0 + textLen, pb, tt);
            const double dx = pb.x() - pa.x(), dz = pb.y() - pa.y();
            const bool rev = dx < -0.2 * textLen || (std::abs(dx) <= 0.2 * textLen && dz > 0);
            // hướng đọc tổng thể của cách A (shader so với hướng phải của camera để chọn A/B)
            const QPointF dirA = norm2(rev ? pa - pb : pb - pa);

            auto &out = sd.cells[size_t(cellGrid.cell(mid.x(), mid.y()))].glyphs;
            // vị trí + hướng của ký tự tại khoảng `a` tính từ đầu chữ, theo chiều đọc r
            auto place = [&](double a, bool r, QPointF &p, QPointF &t) {
                at(r ? s0 + textLen - a : s0 + a, p, t);
                if (r) t = -t;
            };
            double cursor = 0;
            for (const QChar ch : c.name) {
                const Glyph g = glyphs.value(ch);
                const double advM = g.adv * mpp;
                const double a = cursor + advM / 2;
                cursor += advM;
                if (ch.isSpace()) continue;
                QPointF pA, tA, pB, tB;
                place(a, rev, pA, tA);     // cách A: đọc theo hướng Tây→Đông
                place(a, !rev, pB, tB);    // cách B: đọc ngược lại (chữ xoay 180°)
                LabelGlyph G;
                G.xA = float(pA.x()); G.zA = float(pA.y()); G.hA = T.at(pA.x(), pA.y()); G.yOff = 0.55f;
                G.tAx = float(tA.x()); G.tAz = float(tA.y()); G.xB = float(pB.x()); G.zB = float(pB.y());
                G.hB = T.at(pB.x(), pB.y()); G.tBx = float(tB.x()); G.tBz = float(tB.y());
                G.hw = float((advM + 2 * pad * mpp) / 2);
                G.hh = float(cellH * mpp / 2); G.dirX = float(dirA.x()); G.dirZ = float(dirA.y()); G.pad = 0;
                G.u0 = g.u0; G.v0 = g.v0; G.u1 = g.u1; G.v1 = g.v1;
                out.push_back(G);
            }
            sd.nLabels++;
        }
    }
}

} // namespace

std::shared_ptr<SceneData> buildScene(const BuildInput &in)
{
    auto sd = std::make_shared<SceneData>();
    sd->region = in.region;
    Builder b(in, *sd);
    b.run();
    return sd;
}
