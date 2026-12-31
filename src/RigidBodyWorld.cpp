// RigidBodyWorld.cpp
#include "dfsimulatorc++/RigidBodyWorld.h"
#include <cmath>
#include <algorithm>
#include <limits>

namespace dfsim {

// =========================================================================
// RigidBody Helpers
// =========================================================================
Vec3d RigidBody::localToWorld(const Vec3d& localPt) const {
    double c = std::cos(orientationRad.z);
    double s = std::sin(orientationRad.z);
    Vec3d rotated{
        localPt.x * c - localPt.y * s,
        localPt.x * s + localPt.y * c,
        localPt.z
    };
    return pos + rotated;
}

Vec3d RigidBody::getVelocityAtWorldPoint(const Vec3d& worldPt) const {
    Vec3d r = worldPt - pos;
    return vel + angularVel.cross(r);
}

double RigidBody::getBoundingRadius() const {
    if (shapeType == ShapeType::Circle2D || shapeType == ShapeType::Sphere3D) {
        return radius;
    }
    if (shapeType == ShapeType::Box2D) {
        return std::hypot(halfExtents.x, halfExtents.y);
    }
    if (shapeType == ShapeType::Box3D) {
        return halfExtents.norm();
    }
    double maxR = 0.0;
    for (const auto& v : localVertices) {
        maxR = std::max(maxR, v.norm());
    }
    return maxR;
}

double RigidBody::getKineticEnergy() const {
    if (bodyType != BodyType::Dynamic) return 0.0;
    double linKE = 0.5 * mass * vel.normSq();
    double rotKE = 0.5 * (inertia.x * angularVel.x * angularVel.x +
                          inertia.y * angularVel.y * angularVel.y +
                          inertia.z * angularVel.z * angularVel.z);
    return linKE + rotKE;
}

// =========================================================================
// RigidBodyWorld
// =========================================================================
RigidBodyWorld::RigidBodyWorld(bool is2DMode) : is2DMode_(is2DMode) {}

void RigidBodyWorld::clear() {
    bodies_.clear();
    joints_.clear();
    distanceJoints_.clear();
    pulleyJoints_.clear();
}


void RigidBodyWorld::computeMassAndInertia(RigidBody& b, double mass) {
    if (b.bodyType != BodyType::Dynamic || mass <= 0.0) {
        b.mass = 0.0;
        b.invMass = 0.0;
        b.inertia = {0.0, 0.0, 0.0};
        b.invInertia = {0.0, 0.0, 0.0};
        return;
    }

    b.mass = mass;
    b.invMass = 1.0 / mass;

    switch (b.shapeType) {
        case ShapeType::Circle2D: {
            double Iz = 0.5 * mass * b.radius * b.radius;
            b.inertia = {Iz, Iz, Iz};
            break;
        }
        case ShapeType::Box2D: {
            double w = 2.0 * b.halfExtents.x;
            double h = 2.0 * b.halfExtents.y;
            double Iz = (1.0 / 12.0) * mass * (w * w + h * h);
            b.inertia = {Iz, Iz, Iz};
            break;
        }
        case ShapeType::Polygon2D: {
            double r = b.getBoundingRadius();
            double Iz = 0.5 * mass * r * r;
            b.inertia = {Iz, Iz, Iz};
            break;
        }
        case ShapeType::Sphere3D: {
            double I = 0.4 * mass * b.radius * b.radius; // (2/5) m R^2
            b.inertia = {I, I, I};
            break;
        }
        case ShapeType::Box3D: {
            double w = 2.0 * b.halfExtents.x;
            double h = 2.0 * b.halfExtents.y;
            double d = 2.0 * b.halfExtents.z;
            b.inertia = {
                (1.0 / 12.0) * mass * (h * h + d * d),
                (1.0 / 12.0) * mass * (w * w + d * d),
                (1.0 / 12.0) * mass * (w * w + h * h)
            };
            break;
        }
    }

    b.invInertia = {
        (b.inertia.x > 1e-12) ? (1.0 / b.inertia.x) : 0.0,
        (b.inertia.y > 1e-12) ? (1.0 / b.inertia.y) : 0.0,
        (b.inertia.z > 1e-12) ? (1.0 / b.inertia.z) : 0.0
    };
}

int RigidBodyWorld::createCircle2D(const std::string& name, BodyType type, const Vec3d& pos,
                                   double radius, double mass, const PhysicsMaterial& mat) {
    RigidBody b;
    b.id = static_cast<int>(bodies_.size());
    b.name = name;
    b.bodyType = type;
    b.shapeType = ShapeType::Circle2D;
    b.material = mat;
    b.pos = {pos.x, pos.y, 0.0};
    b.radius = std::max(1e-4, radius);
    computeMassAndInertia(b, mass);
    bodies_.push_back(b);
    return b.id;
}

int RigidBodyWorld::createBox2D(const std::string& name, BodyType type, const Vec3d& pos,
                                double width, double height, double angleRad, double mass,
                                const PhysicsMaterial& mat) {
    RigidBody b;
    b.id = static_cast<int>(bodies_.size());
    b.name = name;
    b.bodyType = type;
    b.shapeType = ShapeType::Box2D;
    b.material = mat;
    b.pos = {pos.x, pos.y, 0.0};
    b.halfExtents = {0.5 * width, 0.5 * height, 0.0};
    b.orientationRad = {0.0, 0.0, angleRad};
    b.localVertices = {
        {-b.halfExtents.x, -b.halfExtents.y, 0.0},
        { b.halfExtents.x, -b.halfExtents.y, 0.0},
        { b.halfExtents.x,  b.halfExtents.y, 0.0},
        {-b.halfExtents.x,  b.halfExtents.y, 0.0}
    };
    computeMassAndInertia(b, mass);
    bodies_.push_back(b);
    return b.id;
}

int RigidBodyWorld::createPolygon2D(const std::string& name, BodyType type, const Vec3d& pos,
                                    const std::vector<Vec3d>& ccwVertices, double angleRad,
                                    double mass, const PhysicsMaterial& mat) {
    RigidBody b;
    b.id = static_cast<int>(bodies_.size());
    b.name = name;
    b.bodyType = type;
    b.shapeType = ShapeType::Polygon2D;
    b.material = mat;
    b.pos = {pos.x, pos.y, 0.0};
    b.orientationRad = {0.0, 0.0, angleRad};
    b.localVertices = ccwVertices;
    computeMassAndInertia(b, mass);
    bodies_.push_back(b);
    return b.id;
}

int RigidBodyWorld::createRegularPolygon2D(const std::string& name, BodyType type, const Vec3d& pos,
                                           int numSides, double radius, double angleRad,
                                           double mass, const PhysicsMaterial& mat) {
    int sides = std::max(3, numSides);
    std::vector<Vec3d> verts;
    verts.reserve(sides);
    for (int i = 0; i < sides; ++i) {
        double theta = (2.0 * Constants::PI * i) / sides;
        verts.push_back({radius * std::cos(theta), radius * std::sin(theta), 0.0});
    }
    return createPolygon2D(name, type, pos, verts, angleRad, mass, mat);
}

int RigidBodyWorld::createSphere3D(const std::string& name, BodyType type, const Vec3d& pos,
                                   double radius, double mass, const PhysicsMaterial& mat) {
    RigidBody b;
    b.id = static_cast<int>(bodies_.size());
    b.name = name;
    b.bodyType = type;
    b.shapeType = ShapeType::Sphere3D;
    b.material = mat;
    b.pos = pos;
    b.radius = std::max(1e-4, radius);
    computeMassAndInertia(b, mass);
    bodies_.push_back(b);
    return b.id;
}

int RigidBodyWorld::createBox3D(const std::string& name, BodyType type, const Vec3d& pos,
                                double width, double height, double depth, double mass,
                                const PhysicsMaterial& mat) {
    RigidBody b;
    b.id = static_cast<int>(bodies_.size());
    b.name = name;
    b.bodyType = type;
    b.shapeType = ShapeType::Box3D;
    b.material = mat;
    b.pos = pos;
    b.halfExtents = {0.5 * width, 0.5 * height, 0.5 * depth};
    computeMassAndInertia(b, mass);
    bodies_.push_back(b);
    return b.id;
}

int RigidBodyWorld::addSpringJoint(int bodyA, int bodyB, const Vec3d& localA, const Vec3d& localB,
                                   double restLength, double stiffnessK, double dampingB) {
    PhysicsJoint j;
    j.bodyA = bodyA;
    j.bodyB = bodyB;
    j.localAnchorA = localA;
    j.localAnchorB = localB;
    j.restLength = restLength;
    j.stiffnessK = stiffnessK;
    j.dampingB = dampingB;
    joints_.push_back(j);
    return static_cast<int>(joints_.size()) - 1;
}

int RigidBodyWorld::addWheelMotorJoint(int chassisId, int wheelId, const Vec3d& localChassisMount,
                                       double suspensionK, double suspensionB,
                                       double targetOmega, double maxTorque) {
    PhysicsJoint j;
    j.bodyA = chassisId;
    j.bodyB = wheelId;
    j.localAnchorA = localChassisMount;
    j.localAnchorB = {0.0, 0.0, 0.0};
    j.restLength = 0.0;
    j.stiffnessK = suspensionK;
    j.dampingB = suspensionB;
    j.isMotorWheel = true;
    j.motorSpeed = targetOmega;
    j.motorTorque = maxTorque;
    joints_.push_back(j);
    return static_cast<int>(joints_.size()) - 1;
}

// =========================================================================
// Preset Demos (Halliday Chapters 1-12)
// =========================================================================
void RigidBodyWorld::setupInclinedPlaneDemo(double angleDeg) {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, -Constants::g_EARTH, 0.0};

