#include "Triangulate.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace {
inline double cross(const QPointF &a, const QPointF &b, const QPointF &c)
{
    return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
}
inline bool samePt(const QPointF &a, const QPointF &b)
{
    return std::abs(a.x() - b.x()) < 1e-9 && std::abs(a.y() - b.y()) < 1e-9;
}
inline double dist2(const QPointF &a, const QPointF &b)
{
    const double dx = a.x() - b.x(), dy = a.y() - b.y();
    return dx * dx + dy * dy;
}
inline bool inTri(const QPointF &p, const QPointF &a, const QPointF &b, const QPointF &c)
{
    return cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0;
}
// giao nhau thật sự (không tính chạm đầu mút)
bool segCross(const QPointF &p1, const QPointF &p2, const QPointF &q1, const QPointF &q2)
{
    const double d1 = cross(q1, q2, p1), d2 = cross(q1, q2, p2);
    const double d3 = cross(p1, p2, q1), d4 = cross(p1, p2, q2);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}

Ring clean(const Ring &r)
{
    Ring o;
    o.reserve(r.size());
    for (const QPointF &p : r)
        if (o.empty() || !samePt(o.back(), p)) o.push_back(p);
    if (o.size() > 1 && samePt(o.front(), o.back())) o.pop_back();
    return o;
}

// nối lỗ vào vòng ngoài bằng "cầu" để thành 1 đa giác đơn
Ring bridgeHoles(Ring outer, std::vector<Ring> holes)
{
    std::sort(holes.begin(), holes.end(), [](const Ring &a, const Ring &b) {
        auto mx = [](const Ring &r) { double m = -1e300; for (auto &p : r) m = std::max(m, p.x()); return m; };
        return mx(a) > mx(b);
    });
    for (const Ring &hole : holes) {
        size_t m = 0;
        for (size_t i = 1; i < hole.size(); ++i) if (hole[i].x() > hole[m].x()) m = i;
        const QPointF M = hole[m];
        int best = -1;
        double bestD = std::numeric_limits<double>::max();
        for (size_t i = 0; i < outer.size(); ++i) {
            const QPointF &P = outer[i];
            const double d = dist2(M, P);
            if (d >= bestD) continue;
            bool vis = true;
            for (size_t e = 0; e < outer.size() && vis; ++e) {
                const size_t f = (e + 1) % outer.size();
                if (e == i || f == i) continue;
                if (segCross(M, P, outer[e], outer[f])) vis = false;
            }
            for (size_t e = 0; e < hole.size() && vis; ++e) {
                const size_t f = (e + 1) % hole.size();
                if (e == m || f == m) continue;
                if (segCross(M, P, hole[e], hole[f])) vis = false;
            }
            if (vis) { best = int(i); bestD = d; }
        }
        if (best < 0) {   // không tìm được điểm "nhìn thấy" → lấy điểm gần nhất
            for (size_t i = 0; i < outer.size(); ++i)
                if (dist2(M, outer[i]) < bestD) { bestD = dist2(M, outer[i]); best = int(i); }
        }
        Ring merged;
        merged.reserve(outer.size() + hole.size() + 2);
        merged.insert(merged.end(), outer.begin(), outer.begin() + best + 1);
        for (size_t k = 0; k <= hole.size(); ++k) merged.push_back(hole[(m + k) % hole.size()]);
        merged.push_back(outer[size_t(best)]);
        merged.insert(merged.end(), outer.begin() + best + 1, outer.end());
        outer.swap(merged);
    }
    return outer;
}

std::vector<QPointF> earClip(const Ring &P)
{
    std::vector<QPointF> out;
    std::vector<int> V(P.size());
    std::iota(V.begin(), V.end(), 0);
    size_t start = 0;
    while (V.size() > 3) {
        const size_t m = V.size();
        bool clipped = false;
        for (size_t t = 0; t < m; ++t) {
            const size_t k = (start + t) % m;
            const int a = V[(k + m - 1) % m], b = V[k], c = V[(k + 1) % m];
            if (cross(P[a], P[b], P[c]) <= 1e-12) continue;   // đỉnh lõm hoặc thẳng hàng
            bool ok = true;
            for (size_t s = 0; s < m && ok; ++s) {
                const int j = V[s];
                if (j == a || j == b || j == c) continue;
                const QPointF &q = P[j];
                if (samePt(q, P[a]) || samePt(q, P[b]) || samePt(q, P[c])) continue;
                if (inTri(q, P[a], P[b], P[c])) ok = false;
            }
            if (!ok) continue;
            out.push_back(P[a]); out.push_back(P[b]); out.push_back(P[c]);
            V.erase(V.begin() + long(k));
            start = k % V.size();
            clipped = true;
            break;
        }
        if (!clipped) {
            // loại đỉnh suy biến; nếu không có thì quạt tam giác phần còn lại
            bool removed = false;
            for (size_t k = 0; k < m; ++k) {
                const int a = V[(k + m - 1) % m], b = V[k], c = V[(k + 1) % m];
                if (std::abs(cross(P[a], P[b], P[c])) <= 1e-9) { V.erase(V.begin() + long(k)); removed = true; break; }
            }
            if (!removed) {
                for (size_t k = 1; k + 1 < V.size(); ++k) { out.push_back(P[V[0]]); out.push_back(P[V[k]]); out.push_back(P[V[k + 1]]); }
                V.clear();
            }
        }
    }
    if (V.size() == 3) { out.push_back(P[V[0]]); out.push_back(P[V[1]]); out.push_back(P[V[2]]); }
    return out;
}

