#pragma once

#include <array>

namespace colour {

// luminance (cd/m²) = 179 lm/W x radiance (W/sr/m²), Radiance WHTEFFICACY
constexpr double kWhiteEfficacy = 179.0;

// CIE 1931 xy of red, green, blue and white
using Chromaticities = std::array<double, 8>;
using Matrix3 = std::array<std::array<double, 3>, 3>;

// CIE 1931 xy, white 1/3 1/3: Radiance 6.1 color.h
constexpr Chromaticities kRadiance{0.640, 0.330, 0.290, 0.600, 0.150, 0.060, 1.0 / 3.0, 1.0 / 3.0};
// CIE 1931 xy, white 0.3333 0.3333: the white mergehdr rad headers declare
constexpr Chromaticities kRadianceWhite3333{0.640, 0.330, 0.290, 0.600, 0.150, 0.060, 0.3333, 0.3333};
// IEC 61966-2-1
constexpr Chromaticities kSrgb{0.640, 0.330, 0.300, 0.600, 0.150, 0.060, 0.3127, 0.3290};
constexpr Chromaticities kXyz{1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0 / 3.0, 1.0 / 3.0};

// XYZ = m * RGB, Radiance comprgb2xyzmat() (color.c) in its order of operations
constexpr bool rgbToXyz(const Chromaticities &c, Matrix3 &m) {
    const double rx = c[0], ry = c[1], gx = c[2], gy = c[3], bx = c[4], by = c[5], wx = c[6], wy = c[7];
    if (!(wy > 0.0))
        return false;
    const double d = rx * (gy - by) + gx * (by - ry) + bx * (ry - gy);
    if (!(d > 1e-12 || d < -1e-12))
        return false;
    const double cr = (1.0 / wy) * (wx * (gy - by) - wy * (gx - bx) + gx * by - bx * gy);
    const double cg = (1.0 / wy) * (wx * (by - ry) - wy * (bx - rx) - rx * by + bx * ry);
    const double cb = (1.0 / wy) * (wx * (ry - gy) - wy * (rx - gx) + rx * gy - gx * ry);
    m = Matrix3{{{rx * cr / d, gx * cg / d, bx * cb / d},
                 {ry * cr / d, gy * cg / d, by * cb / d},
                 {(1.0 - rx - ry) * cr / d, (1.0 - gx - gy) * cg / d, (1.0 - bx - by) * cb / d}}};
    return true;
}

constexpr bool invert(const Matrix3 &a, Matrix3 &out) {
    const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
                       a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                       a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (!(det - det == 0.0) || !(det > 1e-12 || det < -1e-12))
        return false;
    const double i = 1.0 / det;
    out = Matrix3{{{(a[1][1] * a[2][2] - a[1][2] * a[2][1]) * i, -(a[0][1] * a[2][2] - a[0][2] * a[2][1]) * i,
                    (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * i},
                   {-(a[1][0] * a[2][2] - a[1][2] * a[2][0]) * i, (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * i,
                    -(a[0][0] * a[1][2] - a[0][2] * a[1][0]) * i},
                   {(a[1][0] * a[2][1] - a[1][1] * a[2][0]) * i, -(a[0][0] * a[2][1] - a[0][1] * a[2][0]) * i,
                    (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * i}}};
    return true;
}

constexpr std::array<double, 3> multiply(const Matrix3 &m, const std::array<double, 3> &v) {
    return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

constexpr Matrix3 rgbToXyz(const Chromaticities &c) {
    Matrix3 m{};
    rgbToXyz(c, m);
    return m;
}

constexpr std::array<double, 3> luminanceWeights(const Chromaticities &c) {
    return rgbToXyz(c)[1];
}

constexpr std::array<double, 3> whiteXyz(const Chromaticities &c) {
    return {c[6] / c[7], 1.0, (1.0 - c[6] - c[7]) / c[7]};
}

constexpr bool sameRgbPrimaries(const Chromaticities &a, const Chromaticities &b, double tolerance = 5e-3) {
    for (int i = 0; i < 6; ++i)
        if (a[i] - b[i] > tolerance || b[i] - a[i] > tolerance)
            return false;
    return true;
}

}