    double theta = degToRad(angleDeg);
    PhysicsMaterial rampMat{2000.0, 0.1, 0.35, 0.25};
    createBox2D("Inclined Ramp", BodyType::Static, {0.0, -1.5, 0.0}, 10.0, 0.4, -theta, 0.0, rampMat);

    // Sliding block & rolling cylinder on the incline
    Vec3d startBlock{-3.0 * std::cos(theta) + 0.6 * std::sin(theta),
                     -1.5 + 3.0 * std::sin(theta) + 0.6 * std::cos(theta), 0.0};
    createBox2D("Sliding Block", BodyType::Dynamic, startBlock, 0.8, 0.6, -theta, 5.0, rampMat);

    Vec3d startWheel{-1.5 * std::cos(theta) + 0.65 * std::sin(theta),
                     -1.5 + 1.5 * std::sin(theta) + 0.65 * std::cos(theta), 0.0};
    createCircle2D("Rolling Cylinder", BodyType::Dynamic, startWheel, 0.4, 3.0, rampMat);
}

void RigidBodyWorld::setupPhysicsCarDemo(double motorAngularSpeed) {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, -Constants::g_EARTH, 0.0};

    PhysicsMaterial roadMat{2500.0, 0.1, 0.9, 0.85};
    createBox2D("Flat Ground", BodyType::Static, {0.0, -2.0, 0.0}, 20.0, 0.5, 0.0, 0.0, roadMat);
    createBox2D("Hill Ramp", BodyType::Static, {11.0, -0.3, 0.0}, 8.0, 0.5, degToRad(22.0), 0.0, roadMat);

    // Car Chassis (Box2D) + 2 Motorized Wheels (Circle2D)
    PhysicsMaterial carMat{1200.0, 0.2, 0.95, 0.90};
    int chassis    = createBox2D("Car Chassis", BodyType::Dynamic, {-4.0, -0.6, 0.0}, 2.4, 0.6, 0.0, 15.0, carMat);
    int rearWheel  = createCircle2D("Rear Wheel",  BodyType::Dynamic, {-4.85, -1.1, 0.0}, 0.42, 3.0, carMat);
    int frontWheel = createCircle2D("Front Wheel", BodyType::Dynamic, {-3.15, -1.1, 0.0}, 0.42, 3.0, carMat);

    addWheelMotorJoint(chassis, rearWheel,  {-0.85, -0.5, 0.0}, 450.0, 25.0, motorAngularSpeed, 75.0);
    addWheelMotorJoint(chassis, frontWheel, { 0.85, -0.5, 0.0}, 450.0, 25.0, motorAngularSpeed, 75.0);
}

