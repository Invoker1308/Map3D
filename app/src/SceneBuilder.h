#pragma once
#include "SceneData.h"
#include <QByteArray>
#include <QImage>
#include <QVector>
#include <memory>

struct BuildInput {
    Region region;
    QVector<QImage> dem;      // N*N tile Terrarium
    QByteArray osmJson;       // kết quả Overpass (có thể rỗng)
    QImage imagery;           // ảnh vệ tinh ghép (rỗng = dùng bản đồ OSM)
    int texSize = 8192;       // kích thước texture mặt đất tối đa
};

// Chạy trên thread nền: dựng toàn bộ hình học CPU, MapView chỉ việc upload lên GPU.
std::shared_ptr<SceneData> buildScene(const BuildInput &in);
