#pragma once
#include "Geo.h"
#include "Triangulate.h"
#include <QByteArray>
#include <QHash>
#include <QString>
#include <vector>

using Tags = QHash<QString, QString>;

struct Feature {
    qint64 id = 0;
    Tags tags;
    std::vector<Ring> rings;   // vùng: vòng ngoài + lỗ (không lặp điểm đầu); đường: 1 polyline
};

struct OsmData {
    std::vector<Feature> buildings, parts, roads, rails, waterways, areas, treeRows;
    std::vector<QPointF> trees;
};

namespace osm {
// Đọc kết quả Overpass "out geom" (JSON) → tọa độ cục bộ (mét) của vùng.
bool parse(const QByteArray &json, const Region &region, OsmData &out, QString *error);
// Câu truy vấn Overpass cho vùng
QString overpassQuery(const Region &region);
}
