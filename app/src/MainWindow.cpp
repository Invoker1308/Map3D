#include "MainWindow.h"
#include "MapView.h"
#include "RegionPackage.h"
#include "SceneBuilder.h"
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

namespace {
struct Preset { const char *name; double lat, lon; };
const Preset kPresets[] = {
    { "Hòa Lạc – Khu CNC (điểm bạn chọn)", 21.0093062, 105.5311530 },
    { "Hà Nội – Quảng trường Ba Đình", 21.0363461, 105.8335150 },
    { "Hà Nội – Hồ Hoàn Kiếm", 21.0287, 105.8524 },
    { "Đà Nẵng – Sông Hàn", 16.0650, 108.2220 },
    { "TP.HCM – Quận 1", 10.7769, 106.7009 },
};
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(tr("Map3D – Bản đồ 3D từ OpenStreetMap"));
    m_view = new MapView(this);
    m_loader = new DataLoader(this);

    // ---------------- bảng điều khiển
    auto *panel = new QWidget(this);
    panel->setFixedWidth(300);
    auto *pv = new QVBoxLayout(panel);

    auto *gArea = new QGroupBox(tr("Khu vực"), panel);
    auto *fa = new QFormLayout(gArea);
    m_preset = new QComboBox(gArea);
    for (const Preset &p : kPresets) m_preset->addItem(QString::fromUtf8(p.name));
    m_preset->addItem(tr("Tùy chỉnh…"));
    m_lat = new QDoubleSpinBox(gArea);
    m_lat->setRange(-85, 85); m_lat->setDecimals(7); m_lat->setValue(kPresets[0].lat);
    m_lon = new QDoubleSpinBox(gArea);
    m_lon->setRange(-180, 180); m_lon->setDecimals(7); m_lon->setValue(kPresets[0].lon);
    m_radius = new QDoubleSpinBox(gArea);
    m_radius->setRange(0.3, 5.0); m_radius->setSingleStep(0.5); m_radius->setDecimals(1); m_radius->setValue(1.0);
    m_radius->setSuffix(" km");
    m_ground = new QComboBox(gArea);
    m_ground->addItems({ tr("Bản đồ (OSM)"), tr("Ảnh vệ tinh (Esri)") });
    fa->addRow(m_preset);
    fa->addRow(tr("Vĩ độ"), m_lat);
    fa->addRow(tr("Kinh độ"), m_lon);
    fa->addRow(tr("Bán kính"), m_radius);
    fa->addRow(tr("Mặt đất"), m_ground);
    m_build = new QPushButton(tr("Dựng mô hình"), gArea);
    m_build->setMinimumHeight(32);
    fa->addRow(m_build);
    pv->addWidget(gArea);

    // ---------------- dữ liệu offline
    auto *gOff = new QGroupBox(tr("Dữ liệu offline"), panel);
    auto *vo = new QVBoxLayout(gOff);
    m_saved = new QComboBox(gOff);
    m_saved->setToolTip(tr("Các gói vùng đã lưu trong thư mục data\\regions"));
    m_openSaved = new QPushButton(tr("Mở vùng đã lưu (không cần mạng)"), gOff);
    auto *row = new QHBoxLayout();
    auto *importBtn = new QPushButton(tr("Mở gói từ file…"), gOff);
    m_export = new QPushButton(tr("Lưu gói ra file…"), gOff);
    m_export->setEnabled(false);
    row->addWidget(importBtn);
    row->addWidget(m_export);
    auto *openDir = new QPushButton(tr("Mở thư mục dữ liệu"), gOff);
    auto *hint = new QLabel(tr("Mỗi lần tải xong, vùng được tự lưu thành 1 file .m3d. "
                               "Sang máy không có mạng: chép file .m3d vào thư mục <i>data\\regions</i> cạnh Map3D.exe "
                               "(hoặc dùng “Mở gói từ file…”)."), gOff);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray; font-size: 11px");
    vo->addWidget(m_saved);
    vo->addWidget(m_openSaved);
    vo->addLayout(row);
    vo->addWidget(openDir);
    vo->addWidget(hint);
    pv->addWidget(gOff);

