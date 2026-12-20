#include "MapView.h"
#include <QFile>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QRegularExpression>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <cmath>

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

namespace {
// Đọc shader từ resource, bỏ comment: GLSL 3.30 chỉ cho phép ASCII, comment tiếng Việt
// có dấu có thể làm một số driver từ chối biên dịch.
QString readRes(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QString s = QString::fromUtf8(f.readAll());
    s.remove(QRegularExpression("//[^\n]*"));
    return s;
}
const QVector3D kHorizon(0.82f, 0.86f, 0.92f);
const QVector3D kZenith(0.40f, 0.57f, 0.82f);
constexpr float kRoadDist = 2600.f;    // ngoài khoảng này đường chỉ còn trên texture mặt đất
constexpr float kTreeDist = 2800.f;
constexpr float kTreeShadowDist = 1200.f;
}

// =====================================================================  frustum
MapView::Frustum MapView::Frustum::from(const QMatrix4x4 &m)
{
    Frustum f;
    const QVector4D r0 = m.row(0), r1 = m.row(1), r2 = m.row(2), r3 = m.row(3);
    f.p[0] = r3 + r0; f.p[1] = r3 - r0;
    f.p[2] = r3 + r1; f.p[3] = r3 - r1;
    f.p[4] = r3 + r2; f.p[5] = r3 - r2;
    return f;
}

bool MapView::Frustum::box(const QVector3D &mn, const QVector3D &mx) const
{
    for (const QVector4D &pl : p) {
        const QVector3D v(pl.x() >= 0 ? mx.x() : mn.x(), pl.y() >= 0 ? mx.y() : mn.y(), pl.z() >= 0 ? mx.z() : mn.z());
        if (pl.x() * v.x() + pl.y() * v.y() + pl.z() * v.z() + pl.w() < 0) return false;
    }
    return true;
}

// =====================================================================  khởi tạo
MapView::MapView(QWidget *parent) : QOpenGLWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(400, 300);
}

MapView::~MapView()
{
    if (!m_glOk) return;
    makeCurrent();
    releaseScene();
    if (m_shadowFbo) glDeleteFramebuffers(1, &m_shadowFbo);
    if (m_shadowTex) glDeleteTextures(1, &m_shadowTex);
    if (m_emptyVao) glDeleteVertexArrays(1, &m_emptyVao);
    if (m_quadVbo) glDeleteBuffers(1, &m_quadVbo);
    doneCurrent();
}

bool MapView::buildProgram(QOpenGLShaderProgram &p, const QString &vert, const QString &frag, bool lit)
{
    const QString header = "#version 330 core\n";
    const QString vs = header + readRes(":/shaders/" + vert);
    const QString fs = header + (lit ? readRes(":/shaders/common.glsl") : QString()) + readRes(":/shaders/" + frag);
    if (!p.addShaderFromSourceCode(QOpenGLShader::Vertex, vs) || !p.addShaderFromSourceCode(QOpenGLShader::Fragment, fs) || !p.link()) {
        qWarning("Shader %s/%s lỗi: %s", qPrintable(vert), qPrintable(frag), qPrintable(p.log()));
        return false;
    }
    return true;
}

