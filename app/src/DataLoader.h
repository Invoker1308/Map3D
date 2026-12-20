#pragma once
#include "Geo.h"
#include <QByteArray>
#include <QImage>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QVector>
#include <functional>

// Tải dữ liệu cho một vùng: tile độ cao, dữ liệu OSM (Overpass), ảnh vệ tinh (tùy chọn).
// Mọi thứ được cache trên đĩa → lần sau mở lại vùng cũ không cần mạng.
class DataLoader : public QObject {
    Q_OBJECT
public:
    explicit DataLoader(QObject *parent = nullptr);
    void start(const Region &r, bool imagery, int texSize);
    QString cacheDir() const { return m_cacheDir; }

signals:
    void progress(const QString &msg, int done, int total);
    void finished(const QVector<QImage> &dem, const QByteArray &osm, const QImage &imagery, const QString &warning);

private:
    void fetch(const QUrl &url, const QString &cacheFile, std::function<void(const QByteArray &)> cb);
    void fetchOverpass(int mirror);
    void step(const QString &what);
    void checkDone();

    QNetworkAccessManager m_nam;
    QString m_cacheDir;
    int m_gen = 0;
    Region m_r;
    QVector<QImage> m_dem;
    QByteArray m_osm;
    QImage m_img;
    int m_imgK = 0;
    int m_pending = 0, m_total = 0, m_done = 0;
    QStringList m_warn;
};