std::vector<QPointF> convexHull(Ring p)
{
    std::sort(p.begin(), p.end(), [](const QPointF &a, const QPointF &b) {
        return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
    });
    if (p.size() < 3) return p;
    std::vector<QPointF> h(2 * p.size());
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0) --k;
        h[k++] = p[i];
    }
    for (size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
        while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
        h[k++] = p[i - 1];
    }
    h.resize(k - 1);
    return h;
}
} // namespace

namespace poly {

double signedArea(const Ring &r)
{
    double s = 0;
    for (size_t i = 0, n = r.size(); i < n; ++i) {
        const QPointF &p = r[i], &q = r[(i + 1) % n];
        s += p.x() * q.y() - q.x() * p.y();
    }
    return s * 0.5;
}

QPointF centroid(const Ring &r)
{
    double a = 0, cx = 0, cy = 0;
    for (size_t i = 0, n = r.size(); i < n; ++i) {
        const QPointF &p = r[i], &q = r[(i + 1) % n];
        const double f = p.x() * q.y() - q.x() * p.y();
        a += f; cx += (p.x() + q.x()) * f; cy += (p.y() + q.y()) * f;
    }
    if (std::abs(a) < 1e-9) {
        QPointF s;
        for (auto &p : r) s += p;
        return r.empty() ? s : s / double(r.size());
    }
    return QPointF(cx / (3 * a), cy / (3 * a));
}

bool pointInRing(const QPointF &p, const Ring &r)
{
    bool in = false;
    for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
        const QPointF &a = r[i], &b = r[j];
        if (((a.y() > p.y()) != (b.y() > p.y())) &&
            (p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()))
            in = !in;
    }
    return in;
}

bool pointInRings(const QPointF &p, const std::vector<Ring> &rings)
{
    bool in = false;
    for (const Ring &r : rings) if (r.size() >= 3 && pointInRing(p, r)) in = !in;
    return in;
}

std::vector<QPointF> triangulate(const std::vector<Ring> &rings)
{
    if (rings.empty()) return {};
    Ring outer = clean(rings[0]);
    if (outer.size() < 3) return {};
    if (signedArea(outer) < 0) std::reverse(outer.begin(), outer.end());
    std::vector<Ring> holes;
    for (size_t i = 1; i < rings.size(); ++i) {
        Ring h = clean(rings[i]);
        if (h.size() < 3) continue;
        if (signedArea(h) > 0) std::reverse(h.begin(), h.end());
        holes.push_back(std::move(h));
    }
    return earClip(holes.empty() ? outer : bridgeHoles(outer, holes));
}

bool minAreaRect(const Ring &r, QPointF corners[4], double &lenLong, double &lenShort)
{
    const std::vector<QPointF> h = convexHull(r);
    if (h.size() < 3) return false;
    double bestArea = std::numeric_limits<double>::max(), bc = 1, bs = 0, x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    for (size_t i = 0; i < h.size(); ++i) {
        const QPointF &a = h[i], &b = h[(i + 1) % h.size()];
        const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
        const double c = std::cos(ang), s = std::sin(ang);
        double mnx = 1e300, mxx = -1e300, mnz = 1e300, mxz = -1e300;
        for (const QPointF &p : h) {
            const double rx = p.x() * c + p.y() * s, rz = -p.x() * s + p.y() * c;
            mnx = std::min(mnx, rx); mxx = std::max(mxx, rx);
            mnz = std::min(mnz, rz); mxz = std::max(mxz, rz);
        }
        const double area = (mxx - mnx) * (mxz - mnz);
        if (area < bestArea) { bestArea = area; bc = c; bs = s; x0 = mnx; x1 = mxx; z0 = mnz; z1 = mxz; }
    }
    auto back = [&](double rx, double rz) { return QPointF(rx * bc - rz * bs, rx * bs + rz * bc); };
    QPointF c4[4] = { back(x0, z0), back(x1, z0), back(x1, z1), back(x0, z1) };
    const double la = x1 - x0, lb = z1 - z0;
    const int shift = la >= lb ? 0 : 1;      // đảm bảo c0→c1 là cạnh dài
    for (int i = 0; i < 4; ++i) corners[i] = c4[(i + shift) % 4];
    lenLong = std::max(la, lb);
    lenShort = std::min(la, lb);
    return lenShort > 0.05;
}

} // namespace poly