    connect(m_openSaved, &QPushButton::clicked, this, [this] {
        const QString path = m_saved->currentData().toString();
        if (!path.isEmpty()) loadPackage(path);
    });
    connect(importBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Mở gói vùng"), AppPaths::regionsDir(), tr("Gói vùng Map3D (*.m3d)"));
        if (!path.isEmpty()) loadPackage(path);
    });
    connect(m_export, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Lưu gói vùng"),
                                                          QDir(AppPaths::regionsDir()).filePath(suggestedName() + ".m3d"),
                                                          tr("Gói vùng Map3D (*.m3d)"));
        if (!path.isEmpty()) saveCurrentPackage(path);
    });
    connect(openDir, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(AppPaths::dataDir())); });
    connect(&m_saveWatcher, &QFutureWatcher<QString>::finished, this, [this] {
        const QString err = m_saveWatcher.result();
        if (err.startsWith("OK:")) {
            refreshSaved(err.mid(3));
            m_status->setText(m_status->text() + tr("\nĐã lưu gói offline: %1").arg(QFileInfo(err.mid(3)).fileName()));
        } else {
            m_status->setText(m_status->text() + "\n" + err);
        }
    });
    refreshSaved();

    connect(m_preset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int i) {
        if (i < 0 || i >= int(sizeof(kPresets) / sizeof(kPresets[0]))) return;
        m_lat->setValue(kPresets[i].lat);
        m_lon->setValue(kPresets[i].lon);
    });
    connect(m_build, &QPushButton::clicked, this, &MainWindow::startBuild);

    auto *gView = new QGroupBox(tr("Hiển thị"), panel);
    auto *fv = new QFormLayout(gView);
    auto check = [&](const QString &label, bool on, std::function<void(bool)> apply) {
        auto *c = new QCheckBox(label, gView);
        c->setChecked(on);
        connect(c, &QCheckBox::toggled, this, [this, apply](bool v) { apply(v); m_view->update(); });
        fv->addRow(c);
    };
    MapView::Settings &S = m_view->settings();
    check(tr("Bóng đổ"), S.shadows, [&S](bool v) { S.shadows = v; });
    check(tr("Cây xanh 3D"), S.trees, [&S](bool v) { S.trees = v; });
    check(tr("Cửa sổ trên tường"), S.windows, [&S](bool v) { S.windows = v; });
    check(tr("Đường 3D"), S.roads, [&S](bool v) { S.roads = v; });
    check(tr("Tên đường"), S.labels, [&S](bool v) { S.labels = v; });
    check(tr("Wireframe (xem lưới, LOD)"), S.wireframe, [&S](bool v) { S.wireframe = v; });
    addSlider(fv, tr("Phóng đại độ cao"), 10, 30, 10, [&S](int v) { S.exag = v / 10.f; });
    addSlider(fv, tr("Hướng nắng"), 0, 359, int(S.sunAzimuth), [&S](int v) { S.sunAzimuth = float(v); });
    addSlider(fv, tr("Độ cao mặt trời"), 8, 85, int(S.sunElevation), [&S](int v) { S.sunElevation = float(v); });
    pv->addWidget(gView);

    m_progress = new QProgressBar(panel);
    m_progress->setTextVisible(false);
    m_progress->setMaximumHeight(8);
    m_status = new QLabel(tr("Chọn khu vực rồi bấm “Dựng mô hình”."), panel);
    m_status->setWordWrap(true);
    pv->addWidget(m_progress);
    pv->addWidget(m_status);
    pv->addStretch(1);
    auto *help = new QLabel(tr("<b>Điều khiển</b><br>Chuột trái: kéo bản đồ<br>Chuột phải / Ctrl+trái: xoay<br>Con lăn: phóng to/thu nhỏ"), panel);
    help->setWordWrap(true);
    pv->addWidget(help);
    m_glInfo = new QLabel(panel);
    m_glInfo->setWordWrap(true);
    m_glInfo->setStyleSheet("color: gray; font-size: 10px");
    pv->addWidget(m_glInfo);
    auto *attr = new QLabel(tr("Dữ liệu: © OpenStreetMap contributors · Độ cao: AWS Terrain Tiles · Ảnh: © Esri, Maxar"), panel);
    attr->setWordWrap(true);
    attr->setStyleSheet("color: gray; font-size: 10px");
    pv->addWidget(attr);

    auto *central = new QWidget(this);
    auto *h = new QHBoxLayout(central);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(panel);
    h->addWidget(m_view, 1);
    setCentralWidget(central);

    m_stats = new QLabel(this);
    statusBar()->addWidget(m_stats, 1);
    connect(m_view, &MapView::statsChanged, m_stats, &QLabel::setText);
    connect(m_view, &MapView::glReady, this, [this] {
        m_glInfo->setText(m_view->glInfo() + tr("\nCache: %1").arg(m_loader->cacheDir()));
        if (!m_view->glOk()) QMessageBox::critical(this, tr("Lỗi OpenGL"), m_view->glInfo());
    });

    connect(m_loader, &DataLoader::progress, this, [this](const QString &msg, int done, int total) {
        m_status->setText(msg);
        m_progress->setRange(0, std::max(total, 1));
        m_progress->setValue(done);
    });
    connect(m_loader, &DataLoader::finished, this,
            [this](const QVector<QImage> &dem, const QByteArray &osm, const QImage &imagery, const QString &warning) {
                m_lastDem = dem;
                m_lastOsm = osm;
                m_lastImagery = imagery;
                bool anyDem = false;
                for (const QImage &i : dem) anyDem |= !i.isNull();
                m_haveData = anyDem;
                m_export->setEnabled(anyDem);
                // tự lưu gói offline khi tải được dữ liệu (độ cao + OSM)
                if (anyDem && !osm.isEmpty())
                    saveCurrentPackage(QDir(AppPaths::regionsDir()).filePath(suggestedName() + ".m3d"));
                onDataLoaded(dem, osm, imagery, warning);
            });
    connect(&m_watcher, &QFutureWatcher<std::shared_ptr<SceneData>>::finished, this, &MainWindow::onSceneBuilt);

    // đổi kiểu mặt đất sau khi đã dựng: dựng lại ngay từ dữ liệu đang có, không tải lại
    connect(m_ground, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (!m_haveData || !m_build->isEnabled()) return;   // chưa có vùng, hoặc đang tải/dựng
        if (idx == 1 && m_lastImagery.isNull()) {
            m_status->setText(tr("Vùng hiện tại chưa có ảnh vệ tinh. Bấm “Dựng mô hình” để tải ảnh (cần mạng)."));
            return;
        }
        m_build->setEnabled(false);
        onDataLoaded(m_lastDem, m_lastOsm, idx == 1 ? m_lastImagery : QImage(), QString());
    });
}

