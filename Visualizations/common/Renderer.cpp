// Renderer.cpp
#include "dfsimulatorc++/Renderer.h"
#include <cmath>
#include <iostream>

namespace dfsim_ui {

namespace {

const char* kVertexShaderSrc = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec4 aColor;

uniform mat4 uView;
uniform mat4 uProj;

out vec3 vNormal;
out vec4 vColor;

void main() {
    vNormal = aNormal;
    vColor = aColor;
    gl_Position = uProj * uView * vec4(aPos, 1.0);
}
)";

const char* kFragmentShaderSrc = R"(
#version 330 core
in vec3 vNormal;
in vec4 vColor;

uniform int uUseLighting;
uniform vec3 uLightDir;

out vec4 FragColor;

void main() {
    if (uUseLighting == 1) {
        vec3 norm = normalize(vNormal);
        float diff = max(dot(norm, normalize(uLightDir)), 0.0);
        float ambient = 0.35;
        vec3 litColor = vColor.rgb * (ambient + 0.65 * diff);
        FragColor = vec4(litColor, vColor.a);
    } else {
        FragColor = vColor;
    }
}
)";

GLuint compileShader(GLenum type, const char* src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char log[512];
        glGetShaderInfoLog(shader, 512, nullptr, log);
        std::cerr << "[Renderer] Shader compile error: " << log << "\n";
    }
    return shader;
}

dfsim::Vec3d rotateZ(const dfsim::Vec3d& p, double angleRad) {
    double c = std::cos(angleRad);
    double s = std::sin(angleRad);
    return {p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

} // namespace

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::init() {
    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShaderSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShaderSrc);

    shaderProgram_ = glCreateProgram();
    glAttachShader(shaderProgram_, vs);
    glAttachShader(shaderProgram_, fs);
    glLinkProgram(shaderProgram_);

    glDeleteShader(vs);
    glDeleteShader(fs);

    uViewLoc_        = glGetUniformLocation(shaderProgram_, "uView");
    uProjLoc_        = glGetUniformLocation(shaderProgram_, "uProj");
    uUseLightingLoc_ = glGetUniformLocation(shaderProgram_, "uUseLighting");
    uLightDirLoc_    = glGetUniformLocation(shaderProgram_, "uLightDir");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(6 * sizeof(float)));

    glBindVertexArray(0);
    return true;
}

void Renderer::shutdown() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (shaderProgram_) { glDeleteProgram(shaderProgram_); shaderProgram_ = 0; }
}

void Renderer::beginFrame(const Camera& camera) {
    glUseProgram(shaderProgram_);
    Mat4f view = camera.getViewMatrix();
    Mat4f proj = camera.getProjectionMatrix();
    glUniformMatrix4fv(uViewLoc_, 1, GL_FALSE, view.data());
    glUniformMatrix4fv(uProjLoc_, 1, GL_FALSE, proj.data());
    glUniform3f(uLightDirLoc_, 0.45f, 0.80f, 0.60f);

    if (camera.is2D()) {
        glDisable(GL_DEPTH_TEST);
    } else {
        glEnable(GL_DEPTH_TEST);
    }
}

void Renderer::submitVertices(GLenum mode, const std::vector<Vertex>& verts, bool useLighting) {
    if (verts.empty()) return;
    glUniform1i(uUseLightingLoc_, useLighting ? 1 : 0);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vertex), verts.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(mode, 0, static_cast<GLsizei>(verts.size()));
    glBindVertexArray(0);
}