void MapView::initializeGL()
{
    const QSurfaceFormat fmt = context()->format();
    if (!initializeOpenGLFunctions() || fmt.majorVersion() * 10 + fmt.minorVersion() < 33) {
        m_glInfo = tr("Cần OpenGL 3.3 trở lên (máy đang có %1.%2)").arg(fmt.majorVersion()).arg(fmt.minorVersion());
        emit glReady();
        return;
    }
    m_glInfo = QString("OpenGL %1 – %2")
                   .arg(reinterpret_cast<const char *>(glGetString(GL_VERSION)))
                   .arg(reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m_maxTex);
    if (context()->hasExtension("GL_EXT_texture_filter_anisotropic") || context()->hasExtension("GL_ARB_texture_filter_anisotropic"))
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m_maxAniso);

    bool ok = true;
    ok &= buildProgram(m_pTerrain, "terrain.vert", "terrain.frag", true);
    ok &= buildProgram(m_pTerrainD, "terrain.vert", "depth.frag", false);
    ok &= buildProgram(m_pBuilding, "building.vert", "building.frag", true);
    ok &= buildProgram(m_pBuildingD, "building.vert", "depth.frag", false);
    ok &= buildProgram(m_pRoad, "road.vert", "road.frag", true);
    ok &= buildProgram(m_pTree, "tree.vert", "tree.frag", true);
    ok &= buildProgram(m_pTreeD, "tree.vert", "depth.frag", false);
    ok &= buildProgram(m_pSky, "sky.vert", "sky.frag", false);
    ok &= buildProgram(m_pLabel, "label.vert", "label.frag", false);
    if (!ok) {
        m_glInfo += tr(" – lỗi biên dịch shader (xem log)");
        emit glReady();
        return;
    }

    glGenVertexArrays(1, &m_emptyVao);
    // ô vuông đơn vị cho chữ (instancing): 4 góc, vẽ bằng triangle strip
    const float quad[8] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glGenBuffers(1, &m_quadVbo);
    glBindBuffer(GL_ARRAY_BUFFER, m_quadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);

    // shadow map
    m_shadowSize = std::min(4096, m_maxTex);
    glGenTextures(1, &m_shadowTex);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, m_shadowSize, m_shadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &m_shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadowTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) qWarning("Shadow FBO không hoàn chỉnh");
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());

    m_glOk = true;
    m_clock.start();
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] { update(); });   // vẽ liên tục
    emit glReady();
}

void MapView::resizeGL(int, int) {}

// =====================================================================  upload cảnh
void MapView::setScene(std::shared_ptr<SceneData> scene)
{
    m_scene = std::move(scene);
    m_needUpload = true;
    if (m_scene) {
        m_target = QVector3D(0, 0, 0);
        m_dist = float(std::clamp(m_scene->region.radius * 1.3, 300.0, 9000.0));
        m_yaw = 0.55f;
        m_pitch = 0.72f;
    }
    update();
}

void MapView::deleteMesh(Mesh &m)
{
    if (m.vao) glDeleteVertexArrays(1, &m.vao);
    if (m.vbo) glDeleteBuffers(1, &m.vbo);
    if (m.ibo) glDeleteBuffers(1, &m.ibo);
    m = Mesh();
}

void MapView::releaseScene()
{
    for (GChunk &c : m_chunks) for (Mesh &m : c.lod) deleteMesh(m);
    for (GCell &c : m_cells) { deleteMesh(c.b); deleteMesh(c.r); deleteMesh(c.l); }
    m_chunks.clear();
    m_cells.clear();
    for (int t = 0; t < 2; ++t) {
        deleteMesh(m_tree[t]);
        if (m_treeInst[t]) glDeleteBuffers(1, &m_treeInst[t]);
        m_treeInst[t] = 0;
        m_treeRange[t].clear();
    }
    if (m_groundTex) glDeleteTextures(1, &m_groundTex);
    if (m_labelTex) glDeleteTextures(1, &m_labelTex);
    m_groundTex = m_labelTex = 0;
}