void RigidBodyWorld::setupElasticCollisionDemo() {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, 0.0, 0.0};

    PhysicsMaterial elasticMat{1000.0, 1.0, 0.0, 0.0};
    int b1 = createCircle2D("Mass 1", BodyType::Dynamic, {-3.0, 0.0, 0.0}, 0.5, 2.0, elasticMat);
    int b2 = createCircle2D("Mass 2", BodyType::Dynamic, { 1.5, 0.0, 0.0}, 0.5, 6.0, elasticMat);
    bodies_[b1].vel = {4.0, 0.0, 0.0};
    bodies_[b2].vel = {-1.0, 0.0, 0.0};
}

// =========================================================================
// Physics Stepping & Collision Resolution
// =========================================================================
void RigidBodyWorld::step(double dt, int subSteps) {
    int steps = std::max(1, subSteps);
    double subDt = dt / steps;

    for (int s = 0; s < steps; ++s) {
        // 1. Clear forces/torques and apply gravity to Dynamic bodies
        for (auto& b : bodies_) {
            b.forceAccum = {0.0, 0.0, 0.0};
            b.torqueAccum = {0.0, 0.0, 0.0};
            if (b.bodyType == BodyType::Dynamic) {
                b.forceAccum += gravity_ * b.mass;
            }
        }

        // 2. Evaluate Spring-Damper & Wheel Motor Joints
        for (const auto& j : joints_) {
            if (j.bodyA < 0 || j.bodyB < 0 ||
                j.bodyA >= static_cast<int>(bodies_.size()) ||
                j.bodyB >= static_cast<int>(bodies_.size())) {
                continue;
            }

            RigidBody& a = bodies_[j.bodyA];
            RigidBody& b = bodies_[j.bodyB];

            Vec3d worldA = a.localToWorld(j.localAnchorA);
            Vec3d worldB = b.localToWorld(j.localAnchorB);
            Vec3d delta = worldB - worldA;
            double dist = delta.norm();

            Vec3d relVel = b.getVelocityAtWorldPoint(worldB) - a.getVelocityAtWorldPoint(worldA);
            Vec3d fSpring{0.0, 0.0, 0.0};

            if (j.isMotorWheel) {
                // Decompose suspension into chassis local up (soft) and forward/axle (rigid strut)
                double c = std::cos(a.orientationRad.z);
                double s = std::sin(a.orientationRad.z);
                Vec3d chassisRight{c, s, 0.0};
                Vec3d chassisUp{-s, c, 0.0};

                double dx = delta.dot(chassisRight);
                double dy = delta.dot(chassisUp) - j.restLength;
                double vx = relVel.dot(chassisRight);
                double vy = relVel.dot(chassisUp);

                double fx = -4500.0 * dx - 140.0 * vx; // Stiff horizontal axle guide
                double fy = -j.stiffnessK * dy - j.dampingB * vy; // Vertical suspension strut
                fSpring = chassisRight * fx + chassisUp * fy;
            } else if (dist > 1e-9) {
                Vec3d dir = delta / dist;
                double stretch = dist - j.restLength;
                double forceMag = -j.stiffnessK * stretch - j.dampingB * relVel.dot(dir);
                fSpring = dir * forceMag;
            }

            if (b.bodyType == BodyType::Dynamic) {
                b.forceAccum += fSpring;
                b.torqueAccum += (worldB - b.pos).cross(fSpring);
            }
            if (a.bodyType == BodyType::Dynamic) {
                a.forceAccum -= fSpring;
                a.torqueAccum -= (worldA - a.pos).cross(fSpring);
            }

            if (j.isMotorWheel && b.bodyType == BodyType::Dynamic) {
                double speedError = j.motorSpeed - b.angularVel.z;
                double driveTorque = clampDouble(speedError * 15.0, -j.motorTorque, j.motorTorque);
                b.torqueAccum.z += driveTorque;
                if (a.bodyType == BodyType::Dynamic) {
                    a.torqueAccum.z -= driveTorque; // Newton's 3rd law reaction torque on chassis
                }
            }
        }

        // 3. Symplectic Euler Velocity Update
        for (auto& b : bodies_) {
            if (b.bodyType == BodyType::Dynamic) {
                b.vel += (b.forceAccum * b.invMass) * subDt;
                b.angularVel.x += (b.torqueAccum.x * b.invInertia.x) * subDt;
                b.angularVel.y += (b.torqueAccum.y * b.invInertia.y) * subDt;
                b.angularVel.z += (b.torqueAccum.z * b.invInertia.z) * subDt;
            }
        }

        // Reset per-step tension accumulators
        for (auto& dj : distanceJoints_) dj.currentTension = 0.0;
        for (auto& pj : pulleyJoints_) pj.currentTension = 0.0;

        // 4. Interleave Constraint & Collision/Friction Solvers
        for (int iter = 0; iter < 6; ++iter) {
            solveConstraintVelocities(subDt);
            resolveAllCollisions();
        }

        // 5. Position & Orientation Integration
        for (auto& b : bodies_) {

            if (b.bodyType == BodyType::Dynamic || b.bodyType == BodyType::Kinematic) {
                b.pos += b.vel * subDt;
                b.orientationRad += b.angularVel * subDt;
                if (is2DMode_ || b.is2D()) {
                    b.pos.z = 0.0;
                    b.vel.z = 0.0;
                    b.angularVel.x = 0.0;
                    b.angularVel.y = 0.0;
                }
            }
        }
    }
}