void Renderer::drawGridAndAxes(const Camera& camera, double spacing, int halfLines) {
    Color4 gridCol{0.32f, 0.32f, 0.34f, 0.6f};
    double extent = spacing * halfLines;

    if (camera.is2D()) {
        for (int i = -halfLines; i <= halfLines; ++i) {
            double c = i * spacing;
            drawLine({c, -extent, 0.0}, {c, extent, 0.0}, gridCol);
            drawLine({-extent, c, 0.0}, {extent, c, 0.0}, gridCol);
        }
        drawLine({-extent, 0.0, 0.0}, {extent, 0.0, 0.0}, {0.75f, 0.25f, 0.25f, 0.9f}); // X-axis
        drawLine({0.0, -extent, 0.0}, {0.0, extent, 0.0}, {0.25f, 0.75f, 0.25f, 0.9f}); // Y-axis
    } else {
        // Lower the 3D floor plane and grid to y = -4.5 so ramps in all chapters stay above ground
        const double groundY = -4.5;
        float extF = static_cast<float>(extent);
        float yFloor = static_cast<float>(groundY - 0.004);
        Color4 floorCol{0.15f, 0.17f, 0.20f, 0.55f};
        std::vector<Vertex> floorTris = {
            {-extF, yFloor, -extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a},
            {-extF, yFloor,  extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a},
            { extF, yFloor,  extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a},
            {-extF, yFloor, -extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a},
            { extF, yFloor,  extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a},
            { extF, yFloor, -extF, 0, 1, 0, floorCol.r, floorCol.g, floorCol.b, floorCol.a}
        };
        submitVertices(GL_TRIANGLES, floorTris, false);

        // Subtle charcoal grid lines + XYZ coordinate axes aligned with groundY
        Color4 grid3DCol{0.34f, 0.37f, 0.42f, 0.65f};
        for (int i = -halfLines; i <= halfLines; ++i) {
            double c = i * spacing;
            drawLine({c, groundY, -extent}, {c, groundY, extent}, grid3DCol);
            drawLine({-extent, groundY, c}, {extent, groundY, c}, grid3DCol);
        }
        drawLine({0.0, groundY + 0.002, 0.0}, {extent * 0.5, groundY + 0.002, 0.0}, {0.85f, 0.25f, 0.25f, 1.0f}); // +X
        drawLine({0.0, groundY,         0.0}, {0.0, extent * 0.5, 0.0},            {0.25f, 0.85f, 0.25f, 1.0f}); // +Y
        drawLine({0.0, groundY + 0.002, 0.0}, {0.0, groundY + 0.002, extent * 0.5}, {0.25f, 0.45f, 0.95f, 1.0f}); // +Z
    }
}

void Renderer::drawLine(const dfsim::Vec3d& p0, const dfsim::Vec3d& p1, const Color4& c) {
    std::vector<Vertex> v = {
        {static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z), 0,0,1, c.r, c.g, c.b, c.a},
        {static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z), 0,0,1, c.r, c.g, c.b, c.a}
    };
    submitVertices(GL_LINES, v, false);
}

void Renderer::drawPolyline(const std::vector<dfsim::Vec3d>& pts, const Color4& c, bool closed) {
    if (pts.size() < 2) return;
    std::vector<Vertex> v;
    v.reserve(pts.size());
    for (const auto& p : pts) {
        v.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z), 0,0,1, c.r, c.g, c.b, c.a});
    }
    submitVertices(closed ? GL_LINE_LOOP : GL_LINE_STRIP, v, false);
}

void Renderer::drawArrow(const dfsim::Vec3d& start, const dfsim::Vec3d& end, const Color4& c, double headSize) {
    dfsim::Vec3d dir = end - start;
    double len = dir.norm();
    if (len < 1e-6) return;

    dfsim::Vec3d u = dir / len;

    // Cap maximum arrow length to 0.34 units so 0.50-spaced grid arrows always keep clear gaps
    const double kMaxArrowLen = 0.34;
    double clampedLen = kMaxArrowLen * (1.0 - std::exp(-len / 0.35));
    dfsim::Vec3d clampedEnd = start + u * clampedLen;

    drawLine(start, clampedEnd, c);
    dfsim::Vec3d perp{-u.y, u.x, 0.0};
    double hs = std::min(headSize, 0.32 * clampedLen);
    dfsim::Vec3d tipBase = clampedEnd - u * hs;
    drawLine(clampedEnd, tipBase + perp * (0.5 * hs), c);
    drawLine(clampedEnd, tipBase - perp * (0.5 * hs), c);
}


void Renderer::drawSpring(const dfsim::Vec3d& start, const dfsim::Vec3d& end, int coils, double width, const Color4& c) {
    dfsim::Vec3d delta = end - start;
    double len = delta.norm();
    if (len < 1e-6) return;
    dfsim::Vec3d dir = delta / len;
    dfsim::Vec3d perp{-dir.y, dir.x, 0.0};
    if (perp.normSq() < 1e-6) perp = {0.0, 0.0, 1.0};

    std::vector<dfsim::Vec3d> pts;
    pts.push_back(start);
    int segments = std::max(4, coils * 2);
    for (int i = 1; i < segments; ++i) {
        double t = static_cast<double>(i) / segments;
        double sign = (i % 2 == 1) ? 1.0 : -1.0;
        pts.push_back(start + delta * t + perp * (sign * 0.5 * width));
    }
    pts.push_back(end);
    drawPolyline(pts, c, false);
}

