#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

// Thư mục dữ liệu: ưu tiên "data" cạnh file exe (mang đi được), không ghi được thì dùng AppData.
namespace AppPaths {
QString dataDir();
QString cacheDir();     // cache tile/OSM khi tải qua mạng
QString regionsDir();   // nơi lưu các gói vùng .m3d
}

// Gói vùng: 1 file chứa đủ dữ liệu để dựng lại vùng mà không cần mạng.
struct RegionPackage {
    QString name;
    double lat = 0, lon = 0, radius = 1000;   // radius (m)
    QDateTime created;
    QVector<QByteArray> demPng;   // N*N tile Terrarium (PNG, giữ nguyên giá trị độ cao)
    QByteArray osmJson;           // kết quả Overpass (lưu nén)
    QByteArray imageryJpg;        // ảnh vệ tinh ghép (có thể rỗng)

    bool save(const QString &path, QString *error) const;
    bool load(const QString &path, QString *error);   // đọc đầy đủ
    static bool readHeader(const QString &path, RegionPackage &out);   // chỉ đọc thông tin, không đọc dữ liệu
};