QSlider *MainWindow::addSlider(QFormLayout *form, const QString &label, int min, int max, int value, std::function<void(int)> apply)
{
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(min, max);
    s->setValue(value);
    connect(s, &QSlider::valueChanged, this, [this, apply](int v) { apply(v); m_view->update(); });
    form->addRow(label, s);
    return s;
}

void MainWindow::startBuild()
{
    if (!m_view->glOk()) {
        QMessageBox::warning(this, tr("Map3D"), m_view->glInfo());
        return;
    }
    m_region = Region::make(m_lat->value(), m_lon->value(), m_radius->value() * 1000.0);
    m_build->setEnabled(false);
    const int tex = std::min(8192, m_view->maxTextureSize());
    m_loader->start(m_region, m_ground->currentIndex() == 1, tex);
}

void MainWindow::onDataLoaded(const QVector<QImage> &dem, const QByteArray &osm, const QImage &imagery, const QString &warning)
{
    m_loadWarning = warning;
    m_status->setText(tr("Đang dựng hình học 3D (nhà, mái, đường, cây)…"));
    m_progress->setRange(0, 0);   // chạy vô định
    BuildInput in;
    in.region = m_region;
    in.dem = dem;
    in.osmJson = osm;
    in.imagery = imagery;
    in.texSize = std::min(8192, m_view->maxTextureSize());
    m_watcher.setFuture(QtConcurrent::run([in] { return buildScene(in); }));
}

void MainWindow::onSceneBuilt()
{
    std::shared_ptr<SceneData> sd = m_watcher.result();
    m_progress->setRange(0, 1);
    m_progress->setValue(1);
    m_build->setEnabled(true);
    QStringList msg;
    if (sd) {
        msg << tr("Xong: vùng %1 × %1 km · %2 nhà (%3 có cao độ thật) · %4 đường · %5 cây.")
                   .arg(sd->region.W / 1000.0, 0, 'f', 1).arg(sd->nBuildings).arg(sd->nRealHeight).arg(sd->nRoads).arg(sd->nTrees);
        if (!sd->warning.isEmpty()) msg << sd->warning;
    }
    if (!m_loadWarning.isEmpty()) msg << m_loadWarning;
    m_status->setText(msg.join("\n"));
    m_view->setScene(sd);
}

// =====================================================================  dữ liệu offline
QString MainWindow::suggestedName() const
{
    QString base;
    for (const Preset &p : kPresets)
        if (std::abs(p.lat - m_region.lat) < 1e-6 && std::abs(p.lon - m_region.lon) < 1e-6) base = QString::fromUtf8(p.name);
    if (base.isEmpty()) base = QString("Vung %1, %2").arg(m_region.lat, 0, 'f', 4).arg(m_region.lon, 0, 'f', 4);
    base += QString(" r%1km").arg(m_region.radius / 1000.0, 0, 'f', 1);
    if (!m_lastImagery.isNull()) base += " anh";
    base.replace(QRegularExpression("[\\/:*?\"<>|]"), "_");
    base.replace(QString::fromUtf8("–"), "-");
    return base;
}

