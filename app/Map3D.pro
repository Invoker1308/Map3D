QT       += core gui widgets opengl network concurrent
CONFIG   += c++17
TARGET    = Map3D
TEMPLATE  = app

DEFINES  += QT_DEPRECATED_WARNINGS _USE_MATH_DEFINES NOMINMAX

msvc {
    QMAKE_CXXFLAGS += /utf-8
    QMAKE_CXXFLAGS_RELEASE += /O2
}

SOURCES += \
    src/main.cpp \
    src/MainWindow.cpp \
    src/MapView.cpp \
    src/DataLoader.cpp \
    src/Terrain.cpp \
    src/Triangulate.cpp \
    src/OsmParser.cpp \
    src/SceneBuilder.cpp \
    src/RegionPackage.cpp

HEADERS += \
    src/Geo.h \
    src/SceneData.h \
    src/MainWindow.h \
    src/MapView.h \
    src/DataLoader.h \
    src/Terrain.h \
    src/Triangulate.h \
    src/OsmParser.h \
    src/SceneBuilder.h \
    src/RegionPackage.h

RESOURCES += shaders.qrc

# Qt 5.12 cần OpenSSL 1.1 để tải dữ liệu qua HTTPS → copy DLL cạnh file exe
OPENSSL_DIR = $$[QT_INSTALL_PREFIX]/../../Tools/QtCreator/bin
CONFIG(debug, debug|release): OUT_DIR = $$OUT_PWD/debug
else: OUT_DIR = $$OUT_PWD/release
exists($$OPENSSL_DIR/libssl-1_1-x64.dll) {
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_quote($$shell_path($$OPENSSL_DIR/libssl-1_1-x64.dll)) $$shell_quote($$shell_path($$OUT_DIR)) $$escape_expand(\\n\\t)
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_quote($$shell_path($$OPENSSL_DIR/libcrypto-1_1-x64.dll)) $$shell_quote($$shell_path($$OUT_DIR)) $$escape_expand(\\n\\t)
}
