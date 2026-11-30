#include "TestHarness.h"

#include "native/Blur.h"
#include "colour.h"
#include "hdrimage.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

using namespace hdrspace::blur;

namespace {

constexpr double kPi = 3.14159265358979323846;

HdrImage flatPicture(size_t width, size_t height, float value, const std::vector<std::string>& headerBody = {}) {
    HdrImage image;
    image.width = width;
    image.height = height;
    image.rgb.assign(width * height * 3, value);
    std::vector<std::string> raw{"#?RADIANCE"};
    raw.insert(raw.end(), headerBody.begin(), headerBody.end());
    raw.push_back("FORMAT=32-bit_rle_rgbe");
    image.magicLine = raw.front();
    image.rawHeaderLines = raw;
    image.headerLines = radianceParsedHeaderLines(raw);
    image.header = radianceDescribingValues(raw);
    return image;
}

void setGrey(HdrImage& image, size_t x, size_t y, float value) {
    const size_t index = (y * image.width + x) * 3;
    image.rgb[index + 0] = value;
    image.rgb[index + 1] = value;
    image.rgb[index + 2] = value;
}

float red(const HdrImage& image, size_t x, size_t y) {
    return image.rgb[(y * image.width + x) * 3];
}

// luminance (cd/m²) = 179 x Y of the Radiance primaries; Y of grey value v is v
HdrLuminanceEvaluator radianceRgbEvaluator() {
    HdrLuminanceEvaluator evaluator;
    evaluator.valid = true;
    evaluator.weights = colour::luminanceWeights(colour::kRadiance);
    return evaluator;
}

std::string viewLine(const std::string& type, double vh, double vv) {
    return "VIEW= " + type + " -vp 0 0 0 -vd 0 1 0 -vu 0 0 1 -vh " + std::to_string(vh) + " -vv " + std::to_string(vv);
}

bool hasLine(const std::vector<std::string>& lines, const std::string& wanted) {
    return std::find(lines.begin(), lines.end(), wanted) != lines.end();
}

// solid angle of [u0, u1] x [v0, v1] on the plane z = 1: F(u1,v1) - F(u0,v1) - F(u1,v0) + F(u0,v0),
// F(u, v) = atan(u v / sqrt(1 + u² + v²))
double planeRectangleSolidAngle(double u0, double u1, double v0, double v1) {
    const auto f = [](double u, double v) { return std::atan(u * v / std::sqrt(1.0 + u * u + v * v)); };
    return f(u1, v1) - f(u0, v1) - f(u1, v0) + f(u0, v0);
}

}

TEST_CASE("blur: the Gaussian kernel is normalised, symmetric and spans 3 sigma") {
    const double sigma = 2.0;
    const auto kernel = buildBlurGaussianKernel(sigma);
    CHECK(kernel.size() == 13);
    CHECK_NEAR(std::accumulate(kernel.begin(), kernel.end(), 0.0), 1.0, 1e-12);
    for (size_t i = 0; i < kernel.size(); ++i)
        CHECK_NEAR(kernel[i], kernel[kernel.size() - 1 - i], 1e-15);
    CHECK_NEAR(kernel[7] / kernel[6], std::exp(-1.0 / (2.0 * sigma * sigma)), 1e-12);
    CHECK(buildBlurGaussianKernel(0.0).size() == 1);
}

TEST_CASE("blur: a flat picture stays flat, edges included") {
    const HdrImage flat = flatPicture(17, 11, 3.5f);
    const HdrImage blurred = applyHdrGaussianBlurReflect(flat, 2.5);
    double worst = 0.0;
    for (float value : blurred.rgb)
        worst = std::max(worst, std::abs(static_cast<double>(value) - 3.5));
    CHECK(worst < 1e-5);
}

TEST_CASE("blur: a point spreads into the product of two kernels and keeps its energy") {
    HdrImage point = flatPicture(31, 31, 0.0f);
    setGrey(point, 15, 15, 1.0f);
    const double sigma = 2.0;
    const HdrImage blurred = applyHdrGaussianBlurReflect(point, sigma);
    const auto kernel = buildBlurGaussianKernel(sigma);
    double sum = 0.0;
    for (size_t y = 0; y < blurred.height; ++y)
        for (size_t x = 0; x < blurred.width; ++x)
            sum += red(blurred, x, y);
    CHECK_NEAR(sum, 1.0, 1e-6);
    CHECK_NEAR(red(blurred, 15, 15), kernel[6] * kernel[6], 1e-7);
    CHECK_NEAR(red(blurred, 17, 14), kernel[8] * kernel[5], 1e-7);
}

