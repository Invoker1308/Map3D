#pragma once
#include "Geo.h"
#include "Terrain.h"
#include <QImage>
#include <QString>
#include <cstdint>
#include <utility>
#include <vector>

// ---- Định dạng đỉnh gửi lên GPU (đóng gói gọn để tiết kiệm băng thông) ----
struct TerrainVert { float x, z, h, gx, gz, u, v; };                 // 28 B
struct BuildingVert {                                                  // 32 B
    float x, y, z;          // y: độ cao tương đối so với chân nhà
    float baseH;            // độ cao địa hình tại chân nhà (nhân hệ số phóng đại trong shader)
    int8_t nx, ny, nz, pad; // pháp tuyến
    uint8_t r, g, b, kind;  // kind: 0 mái, 1 tường có cửa sổ, 2 tường trơn
    float wu, wv;           // tọa độ mặt tường (m): dọc tường, độ cao
};
struct RoadVert { float x, z, h, yOff, along, across, style; };       // 28 B
struct TreeVert { float x, y, z, nx, ny, nz, r, g, b; };              // 36 B
struct TreeInst { float x, z, h, scale, tint; };                       // 20 B
// Một ký tự tên đường (vẽ bằng instancing). Lưu sẵn 2 cách đặt: A = chiều đọc xuôi, B = chiều ngược;
// shader chọn A/B theo hướng camera để chữ luôn đọc được từ trái sang phải.
struct LabelGlyph {                                                    // 80 B
    float xA, zA, hA, yOff;     // tâm ký tự (cách A), độ cao địa hình, độ nâng
    float tAx, tAz, xB, zB;     // hướng đọc (A), tâm ký tự (cách B)
    float hB, tBx, tBz, hw;     // độ cao (B), hướng đọc (B), nửa bề rộng (m)
    float hh, dirX, dirZ, pad;  // nửa chiều cao (m), hướng đọc tổng thể của cả tên (cách A)
    float u0, v0, u1, v1;       // ô ký tự trong atlas
};

struct TerrainChunk {
    std::vector<TerrainVert> verts[4];
    std::vector<uint32_t> idx[4];
    float minX = 0, maxX = 0, minZ = 0, maxZ = 0, minH = 0, maxH = 0;
};

// Ô lưới gộp hình học (nhà, đường) → mỗi ô 1 draw call, cull theo ô
struct Cell {
    std::vector<BuildingVert> bverts;
    std::vector<RoadVert> rverts;
    std::vector<LabelGlyph> glyphs;
    float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
    float minH = 0, maxH = 0;     // độ cao địa hình trong ô
    float maxBase = 0, maxRel = 0;
};

enum RoadStyle {
    RS_MOTORWAY, RS_PRIMARY, RS_SECONDARY, RS_RESIDENTIAL, RS_SERVICE, RS_PEDESTRIAN,
    RS_FOOTWAY, RS_CYCLEWAY, RS_TRACK, RS_SIDEWALK, RS_RAIL, RS_STEPS, RS_COUNT
};
constexpr int RS_NO_CENTER = 16;   // cộng vào style: không vẽ vạch giữa (đường một chiều)

struct RoadStyleDef { QRgb color; float centerDash, edgeLine, rail; };
inline const RoadStyleDef *roadStyles()
{
    static const RoadStyleDef s[RS_COUNT] = {
        { qRgb(0x5a, 0x5c, 0x63), 1, 1, 0 },   // motorway / trunk
        { qRgb(0x60, 0x62, 0x69), 1, 1, 0 },   // primary
        { qRgb(0x66, 0x68, 0x6f), 1, 0, 0 },   // secondary / tertiary
        { qRgb(0x70, 0x72, 0x78), 1, 0, 0 },   // residential
        { qRgb(0x7c, 0x7e, 0x84), 0, 0, 0 },   // service
        { qRgb(0xc9, 0xc3, 0xbd), 0, 0, 0 },   // pedestrian (lát gạch)
        { qRgb(0xd2, 0xc4, 0xae), 0, 0, 0 },   // footway / path
        { qRgb(0xb4, 0x7c, 0x6c), 0, 0, 0 },   // cycleway
        { qRgb(0xa6, 0x91, 0x6c), 0, 0, 0 },   // track
        { qRgb(0xbb, 0xb8, 0xbf), 0, 0, 0 },   // vỉa hè
        { qRgb(0x86, 0x81, 0x7c), 0, 0, 1 },   // đường sắt (đá ballast)
        { qRgb(0xc4, 0xb9, 0xad), 0, 0, 0 },   // bậc thang
    };
    return s;
}

struct SceneData {
    Region region;
    Terrain terrain;
    QImage ground;                       // texture mặt đất (RGBA8888)

    int chunksPerSide = 0;
    float chunkSize = 0;
    std::vector<TerrainChunk> chunks;

    int cellsPerSide = 0;
    float cellSize = 400.f;
    std::vector<Cell> cells;

    std::vector<TreeVert> treeMesh[2];   // 0: cây lá rộng, 1: cây lá kim
    std::vector<TreeInst> treeInst[2];   // sắp xếp theo ô
    std::vector<std::pair<int, int>> treeRange[2];   // (first, count) theo ô

    QImage labelAtlas;                   // atlas ký tự cho tên đường (RGBA premultiplied)

    int nBuildings = 0, nRealHeight = 0, nRoads = 0, nTrees = 0, nLabels = 0;
    QString warning;
};