void Renderer::drawCircleOrCylinder(const dfsim::Vec3d& center, double radius, double angleZRad,
                                    const Color4& fillColor, const Color4& outlineColor, bool is3D) {
    constexpr int kSegs = 36;
    if (!is3D) {
        std::vector<Vertex> fillVerts;
        std::vector<dfsim::Vec3d> rimPts;
        fillVerts.push_back({static_cast<float>(center.x), static_cast<float>(center.y), static_cast<float>(center.z),
                             0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
        for (int i = 0; i <= kSegs; ++i) {
            double a = (2.0 * dfsim::Constants::PI * i) / kSegs;
            dfsim::Vec3d p = center + dfsim::Vec3d(radius * std::cos(a), radius * std::sin(a), 0.0);
            fillVerts.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z),
                                 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            if (i < kSegs) rimPts.push_back(p);
        }
        submitVertices(GL_TRIANGLE_FAN, fillVerts, false);
        drawPolyline(rimPts, outlineColor, true);

        // Radial orientation spoke (just like Box2D Testbed wheels)
        dfsim::Vec3d spokeEnd = center + dfsim::Vec3d(radius * std::cos(angleZRad), radius * std::sin(angleZRad), 0.0);
        drawLine(center, spokeEnd, outlineColor);
    } else {
        // 3D extruded cylinder along Z
        double hz = std::max(0.15, 0.4 * radius);
        std::vector<Vertex> tris;
        for (int i = 0; i < kSegs; ++i) {
            double a0 = (2.0 * dfsim::Constants::PI * i) / kSegs;
            double a1 = (2.0 * dfsim::Constants::PI * (i + 1)) / kSegs;
            double x0 = radius * std::cos(a0), y0 = radius * std::sin(a0);
            double x1 = radius * std::cos(a1), y1 = radius * std::sin(a1);

            float cx = static_cast<float>(center.x);
            float cy = static_cast<float>(center.y);
            float cz = static_cast<float>(center.z);
            float fz = static_cast<float>(hz);

            // Front cap (+Z)
            tris.push_back({cx, cy, cz + fz, 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x0), cy + static_cast<float>(y0), cz + fz, 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x1), cy + static_cast<float>(y1), cz + fz, 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});

            // Back cap (-Z)
            tris.push_back({cx, cy, cz - fz, 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x1), cy + static_cast<float>(y1), cz - fz, 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x0), cy + static_cast<float>(y0), cz - fz, 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});

            // Side wall
            float nx = static_cast<float>(std::cos(0.5 * (a0 + a1)));
            float ny = static_cast<float>(std::sin(0.5 * (a0 + a1)));

            tris.push_back({cx + static_cast<float>(x0), cy + static_cast<float>(y0), cz + fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x0), cy + static_cast<float>(y0), cz - fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x1), cy + static_cast<float>(y1), cz - fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});

            tris.push_back({cx + static_cast<float>(x0), cy + static_cast<float>(y0), cz + fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x1), cy + static_cast<float>(y1), cz - fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({cx + static_cast<float>(x1), cy + static_cast<float>(y1), cz + fz, nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
        }
        submitVertices(GL_TRIANGLES, tris, true);
    }
}

void Renderer::drawBox(const dfsim::Vec3d& center, const dfsim::Vec3d& halfExtents, double angleZRad,
                       const Color4& fillColor, const Color4& outlineColor, bool is3D) {
    std::vector<dfsim::Vec3d> localCorners = {
        {-halfExtents.x, -halfExtents.y, 0.0},
        { halfExtents.x, -halfExtents.y, 0.0},
        { halfExtents.x,  halfExtents.y, 0.0},
        {-halfExtents.x,  halfExtents.y, 0.0}
    };
    drawPolygon(center, localCorners, angleZRad, fillColor, outlineColor, is3D);
}

