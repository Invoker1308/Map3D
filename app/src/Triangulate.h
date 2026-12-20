#pragma once
#include <QPointF>
#include <vector>

using Ring = std::vector<QPointF>;

namespace poly {
double signedArea(const Ring &r);
QPointF centroid(const Ring &r);
bool pointInRing(const QPointF &p, const Ring &r);
// even-odd trên nhiều vòng (vòng ngoài + lỗ)
bool pointInRings(const QPointF &p, const std::vector<Ring> &rings);
// Tam giác hóa đa giác (vòng đầu là vòng ngoài, các vòng sau là lỗ) bằng ear clipping.
// Trả về danh sách điểm, cứ 3 điểm là 1 tam giác (ngược chiều kim đồng hồ trong mặt phẳng x/z-up).
std::vector<QPointF> triangulate(const std::vector<Ring> &rings);
// Hình chữ nhật xoay có diện tích nhỏ nhất bao đa giác (rotating calipers trên bao lồi).
// axisLong: vector đơn vị theo cạnh dài; trả về false nếu suy biến.
bool minAreaRect(const Ring &r, QPointF corners[4], double &lenLong, double &lenShort);
}
