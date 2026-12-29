// RigidBodyWorld.h
#pragma once

#include <vector>
#include <string>
#include "MathTypes.h"

namespace dfsim {

enum class BodyType {
    Static,    // Fixed environment (inclined planes, floors, walls)
    Kinematic, // Prescribed motion (moving pistons, conveyor belts)
    Dynamic    // Full Newtonian forces, torque, gravity & collisions
};

enum class ShapeType {
    Circle2D,
    Box2D,
    Polygon2D,
    Sphere3D,
    Box3D
};

struct PhysicsMaterial {
    double density           = 1000.0; // kg/m^3 (or kg/m^2 in 2D)
    double restitution       = 0.8;    // Coefficient of restitution e in [0, 1]
    double staticFriction    = 0.4;    // mu_s
    double kineticFriction   = 0.3;    // mu_k
};

struct RigidBody {
    int id = 0;
    std::string name = "Body";
    BodyType bodyType   = BodyType::Dynamic;
    ShapeType shapeType = ShapeType::Circle2D;
    PhysicsMaterial material;

    // Shape dimensions (SI meters)
    double radius = 0.5;                 // Circle2D, Sphere3D
    Vec3d halfExtents{0.5, 0.5, 0.5};    // Box2D (x, y), Box3D (x, y, z)
    std::vector<Vec3d> localVertices;    // Convex Polygon2D vertices (CCW in xy-plane)

    // Linear kinematics & mass
    Vec3d pos{0.0, 0.0, 0.0};
    Vec3d vel{0.0, 0.0, 0.0};
    Vec3d forceAccum{0.0, 0.0, 0.0};
    double mass    = 1.0;
    double invMass = 1.0;

    // Angular kinematics & rotational inertia (3D vector; z-component used in 2D)
    Vec3d orientationRad{0.0, 0.0, 0.0}; // Euler angles (roll, pitch, yaw / theta_z)
    Vec3d angularVel{0.0, 0.0, 0.0};     // rad/s
    Vec3d torqueAccum{0.0, 0.0, 0.0};
    Vec3d inertia{1.0, 1.0, 1.0};        // Principal moments of inertia (Ix, Iy, Iz)
    Vec3d invInertia{1.0, 1.0, 1.0};

    bool is2D() const noexcept {
        return shapeType == ShapeType::Circle2D ||
               shapeType == ShapeType::Box2D ||
               shapeType == ShapeType::Polygon2D;
    }

    // Transform local point to world coordinates (2D z-rotation + 3D translation)
    Vec3d localToWorld(const Vec3d& localPt) const;
    Vec3d getVelocityAtWorldPoint(const Vec3d& worldPt) const;
    double getBoundingRadius() const;
    double getKineticEnergy() const;
};

struct PhysicsJoint {
    int bodyA = -1;
    int bodyB = -1;
    Vec3d localAnchorA{0.0, 0.0, 0.0};
    Vec3d localAnchorB{0.0, 0.0, 0.0};
    double restLength   = 1.0;
    double stiffnessK   = 200.0; // Spring constant k (N/m)
    double dampingB     = 5.0;   // Damping constant b (N s/m)
    bool isMotorWheel   = false;
    double motorSpeed   = 0.0;   // Target wheel angular speed (rad/s)
    double motorTorque  = 0.0;   // Max drive torque (N m)
};

struct DistanceJoint {
    int bodyA = -1;
    int bodyB = -1;
    Vec3d localAnchorA{0.0, 0.0, 0.0};
    Vec3d localAnchorB{0.0, 0.0, 0.0};
    double targetLength   = 2.0; // Fixed inextensible rope/rod length L (m)
    double currentTension = 0.0; // Live measured rope tension T (N)
};

struct PulleyJoint {
    int bodyA = -1;
    int bodyB = -1;
    Vec3d groundAnchorA{0.0, 0.0, 0.0}; // Fixed world pulley anchor for body A
    Vec3d groundAnchorB{0.0, 0.0, 0.0}; // Fixed world pulley anchor for body B
    Vec3d localAnchorA{0.0, 0.0, 0.0};
    Vec3d localAnchorB{0.0, 0.0, 0.0};
    double ratio          = 1.0;        // Mechanical advantage ratio (1.0 -> L1 + L2 = L_total)
    double totalLength    = 10.0;       // Constant total cord length L1 + ratio * L2 (m)
    double currentTension = 0.0;        // Live measured cord tension T (N)
};

class RigidBodyWorld {
public:
    RigidBodyWorld(bool is2DMode = true);

    void clear();
    void setGravity(const Vec3d& g) { gravity_ = g; }
    Vec3d getGravity() const noexcept { return gravity_; }
    void set2DMode(bool is2D) { is2DMode_ = is2D; }
    bool is2DMode() const noexcept { return is2DMode_; }