TEST_CASE("blur: the edge mirrors the picture (half-sample reflection)") {
    HdrImage row = flatPicture(8, 1, 0.0f);
    setGrey(row, 0, 0, 1.0f);
    const HdrImage blurred = applyHdrGaussianBlurReflect(row, 1.0);
    const auto kernel = buildBlurGaussianKernel(1.0);
    const size_t r = kernel.size() / 2;
    for (size_t x = 0; x + 1 <= r; ++x)
        CHECK_NEAR(red(blurred, x, 0), kernel[r - x] + kernel[r - x - 1], 1e-7);
}

TEST_CASE("blur: human-vision resolution limits fall with eccentricity, colour below achromatic") {
    const double achromatic = blurHumanVisionPpdLimit(BlurHumanVisionChannel::Achromatic, 0.0);
    const double redGreen = blurHumanVisionPpdLimit(BlurHumanVisionChannel::RedGreen, 0.0);
    const double yellowViolet = blurHumanVisionPpdLimit(BlurHumanVisionChannel::YellowViolet, 0.0);
    CHECK_NEAR(achromatic, 95.3836, 1e-3);
    CHECK(achromatic > redGreen && redGreen > yellowViolet && yellowViolet > 0.0);
    for (auto channel : {BlurHumanVisionChannel::Achromatic, BlurHumanVisionChannel::RedGreen, BlurHumanVisionChannel::YellowViolet}) {
        double previous = blurHumanVisionPpdLimit(channel, 0.0);
        for (double eccentricity : {1.0, 5.0, 20.0, 60.0}) {
            const double limit = blurHumanVisionPpdLimit(channel, eccentricity);
            CHECK(limit < previous && limit > 0.0);
            previous = limit;
        }
    }
}

TEST_CASE("blur: pixels per degree and view solid angle come from the picture's VIEW") {
    const HdrImage picture = flatPicture(120, 90, 1.0f, {viewLine("-vtv", 60, 45)});
    const auto info = parseBlurPerspectiveImageInfo(picture, radianceRgbEvaluator(), "picture.hdr");
    CHECK(info.valid && info.metricsAvailable);
    CHECK_NEAR(info.ppdX, 2.0, 1e-12);
    CHECK_NEAR(info.ppdY, 2.0, 1e-12);
    CHECK_NEAR(info.fullViewSolidAngleSteradians, 4.0 * std::asin(std::sin(30.0 * kPi / 180.0) * std::sin(22.5 * kPi / 180.0)), 1e-9);

    const auto manual = parseBlurPerspectiveImageInfo(flatPicture(120, 90, 1.0f), radianceRgbEvaluator(), "picture.hdr", {}, 2.0, 2.0);
    CHECK(manual.metricsAvailable);
    CHECK_NEAR(manual.viewInfo.vh, 60.0, 1e-12);
    CHECK_NEAR(manual.viewInfo.vv, 45.0, 1e-12);
}

TEST_CASE("blur: no source metrics without a perspective view or luminance") {
    const HdrImage fisheye = flatPicture(64, 64, 1.0f, {viewLine("-vta", 180, 180)});
    CHECK(!parseBlurPerspectiveImageInfo(fisheye, radianceRgbEvaluator(), "f.hdr").metricsAvailable);
    CHECK(!parseBlurPerspectiveImageInfo(flatPicture(64, 64, 1.0f), radianceRgbEvaluator(), "n.hdr").metricsAvailable);
    const HdrImage perspective = flatPicture(64, 64, 1.0f, {viewLine("-vtv", 40, 40)});
    CHECK(!parseBlurPerspectiveImageInfo(perspective, radianceRgbEvaluator(), "p.hdr", "-vta").metricsAvailable);
    CHECK(!parseBlurPerspectiveImageInfo(perspective, HdrLuminanceEvaluator{}, "p.hdr").metricsAvailable);
}

TEST_CASE("blur: a VIEW copied from an input picture is not the picture's view") {
    const HdrImage copied = flatPicture(64, 64, 1.0f, {"pcomb -s 2 in.hdr", "\t" + viewLine("-vtv", 40, 40)});
    const auto info = parseBlurPerspectiveImageInfo(copied, radianceRgbEvaluator(), "c.hdr");
    CHECK(info.valid && !info.metricsAvailable);
    const HdrImage own = flatPicture(64, 64, 1.0f, {"\t" + viewLine("-vta", 180, 180), viewLine("-vtv", 40, 40)});
    CHECK(parseBlurPerspectiveImageInfo(own, radianceRgbEvaluator(), "o.hdr").metricsAvailable);
}