void MapView::uploadScene()
{
    releaseScene();
    if (!m_scene) return;
    SceneData &sd = *m_scene;
    auto attrib = [this](GLuint loc, GLint n, GLenum type, GLboolean norm, GLsizei stride, size_t off) {
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, n, type, norm, stride, reinterpret_cast<const void *>(off));
    };

    // ---- texture mặt đất
    if (!sd.ground.isNull()) {
        glGenTextures(1, &m_groundTex);
        glBindTexture(GL_TEXTURE_2D, m_groundTex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sd.ground.width(), sd.ground.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, sd.ground.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (m_maxAniso > 1.f) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(8.f, m_maxAniso));
    }

    // ---- atlas chữ tên đường
    if (!sd.labelAtlas.isNull()) {
        glGenTextures(1, &m_labelTex);
        glBindTexture(GL_TEXTURE_2D, m_labelTex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sd.labelAtlas.width(), sd.labelAtlas.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, sd.labelAtlas.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (m_maxAniso > 1.f) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(8.f, m_maxAniso));
    }

    // ---- địa hình
    m_chunkSize = sd.chunkSize;
    for (const TerrainChunk &tc : sd.chunks) {
        GChunk g{};
        g.minX = tc.minX; g.maxX = tc.maxX; g.minZ = tc.minZ; g.maxZ = tc.maxZ; g.minH = tc.minH; g.maxH = tc.maxH;
        for (int l = 0; l < 4; ++l) {
            Mesh &m = g.lod[l];
            glGenVertexArrays(1, &m.vao);
            glBindVertexArray(m.vao);
            glGenBuffers(1, &m.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(tc.verts[l].size() * sizeof(TerrainVert)), tc.verts[l].data(), GL_STATIC_DRAW);
            glGenBuffers(1, &m.ibo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(tc.idx[l].size() * sizeof(uint32_t)), tc.idx[l].data(), GL_STATIC_DRAW);
            attrib(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVert), 0);
            attrib(1, 2, GL_FLOAT, GL_FALSE, sizeof(TerrainVert), 12);
            attrib(2, 2, GL_FLOAT, GL_FALSE, sizeof(TerrainVert), 20);
            m.count = GLsizei(tc.idx[l].size());
        }
        m_chunks.push_back(g);
    }

    // ---- nhà + đường theo ô
    for (const Cell &c : sd.cells) {
        GCell g{};
        g.minX = c.minX; g.maxX = c.maxX; g.minZ = c.minZ; g.maxZ = c.maxZ;
        g.minH = c.minH; g.maxH = std::max(c.maxH, c.maxBase); g.maxRel = c.maxRel;
        if (!c.bverts.empty()) {
            Mesh &m = g.b;
            glGenVertexArrays(1, &m.vao);
            glBindVertexArray(m.vao);
            glGenBuffers(1, &m.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(c.bverts.size() * sizeof(BuildingVert)), c.bverts.data(), GL_STATIC_DRAW);
            attrib(0, 3, GL_FLOAT, GL_FALSE, sizeof(BuildingVert), 0);
            attrib(1, 1, GL_FLOAT, GL_FALSE, sizeof(BuildingVert), 12);
            attrib(2, 4, GL_BYTE, GL_TRUE, sizeof(BuildingVert), 16);
            attrib(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(BuildingVert), 20);
            attrib(4, 2, GL_FLOAT, GL_FALSE, sizeof(BuildingVert), 24);
            m.count = GLsizei(c.bverts.size());
        }
        if (!c.rverts.empty()) {
            Mesh &m = g.r;
            glGenVertexArrays(1, &m.vao);
            glBindVertexArray(m.vao);
            glGenBuffers(1, &m.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(c.rverts.size() * sizeof(RoadVert)), c.rverts.data(), GL_STATIC_DRAW);
            attrib(0, 4, GL_FLOAT, GL_FALSE, sizeof(RoadVert), 0);
            attrib(1, 3, GL_FLOAT, GL_FALSE, sizeof(RoadVert), 16);
            m.count = GLsizei(c.rverts.size());
        }
        if (!c.glyphs.empty()) {
            Mesh &m = g.l;   // count = số ký tự (instance)
            glGenVertexArrays(1, &m.vao);
            glBindVertexArray(m.vao);
            glBindBuffer(GL_ARRAY_BUFFER, m_quadVbo);
            attrib(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), 0);
            glGenBuffers(1, &m.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(c.glyphs.size() * sizeof(LabelGlyph)), c.glyphs.data(), GL_STATIC_DRAW);
            for (GLuint k = 0; k < 5; ++k) {
                attrib(1 + k, 4, GL_FLOAT, GL_FALSE, sizeof(LabelGlyph), k * 16);
                glVertexAttribDivisor(1 + k, 1);
            }
            m.count = GLsizei(c.glyphs.size());
        }
        m_cells.push_back(g);
    }

    // ---- cây (instancing)
    for (int t = 0; t < 2; ++t) {
        if (sd.treeMesh[t].empty() || sd.treeInst[t].empty()) continue;
        Mesh &m = m_tree[t];
        glGenVertexArrays(1, &m.vao);
        glBindVertexArray(m.vao);
        glGenBuffers(1, &m.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(sd.treeMesh[t].size() * sizeof(TreeVert)), sd.treeMesh[t].data(), GL_STATIC_DRAW);
        attrib(0, 3, GL_FLOAT, GL_FALSE, sizeof(TreeVert), 0);
        attrib(1, 3, GL_FLOAT, GL_FALSE, sizeof(TreeVert), 12);
        attrib(2, 3, GL_FLOAT, GL_FALSE, sizeof(TreeVert), 24);
        m.count = GLsizei(sd.treeMesh[t].size());
        glGenBuffers(1, &m_treeInst[t]);
        glBindBuffer(GL_ARRAY_BUFFER, m_treeInst[t]);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(sd.treeInst[t].size() * sizeof(TreeInst)), sd.treeInst[t].data(), GL_STATIC_DRAW);
        attrib(3, 4, GL_FLOAT, GL_FALSE, sizeof(TreeInst), 0);
        attrib(4, 1, GL_FLOAT, GL_FALSE, sizeof(TreeInst), 16);
        glVertexAttribDivisor(3, 1);
        glVertexAttribDivisor(4, 1);
        m_treeRange[t] = sd.treeRange[t];
    }
    glBindVertexArray(0);

    // giải phóng bản sao CPU (giữ lại heightmap để camera bám địa hình)
    sd.ground = QImage();
    sd.labelAtlas = QImage();
    for (TerrainChunk &tc : sd.chunks) for (int l = 0; l < 4; ++l) { std::vector<TerrainVert>().swap(tc.verts[l]); std::vector<uint32_t>().swap(tc.idx[l]); }
    for (Cell &c : sd.cells) {
        std::vector<BuildingVert>().swap(c.bverts);
        std::vector<RoadVert>().swap(c.rverts);
        std::vector<LabelGlyph>().swap(c.glyphs);
    }
    for (int t = 0; t < 2; ++t) std::vector<TreeInst>().swap(sd.treeInst[t]);
}

