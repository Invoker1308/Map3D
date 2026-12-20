#pragma once
#include "Geo.h"
#include <QImage>
#include <QVector>
#include <cstdint>
#include <vector>

// Heightmap ghép từ các tile Terrarium (AWS Terrain Tiles).
class Terrain {
public:
    int S = 0;                 // số pixel mỗi cạnh
    double W = 0, cu = 0.5, cv = 0.5;
    float hMin = 0, hMax = 0;
    std::vector<float> h;
    std::vector<uint8_t> sea;  // 1 = pixel dưới mực nước biển (dữ liệu gốc < 0)

    void build(const Region &r, const QVector<QImage> &tiles);
    float sampleUV(double u, double v) const;
    float at(double x, double z) const { return sampleUV(x / W + cu, z / W + cv); }
    // đạo hàm độ cao theo x, z (m/m)
    void gradient(double x, double z, float &dx, float &dz) const;
};