void Renderer::drawPolygon(const dfsim::Vec3d& center, const std::vector<dfsim::Vec3d>& localVerts,
                           double angleZRad, const Color4& fillColor, const Color4& outlineColor, bool is3D) {
    if (localVerts.size() < 3) return;
    std::vector<dfsim::Vec3d> worldVerts;
    worldVerts.reserve(localVerts.size());
    for (const auto& lv : localVerts) {
        worldVerts.push_back(center + rotateZ(lv, angleZRad));
    }

    if (!is3D) {
        std::vector<Vertex> fan;
        for (const auto& wv : worldVerts) {
            fan.push_back({static_cast<float>(wv.x), static_cast<float>(wv.y), static_cast<float>(wv.z),
                           0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
        }
        submitVertices(GL_TRIANGLE_FAN, fan, false);
        drawPolyline(worldVerts, outlineColor, true);
    } else {
        // Extrude 2D polygon into a lit 3D prism along Z
        double hz = 0.4;
        std::vector<Vertex> tris;
        const size_t n = worldVerts.size();

        // Front face (+Z) and Back face (-Z)
        for (size_t i = 1; i + 1 < n; ++i) {
            dfsim::Vec3d p0 = worldVerts[0];
            dfsim::Vec3d p1 = worldVerts[i];
            dfsim::Vec3d p2 = worldVerts[i + 1];

            tris.push_back({static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z + hz), 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z + hz), 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(p2.x), static_cast<float>(p2.y), static_cast<float>(p2.z + hz), 0, 0, 1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});

            tris.push_back({static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z - hz), 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(p2.x), static_cast<float>(p2.y), static_cast<float>(p2.z - hz), 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z - hz), 0, 0, -1, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
        }

        // Extruded side walls
        for (size_t i = 0; i < n; ++i) {
            dfsim::Vec3d a = worldVerts[i];
            dfsim::Vec3d b = worldVerts[(i + 1) % n];
            dfsim::Vec3d edge = (b - a).normalized();
            float nx = static_cast<float>(edge.y);
            float ny = static_cast<float>(-edge.x);

            tris.push_back({static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z + hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z - hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z - hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});

            tris.push_back({static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z + hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z - hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
            tris.push_back({static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z + hz), nx, ny, 0, fillColor.r, fillColor.g, fillColor.b, fillColor.a});
        }
        submitVertices(GL_TRIANGLES, tris, true);
    }
}

void Renderer::drawSphere3D(const dfsim::Vec3d& center, double radius, const Color4& c) {
    constexpr int stacks = 14;
    constexpr int slices = 24;
    std::vector<Vertex> tris;
    for (int i = 0; i < stacks; ++i) {
        double phi0 = dfsim::Constants::PI * (-0.5 + static_cast<double>(i) / stacks);
        double phi1 = dfsim::Constants::PI * (-0.5 + static_cast<double>(i + 1) / stacks);
        for (int j = 0; j < slices; ++j) {
            double th0 = 2.0 * dfsim::Constants::PI * static_cast<double>(j) / slices;
            double th1 = 2.0 * dfsim::Constants::PI * static_cast<double>(j + 1) / slices;

            auto makeV = [&](double phi, double th) -> Vertex {
                float nx = static_cast<float>(std::cos(phi) * std::cos(th));
                float ny = static_cast<float>(std::sin(phi));
                float nz = static_cast<float>(std::cos(phi) * std::sin(th));
                return {
                    static_cast<float>(center.x + radius * nx),
                    static_cast<float>(center.y + radius * ny),
                    static_cast<float>(center.z + radius * nz),
                    nx, ny, nz, c.r, c.g, c.b, c.a
                };
            };

            Vertex v00 = makeV(phi0, th0), v10 = makeV(phi1, th0);
            Vertex v11 = makeV(phi1, th1), v01 = makeV(phi0, th1);
            tris.push_back(v00); tris.push_back(v10); tris.push_back(v11);
            tris.push_back(v00); tris.push_back(v11); tris.push_back(v01);
        }
    }
    submitVertices(GL_TRIANGLES, tris, true);
}

void Renderer::drawRigidBodyWorld(const dfsim::RigidBodyWorld& world, bool is3D) {
    // 1. Render all Static, Kinematic, and Dynamic bodies (matching Box2D Testbed color coding)
    for (const auto& b : world.getBodies()) {
        Color4 outline, fill;
        if (b.bodyType == dfsim::BodyType::Static) {
            outline = {0.45f, 0.85f, 0.45f, 1.0f}; // Classic green static ground/ramps
            fill    = {0.25f, 0.55f, 0.25f, 0.35f};
        } else if (b.bodyType == dfsim::BodyType::Kinematic) {
            outline = {0.45f, 0.45f, 0.90f, 1.0f}; // Blue kinematic drivers
            fill    = {0.30f, 0.30f, 0.70f, 0.40f};
        } else {
            outline = {0.85f, 0.65f, 0.65f, 1.0f}; // Salmon/rose dynamic bodies
            fill    = {0.65f, 0.45f, 0.45f, 0.45f};
        }

        if (b.shapeType == dfsim::ShapeType::Circle2D) {
            drawCircleOrCylinder(b.pos, b.radius, b.orientationRad.z, fill, outline, is3D);
        } else if (b.shapeType == dfsim::ShapeType::Box2D) {
            drawBox(b.pos, b.halfExtents, b.orientationRad.z, fill, outline, is3D);
        } else if (b.shapeType == dfsim::ShapeType::Polygon2D) {
            drawPolygon(b.pos, b.localVertices, b.orientationRad.z, fill, outline, is3D);
        } else if (b.shapeType == dfsim::ShapeType::Sphere3D) {
            drawSphere3D(b.pos, b.radius, outline);
        } else if (b.shapeType == dfsim::ShapeType::Box3D) {
            drawBox(b.pos, b.halfExtents, b.orientationRad.z, fill, outline, true);
        }
    }

    // 2. Render all Spring-Damper & Motor Joints
    const auto& bodies = world.getBodies();
    for (const auto& j : world.getJoints()) {
        if (j.bodyA < 0 || j.bodyB < 0 ||
            j.bodyA >= static_cast<int>(bodies.size()) ||
            j.bodyB >= static_cast<int>(bodies.size())) {
            continue;
        }

        dfsim::Vec3d wA = bodies[j.bodyA].localToWorld(j.localAnchorA);
        dfsim::Vec3d wB = bodies[j.bodyB].localToWorld(j.localAnchorB);
        if (j.isMotorWheel) {
            drawLine(wA, wB, {0.35f, 0.85f, 0.85f, 1.0f});
        } else {
            drawSpring(wA, wB, 10, 0.22, {0.35f, 0.85f, 0.85f, 1.0f});
        }
    }

    // 3. Render Inextensible Ropes / Pendulum Rods (DistanceJoint)
    for (const auto& dj : world.getDistanceJoints()) {
        if (dj.bodyA < 0 || dj.bodyB < 0 ||
            dj.bodyA >= static_cast<int>(bodies.size()) ||
            dj.bodyB >= static_cast<int>(bodies.size())) {
            continue;
        }
        dfsim::Vec3d wA = bodies[dj.bodyA].localToWorld(dj.localAnchorA);
        dfsim::Vec3d wB = bodies[dj.bodyB].localToWorld(dj.localAnchorB);
        drawLine(wA, wB, {0.35f, 0.88f, 0.88f, 1.0f});
    }

    // 4. Render Pulley Cords (Body A <-> Ground Anchor A <-> Ground Anchor B <-> Body B)
    for (const auto& pj : world.getPulleyJoints()) {
        if (pj.bodyA < 0 || pj.bodyB < 0 ||
            pj.bodyA >= static_cast<int>(bodies.size()) ||
            pj.bodyB >= static_cast<int>(bodies.size())) {
            continue;
        }
        dfsim::Vec3d wA = bodies[pj.bodyA].localToWorld(pj.localAnchorA);
        dfsim::Vec3d wB = bodies[pj.bodyB].localToWorld(pj.localAnchorB);
        drawLine(wA, pj.groundAnchorA, {0.35f, 0.88f, 0.88f, 1.0f});
        drawLine(pj.groundAnchorA, pj.groundAnchorB, {0.35f, 0.88f, 0.88f, 1.0f});
        drawLine(pj.groundAnchorB, wB, {0.35f, 0.88f, 0.88f, 1.0f});
    }
}

} // namespace dfsim_ui