// =====================================================================  camera
QVector3D MapView::eye() const
{
    const float cp = std::cos(m_pitch), sp = std::sin(m_pitch);
    return m_target + QVector3D(cp * std::sin(m_yaw), sp, cp * std::cos(m_yaw)) * m_dist;
}

void MapView::clampTarget()
{
    if (!m_scene) return;
    const Region &r = m_scene->region;
    m_target.setX(float(std::clamp(double(m_target.x()), r.minX(), r.minX() + r.W)));
    m_target.setZ(float(std::clamp(double(m_target.z()), r.minZ(), r.minZ() + r.W)));
    m_target.setY(m_scene->terrain.at(m_target.x(), m_target.z()) * m_set.exag);
}

void MapView::mousePressEvent(QMouseEvent *e) { m_lastMouse = e->pos(); }
void MapView::mouseReleaseEvent(QMouseEvent *) {}

void MapView::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint d = e->pos() - m_lastMouse;
    m_lastMouse = e->pos();
    const bool rotate = (e->buttons() & (Qt::RightButton | Qt::MiddleButton)) ||
                        ((e->buttons() & Qt::LeftButton) && (e->modifiers() & Qt::ControlModifier));
    if (rotate) {
        m_yaw -= d.x() * 0.005f;
        m_pitch = std::clamp(m_pitch + d.y() * 0.005f, 0.08f, 1.52f);
    } else if (e->buttons() & Qt::LeftButton) {
        const float s = 2.f * m_dist * std::tan(qDegreesToRadians(m_fov) * 0.5f) / std::max(height(), 1);
        const QVector3D right(std::cos(m_yaw), 0, -std::sin(m_yaw));
        const QVector3D fwd(-std::sin(m_yaw), 0, -std::cos(m_yaw));
        m_target += (-right * float(d.x()) + fwd * float(d.y()) / std::max(std::sin(m_pitch), 0.35f)) * s;
    }
    update();
}

void MapView::wheelEvent(QWheelEvent *e)
{
    const float steps = e->angleDelta().y() / 120.f;
    const float maxD = m_scene ? float(m_scene->region.W * 1.8) : 20000.f;
    m_dist = std::clamp(m_dist * std::pow(0.85f, steps), 25.f, maxD);
    update();
}

