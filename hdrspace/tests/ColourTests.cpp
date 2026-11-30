#include "TestHarness.h"

#include "colour.h"

#include <array>
#include <cstdio>
#include <string>

namespace {

std::string headerText(const std::array<double, 3> &w) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.8f %.8f %.8f", w[0], w[1], w[2]);
    return text;
}

}

TEST_CASE("colour: Radiance RGB luminance is Radiance 6.1 color.h's, equal-energy white") {
    const std::array<double, 3> w = colour::luminanceWeights(colour::kRadiance);
    CHECK(w[0] == 0.26510582010582007);
    CHECK(w[1] == 0.67010582010581987);
    CHECK(w[2] == 0.064788359788359784);
}

TEST_CASE("colour: mergehdr rad luminance is the LuminanceRGB its headers carry") {
    CHECK(headerText(colour::luminanceWeights(colour::kRadianceWhite3333)) == "0.26507413 0.67011463 0.06481124");
}

TEST_CASE("colour: sRGB luminance from the IEC 61966-2-1 chromaticities") {
    const std::array<double, 3> w = colour::luminanceWeights(colour::kSrgb);
    CHECK_NEAR(w[0], 0.2126, 5e-5);
    CHECK_NEAR(w[1], 0.7152, 5e-5);
    CHECK_NEAR(w[2], 0.0722, 5e-5);
    CHECK(headerText(w) == "0.21263901 0.71516868 0.07219232");
}

TEST_CASE("colour: RGB (1, 1, 1) is the white point, with Y = 1") {
    for (const colour::Chromaticities &c : {colour::kRadiance, colour::kRadianceWhite3333, colour::kSrgb, colour::kXyz}) {
        const colour::Matrix3 m = colour::rgbToXyz(c);
        const std::array<double, 3> white = colour::whiteXyz(c);
        for (size_t row = 0; row < 3; ++row)
            CHECK_NEAR(m[row][0] + m[row][1] + m[row][2], white[row], 1e-15);
        CHECK_NEAR(white[1], 1.0, 0.0);
    }
}

TEST_CASE("colour: XYZ primaries give the identity") {
    const colour::Matrix3 m = colour::rgbToXyz(colour::kXyz);
    for (size_t row = 0; row < 3; ++row)
        for (size_t col = 0; col < 3; ++col)
            CHECK(m[row][col] == (row == col ? 1.0 : 0.0));
}

TEST_CASE("colour: coincident primaries and a white with y <= 0 are refused") {
    colour::Matrix3 m{};
    CHECK(!colour::rgbToXyz({0.64, 0.33, 0.64, 0.33, 0.15, 0.06, 0.3127, 0.3290}, m));
    CHECK(!colour::rgbToXyz({0.64, 0.33, 0.30, 0.60, 0.15, 0.06, 0.3127, 0.0}, m));
    CHECK(colour::rgbToXyz(colour::kSrgb, m));
}

TEST_CASE("colour: the inverse of RGB to XYZ gives the identity, and a singular matrix is refused") {
    const colour::Matrix3 m = colour::rgbToXyz(colour::kSrgb);
    colour::Matrix3 inverse{};
    CHECK(colour::invert(m, inverse));
    for (size_t row = 0; row < 3; ++row)
        for (size_t col = 0; col < 3; ++col)
            CHECK_NEAR(m[row][0] * inverse[0][col] + m[row][1] * inverse[1][col] + m[row][2] * inverse[2][col],
                       row == col ? 1.0 : 0.0, 1e-14);
    CHECK(!colour::invert(colour::Matrix3{{{1, 2, 3}, {2, 4, 6}, {0, 0, 1}}}, inverse));
    CHECK(!colour::invert(colour::Matrix3{{{1e300, 0, 0}, {0, 1e300, 0}, {0, 0, 1e300}}}, inverse));
}