void RigidBodyWorld::resolveAllCollisions() {
    const size_t n = bodies_.size();
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            if (bodies_[i].bodyType != BodyType::Dynamic &&
                bodies_[j].bodyType != BodyType::Dynamic) {
                continue;
            }

            // Don't collide chassis with its own attached wheels
            bool connectedByMotor = false;
            for (const auto& joint : joints_) {
                if (joint.isMotorWheel &&
                    ((joint.bodyA == static_cast<int>(i) && joint.bodyB == static_cast<int>(j)) ||
                     (joint.bodyA == static_cast<int>(j) && joint.bodyB == static_cast<int>(i)))) {
                    connectedByMotor = true;
                    break;
                }
            }
            if (!connectedByMotor) {
                solvePairCollision(bodies_[i], bodies_[j]);
            }
        }
    }
}

void RigidBodyWorld::solvePairCollision(RigidBody& a, RigidBody& b) {
    if (a.shapeType == ShapeType::Circle2D && b.shapeType == ShapeType::Circle2D) {
        collideCircleCircle(a, b);
    } else if (a.shapeType == ShapeType::Circle2D &&
               (b.shapeType == ShapeType::Box2D || b.shapeType == ShapeType::Polygon2D)) {
        collideCirclePolygon(a, b);
    } else if ((a.shapeType == ShapeType::Box2D || a.shapeType == ShapeType::Polygon2D) &&
               b.shapeType == ShapeType::Circle2D) {
        collideCirclePolygon(b, a);
    } else if ((a.shapeType == ShapeType::Box2D || a.shapeType == ShapeType::Polygon2D) &&
               (b.shapeType == ShapeType::Box2D || b.shapeType == ShapeType::Polygon2D)) {
        collidePolygonPolygon(a, b);
    } else if (a.shapeType == ShapeType::Sphere3D && b.shapeType == ShapeType::Sphere3D) {
        collideSphereSphere3D(a, b);
    }
}

std::vector<Vec3d> RigidBodyWorld::getWorldPolygonVertices(const RigidBody& b) {
    std::vector<Vec3d> worldVerts;
    worldVerts.reserve(b.localVertices.size());
    for (const auto& v : b.localVertices) {
        worldVerts.push_back(b.localToWorld(v));
    }
    return worldVerts;
}

bool RigidBodyWorld::collideCircleCircle(RigidBody& a, RigidBody& b) {
    Vec3d delta = b.pos - a.pos;
    delta.z = 0.0;
    double dist = delta.norm();
    double rSum = a.radius + b.radius;
    if (dist >= rSum || dist < 1e-12) return false;

    Vec3d normal = delta / dist;
    double penetration = rSum - dist;
    Vec3d contactPt = a.pos + normal * a.radius;
    applyImpulse(a, b, normal, contactPt, penetration);
    return true;
}

bool RigidBodyWorld::collideSphereSphere3D(RigidBody& a, RigidBody& b) {
    Vec3d delta = b.pos - a.pos;
    double dist = delta.norm();
    double rSum = a.radius + b.radius;
    if (dist >= rSum || dist < 1e-12) return false;

    Vec3d normal = delta / dist;
    double penetration = rSum - dist;
    Vec3d contactPt = a.pos + normal * a.radius;
    applyImpulse(a, b, normal, contactPt, penetration);
    return true;
}

bool RigidBodyWorld::collideCirclePolygon(RigidBody& circle, RigidBody& poly) {
    auto verts = getWorldPolygonVertices(poly);
    if (verts.size() < 3) return false;

    double minDistSq = std::numeric_limits<double>::max();

    Vec3d closestPt = verts[0];

    for (size_t i = 0; i < verts.size(); ++i) {
        Vec3d p1 = verts[i];
        Vec3d p2 = verts[(i + 1) % verts.size()];
        Vec3d edge = p2 - p1;
        double lenSq = edge.normSq();
        double t = (lenSq > 1e-12) ? clampDouble((circle.pos - p1).dot(edge) / lenSq, 0.0, 1.0) : 0.0;
        Vec3d proj = p1 + edge * t;
        double dSq = (circle.pos - proj).normSq();
        if (dSq < minDistSq) {
            minDistSq = dSq;
            closestPt = proj;
        }
    }

    double dist = std::sqrt(minDistSq);
    if (dist >= circle.radius || dist < 1e-12) return false;

    // Normal points from A (circle) toward B (poly)
    Vec3d normal = (closestPt - circle.pos) / dist;
    double penetration = circle.radius - dist;
    applyImpulse(circle, poly, normal, closestPt, penetration);
    return true;
}