// =====================================================================  vẽ
void MapView::setFrameUniforms(QOpenGLShaderProgram &p, const QMatrix4x4 &vp, const Lighting &L)
{
    const float el = qDegreesToRadians(m_set.sunElevation);
    const float sunI = 0.55f + 0.35f * std::sin(el);
    const float W = m_scene ? float(m_scene->region.W) : 5000.f;
    p.setUniformValue("uVP", vp);
    p.setUniformValue("uExag", m_set.exag);
    p.setUniformValue("uSunDir", L.sun);
    p.setUniformValue("uSunColor", QVector3D(1.0f, 0.95f, 0.86f) * sunI);
    p.setUniformValue("uSkyAmbient", QVector3D(0.60f, 0.64f, 0.72f));
    p.setUniformValue("uGroundAmbient", QVector3D(0.42f, 0.40f, 0.38f));
    p.setUniformValue("uCamPos", eye());
    p.setUniformValue("uFogColor", kHorizon);
    p.setUniformValue("uFogDensity", 0.75f / std::max(W, m_dist * 3.f));
    p.setUniformValue("uShadowMap", 1);
    p.setUniformValue("uLightVP", L.lightVP);
    p.setUniformValue("uShadows", L.shadows ? 1 : 0);
    p.setUniformValue("uShadowOffset", L.shadowOffset);
}

float MapView::cellMaxY(const GCell &c) const { return c.maxH * m_set.exag + c.maxRel + 20.f; }

void MapView::drawTerrain(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &e)
{
    const float ex = m_set.exag, cs = m_chunkSize;
    for (const GChunk &c : m_chunks) {
        if (!fr.box(QVector3D(c.minX, c.minH * ex - 30.f, c.minZ), QVector3D(c.maxX, c.maxH * ex + 1.f, c.maxZ))) continue;
        const QVector3D ctr((c.minX + c.maxX) * 0.5f, (c.minH + c.maxH) * 0.5f * ex, (c.minZ + c.maxZ) * 0.5f);
        const float d = (ctr - e).length();
        const int l = d < cs * 1.6f ? 0 : d < cs * 3.2f ? 1 : d < cs * 6.4f ? 2 : 3;
        glBindVertexArray(c.lod[l].vao);
        glDrawElements(GL_TRIANGLES, c.lod[l].count, GL_UNSIGNED_INT, nullptr);
        ++m_drawCalls;
        m_tris += c.lod[l].count / 3;
    }
    Q_UNUSED(p);
}

void MapView::drawBuildings(QOpenGLShaderProgram &p, const Frustum &fr)
{
    for (const GCell &c : m_cells) {
        if (!c.b.count) continue;
        if (!fr.box(QVector3D(c.minX, c.minH * m_set.exag - 10.f, c.minZ), QVector3D(c.maxX, cellMaxY(c), c.maxZ))) continue;
        glBindVertexArray(c.b.vao);
        glDrawArrays(GL_TRIANGLES, 0, c.b.count);
        ++m_drawCalls;
        m_tris += c.b.count / 3;
    }
    Q_UNUSED(p);
}

void MapView::drawRoads(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &e)
{
    for (const GCell &c : m_cells) {
        if (!c.r.count) continue;
        const float dx = std::max({ c.minX - e.x(), 0.f, e.x() - c.maxX }), dz = std::max({ c.minZ - e.z(), 0.f, e.z() - c.maxZ });
        if (std::hypot(dx, dz) > kRoadDist) continue;
        if (!fr.box(QVector3D(c.minX, c.minH * m_set.exag - 10.f, c.minZ), QVector3D(c.maxX, c.maxH * m_set.exag + 60.f, c.maxZ))) continue;
        glBindVertexArray(c.r.vao);
        glDrawArrays(GL_TRIANGLES, 0, c.r.count);
        ++m_drawCalls;
        m_tris += c.r.count / 3;
    }
    Q_UNUSED(p);
}

void MapView::drawTrees(QOpenGLShaderProgram &p, const Frustum &fr, const QVector3D &e, float maxDist)
{
    for (int t = 0; t < 2; ++t) {
        if (!m_tree[t].vao) continue;
        glBindVertexArray(m_tree[t].vao);
        glBindBuffer(GL_ARRAY_BUFFER, m_treeInst[t]);
        for (size_t ci = 0; ci < m_cells.size() && ci < m_treeRange[t].size(); ++ci) {
            const auto &rg = m_treeRange[t][ci];
            if (rg.second == 0) continue;
            const GCell &c = m_cells[ci];
            const float dx = std::max({ c.minX - e.x(), 0.f, e.x() - c.maxX }), dz = std::max({ c.minZ - e.z(), 0.f, e.z() - c.maxZ });
            if (std::hypot(dx, dz) > maxDist) continue;
            if (!fr.box(QVector3D(c.minX, c.minH * m_set.exag - 5.f, c.minZ), QVector3D(c.maxX, cellMaxY(c), c.maxZ))) continue;
            const size_t off = size_t(rg.first) * sizeof(TreeInst);
            glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(TreeInst), reinterpret_cast<const void *>(off));
            glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(TreeInst), reinterpret_cast<const void *>(off + 16));
            glDrawArraysInstanced(GL_TRIANGLES, 0, m_tree[t].count, rg.second);
            ++m_drawCalls;
            m_tris += qint64(m_tree[t].count / 3) * rg.second;
        }
    }
    Q_UNUSED(p);
}

