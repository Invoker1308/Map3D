#pragma once
#include "DataLoader.h"
#include "SceneData.h"
#include <QFutureWatcher>
#include <QMainWindow>
#include <functional>
#include <memory>

class MapView;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    void startBuild();
    void onDataLoaded(const QVector<QImage> &dem, const QByteArray &osm, const QImage &imagery, const QString &warning);
    void onSceneBuilt();
    QSlider *addSlider(QFormLayout *form, const QString &label, int min, int max, int value, std::function<void(int)> apply);

    // ---- dữ liệu offline
    void refreshSaved(const QString &select = QString());
    void loadPackage(const QString &path);
    void saveCurrentPackage(const QString &path);
    QString suggestedName() const;

    MapView *m_view = nullptr;
    DataLoader *m_loader = nullptr;
    QFutureWatcher<std::shared_ptr<SceneData>> m_watcher;

    QComboBox *m_preset = nullptr;
    QDoubleSpinBox *m_lat = nullptr, *m_lon = nullptr, *m_radius = nullptr;
    QComboBox *m_ground = nullptr;
    QPushButton *m_build = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_status = nullptr, *m_stats = nullptr, *m_glInfo = nullptr;

    QComboBox *m_saved = nullptr;
    QPushButton *m_openSaved = nullptr, *m_export = nullptr;
    QFutureWatcher<QString> m_saveWatcher;

    Region m_region;
    QString m_loadWarning;
    // dữ liệu thô của vùng đang hiển thị (để lưu thành gói)
    QVector<QImage> m_lastDem;
    QByteArray m_lastOsm;
    QImage m_lastImagery;
    bool m_haveData = false;
};