TEST_CASE("blur: source metrics of a bright square match its solid angle and angular size") {
    HdrImage picture = flatPicture(120, 90, 1.0f, {viewLine("-vtv", 60, 45)});
    for (size_t y = 40; y < 50; ++y)
        for (size_t x = 55; x < 65; ++x)
            setGrey(picture, x, y, 10.0f);
    const auto info = parseBlurPerspectiveImageInfo(picture, radianceRgbEvaluator(), "square.hdr");
    const auto metrics = computeBlurThresholdMetrics(picture, info, 1000.0);
    CHECK(metrics.valid);
    CHECK(metrics.activePixelCount == 100);
    CHECK_NEAR(metrics.averageLuminance, 1790.0, 1e-3);
    CHECK_NEAR(metrics.minLuminance, 1790.0, 1e-3);
    CHECK_NEAR(metrics.maxLuminance, 1790.0, 1e-3);

    const double tu = std::tan(30.0 * kPi / 180.0);
    const double tv = std::tan(22.5 * kPi / 180.0);
    const double u0 = (2.0 * 55.0 / 120.0 - 1.0) * tu, u1 = (2.0 * 65.0 / 120.0 - 1.0) * tu;
    const double v0 = (2.0 * 40.0 / 90.0 - 1.0) * tv, v1 = (2.0 * 50.0 / 90.0 - 1.0) * tv;
    const double omega = planeRectangleSolidAngle(u0, u1, v0, v1);
    CHECK_NEAR(metrics.solidAngleSteradians, omega, 1e-9);
    CHECK_NEAR(metrics.solidAnglePercentOfView, omega / info.fullViewSolidAngleSteradians * 100.0, 1e-7);
    CHECK_NEAR(metrics.widthDegrees, (std::atan(u1) - std::atan(u0)) * 180.0 / kPi, 1e-9);
    CHECK_NEAR(metrics.heightDegrees, (std::atan(v1) - std::atan(v0)) * 180.0 / kPi, 1e-9);
    CHECK_NEAR(metrics.leftDegrees, metrics.rightDegrees, 1e-9);
    CHECK_NEAR(metrics.upDegrees, metrics.downDegrees, 1e-9);

    const auto none = computeBlurThresholdMetrics(picture, info, 5000.0);
    CHECK(!none.valid && none.activePixelCount == 0);
}

TEST_CASE("blur: profile means run top row first, over the selected pixels only") {
    HdrImage picture = flatPicture(4, 3, 0.0f);
    setGrey(picture, 1, 0, 10.0f);
    setGrey(picture, 3, 2, 20.0f);
    const auto profile = computeBlurThresholdProfileData(picture, radianceRgbEvaluator(), 100.0);
    CHECK(profile.valid && profile.activePixelCount == 2);
    CHECK(profile.rowMeans.size() == 3 && profile.columnMeans.size() == 4);
    CHECK_NEAR(profile.rowMeans[0], 3580.0, 1e-2);
    CHECK_NEAR(profile.rowMeans[1], 0.0, 1e-9);
    CHECK_NEAR(profile.rowMeans[2], 1790.0, 1e-2);
    CHECK_NEAR(profile.columnMeans[1], 1790.0, 1e-2);
    CHECK_NEAR(profile.columnMeans[3], 3580.0, 1e-2);
}

TEST_CASE("blur: XYZ primaries need no colour transform") {
    HdrImage xyz = flatPicture(2, 2, 1.0f, {"PRIMARIES= 1 0 0 1 0 0 0.3333 0.3333"});
    xyz.rgb[0] = 2.0f;
    const auto xyzInfo = resolveBlurSourceColorInfo(xyz);
    CHECK(xyzInfo.valid && xyzInfo.xyzIdentity);
    HdrImage radiance = flatPicture(2, 2, 1.0f, {"PRIMARIES= 0.640 0.330 0.290 0.600 0.150 0.060 0.3333 0.3333"});
    radiance.rgb[0] = 2.0f;
    const auto radianceInfo = resolveBlurSourceColorInfo(radiance);
    CHECK(radianceInfo.valid && !radianceInfo.xyzIdentity);
    CHECK_NEAR(radianceInfo.sourceToXyz[1][1], colour::rgbToXyz(colour::kRadianceWhite3333)[1][1], 1e-12);
}