bool RigidBodyWorld::collidePolygonPolygon(RigidBody& a, RigidBody& b) {
    // Separating Axis Theorem (SAT) for 2D convex polygons
    auto vertsA = getWorldPolygonVertices(a);
    auto vertsB = getWorldPolygonVertices(b);
    if (vertsA.size() < 3 || vertsB.size() < 3) return false;

    double minOverlap = std::numeric_limits<double>::max();
    Vec3d bestAxis{0.0, 1.0, 0.0};

    auto testAxes = [&](const std::vector<Vec3d>& polyVerts) -> bool {
        for (size_t i = 0; i < polyVerts.size(); ++i) {
            Vec3d edge = polyVerts[(i + 1) % polyVerts.size()] - polyVerts[i];
            Vec3d axis = Vec3d(-edge.y, edge.x, 0.0).normalized();

            double minA = std::numeric_limits<double>::max(), maxA = -minA;
            for (const auto& v : vertsA) {
                double proj = v.dot(axis);
                minA = std::min(minA, proj);
                maxA = std::max(maxA, proj);
            }

            double minB = std::numeric_limits<double>::max(), maxB = -minB;
            for (const auto& v : vertsB) {
                double proj = v.dot(axis);
                minB = std::min(minB, proj);
                maxB = std::max(maxB, proj);
            }

            if (maxA < minB || maxB < minA) return false; // Separating axis found
            double overlap = std::min(maxA, maxB) - std::max(minA, minB);
            if (overlap < minOverlap) {
                minOverlap = overlap;
                bestAxis = axis;
            }
        }
        return true;
    };

    if (!testAxes(vertsA) || !testAxes(vertsB)) return false;

    if ((b.pos - a.pos).dot(bestAxis) < 0.0) {
        bestAxis = -bestAxis;
    }

    // Use the dynamic body's deepest contact vertices so a wide static floor/ramp doesn't skew contactPt
    const std::vector<Vec3d>& contactVerts = (a.bodyType == BodyType::Static) ? vertsB : vertsA;
    double sign = (a.bodyType == BodyType::Static) ? -1.0 : 1.0;

    double bestProj = -std::numeric_limits<double>::max();
    for (const auto& v : contactVerts) {
        bestProj = std::max(bestProj, sign * v.dot(bestAxis));
    }

    Vec3d sumContact{0.0, 0.0, 0.0};
    int contactCount = 0;
    const double faceTol = 1e-3;

    for (const auto& v : contactVerts) {
        if (sign * v.dot(bestAxis) >= bestProj - faceTol) {
            sumContact += v;
            ++contactCount;
        }
    }

    Vec3d contactPt = (contactCount > 0) ? (sumContact * (1.0 / contactCount)) : (0.5 * (a.pos + b.pos));
    applyImpulse(a, b, bestAxis, contactPt, minOverlap);
    return true;
}


void RigidBodyWorld::applyImpulse(RigidBody& a, RigidBody& b, const Vec3d& normal,
                                  const Vec3d& contactPt, double penetration) {
    double invMassSum = a.invMass + b.invMass;
    if (invMassSum <= 1e-12) return;

    // Positional correction (prevents sinking)
    const double percent = 0.2;
    const double slop = 0.002;

    Vec3d correction = normal * (std::max(penetration - slop, 0.0) / invMassSum * percent);
    if (a.bodyType == BodyType::Dynamic) a.pos -= correction * a.invMass;
    if (b.bodyType == BodyType::Dynamic) b.pos += correction * b.invMass;

    Vec3d rA = contactPt - a.pos;
    Vec3d rB = contactPt - b.pos;
    Vec3d relVel = b.getVelocityAtWorldPoint(contactPt) - a.getVelocityAtWorldPoint(contactPt);
    double velAlongNormal = relVel.dot(normal);

    if (velAlongNormal > 0.0) return;

    double e = std::min(a.material.restitution, b.material.restitution);
    Vec3d rAxN = rA.cross(normal);
    Vec3d rBxN = rB.cross(normal);
    double angularDenom = (rAxN.x * rAxN.x * a.invInertia.x + rAxN.y * rAxN.y * a.invInertia.y + rAxN.z * rAxN.z * a.invInertia.z) +
                          (rBxN.x * rBxN.x * b.invInertia.x + rBxN.y * rBxN.y * b.invInertia.y + rBxN.z * rBxN.z * b.invInertia.z);

    double jImpulse = -(1.0 + e) * velAlongNormal / (invMassSum + angularDenom);
    Vec3d impulse = normal * jImpulse;

    if (a.bodyType == BodyType::Dynamic) {
        a.vel -= impulse * a.invMass;
        Vec3d dOmegaA = rA.cross(impulse);
        a.angularVel.x -= dOmegaA.x * a.invInertia.x;
        a.angularVel.y -= dOmegaA.y * a.invInertia.y;
        a.angularVel.z -= dOmegaA.z * a.invInertia.z;
    }
    if (b.bodyType == BodyType::Dynamic) {
        b.vel += impulse * b.invMass;
        Vec3d dOmegaB = rB.cross(impulse);
        b.angularVel.x += dOmegaB.x * b.invInertia.x;
        b.angularVel.y += dOmegaB.y * b.invInertia.y;
        b.angularVel.z += dOmegaB.z * b.invInertia.z;
    }

    // Coulomb Tangential Friction Impulse
    relVel = b.getVelocityAtWorldPoint(contactPt) - a.getVelocityAtWorldPoint(contactPt);
    Vec3d tangent = relVel - normal * relVel.dot(normal);
    if (tangent.normSq() > 1e-12) {
        tangent = tangent.normalized();
        Vec3d rAxT = rA.cross(tangent);
        Vec3d rBxT = rB.cross(tangent);
        double tangAngDenom = (rAxT.x * rAxT.x * a.invInertia.x + rAxT.y * rAxT.y * a.invInertia.y + rAxT.z * rAxT.z * a.invInertia.z) +
                              (rBxT.x * rBxT.x * b.invInertia.x + rBxT.y * rBxT.y * b.invInertia.y + rBxT.z * rBxT.z * b.invInertia.z);

        double jt = -relVel.dot(tangent) / (invMassSum + tangAngDenom);
        double muS = std::sqrt(a.material.staticFriction * b.material.staticFriction);
        double muK = std::sqrt(a.material.kineticFriction * b.material.kineticFriction);
        Vec3d frictionImpulse = (std::abs(jt) < jImpulse * muS)
            ? tangent * jt
            : tangent * (-jImpulse * muK);

        if (a.bodyType == BodyType::Dynamic) {
            a.vel -= frictionImpulse * a.invMass;
            Vec3d dOmegaA = rA.cross(frictionImpulse);
            a.angularVel.z -= dOmegaA.z * a.invInertia.z;
        }
        if (b.bodyType == BodyType::Dynamic) {
            b.vel += frictionImpulse * b.invMass;
            Vec3d dOmegaB = rB.cross(frictionImpulse);
            b.angularVel.z += dOmegaB.z * b.invInertia.z;
        }
    }
}

