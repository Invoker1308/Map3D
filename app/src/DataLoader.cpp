#include "DataLoader.h"
#include "OsmParser.h"
#include "RegionPackage.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace {
const QByteArray kUserAgent = "Map3D/0.1 (Qt desktop prototype)";
const QStringList kOverpass = {
    "https://overpass-api.de/api/interpreter",
    "https://overpass.private.coffee/api/interpreter",
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
};
}

DataLoader::DataLoader(QObject *parent) : QObject(parent)
{
    m_cacheDir = AppPaths::cacheDir();   // thư mục "data/cache" cạnh exe (mang đi được)
}

void DataLoader::start(const Region &r, bool imagery, int texSize)
{
    const int gen = ++m_gen;
    m_r = r;
    m_dem = QVector<QImage>(r.N * r.N);
    m_osm.clear();
    m_img = QImage();
    m_warn.clear();
    m_done = 0;

    int k = 0, M = 0;
    if (imagery) {
        k = 3;
        while (k > 0 && r.N * 256 * (1 << k) > texSize) --k;
        M = r.N << k;
        m_img = QImage(M * 256, M * 256, QImage::Format_RGB32);
        m_img.fill(QColor(0x55, 0x66, 0x55));
    }
    m_imgK = k;
    m_total = m_pending = r.N * r.N + 1 + M * M;
    emit progress(tr("Bắt đầu tải dữ liệu…"), 0, m_total);

    // ---- độ cao (Terrarium)
    for (int j = 0; j < r.N; ++j)
        for (int i = 0; i < r.N; ++i) {
            const int x = r.tx0 + i, y = r.ty0 + j, idx = j * r.N + i;
            const QUrl url(QString("https://s3.amazonaws.com/elevation-tiles-prod/terrarium/14/%1/%2.png").arg(x).arg(y));
            fetch(url, QString("%1/dem/14/%2/%3.png").arg(m_cacheDir).arg(x).arg(y), [this, gen, idx](const QByteArray &d) {
                if (gen != m_gen) return;
                if (d.isEmpty() || !m_dem[idx].loadFromData(d)) m_warn << tr("Thiếu 1 tile độ cao");
                step(tr("độ cao"));
            });
        }

    // ---- ảnh vệ tinh (Esri World Imagery)
    for (int j = 0; j < M; ++j)
        for (int i = 0; i < M; ++i) {
            const int z = 14 + k, x = (r.tx0 << k) + i, y = (r.ty0 << k) + j;
            const QUrl url(QString("https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/%1/%2/%3").arg(z).arg(y).arg(x));
            fetch(url, QString("%1/esri/%2/%3/%4.jpg").arg(m_cacheDir).arg(z).arg(x).arg(y), [this, gen, i, j](const QByteArray &d) {
                if (gen != m_gen) return;
                QImage tile;
                if (!d.isEmpty() && tile.loadFromData(d)) {
                    QPainter p(&m_img);
                    p.drawImage(i * 256, j * 256, tile);
                }
                step(tr("ảnh vệ tinh"));
            });
        }

    // ---- OSM
    fetchOverpass(0);
}

void DataLoader::fetch(const QUrl &url, const QString &cacheFile, std::function<void(const QByteArray &)> cb)
{
    QFile cached(cacheFile);
    if (cached.exists() && cached.open(QIODevice::ReadOnly)) {
        const QByteArray d = cached.readAll();
        QTimer::singleShot(0, this, [cb, d] { cb(d); });
        return;
    }
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    QNetworkReply *rep = m_nam.get(req);
    connect(rep, &QNetworkReply::finished, this, [rep, cacheFile, cb] {
        QByteArray d;
        const int code = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (rep->error() == QNetworkReply::NoError && code == 200) {
            d = rep->readAll();
            QDir().mkpath(QFileInfo(cacheFile).path());
            QFile f(cacheFile);
            if (f.open(QIODevice::WriteOnly)) f.write(d);
        }
        rep->deleteLater();
        cb(d);
    });
}

void DataLoader::fetchOverpass(int mirror)
{
    const int gen = m_gen;
    const QString query = osm::overpassQuery(m_r);
    const QString key = QCryptographicHash::hash(query.toUtf8(), QCryptographicHash::Sha1).toHex();
    const QString cacheFile = QString("%1/osm/%2.json").arg(m_cacheDir, key);

    if (mirror == 0) {
        QFile f(cacheFile);
        if (f.exists() && f.open(QIODevice::ReadOnly)) {
            m_osm = f.readAll();
            QTimer::singleShot(0, this, [this, gen] { if (gen == m_gen) step(tr("OSM (cache)")); });
            return;
        }
    }
    if (mirror >= kOverpass.size()) {
        m_warn << tr("Không tải được dữ liệu OpenStreetMap: tất cả máy chủ Overpass đều lỗi. Thử lại sau ít phút.");
        step(tr("OSM"));
        return;
    }
    emit progress(tr("Đang tải dữ liệu OSM từ %1…").arg(QUrl(kOverpass[mirror]).host()), m_done, m_total);

    QNetworkRequest req{ QUrl(kOverpass[mirror]) };
    req.setRawHeader("User-Agent", kUserAgent);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QNetworkReply *rep = m_nam.post(req, "data=" + QUrl::toPercentEncoding(query));
    auto *timer = new QTimer(rep);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    timer->start(200000);

    connect(rep, &QNetworkReply::finished, this, [this, rep, gen, mirror, cacheFile] {
        rep->deleteLater();
        if (gen != m_gen) return;
        const QByteArray d = rep->readAll();
        const int code = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool good = rep->error() == QNetworkReply::NoError && code == 200 &&
                    d.trimmed().startsWith('{') && d.contains("\"elements\"");
        // Overpass đôi khi trả 200 nhưng kèm lỗi runtime (timeout, hết bộ nhớ…)
        if (good && d.contains("\"remark\"") && (d.contains("runtime error") || d.contains("Query timed out"))) good = false;
        if (!good) { fetchOverpass(mirror + 1); return; }
        QDir().mkpath(QFileInfo(cacheFile).path());
        QFile f(cacheFile);
        if (f.open(QIODevice::WriteOnly)) f.write(d);
        m_osm = d;
        step(tr("OSM"));
    });
}

void DataLoader::step(const QString &what)
{
    ++m_done;
    --m_pending;
    emit progress(tr("Đang tải %1… %2/%3").arg(what).arg(m_done).arg(m_total), m_done, m_total);
    checkDone();
}

void DataLoader::checkDone()
{
    if (m_pending > 0) return;
    m_warn.removeDuplicates();
    emit finished(m_dem, m_osm, m_img, m_warn.join('\n'));
}