    // --- Factory Methods for Creating Physics Objects ---
    int createCircle2D(const std::string& name, BodyType type, const Vec3d& pos, double radius,
                       double mass, const PhysicsMaterial& mat = {});
    int createBox2D(const std::string& name, BodyType type, const Vec3d& pos, double width, double height,
                    double angleRad, double mass, const PhysicsMaterial& mat = {});
    int createPolygon2D(const std::string& name, BodyType type, const Vec3d& pos,
                        const std::vector<Vec3d>& ccwVertices, double angleRad, double mass,
                        const PhysicsMaterial& mat = {});
    int createRegularPolygon2D(const std::string& name, BodyType type, const Vec3d& pos,
                               int numSides, double radius, double angleRad, double mass,
                               const PhysicsMaterial& mat = {});
    int createSphere3D(const std::string& name, BodyType type, const Vec3d& pos, double radius,
                       double mass, const PhysicsMaterial& mat = {});
    int createBox3D(const std::string& name, BodyType type, const Vec3d& pos,
                    double width, double height, double depth, double mass,
                    const PhysicsMaterial& mat = {});

    int addSpringJoint(int bodyA, int bodyB, const Vec3d& localA, const Vec3d& localB,
                       double restLength, double stiffnessK, double dampingB);
    int addWheelMotorJoint(int chassisId, int wheelId, const Vec3d& localChassisMount,
                           double suspensionK, double suspensionB, double targetOmega, double maxTorque);

    // --- Preset Halliday & Resnick Demonstrations ---
    void setupInclinedPlaneDemo(double angleDeg = 25.0);
    void setupPhysicsCarDemo(double motorAngularSpeed = -8.0);
    void setupElasticCollisionDemo();

    // --- Simulation Step ---
    void step(double dt, int subSteps = 8);

    double computeTotalKineticEnergy() const;
    Vec3d computeTotalMomentum() const;

    // Live GUI Parameter Mutators (automatically updates invMass & rotational inertia)
    void setBodyMass(int bodyId, double newMass);
    void setBodyType(int bodyId, BodyType newType);

    // Mouse Picking: returns body ID under cursor/ray, or -1 if none hit
    int pickBody(const Vec3d& rayOrigin, const Vec3d& rayDir, bool is2D) const;

    const std::vector<RigidBody>& getBodies() const noexcept { return bodies_; }
    std::vector<RigidBody>& getBodiesMutable() noexcept { return bodies_; }
    const std::vector<PhysicsJoint>& getJoints() const noexcept { return joints_; }
    std::vector<PhysicsJoint>& getJointsMutable() noexcept { return joints_; }

    int addDistanceJoint(int bodyA, int bodyB, const Vec3d& localA, const Vec3d& localB, double length = -1.0);
    int addPulleyJoint(int bodyA, int bodyB, const Vec3d& groundA, const Vec3d& groundB,
                       const Vec3d& localA = {0.0, 0.0, 0.0}, const Vec3d& localB = {0.0, 0.0, 0.0},
                       double ratio = 1.0);

    // Preset Halliday Ch. 5-8 Rope, Pendulum & Pulley Scenes
    void setupCratePendulumDemo(double crateMass = 230.0, double ropeLength = 4.0, double initialAngleDeg = 19.47);
    void setupAtwoodMachineDemo(double mass1 = 2.0, double mass2 = 3.0);
    void setupPulleyKineticFrictionDemo(double leftMass = 2.0, double centerMass = 4.0,
                                        double rightMass = 4.0, double muK = 0.372);

    const std::vector<DistanceJoint>& getDistanceJoints() const noexcept { return distanceJoints_; }
    std::vector<DistanceJoint>& getDistanceJointsMutable() noexcept { return distanceJoints_; }
    const std::vector<PulleyJoint>& getPulleyJoints() const noexcept { return pulleyJoints_; }
    std::vector<PulleyJoint>& getPulleyJointsMutable() noexcept { return pulleyJoints_; }

private:
    void computeMassAndInertia(RigidBody& b, double mass);
    void resolveAllCollisions();
    void solvePairCollision(RigidBody& a, RigidBody& b);
    bool collideCircleCircle(RigidBody& a, RigidBody& b);
    bool collideCirclePolygon(RigidBody& circle, RigidBody& poly);
    bool collidePolygonPolygon(RigidBody& a, RigidBody& b);
    bool collideSphereSphere3D(RigidBody& a, RigidBody& b);
    void applyImpulse(RigidBody& a, RigidBody& b, const Vec3d& normal, const Vec3d& contactPt, double penetration);

    static std::vector<Vec3d> getWorldPolygonVertices(const RigidBody& b);

    bool is2DMode_ = true;
    Vec3d gravity_{0.0, -Constants::g_EARTH, 0.0};
    std::vector<RigidBody> bodies_;
    std::vector<PhysicsJoint> joints_;

    void solveConstraintVelocities(double dt);
    void solveConstraintPositions();

    std::vector<DistanceJoint> distanceJoints_;
    std::vector<PulleyJoint> pulleyJoints_;

};

} // namespace dfsim

