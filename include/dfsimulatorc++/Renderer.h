// Renderer.h
#pragma once

#include <vector>
#include <glad/glad.h>
#include <dfsimulatorc++/MathTypes.h>
#include <dfsimulatorc++/RigidBodyWorld.h>
#include "dfsimulatorc++/Camera.h"

namespace dfsim_ui {

struct Color4 {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool init();
    void shutdown();

    void beginFrame(const Camera& camera);

    // Coordinate grid & axes (automatically renders XY grid in 2D, XZ floor + XYZ axes in 3D)
    void drawGridAndAxes(const Camera& camera, double spacing = 1.0, int halfLines = 20);

    // Core primitives (automatically adapt between 2D flat and 3D shaded geometry!)
    void drawLine(const dfsim::Vec3d& p0, const dfsim::Vec3d& p1, const Color4& color);
    void drawPolyline(const std::vector<dfsim::Vec3d>& pts, const Color4& color, bool closed = false);
    void drawArrow(const dfsim::Vec3d& start, const dfsim::Vec3d& end, const Color4& color, double headSize = 0.15);
    void drawSpring(const dfsim::Vec3d& start, const dfsim::Vec3d& end, int coils, double width, const Color4& color);

    void drawCircleOrCylinder(const dfsim::Vec3d& center, double radius, double angleZRad,
                              const Color4& fillColor, const Color4& outlineColor, bool is3D);
    void drawBox(const dfsim::Vec3d& center, const dfsim::Vec3d& halfExtents, double angleZRad,
                 const Color4& fillColor, const Color4& outlineColor, bool is3D);
    void drawPolygon(const dfsim::Vec3d& center, const std::vector<dfsim::Vec3d>& localVerts, double angleZRad,
                     const Color4& fillColor, const Color4& outlineColor, bool is3D);
    void drawSphere3D(const dfsim::Vec3d& center, double radius, const Color4& color);

    // High-level helper: renders an entire dfsim::RigidBodyWorld + Joints in either 2D or 3D
    void drawRigidBodyWorld(const dfsim::RigidBodyWorld& world, bool is3D);

private:
    struct Vertex {
        float x, y, z;
        float nx, ny, nz;
        float r, g, b, a;
    };

    void submitVertices(GLenum mode, const std::vector<Vertex>& verts, bool useLighting);

    GLuint shaderProgram_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;

    GLint uViewLoc_ = -1;
    GLint uProjLoc_ = -1;
    GLint uUseLightingLoc_ = -1;
    GLint uLightDirLoc_ = -1;
};

} // namespace dfsim_ui

