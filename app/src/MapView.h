#pragma once
#include "SceneData.h"
#include <QElapsedTimer>
#include <QMatrix4x4>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>
#include <QVector3D>
#include <QVector2D>
#include <QVector4D>
#include <memory>
#include <vector>

// Renderer OpenGL 3.3 core:
//  - địa hình chia chunk, 4 mức LOD theo khoảng cách + frustum culling
//  - nhà/đường gộp theo ô lưới 400 m → mỗi ô 1 draw call
//  - cây vẽ bằng instancing theo ô, giới hạn tầm nhìn
//  - bóng đổ (shadow map 4096, PCF 3×3) bám theo vùng camera đang nhìn
class MapView : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
    Q_OBJECT
public:
    struct Settings {
        float exag = 1.0f;
        bool shadows = true, trees = true, windows = true, roads = true, labels = true, wireframe = false;
        float sunAzimuth = 135.f, sunElevation = 42.f;   // độ
    };

    explicit MapView(QWidget *parent = nullptr);
    ~MapView() override;

    void setScene(std::shared_ptr<SceneData> scene);
    Settings &settings() { return m_set; }
    int maxTextureSize() const { return m_maxTex; }
    QString glInfo() const { return m_glInfo; }
    bool glOk() const { return m_glOk; }

signals:
    void statsChanged(const QString &text);
    void glReady();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;

private:
    struct Mesh { GLuint vao = 0, vbo = 0, ibo = 0; GLsizei count = 0; };
    struct GChunk { Mesh lod[4]; float minX, maxX, minZ, maxZ, minH, maxH; };
    struct GCell { Mesh b, r, l; float minX, maxX, minZ, maxZ, minH, maxH, maxRel; };
    struct Frustum {
        QVector4D p[6];
        static Frustum from(const QMatrix4x4 &m);
        bool box(const QVector3D &mn, const QVector3D &mx) const;
    };
    struct Lighting { QVector3D sun; QMatrix4x4 lightVP; float shadowOffset = 0.3f; bool shadows = false; };

    bool buildProgram(QOpenGLShaderProgram &p, const QString &vert, const QString &frag, bool lit);
    void setFrameUniforms(QOpenGLShaderProgram &p, const QMatrix4x4 &vp, const Lighting &L);
    void uploadScene();
    void releaseScene();
    void deleteMesh(Mesh &m);
    void clampTarget();
    QVector3D eye() const;
    float cellMaxY(const GCell &c) const;

    void drawTerrain(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &eye);
    void drawBuildings(QOpenGLShaderProgram &p, const Frustum &fr);
    void drawRoads(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &eye);
    void drawTrees(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &eye, float maxDist);
    void drawLabels(const Frustum &fr, const QVector3D &eye, const QMatrix4x4 &vp);

    // ---- dữ liệu cảnh
    std::shared_ptr<SceneData> m_scene;
    bool m_needUpload = false;
    std::vector<GChunk> m_chunks;
    std::vector<GCell> m_cells;
    Mesh m_tree[2];
    GLuint m_treeInst[2] = { 0, 0 };
    std::vector<std::pair<int, int>> m_treeRange[2];
    float m_chunkSize = 400.f;
    GLuint m_groundTex = 0, m_labelTex = 0;

    // ---- tài nguyên GL cố định
    QOpenGLShaderProgram m_pTerrain, m_pTerrainD, m_pBuilding, m_pBuildingD, m_pRoad, m_pTree, m_pTreeD, m_pSky, m_pLabel;
    GLuint m_shadowFbo = 0, m_shadowTex = 0, m_emptyVao = 0, m_quadVbo = 0;
    int m_shadowSize = 4096;
    int m_maxTex = 4096;
    float m_maxAniso = 1.f;
    bool m_glOk = false;
    QString m_glInfo;

    // ---- camera quỹ đạo
    QVector3D m_target;
    float m_dist = 1500.f, m_yaw = 0.6f, m_pitch = 0.75f, m_fov = 45.f;
    QPoint m_lastMouse;

    Settings m_set;

    // ---- thống kê
    QElapsedTimer m_clock;
    qint64 m_lastStat = 0;
    int m_frames = 0, m_drawCalls = 0;
    qint64 m_tris = 0;
    double m_cpuMsAcc = 0;
};