void MapView::drawLabels(const Frustum &fr, const QVector3D &e, const QMatrix4x4 &vp)
{
    if (!m_labelTex) return;
    // chữ mờ dần theo khoảng cách; zoom xa thì tầm hiện chữ cũng xa hơn
    const float fadeEnd = std::clamp(m_dist * 2.2f, 600.f, 2200.f), fadeStart = fadeEnd * 0.6f;
    m_pLabel.bind();
    m_pLabel.setUniformValue("uVP", vp);
    m_pLabel.setUniformValue("uExag", m_set.exag);
    m_pLabel.setUniformValue("uCamPos", e);
    m_pLabel.setUniformValue("uAtlas", 0);
    m_pLabel.setUniformValue("uFadeStart", fadeStart);
    m_pLabel.setUniformValue("uFadeEnd", fadeEnd);
    m_pLabel.setUniformValue("uCamRight", QVector2D(std::cos(m_yaw), -std::sin(m_yaw)));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_labelTex);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);   // atlas premultiplied
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-2.f, -8.f);
    for (const GCell &c : m_cells) {
        if (!c.l.count) continue;
        const float dx = std::max({ c.minX - e.x(), 0.f, e.x() - c.maxX }), dz = std::max({ c.minZ - e.z(), 0.f, e.z() - c.maxZ });
        if (std::hypot(dx, dz) > fadeEnd) continue;
        if (!fr.box(QVector3D(c.minX, c.minH * m_set.exag - 10.f, c.minZ), QVector3D(c.maxX, c.maxH * m_set.exag + 60.f, c.maxZ))) continue;
        glBindVertexArray(c.l.vao);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, c.l.count);
        ++m_drawCalls;
        m_tris += qint64(c.l.count) * 2;
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void MapView::paintGL()
{
    const qreal dpr = devicePixelRatioF();
    const int vw = int(width() * dpr), vh = int(height() * dpr);
    if (!m_glOk) {
        glClearColor(0.2f, 0.2f, 0.25f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    if (m_needUpload) { uploadScene(); m_needUpload = false; }

    QElapsedTimer cpu;
    cpu.start();
    m_drawCalls = 0;
    m_tris = 0;

    clampTarget();
    const QVector3D e = eye();
    const float W = m_scene ? float(m_scene->region.W) : 5000.f;
    QMatrix4x4 proj, view;
    proj.perspective(m_fov, float(vw) / std::max(vh, 1), std::clamp(m_dist * 0.02f, 1.f, 50.f), m_dist * 8.f + W * 1.5f);
    view.lookAt(e, m_target, QVector3D(0, 1, 0));
    const QMatrix4x4 vp = proj * view;
    const Frustum fr = Frustum::from(vp);

    Lighting L;
    const float az = qDegreesToRadians(m_set.sunAzimuth), el = qDegreesToRadians(m_set.sunElevation);
    L.sun = QVector3D(std::cos(el) * std::sin(az), std::sin(el), -std::cos(el) * std::cos(az)).normalized();

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);

    // ---------- pass 1: bóng đổ (chỉ quanh vùng camera đang nhìn)
    if (m_scene && m_set.shadows) {
        const float half = std::clamp(m_dist * 1.1f, 150.f, 2500.f);
        // bám lưới texel để bóng không "rung" khi di chuyển camera
        const float texel = 2.f * half / m_shadowSize;
        QVector3D c = m_target;
        c.setX(std::floor(c.x() / texel) * texel);
        c.setZ(std::floor(c.z() / texel) * texel);
        QMatrix4x4 lv, lp;
        lv.lookAt(c + L.sun * 4000.f, c, std::abs(L.sun.y()) > 0.99f ? QVector3D(0, 0, -1) : QVector3D(0, 1, 0));
        lp.ortho(-half, half, -half, half, 100.f, 9000.f);
        L.lightVP = lp * lv;
        L.shadows = true;
        L.shadowOffset = texel * 1.5f;
        const Frustum lf = Frustum::from(L.lightVP);

        glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
        glViewport(0, 0, m_shadowSize, m_shadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.f, 4.f);
        m_pTerrainD.bind(); setFrameUniforms(m_pTerrainD, L.lightVP, L); drawTerrain(m_pTerrainD, lf, e);
        m_pBuildingD.bind(); setFrameUniforms(m_pBuildingD, L.lightVP, L); drawBuildings(m_pBuildingD, lf);
        if (m_set.trees) { m_pTreeD.bind(); setFrameUniforms(m_pTreeD, L.lightVP, L); drawTrees(m_pTreeD, lf, m_target, kTreeShadowDist); }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    }

    // ---------- pass 2: cảnh chính
    glViewport(0, 0, vw, vh);
    glClearColor(kHorizon.x(), kHorizon.y(), kHorizon.z(), 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    m_pSky.bind();
    m_pSky.setUniformValue("uInvVP", vp.inverted());
    m_pSky.setUniformValue("uCamPos", e);
    m_pSky.setUniformValue("uHorizon", kHorizon);
    m_pSky.setUniformValue("uZenith", kZenith);
    m_pSky.setUniformValue("uSunDir", L.sun);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);

    if (m_scene) {
        if (m_set.wireframe) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_shadowTex);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_groundTex);

        m_pTerrain.bind();
        setFrameUniforms(m_pTerrain, vp, L);
        m_pTerrain.setUniformValue("uGround", 0);
        drawTerrain(m_pTerrain, fr, e);

        if (m_set.roads) {
            QVector3D colors[16];
            QVector4D flags[16];
            const RoadStyleDef *st = roadStyles();
            for (int i = 0; i < RS_COUNT; ++i) {
                const QColor c(st[i].color);
                colors[i] = QVector3D(float(c.redF()), float(c.greenF()), float(c.blueF()));
                flags[i] = QVector4D(st[i].centerDash, st[i].edgeLine, st[i].rail, 0);
            }
            m_pRoad.bind();
            setFrameUniforms(m_pRoad, vp, L);
            m_pRoad.setUniformValueArray("uStyleColor", colors, 16);
            m_pRoad.setUniformValueArray("uStyleFlags", flags, 16);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-1.f, -4.f);
            drawRoads(m_pRoad, fr, e);
            glDisable(GL_POLYGON_OFFSET_FILL);
        }

        m_pBuilding.bind();
        setFrameUniforms(m_pBuilding, vp, L);
        m_pBuilding.setUniformValue("uWindows", m_set.windows ? 1 : 0);
        drawBuildings(m_pBuilding, fr);

        if (m_set.trees) {
            m_pTree.bind();
            setFrameUniforms(m_pTree, vp, L);
            drawTrees(m_pTree, fr, e, kTreeDist);
        }
        if (m_set.labels) drawLabels(fr, e, vp);   // vẽ sau cùng: có trong suốt, bị nhà/cây che đúng
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }
    glBindVertexArray(0);

    // ---------- thống kê
    m_cpuMsAcc += cpu.nsecsElapsed() / 1e6;
    ++m_frames;
    const qint64 now = m_clock.elapsed();
    if (now - m_lastStat >= 500) {
        const double fps = m_frames * 1000.0 / std::max<qint64>(now - m_lastStat, 1);
        QString s = tr("FPS: %1   |   CPU/khung: %2 ms   |   Draw calls: %3   |   Tam giác: %4k")
                        .arg(fps, 0, 'f', 0).arg(m_cpuMsAcc / m_frames, 0, 'f', 2).arg(m_drawCalls).arg(m_tris / 1000);
        if (m_scene)
            s += tr("   |   Nhà: %1 (cao độ thật: %2)   Đường: %3   Cây: %4")
                     .arg(m_scene->nBuildings).arg(m_scene->nRealHeight).arg(m_scene->nRoads).arg(m_scene->nTrees);
        emit statsChanged(s);
        m_frames = 0;
        m_cpuMsAcc = 0;
        m_lastStat = now;
    }
}
