#include "Terrain.h"
#include <limits>

void Terrain::build(const Region &r, const QVector<QImage> &tiles)
{
    const int T = 256;
    S = r.N * T;
    W = r.W; cu = r.cu; cv = r.cv;
    h.assign(size_t(S) * S, 0.f);
    sea.assign(size_t(S) * S, 0);
    hMin = std::numeric_limits<float>::max();
    hMax = -hMin;
    for (int j = 0; j < r.N; ++j) {
        for (int i = 0; i < r.N; ++i) {
            const int k = j * r.N + i;
            if (k >= tiles.size() || tiles[k].isNull()) continue;
            const QImage img = tiles[k].convertToFormat(QImage::Format_ARGB32);
            for (int y = 0; y < T && y < img.height(); ++y) {
                const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                for (int x = 0; x < T && x < img.width(); ++x) {
                    const QRgb p = line[x];
                    float v = 0.f;
                    if (qAlpha(p) > 0)   // Terrarium: h = R*256 + G + B/256 - 32768
                        v = float(qRed(p) * 256 + qGreen(p) + qBlue(p) / 256.0 - 32768.0);
                    const size_t idx = size_t(j * T + y) * S + (i * T + x);
                    if (v < 0.f) { v = 0.f; sea[idx] = 1; }   // mặt biển phẳng
                    h[idx] = v;
                }
            }
        }
    }
    for (float v : h) { hMin = std::min(hMin, v); hMax = std::max(hMax, v); }
    if (h.empty()) hMin = hMax = 0;
}

float Terrain::sampleUV(double u, double v) const
{
    if (S == 0) return 0.f;
    const double fx = std::clamp(u * (S - 1), 0.0, double(S - 1));
    const double fy = std::clamp(v * (S - 1), 0.0, double(S - 1));
    const int x0 = int(fx), y0 = int(fy);
    const int x1 = std::min(x0 + 1, S - 1), y1 = std::min(y0 + 1, S - 1);
    const float ax = float(fx - x0), ay = float(fy - y0);
    const float a = h[size_t(y0) * S + x0], b = h[size_t(y0) * S + x1];
    const float c = h[size_t(y1) * S + x0], d = h[size_t(y1) * S + x1];
    return (a * (1 - ax) + b * ax) * (1 - ay) + (c * (1 - ax) + d * ax) * ay;
}

void Terrain::gradient(double x, double z, float &dx, float &dz) const
{
    const double e = W / std::max(S, 1);   // 1 pixel
    dx = float((at(x + e, z) - at(x - e, z)) / (2 * e));
    dz = float((at(x, z + e) - at(x, z - e)) / (2 * e));
}