void MainWindow::refreshSaved(const QString &select)
{
    m_saved->clear();
    const QFileInfoList files = QDir(AppPaths::regionsDir()).entryInfoList({ "*.m3d" }, QDir::Files, QDir::Time);
    for (const QFileInfo &fi : files) {
        RegionPackage h;
        const QString name = RegionPackage::readHeader(fi.filePath(), h) ? h.name : fi.completeBaseName();
        m_saved->addItem(QString("%1  (%2 MB)").arg(name).arg(fi.size() / 1048576.0, 0, 'f', 1), fi.filePath());
    }
    if (files.isEmpty()) m_saved->addItem(tr("(chưa có vùng nào được lưu)"));
    m_openSaved->setEnabled(!files.isEmpty());
    const int idx = select.isEmpty() ? -1 : m_saved->findData(select);
    if (idx >= 0) m_saved->setCurrentIndex(idx);
}

void MainWindow::saveCurrentPackage(const QString &path)
{
    if (!m_haveData) return;
    RegionPackage pkg;
    pkg.name = QFileInfo(path).completeBaseName();
    pkg.lat = m_region.lat;
    pkg.lon = m_region.lon;
    pkg.radius = m_region.radius;
    pkg.created = QDateTime::currentDateTime();
    pkg.osmJson = m_lastOsm;
    const QVector<QImage> dem = m_lastDem;
    const QImage img = m_lastImagery;
    // nén PNG/JPG ở thread nền để giao diện không bị khựng
    m_saveWatcher.setFuture(QtConcurrent::run([pkg, dem, img, path]() mutable -> QString {
        for (const QImage &d : dem) {
            QByteArray b;
            if (!d.isNull()) { QBuffer buf(&b); buf.open(QIODevice::WriteOnly); d.save(&buf, "PNG"); }
            pkg.demPng.push_back(b);
        }
        if (!img.isNull()) { QBuffer buf(&pkg.imageryJpg); buf.open(QIODevice::WriteOnly); img.save(&buf, "JPG", 90); }
        QString err;
        if (!pkg.save(path, &err)) return err;
        return "OK:" + path;
    }));
}

void MainWindow::loadPackage(const QString &path)
{
    if (!m_view->glOk()) { QMessageBox::warning(this, tr("Map3D"), m_view->glInfo()); return; }
    RegionPackage pkg;
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = pkg.load(path, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) { QMessageBox::warning(this, tr("Map3D"), err); return; }

    const Region r = Region::make(pkg.lat, pkg.lon, pkg.radius);
    if (pkg.demPng.size() != r.N * r.N) {
        QMessageBox::warning(this, tr("Map3D"), tr("Gói %1 không khớp dữ liệu độ cao (cần %2 tile, có %3).")
                                                    .arg(QFileInfo(path).fileName()).arg(r.N * r.N).arg(pkg.demPng.size()));
        return;
    }
    QVector<QImage> dem;
    for (const QByteArray &b : pkg.demPng) { QImage i; if (!b.isEmpty()) i.loadFromData(b, "PNG"); dem << i; }
    QImage imagery;
    if (!pkg.imageryJpg.isEmpty()) imagery.loadFromData(pkg.imageryJpg, "JPG");

    QString note = tr("Dữ liệu offline: %1 (lưu lúc %2)").arg(pkg.name, pkg.created.toString("dd/MM/yyyy HH:mm"));
    if (pkg.osmJson.isEmpty()) note += tr("\nGói không có dữ liệu OSM → chỉ có địa hình.");
    // gói có ảnh vệ tinh thì hiển thị ảnh vệ tinh (đổi lại sang bản đồ bằng ô "Mặt đất", không cần mạng)
    const bool useImagery = !imagery.isNull();
    if (!useImagery && m_ground->currentIndex() == 1) note += tr("\nGói này không có ảnh vệ tinh → dùng bản đồ OSM.");

    // hiển thị lại thông số của vùng trong gói
    m_preset->blockSignals(true);
    m_preset->setCurrentIndex(m_preset->count() - 1);
    m_preset->blockSignals(false);
    m_ground->blockSignals(true);
    m_ground->setCurrentIndex(useImagery ? 1 : 0);
    m_ground->blockSignals(false);
    m_lat->setValue(pkg.lat);
    m_lon->setValue(pkg.lon);
    m_radius->setValue(pkg.radius / 1000.0);

    m_region = r;
    m_lastDem = dem;
    m_lastOsm = pkg.osmJson;
    m_lastImagery = imagery;
    m_haveData = true;
    m_export->setEnabled(true);
    m_build->setEnabled(false);
    onDataLoaded(dem, pkg.osmJson, imagery, note);
}