double RigidBodyWorld::computeTotalKineticEnergy() const {
    double total = 0.0;
    for (const auto& b : bodies_) total += b.getKineticEnergy();
    return total;
}

Vec3d RigidBodyWorld::computeTotalMomentum() const {
    Vec3d total{0.0, 0.0, 0.0};
    for (const auto& b : bodies_) {
        if (b.bodyType == BodyType::Dynamic) total += b.vel * b.mass;
    }
    return total;
}

void RigidBodyWorld::setBodyMass(int bodyId, double newMass) {
    if (bodyId < 0 || bodyId >= static_cast<int>(bodies_.size())) return;
    RigidBody& b = bodies_[bodyId];
    if (newMass <= 0.0) {
        b.bodyType = BodyType::Static;
        computeMassAndInertia(b, 0.0);
    } else {
        if (b.bodyType == BodyType::Static) b.bodyType = BodyType::Dynamic;
        computeMassAndInertia(b, newMass);
    }
}

void RigidBodyWorld::setBodyType(int bodyId, BodyType newType) {
    if (bodyId < 0 || bodyId >= static_cast<int>(bodies_.size())) return;
    RigidBody& b = bodies_[bodyId];
    b.bodyType = newType;
    if (newType != BodyType::Dynamic) {
        computeMassAndInertia(b, 0.0);
    } else {
        computeMassAndInertia(b, (b.mass > 0.0) ? b.mass : 1.0);
    }
}

int RigidBodyWorld::pickBody(const Vec3d& rayOrigin, const Vec3d& rayDir, bool is2D) const {
    int bestId = -1;
    double bestDist = std::numeric_limits<double>::max();

    for (size_t i = 0; i < bodies_.size(); ++i) {
        const auto& b = bodies_[i];
        if (is2D) {
            // In 2D orthographic mode, rayOrigin.x and rayOrigin.y are the exact world click coordinates
            Vec3d clickPt{rayOrigin.x, rayOrigin.y, 0.0};
            double dist = (clickPt - b.pos).norm();
            double hitRadius = b.getBoundingRadius();
            if (dist <= hitRadius && dist < bestDist) {
                bestDist = dist;
                bestId = static_cast<int>(i);
            }
        } else {
            // In 3D perspective mode, ray-sphere intersection against bounding sphere
            Vec3d oc = rayOrigin - b.pos;
            double bProj = oc.dot(rayDir);
            double r = b.getBoundingRadius();
            double cVal = oc.dot(oc) - r * r;
            double disc = bProj * bProj - cVal;
            if (disc >= 0.0) {
                double tHit = -bProj - std::sqrt(disc);
                if (tHit > 0.0 && tHit < bestDist) {
                    bestDist = tHit;
                    bestId = static_cast<int>(i);
                }
            }
        }
    }
    return bestId;
}

int RigidBodyWorld::addDistanceJoint(int bodyA, int bodyB, const Vec3d& localA, const Vec3d& localB, double length) {
    if (bodyA < 0 || bodyB < 0 ||
        bodyA >= static_cast<int>(bodies_.size()) ||
        bodyB >= static_cast<int>(bodies_.size())) {
        return -1;
    }

    DistanceJoint dj;
    dj.bodyA = bodyA;
    dj.bodyB = bodyB;
    dj.localAnchorA = localA;
    dj.localAnchorB = localB;

    if (length > 0.0) {
        dj.targetLength = length;
    } else {
        Vec3d wA = bodies_[bodyA].localToWorld(localA);
        Vec3d wB = bodies_[bodyB].localToWorld(localB);
        dj.targetLength = (wB - wA).norm();
    }

    distanceJoints_.push_back(dj);
    return static_cast<int>(distanceJoints_.size()) - 1;
}