TEST_CASE("blur: colour human-vision blur gives the colours back where the eye resolves every pixel") {
    HdrImage picture = flatPicture(8, 8, 0.0f, {viewLine("-vtv", 60, 60), "PRIMARIES= 0.640 0.330 0.290 0.600 0.150 0.060 0.3333 0.3333"});
    for (size_t i = 0; i < picture.width * picture.height; ++i) {
        picture.rgb[i * 3 + 0] = 0.2f + 0.01f * static_cast<float>(i);
        picture.rgb[i * 3 + 1] = 0.5f;
        picture.rgb[i * 3 + 2] = 0.1f + 0.02f * static_cast<float>(i % 5);
    }
    const auto info = parseBlurPerspectiveImageInfo(picture, radianceRgbEvaluator(), "colour.hdr");
    CHECK(info.metricsAvailable && resolveBlurSourceColorInfo(picture).valid);
    const HdrImage out = applyHdrHumanVisionDklColorExperimental(picture, info);
    double worst = 0.0;
    for (size_t i = 0; i < picture.rgb.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(out.rgb[i]) - picture.rgb[i]) / picture.rgb[i]);
    CHECK(worst < 1e-5);
}

TEST_CASE("blur: achromatic human-vision blur averages a pattern finer than the eye resolves") {
    HdrImage checker = flatPicture(64, 64, 0.0f, {viewLine("-vtv", 0.125, 0.125)});
    for (size_t y = 0; y < 64; ++y)
        for (size_t x = 0; x < 64; ++x)
            setGrey(checker, x, y, (x + y) % 2 ? 1.5f : 0.5f);
    const auto info = parseBlurPerspectiveImageInfo(checker, radianceRgbEvaluator(), "checker.hdr");
    CHECK(info.ppdX > 4.0 * blurHumanVisionPpdLimit(BlurHumanVisionChannel::Achromatic, 0.0));
    const HdrImage out = applyHdrHumanVisionAchromaticExperimental(checker, info);
    double worst = 0.0;
    for (float value : out.rgb)
        worst = std::max(worst, std::abs(static_cast<double>(value) - 1.0));
    CHECK(worst < 1e-4);
}

TEST_CASE("blur: a run writes sigma from FWHM, copies the header and records metrics before and after") {
    const HdrImage picture = flatPicture(40, 30, 10.0f, {"pcomb -s 2 in.hdr", "\tCAPDATE= 2023:11:13 09:55:37", viewLine("-vtv", 40, 30)});
    BlurRequest request;
    request.mmPerPixel = 1.0;
    request.fwhmMm = 3.0;
    request.threshold = 1000.0;
    const BlurOutcome outcome = runBlur(picture, radianceRgbEvaluator(), "dir/source.hdr", request);
    CHECK_NEAR(outcome.sigmaPixels, 3.0 / 2.3548, 1e-12);
    CHECK(outcome.kernelSize == 9);
    const auto& lines = outcome.image.headerLines;
    CHECK(hasLine(lines, "pcomb -s 2 in.hdr"));
    CHECK(hasLine(lines, "\tCAPDATE= 2023:11:13 09:55:37"));
    CHECK(hasLine(lines, viewLine("-vtv", 40, 30)));
    CHECK(hasLine(lines, "MERGEHDR_BLUR_MODE= physical_size"));
    CHECK(hasLine(lines, "MERGEHDR_BLUR_SOURCE= source.hdr"));
    CHECK(hasLine(lines, "MERGEHDR_BLUR_FWHM_MM= 3.00000000"));
    CHECK(!hasLine(lines, "FORMAT=32-bit_rle_rgbe"));
    CHECK(outcome.preMetrics.valid && outcome.postMetrics.valid);
    CHECK(outcome.preMetrics.activePixelCount == 40 * 30);
    CHECK(outcome.postMetrics.activePixelCount == 40 * 30);
}

TEST_CASE("blur: a run refuses what it cannot compute") {
    const HdrImage fisheye = flatPicture(16, 16, 1.0f, {viewLine("-vta", 180, 180)});
    BlurRequest humanVision;
    humanVision.mode = BlurRunMode::HumanVisionAchromaticExperimental;
    bool refused = false;
    try {
        runBlur(fisheye, radianceRgbEvaluator(), "f.hdr", humanVision);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    CHECK(refused);

    BlurRequest noPixelSize;
    noPixelSize.fwhmMm = 3.0;
    refused = false;
    try {
        runBlur(fisheye, radianceRgbEvaluator(), "f.hdr", noPixelSize);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    CHECK(refused);
}
