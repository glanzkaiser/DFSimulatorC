// MathTypes.h
#pragma once

#include <cmath>
#include <vector>

namespace dfsim {

// Exact Halliday & Resnick (10th Edition) SI Constants
namespace Constants {
    constexpr double PI          = 3.14159265358979323846;
    constexpr double G           = 6.67430e-11;   // Universal gravitational constant (N m^2 / kg^2)
    constexpr double g_EARTH     = 9.80665;       // Standard free-fall acceleration (m/s^2)
    constexpr double R_GAS       = 8.314462618;   // Universal gas constant (J / mol K)
    constexpr double N_A         = 6.02214076e23; // Avogadro's number (mol^-1)
    constexpr double k_B         = 1.380649e-23;  // Boltzmann constant (J / K)
    constexpr double SIGMA_SB    = 5.670374419e-8;// Stefan-Boltzmann constant (W / m^2 K^4)
    constexpr double C_LIGHT     = 2.99792458e8;  // Speed of light in vacuum (m/s)
    constexpr double P_ATM       = 1.01325e5;     // Standard atmospheric pressure (Pa)
    constexpr double I_0_SOUND   = 1.0e-12;       // Threshold of hearing (W / m^2)
    constexpr double L_F_WATER   = 3.33e5;        // Heat of fusion of water (J / kg)
    constexpr double L_V_WATER   = 2.256e6;       // Heat of vaporization of water (J / kg)
    constexpr double C_WATER     = 4186.0;        // Specific heat of liquid water (J / kg K)
    constexpr double C_ICE       = 2220.0;        // Specific heat of ice (J / kg K)
    constexpr double M_EARTH     = 5.972e24;      // Mass of Earth (kg)
    constexpr double R_EARTH     = 6.371e6;       // Mean radius of Earth (m)
    constexpr double M_SUN       = 1.9885e30;     // Mass of Sun (kg)
}

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3d() = default;
    Vec3d(double x_, double y_, double z_ = 0.0) : x(x_), y(y_), z(z_) {}

    Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3d operator-() const { return {-x, -y, -z}; }
    Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3d operator/(double s) const { return {x / s, y / s, z / s}; }

    Vec3d& operator+=(const Vec3d& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3d& operator-=(const Vec3d& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3d& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }

    double dot(const Vec3d& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3d cross(const Vec3d& o) const {
        return {
            y * o.z - z * o.y,
            z * o.x - x * o.z,
            x * o.y - y * o.x
        };
    }

    double normSq() const { return x * x + y * y + z * z; }
    double norm() const { return std::sqrt(normSq()); }
    Vec3d normalized() const;
};

inline Vec3d operator*(double s, const Vec3d& v) { return v * s; }

double clampDouble(double val, double minVal, double maxVal);
double degToRad(double deg);
double radToDeg(double rad);
double factorialLog(int n);

} // namespace dfsim

