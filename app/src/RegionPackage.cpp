#include "RegionPackage.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
const QByteArray kMagic = "MAP3DPKG";
const quint32 kVersion = 1;
}

namespace AppPaths {
QString dataDir()
{
    static const QString dir = [] {
        const QString portable = QCoreApplication::applicationDirPath() + "/data";
        QDir().mkpath(portable);
        QFile probe(portable + "/.write_test");
        if (probe.open(QIODevice::WriteOnly)) {
            probe.close();
            probe.remove();
            return portable;
        }
        const QString app = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(app);
        return app;
    }();
    return dir;
}
QString cacheDir() { const QString d = dataDir() + "/cache"; QDir().mkpath(d); return d; }
QString regionsDir() { const QString d = dataDir() + "/regions"; QDir().mkpath(d); return d; }
}

bool RegionPackage::save(const QString &path, QString *error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);   // ghi file tạm rồi đổi tên → không hỏng gói cũ nếu lỗi giữa chừng
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QCoreApplication::translate("RegionPackage", "Không ghi được %1").arg(path);
        return false;
    }
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_5_12);
    s.writeRawData(kMagic.constData(), kMagic.size());
    s << kVersion << name << lat << lon << radius << created;
    s << demPng << qCompress(osmJson, 6) << imageryJpg;
    if (s.status() != QDataStream::Ok || !f.commit()) {
        if (error) *error = QCoreApplication::translate("RegionPackage", "Lỗi khi ghi %1").arg(path);
        return false;
    }
    return true;
}

static bool openPkg(QFile &f, QDataStream &s, quint32 &ver)
{
    if (!f.open(QIODevice::ReadOnly)) return false;
    s.setDevice(&f);
    s.setVersion(QDataStream::Qt_5_12);
    QByteArray magic(kMagic.size(), '\0');
    if (s.readRawData(magic.data(), magic.size()) != magic.size() || magic != kMagic) return false;
    s >> ver;
    return ver >= 1 && ver <= kVersion;
}

bool RegionPackage::readHeader(const QString &path, RegionPackage &out)
{
    QFile f(path);
    QDataStream s;
    quint32 ver = 0;
    if (!openPkg(f, s, ver)) return false;
    s >> out.name >> out.lat >> out.lon >> out.radius >> out.created;
    return s.status() == QDataStream::Ok;
}

bool RegionPackage::load(const QString &path, QString *error)
{
    QFile f(path);
    QDataStream s;
    quint32 ver = 0;
    if (!openPkg(f, s, ver)) {
        if (error) *error = QCoreApplication::translate("RegionPackage", "%1 không phải gói vùng Map3D hợp lệ").arg(QFileInfo(path).fileName());
        return false;
    }
    QByteArray osmZ;
    s >> name >> lat >> lon >> radius >> created >> demPng >> osmZ >> imageryJpg;
    if (s.status() != QDataStream::Ok) {
        if (error) *error = QCoreApplication::translate("RegionPackage", "Gói %1 bị hỏng hoặc chưa chép xong").arg(QFileInfo(path).fileName());
        return false;
    }
    osmJson = osmZ.isEmpty() ? QByteArray() : qUncompress(osmZ);
    return true;
}