int RigidBodyWorld::addPulleyJoint(int bodyA, int bodyB, const Vec3d& groundA, const Vec3d& groundB,
                                   const Vec3d& localA, const Vec3d& localB, double ratio) {
    if (bodyA < 0 || bodyB < 0 ||
        bodyA >= static_cast<int>(bodies_.size()) ||
        bodyB >= static_cast<int>(bodies_.size())) {
        return -1;
    }

    PulleyJoint pj;
    pj.bodyA = bodyA;
    pj.bodyB = bodyB;
    pj.groundAnchorA = groundA;
    pj.groundAnchorB = groundB;
    pj.localAnchorA = localA;
    pj.localAnchorB = localB;
    pj.ratio = std::max(1e-4, ratio);

    Vec3d wA = bodies_[bodyA].localToWorld(localA);
    Vec3d wB = bodies_[bodyB].localToWorld(localB);
    double len1 = (wA - groundA).norm();
    double len2 = (wB - groundB).norm();
    pj.totalLength = len1 + pj.ratio * len2;

    pulleyJoints_.push_back(pj);
    return static_cast<int>(pulleyJoints_.size()) - 1;
}

// =========================================================================
// Preset Rope, Pendulum & Pulley Scenes (Matching Halliday Ch. 5-8)
// =========================================================================
void RigidBodyWorld::setupCratePendulumDemo(double crateMass, double ropeLength, double initialAngleDeg) {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, -Constants::g_EARTH, 0.0};

    PhysicsMaterial mat{1000.0, 0.1, 0.3, 0.2};
    // Overhead static beam & pivot anchor at (0, 3.0)
    int ceiling = createBox2D("Ceiling Support", BodyType::Static, {0.0, 3.2, 0.0}, 6.0, 0.25, 0.0, 0.0, mat);
    createCircle2D("Pivot Pin", BodyType::Static, {0.0, 3.0, 0.0}, 0.16, 0.0, mat);

    double theta = degToRad(initialAngleDeg);
    Vec3d cratePos{ropeLength * std::sin(theta), 3.0 - ropeLength * std::cos(theta), 0.0};
    int crate = createBox2D("Hanging Crate", BodyType::Dynamic, cratePos, 0.95, 0.65, theta, crateMass, mat);

    addDistanceJoint(ceiling, crate, {0.0, -0.2, 0.0}, {0.0, 0.325, 0.0}, ropeLength);
}

void RigidBodyWorld::setupAtwoodMachineDemo(double mass1, double mass2) {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, -Constants::g_EARTH, 0.0};

    PhysicsMaterial mat{1000.0, 0.1, 0.0, 0.0};
    // Overhead pulley wheel at (0, 3.0) of radius 0.5 m
    createCircle2D("Atwood Pulley", BodyType::Static, {0.0, 3.0, 0.0}, 0.5, 0.0, mat);

    int leftBlock  = createBox2D("Left Block m1",  BodyType::Dynamic, {-0.5, 0.5, 0.0}, 0.7, 0.7, 0.0, mass1, mat);
    int rightBlock = createBox2D("Right Block m2", BodyType::Dynamic, { 0.5, 1.0, 0.0}, 0.7, 0.7, 0.0, mass2, mat);

    addPulleyJoint(leftBlock, rightBlock, {-0.5, 3.0, 0.0}, {0.5, 3.0, 0.0},
                   {0.0, 0.35, 0.0}, {0.0, 0.35, 0.0}, 1.0);
}

void RigidBodyWorld::setupPulleyKineticFrictionDemo(double leftMass, double centerMass,
                                                    double rightMass, double muK) {
    clear();
    is2DMode_ = true;
    gravity_ = {0.0, -Constants::g_EARTH, 0.0};

    PhysicsMaterial tableMat{2000.0, 0.05, muK, muK};
    // Horizontal tabletop + two corner pulley wheels (matching your Pulley Kinetic Friction screenshot)
    createBox2D("Tabletop", BodyType::Static, {0.0, -0.25, 0.0}, 7.0, 0.5, 0.0, 0.0, tableMat);
    createCircle2D("Left Pulley",  BodyType::Static, {-3.6, 0.0, 0.0}, 0.45, 0.0, tableMat);
    createCircle2D("Right Pulley", BodyType::Static, { 3.6, 0.0, 0.0}, 0.45, 0.0, tableMat);

    // Three dynamic blocks: Left hanging, Center sliding on table, Right hanging
    int leftBlock   = createBox2D("Left Block",   BodyType::Dynamic, {-4.05, -1.6, 0.0}, 0.65, 0.65, 0.0, leftMass, tableMat);
    int centerBlock = createBox2D("Center Block", BodyType::Dynamic, { 0.0,   0.45, 0.0}, 0.90, 0.90, 0.0, centerMass, tableMat);
    int rightBlock  = createBox2D("Right Block",  BodyType::Dynamic, { 4.05, -1.8, 0.0}, 0.65, 0.65, 0.0, rightMass, tableMat);

    // Left cord: Left hanging block <-> Left pulley top tangent <-> Center block left centerline
    addPulleyJoint(leftBlock, centerBlock, {-4.05, 0.0, 0.0}, {-3.6, 0.45, 0.0},
                   {0.0, 0.325, 0.0}, {-0.45, 0.0, 0.0}, 1.0);

    // Right cord: Center block right centerline <-> Right pulley top tangent <-> Right hanging block
    addPulleyJoint(centerBlock, rightBlock, {3.6, 0.45, 0.0}, {4.05, 0.0, 0.0},
                   {0.45, 0.0, 0.0}, {0.0, 0.325, 0.0}, 1.0);

}

