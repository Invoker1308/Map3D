#pragma once
#include <cmath>
#include <algorithm>

namespace geo {
constexpr double PI = 3.14159265358979323846;
constexpr double EARTH_C = 40075016.686;   // chu vi xích đạo (m)

inline double lon2x(double lon, int z) { return (lon + 180.0) / 360.0 * std::ldexp(1.0, z); }
inline double lat2y(double lat, int z) {
    const double r = lat * PI / 180.0;
    return (1.0 - std::log(std::tan(r) + 1.0 / std::cos(r)) / PI) / 2.0 * std::ldexp(1.0, z);
}
inline double x2lon(double x, int z) { return x / std::ldexp(1.0, z) * 360.0 - 180.0; }
inline double y2lat(double y, int z) {
    return std::atan(std::sinh(PI * (1.0 - 2.0 * y / std::ldexp(1.0, z)))) * 180.0 / PI;
}
} // namespace geo

// Vùng dựng: khối N×N tile Web-Mercator zoom 14 phủ trọn hình tròn bán kính `radius` quanh (lat, lon).
// Hệ tọa độ cục bộ (mét): x hướng Đông, z hướng Nam, y hướng lên; gốc tại điểm (lat, lon).
struct Region {
    double lat = 0, lon = 0, radius = 1500;
    int z = 14;
    int tx0 = 0, ty0 = 0, N = 1;
    double W = 0;            // cạnh vùng (m)
    double cu = 0.5, cv = 0.5; // vị trí điểm tâm trong vùng, [0,1]

    static Region make(double lat, double lon, double radius) {
        Region r;
        r.lat = lat; r.lon = lon; r.radius = radius;
        const double tileW = geo::EARTH_C / std::ldexp(1.0, r.z) * std::cos(lat * geo::PI / 180.0);
        const double cx = geo::lon2x(lon, r.z), cy = geo::lat2y(lat, r.z), rt = radius / tileW;
        r.tx0 = int(std::floor(cx - rt));
        r.ty0 = int(std::floor(cy - rt));
        r.N = std::max(int(std::ceil(cx + rt)) - r.tx0, int(std::ceil(cy + rt)) - r.ty0);
        r.W = r.N * tileW;
        r.cu = (cx - r.tx0) / r.N;
        r.cv = (cy - r.ty0) / r.N;
        return r;
    }
    void toLocal(double la, double lo, double &x, double &zz) const {
        const double u = (geo::lon2x(lo, z) - tx0) / N, v = (geo::lat2y(la, z) - ty0) / N;
        x = (u - cu) * W;
        zz = (v - cv) * W;
    }
    double u(double x) const { return x / W + cu; }
    double v(double zz) const { return zz / W + cv; }
    double minX() const { return -cu * W; }
    double minZ() const { return -cv * W; }
    double north() const { return geo::y2lat(ty0, z); }
    double south() const { return geo::y2lat(ty0 + N, z); }
    double west() const { return geo::x2lon(tx0, z); }
    double east() const { return geo::x2lon(tx0 + N, z); }
};