// =========================================================================
// Sequential Impulse Solvers for Inextensible Ropes & Pulley Cords
// =========================================================================
void RigidBodyWorld::solveConstraintVelocities(double dt) {
    const double invDt = 1.0 / std::max(1e-9, dt);

    // 1. Inextensible Distance Rod / Pendulum Rope Constraints
    for (auto& dj : distanceJoints_) {
        if (dj.bodyA < 0 || dj.bodyB < 0 ||
            dj.bodyA >= static_cast<int>(bodies_.size()) ||
            dj.bodyB >= static_cast<int>(bodies_.size())) {
            continue;
        }

        RigidBody& a = bodies_[dj.bodyA];
        RigidBody& b = bodies_[dj.bodyB];

        Vec3d wA = a.localToWorld(dj.localAnchorA);
        Vec3d wB = b.localToWorld(dj.localAnchorB);
        Vec3d delta = wB - wA;
        double len = delta.norm();
        if (len < 1e-12) continue;

        Vec3d dir = delta / len;
        Vec3d rA = wA - a.pos;
        Vec3d rB = wB - b.pos;

        Vec3d relVel = b.getVelocityAtWorldPoint(wB) - a.getVelocityAtWorldPoint(wA);
        double cDot = relVel.dot(dir);

        // Baumgarte velocity bias to prevent numerical stretch
        double posError = len - dj.targetLength;
        double bias = 0.25 * invDt * posError;

        Vec3d rAxD = rA.cross(dir);
        Vec3d rBxD = rB.cross(dir);
        double effInvMass = a.invMass + b.invMass +
                            (rAxD.x * rAxD.x * a.invInertia.x + rAxD.y * rAxD.y * a.invInertia.y + rAxD.z * rAxD.z * a.invInertia.z) +
                            (rBxD.x * rBxD.x * b.invInertia.x + rBxD.y * rBxD.y * b.invInertia.y + rBxD.z * rBxD.z * b.invInertia.z);

        if (effInvMass <= 1e-12) continue;

        double lambda = -(cDot + bias) / effInvMass;
        Vec3d impulse = dir * lambda;

        // Tension T = -impulse / dt (positive when rope is pulling inward)
        dj.currentTension += -lambda * invDt;

        if (a.bodyType == BodyType::Dynamic) {
            a.vel -= impulse * a.invMass;
            Vec3d dOmegaA = rA.cross(impulse);
            a.angularVel.x -= dOmegaA.x * a.invInertia.x;
            a.angularVel.y -= dOmegaA.y * a.invInertia.y;
            a.angularVel.z -= dOmegaA.z * a.invInertia.z;
        }
        if (b.bodyType == BodyType::Dynamic) {
            b.vel += impulse * b.invMass;
            Vec3d dOmegaB = rB.cross(impulse);
            b.angularVel.x += dOmegaB.x * b.invInertia.x;
            b.angularVel.y += dOmegaB.y * b.invInertia.y;
            b.angularVel.z += dOmegaB.z * b.invInertia.z;
        }
    }

    // 2. Pulley Cord Constraints: C = L1 + ratio * L2 - L_total = 0
    for (auto& pj : pulleyJoints_) {
        if (pj.bodyA < 0 || pj.bodyB < 0 ||
            pj.bodyA >= static_cast<int>(bodies_.size()) ||
            pj.bodyB >= static_cast<int>(bodies_.size())) {
            continue;
        }

        RigidBody& a = bodies_[pj.bodyA];
        RigidBody& b = bodies_[pj.bodyB];

        Vec3d wA = a.localToWorld(pj.localAnchorA);
        Vec3d wB = b.localToWorld(pj.localAnchorB);

        Vec3d d1 = wA - pj.groundAnchorA;
        Vec3d d2 = wB - pj.groundAnchorB;
        double len1 = d1.norm();
        double len2 = d2.norm();
        if (len1 < 1e-12 || len2 < 1e-12) continue;

        // Unit vectors pointing FROM pulley anchor TOWARD each attached body
        Vec3d u1 = d1 / len1;
        Vec3d u2 = d2 / len2;

        Vec3d rA = wA - a.pos;
        Vec3d rB = wB - b.pos;

        Vec3d vA = a.getVelocityAtWorldPoint(wA);
        Vec3d vB = b.getVelocityAtWorldPoint(wB);

        // Rate of change of cord length: dC/dt = u1 . vA + ratio * (u2 . vB)
        double cDot = u1.dot(vA) + pj.ratio * u2.dot(vB);
        double posError = (len1 + pj.ratio * len2) - pj.totalLength;
        double bias = 0.25 * invDt * posError;

        Vec3d rAxU1 = rA.cross(u1);
        Vec3d rBxU2 = rB.cross(u2);
        double effInvMass = a.invMass + (pj.ratio * pj.ratio) * b.invMass +
                            (rAxU1.z * rAxU1.z * a.invInertia.z) +
                            (pj.ratio * pj.ratio) * (rBxU2.z * rBxU2.z * b.invInertia.z);

        if (effInvMass <= 1e-12) continue;

        double lambda = -(cDot + bias) / effInvMass;
        // Rope pulls body A toward groundAnchorA (-u1) and body B toward groundAnchorB (-u2)
        pj.currentTension += std::max(0.0, -lambda * invDt);

        Vec3d impulseA = u1 * lambda;
        Vec3d impulseB = u2 * (pj.ratio * lambda);

        if (a.bodyType == BodyType::Dynamic) {
            a.vel += impulseA * a.invMass;
            a.angularVel.z += rA.cross(impulseA).z * a.invInertia.z;
        }
        if (b.bodyType == BodyType::Dynamic) {
            b.vel += impulseB * b.invMass;
            b.angularVel.z += rB.cross(impulseB).z * b.invInertia.z;
        }
    }
}

} // namespace dfsim


