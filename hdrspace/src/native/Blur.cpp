#include "native/Blur.h"

#include "native/core/TextUtil.h"
#include "native/createview/Environment.h"
#include "native/createview/Geometry.h"
#include "native/createview/ViewFile.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace hdrspace::blur {

namespace fs = std::filesystem;
using namespace hdrspace::createview;
using hdrspace::text::splitWhitespace;

struct BlurGrayPyramidLevel {
    size_t width = 0;
    size_t height = 0;
    std::vector<float> values;
};

struct BlurHumanVisionColorChannels {
    std::vector<float> achromatic;
    std::vector<float> redGreen;
    std::vector<float> yellowViolet;
    std::array<double, 3> lmsWhite{1.0, 1.0, 1.0};
    BlurSourceColorInfo colorInfo;
    bool valid = false;
    bool monochromeFallback = false;
    std::string note;
};

std::string blurModeLabel(BlurRunMode mode) {
    switch (mode) {
        case BlurRunMode::HumanVisionDklColorExperimental:
            return "Human vision (DKL-like color experimental)";
        case BlurRunMode::HumanVisionAchromaticExperimental:
            return "Human vision (achromatic experimental)";
        case BlurRunMode::PhysicalSizeGaussian:
        default:
            return "Physical-size Gaussian";
    }
}

static int blurReflectIndex(int index, int size) {
    if (size <= 1) {
        return 0;
    }
    while (index < 0 || index >= size) {
        if (index < 0) {
            index = -index - 1;
        } else {
            index = 2 * size - index - 1;
        }
    }
    return index;
}

std::vector<double> buildBlurGaussianKernel(double sigmaPixels) {
    if (!(sigmaPixels > 1e-9)) {
        return {1.0};
    }

    const int radius = std::max(0, static_cast<int>(std::ceil(3.0 * sigmaPixels)));
    std::vector<double> kernel(static_cast<size_t>(radius * 2 + 1), 0.0);
    const double twoSigmaSquared = 2.0 * sigmaPixels * sigmaPixels;
    double sum = 0.0;
    for (int i = -radius; i <= radius; ++i) {
        const double value = std::exp(-(static_cast<double>(i * i)) / twoSigmaSquared);
        kernel[static_cast<size_t>(i + radius)] = value;
        sum += value;
    }
    if (sum > 0.0) {
        for (double& value : kernel) {
            value /= sum;
        }
    }
    return kernel;
}

HdrImage applyHdrGaussianBlurReflect(const HdrImage& input, double sigmaPixels) {
    HdrImage output = input;
    if (input.width == 0 || input.height == 0 || input.rgb.empty()) {
        return output;
    }

    const auto kernel = buildBlurGaussianKernel(sigmaPixels);
    if (kernel.size() <= 1) {
        return output;
    }

    const int radius = static_cast<int>(kernel.size() / 2);
    std::vector<float> temporary(input.rgb.size(), 0.0f);
    output.rgb.assign(input.rgb.size(), 0.0f);

    const int width = static_cast<int>(input.width);
    const int height = static_cast<int>(input.height);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double accumR = 0.0;
            double accumG = 0.0;
            double accumB = 0.0;
            for (int k = -radius; k <= radius; ++k) {
                const int sampleX = blurReflectIndex(x + k, width);
                const size_t sampleIndex = (static_cast<size_t>(y) * input.width + static_cast<size_t>(sampleX)) * 3;
                const double weight = kernel[static_cast<size_t>(k + radius)];
                accumR += static_cast<double>(input.rgb[sampleIndex + 0]) * weight;
                accumG += static_cast<double>(input.rgb[sampleIndex + 1]) * weight;
                accumB += static_cast<double>(input.rgb[sampleIndex + 2]) * weight;
            }
            const size_t dstIndex = (static_cast<size_t>(y) * input.width + static_cast<size_t>(x)) * 3;
            temporary[dstIndex + 0] = static_cast<float>(accumR);
            temporary[dstIndex + 1] = static_cast<float>(accumG);
            temporary[dstIndex + 2] = static_cast<float>(accumB);
        }
    }

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double accumR = 0.0;
            double accumG = 0.0;
            double accumB = 0.0;
            for (int k = -radius; k <= radius; ++k) {
                const int sampleY = blurReflectIndex(y + k, height);
                const size_t sampleIndex = (static_cast<size_t>(sampleY) * input.width + static_cast<size_t>(x)) * 3;
                const double weight = kernel[static_cast<size_t>(k + radius)];
                accumR += static_cast<double>(temporary[sampleIndex + 0]) * weight;
                accumG += static_cast<double>(temporary[sampleIndex + 1]) * weight;
                accumB += static_cast<double>(temporary[sampleIndex + 2]) * weight;
            }
            const size_t dstIndex = (static_cast<size_t>(y) * input.width + static_cast<size_t>(x)) * 3;
            output.rgb[dstIndex + 0] = static_cast<float>(accumR);
            output.rgb[dstIndex + 1] = static_cast<float>(accumG);
            output.rgb[dstIndex + 2] = static_cast<float>(accumB);
        }
    }

    return output;
}

static std::array<double, 3> blurXyToXyz(const std::array<double, 2>& white) {
    if (white[1] <= 1e-12) {
        return colour::whiteXyz(colour::kSrgb);
    }
    return {
        white[0] / white[1],
        1.0,
        (1.0 - white[0] - white[1]) / white[1]
    };
}

static const colour::Matrix3& blurXyzToLmsMatrix() {
    static const colour::Matrix3 matrix{{
        {0.4002, 0.7075, -0.0807},
        {-0.2263, 1.1653, 0.0457},
        {0.0, 0.0, 0.9182},
    }};
    return matrix;
}

static const colour::Matrix3& blurLmsToXyzMatrix() {
    static const colour::Matrix3 inverse = [] {
        colour::Matrix3 out{};
        colour::invert(blurXyzToLmsMatrix(), out);
        return out;
    }();
    return inverse;
}

BlurSourceColorInfo resolveBlurSourceColorInfo(const HdrImage& image) {
    BlurSourceColorInfo info;
    if (image.width == 0 || image.height == 0 || image.rgb.empty()) {
        info.description = "Image is empty.";
        return info;
    }

    if (radiancePictureIsMonochrome(image)) {
        info.valid = true;
        info.monochrome = true;
        info.xyzIdentity = false;
        info.sourceToXyz = colour::rgbToXyz(colour::kRadiance);
        colour::invert(info.sourceToXyz, info.xyzToSource);
        info.whitePoint = {colour::kRadiance[6], colour::kRadiance[7]};
        info.description = radianceLooksLikeTechnoteamOrLmk(image)
            ? "Technoteam/LMK monochrome fallback"
            : "Monochrome RGB fallback";
        return info;
    }

    std::array<double, 8> primaries{};
    if (radianceTargetPrimaries(image.header, primaries) || radiancePrimaries(image.header, primaries)) {
        if (colour::rgbToXyz(primaries, info.sourceToXyz) && colour::invert(info.sourceToXyz, info.xyzToSource)) {
            info.valid = true;
            info.whitePoint = {primaries[6], primaries[7]};
            info.xyzIdentity = colour::sameRgbPrimaries(primaries, colour::kXyz, 1e-6);
            info.description = image.header.find("TargetPrimaries") != image.header.end()
                ? "TargetPrimaries/TargetWhitePoint"
                : "Radiance PRIMARIES";
            return info;
        }
    }

    if (radianceSensorToXyz(image.header, info.sourceToXyz) && colour::invert(info.sourceToXyz, info.xyzToSource)) {
        info.valid = true;
        info.whitePoint = {colour::kSrgb[6], colour::kSrgb[7]};
        info.description = image.header.find("SENSOR2XYZ") != image.header.end()
            ? "SENSOR2XYZ + D65 white fallback"
            : "XYZCAM + D65 white fallback";
        return info;
    }

    if (radianceLooksLikePlainRgb(image)) {
        info.valid = true;
        info.whitePoint = {colour::kRadiance[6], colour::kRadiance[7]};
        info.sourceToXyz = colour::rgbToXyz(colour::kRadiance);
        colour::invert(info.sourceToXyz, info.xyzToSource);
        info.description = "Plain Radiance RGB fallback";
        return info;
    }

    info.description = "No usable RGB/XYZ metadata was found for DKL-like color decomposition.";
    return info;
}

static double blurAngleDegreesBetween(
    const std::array<double, 3>& a,
    const std::array<double, 3>& b
) {
    const double dot = std::clamp(createViewVec3Dot(a, b), -1.0, 1.0);
    return std::acos(dot) * 180.0 / M_PI;
}

double blurHumanVisionPpdLimit(BlurHumanVisionChannel channel, double eccentricityDegrees) {
    const double ecc = std::max(0.0, eccentricityDegrees);
    double kSensitivity = 1.094867;
    double kOffsetLogSensitivity = 2.134748;
    double kCf = -0.043936;
    double kCr = 0.160080;
    if (channel == BlurHumanVisionChannel::RedGreen) {
        kSensitivity = 7.415372;
        kOffsetLogSensitivity = 2.179393;
        kCf = -0.029965;
        kCr = 0.453580;
    } else if (channel == BlurHumanVisionChannel::YellowViolet) {
        kSensitivity = 2.051741;
        kOffsetLogSensitivity = 1.776687;
        kCf = -0.055037;
        kCr = 0.462995;
    }
    const double denominator = kCf * (1.0 + (kCr * ecc));
    if (std::abs(denominator) <= 1e-12) {
        return 0.0;
    }
    const double rho = (std::log10(kSensitivity) - kOffsetLogSensitivity) / denominator;
    return std::max(0.0, rho * 2.0);
}

static double blurHumanVisionAchromaticPpdLimit(double eccentricityDegrees) {
    return blurHumanVisionPpdLimit(BlurHumanVisionChannel::Achromatic, eccentricityDegrees);
}

static std::vector<float> buildBlurAchromaticLuminance(
    const HdrImage& image,
    const HdrLuminanceEvaluator& evaluator
) {
    std::vector<float> luminance(image.width * image.height, 0.0f);
    if (!evaluator.valid || image.width == 0 || image.height == 0) {
        return luminance;
    }
    for (size_t y = 0; y < image.height; ++y) {
        for (size_t x = 0; x < image.width; ++x) {
            luminance[y * image.width + x] = static_cast<float>(std::max(0.0, evaluateHdrLuminance(image, x, y, evaluator)));
        }
    }
    return luminance;
}

static BlurGrayPyramidLevel buildBlurDownsampledGrayLevel(const BlurGrayPyramidLevel& source) {
    BlurGrayPyramidLevel next;
    next.width = std::max<size_t>(1, (source.width + 1) / 2);
    next.height = std::max<size_t>(1, (source.height + 1) / 2);
    next.values.assign(next.width * next.height, 0.0f);

    for (size_t y = 0; y < next.height; ++y) {
        for (size_t x = 0; x < next.width; ++x) {
            const size_t x0 = std::min(source.width - 1, x * 2);
            const size_t x1 = std::min(source.width - 1, x * 2 + 1);
            const size_t y0 = std::min(source.height - 1, y * 2);
            const size_t y1 = std::min(source.height - 1, y * 2 + 1);
            const double sum =
                static_cast<double>(source.values[y0 * source.width + x0]) +
                static_cast<double>(source.values[y0 * source.width + x1]) +
                static_cast<double>(source.values[y1 * source.width + x0]) +
                static_cast<double>(source.values[y1 * source.width + x1]);
            next.values[y * next.width + x] = static_cast<float>(sum * 0.25);
        }
    }

    return next;
}

static std::vector<BlurGrayPyramidLevel> buildBlurGrayPyramid(
    const std::vector<float>& baseValues,
    size_t width,
    size_t height
) {
    std::vector<BlurGrayPyramidLevel> pyramid;
    if (width == 0 || height == 0 || baseValues.empty()) {
        return pyramid;
    }

    pyramid.push_back({width, height, baseValues});
    while (pyramid.back().width > 1 || pyramid.back().height > 1) {
        pyramid.push_back(buildBlurDownsampledGrayLevel(pyramid.back()));
    }
    return pyramid;
}

static float sampleBlurGrayLevelBilinear(
    const BlurGrayPyramidLevel& level,
    double sourceX,
    double sourceY,
    size_t baseWidth,
    size_t baseHeight
) {
    if (level.width == 0 || level.height == 0 || baseWidth == 0 || baseHeight == 0) {
        return 0.0f;
    }
    if (level.width == 1 && level.height == 1) {
        return level.values.front();
    }

    const double x = ((sourceX + 0.5) / static_cast<double>(baseWidth)) * static_cast<double>(level.width) - 0.5;
    const double y = ((sourceY + 0.5) / static_cast<double>(baseHeight)) * static_cast<double>(level.height) - 0.5;
    const double clampedX = std::clamp(x, 0.0, static_cast<double>(level.width - 1));
    const double clampedY = std::clamp(y, 0.0, static_cast<double>(level.height - 1));

    const size_t x0 = static_cast<size_t>(std::floor(clampedX));
    const size_t y0 = static_cast<size_t>(std::floor(clampedY));
    const size_t x1 = std::min(level.width - 1, x0 + 1);
    const size_t y1 = std::min(level.height - 1, y0 + 1);
    const double tx = clampedX - static_cast<double>(x0);
    const double ty = clampedY - static_cast<double>(y0);

    const double v00 = level.values[y0 * level.width + x0];
    const double v10 = level.values[y0 * level.width + x1];
    const double v01 = level.values[y1 * level.width + x0];
    const double v11 = level.values[y1 * level.width + x1];
    const double vx0 = v00 * (1.0 - tx) + v10 * tx;
    const double vx1 = v01 * (1.0 - tx) + v11 * tx;
    return static_cast<float>(vx0 * (1.0 - ty) + vx1 * ty);
}

HdrImage applyHdrHumanVisionAchromaticExperimental(
    const HdrImage& input,
    const BlurPerspectiveImageInfo& imageInfo
) {
    HdrImage output = input;
    if (!imageInfo.valid || !imageInfo.metricsAvailable || input.width == 0 || input.height == 0 || input.rgb.empty()) {
        return output;
    }

    const auto achromatic = buildBlurAchromaticLuminance(input, imageInfo.luminanceEvaluator);
    const auto pyramid = buildBlurGrayPyramid(achromatic, input.width, input.height);
    if (pyramid.empty()) {
        return output;
    }

    const auto& viewInfo = imageInfo.viewInfo;
    const auto forward = createViewVec3Normalize(viewInfo.direction, {0.0, -1.0, 0.0});
    auto right = createViewVec3Cross(forward, viewInfo.up);
    right = createViewVec3Normalize(right, {1.0, 0.0, 0.0});
    const auto trueUp = createViewVec3Normalize(createViewVec3Cross(right, forward), {0.0, 0.0, 1.0});
    const auto gazeRay = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 0.5, 0.5);

    auto buildRayRow = [&](size_t rowIndex) {
        std::vector<std::array<double, 3>> row(input.width + 1);
        const double screenY = input.height > 0 ? static_cast<double>(rowIndex) / static_cast<double>(input.height) : 0.0;
        for (size_t x = 0; x <= input.width; ++x) {
            const double screenX = input.width > 0 ? static_cast<double>(x) / static_cast<double>(input.width) : 0.0;
            row[x] = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, screenX, screenY);
        }
        return row;
    };

    auto row0 = buildRayRow(0);
    auto row1 = buildRayRow(1);
    const double maxLevel = static_cast<double>(pyramid.size() - 1);

    for (size_t displayY = 0; displayY < input.height; ++displayY) {
        const size_t imageY = displayY;
        for (size_t x = 0; x < input.width; ++x) {
            const auto& d00 = row0[x];
            const auto& d10 = row0[x + 1];
            const auto& d11 = row1[x + 1];
            const auto& d01 = row1[x];
            const auto centerRay = createViewPerspectiveRayDirection(
                viewInfo,
                forward,
                right,
                trueUp,
                (static_cast<double>(x) + 0.5) / static_cast<double>(input.width),
                (static_cast<double>(displayY) + 0.5) / static_cast<double>(input.height)
            );

            const double horizontalDegrees = 0.5 * (
                blurAngleDegreesBetween(d00, d10) +
                blurAngleDegreesBetween(d01, d11)
            );
            const double verticalDegrees = 0.5 * (
                blurAngleDegreesBetween(d00, d01) +
                blurAngleDegreesBetween(d10, d11)
            );
            const double ppdX = horizontalDegrees > 1e-9 ? 1.0 / horizontalDegrees : 0.0;
            const double ppdY = verticalDegrees > 1e-9 ? 1.0 / verticalDegrees : 0.0;
            const double localPpd = (ppdX > 0.0 && ppdY > 0.0) ? std::sqrt(ppdX * ppdY) : 0.0;
            const double eccentricityDegrees = blurAngleDegreesBetween(centerRay, gazeRay);
            const double ppdLimit = blurHumanVisionAchromaticPpdLimit(eccentricityDegrees);

            const size_t index = imageY * input.width + x;
            const double originalLuminance = std::max(0.0, static_cast<double>(achromatic[index]));
            double blurredLuminance = originalLuminance;

            if (localPpd > ppdLimit * 1.0001 && ppdLimit > 1e-9) {
                const double continuousLevel = std::clamp(std::log2(localPpd / ppdLimit), 0.0, maxLevel);
                const size_t level0 = static_cast<size_t>(std::floor(continuousLevel));
                const size_t level1 = std::min(pyramid.size() - 1, level0 + 1);
                const double t = continuousLevel - static_cast<double>(level0);
                const float low0 = sampleBlurGrayLevelBilinear(pyramid[level0], static_cast<double>(x), static_cast<double>(imageY), input.width, input.height);
                const float low1 = sampleBlurGrayLevelBilinear(pyramid[level1], static_cast<double>(x), static_cast<double>(imageY), input.width, input.height);
                blurredLuminance = static_cast<double>(low0) * (1.0 - t) + static_cast<double>(low1) * t;
            }

            const double scale = originalLuminance > 1e-9
                ? (blurredLuminance / originalLuminance)
                : 1.0;
            const size_t rgbIndex = index * 3;
            output.rgb[rgbIndex + 0] = static_cast<float>(static_cast<double>(input.rgb[rgbIndex + 0]) * scale);
            output.rgb[rgbIndex + 1] = static_cast<float>(static_cast<double>(input.rgb[rgbIndex + 1]) * scale);
            output.rgb[rgbIndex + 2] = static_cast<float>(static_cast<double>(input.rgb[rgbIndex + 2]) * scale);
        }

        if (displayY + 1 < input.height) {
            row0.swap(row1);
            row1 = buildRayRow(displayY + 2);
        }
    }

    return output;
}

static BlurHumanVisionColorChannels buildBlurHumanVisionColorChannels(const HdrImage& input) {
    BlurHumanVisionColorChannels channels;
    channels.colorInfo = resolveBlurSourceColorInfo(input);
    if (!channels.colorInfo.valid) {
        channels.note = channels.colorInfo.description;
        return channels;
    }
    if (channels.colorInfo.monochrome) {
        channels.monochromeFallback = true;
        channels.note = channels.colorInfo.description;
        return channels;
    }

    const auto whiteXyz = blurXyToXyz(channels.colorInfo.whitePoint);
    channels.lmsWhite = colour::multiply(blurXyzToLmsMatrix(), whiteXyz);
    for (double& value : channels.lmsWhite) {
        if (!(value > 1e-9)) {
            value = 1.0;
        }
    }

    const size_t count = input.width * input.height;
    channels.achromatic.assign(count, 0.0f);
    channels.redGreen.assign(count, 0.0f);
    channels.yellowViolet.assign(count, 0.0f);

    for (size_t i = 0; i < count; ++i) {
        const size_t idx = i * 3;
        const std::array<double, 3> rgb{
            static_cast<double>(input.rgb[idx + 0]),
            static_cast<double>(input.rgb[idx + 1]),
            static_cast<double>(input.rgb[idx + 2]),
        };
        const auto xyz = channels.colorInfo.xyzIdentity ? rgb : colour::multiply(channels.colorInfo.sourceToXyz, rgb);
        auto lms = colour::multiply(blurXyzToLmsMatrix(), xyz);
        for (int c = 0; c < 3; ++c) {
            lms[c] /= channels.lmsWhite[static_cast<size_t>(c)];
        }

        const double achromatic = 0.5 * (lms[0] + lms[1]);
        const double redGreen = 0.5 * (lms[0] - lms[1]);
        const double yellowViolet = lms[2] - achromatic;

        channels.achromatic[i] = static_cast<float>(achromatic);
        channels.redGreen[i] = static_cast<float>(redGreen);
        channels.yellowViolet[i] = static_cast<float>(yellowViolet);
    }

    channels.valid = true;
    channels.note = channels.colorInfo.description;
    return channels;
}

HdrImage applyHdrHumanVisionDklColorExperimental(
    const HdrImage& input,
    const BlurPerspectiveImageInfo& imageInfo
) {
    HdrImage output = input;
    if (!imageInfo.valid || !imageInfo.metricsAvailable || input.width == 0 || input.height == 0 || input.rgb.empty()) {
        return output;
    }

    const auto channels = buildBlurHumanVisionColorChannels(input);
    if (!channels.valid) {
        if (channels.monochromeFallback) {
            return applyHdrHumanVisionAchromaticExperimental(input, imageInfo);
        }
        return output;
    }

    const auto achromaticPyramid = buildBlurGrayPyramid(channels.achromatic, input.width, input.height);
    const auto redGreenPyramid = buildBlurGrayPyramid(channels.redGreen, input.width, input.height);
    const auto yellowVioletPyramid = buildBlurGrayPyramid(channels.yellowViolet, input.width, input.height);
    if (achromaticPyramid.empty() || redGreenPyramid.empty() || yellowVioletPyramid.empty()) {
        return output;
    }

    const auto& viewInfo = imageInfo.viewInfo;
    const auto forward = createViewVec3Normalize(viewInfo.direction, {0.0, -1.0, 0.0});
    auto right = createViewVec3Cross(forward, viewInfo.up);
    right = createViewVec3Normalize(right, {1.0, 0.0, 0.0});
    const auto trueUp = createViewVec3Normalize(createViewVec3Cross(right, forward), {0.0, 0.0, 1.0});
    const auto gazeRay = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 0.5, 0.5);

    auto buildRayRow = [&](size_t rowIndex) {
        std::vector<std::array<double, 3>> row(input.width + 1);
        const double screenY = input.height > 0 ? static_cast<double>(rowIndex) / static_cast<double>(input.height) : 0.0;
        for (size_t x = 0; x <= input.width; ++x) {
            const double screenX = input.width > 0 ? static_cast<double>(x) / static_cast<double>(input.width) : 0.0;
            row[x] = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, screenX, screenY);
        }
        return row;
    };

    auto row0 = buildRayRow(0);
    auto row1 = buildRayRow(1);
    const double maxLevelA = static_cast<double>(achromaticPyramid.size() - 1);
    const double maxLevelRG = static_cast<double>(redGreenPyramid.size() - 1);
    const double maxLevelYV = static_cast<double>(yellowVioletPyramid.size() - 1);

    for (size_t displayY = 0; displayY < input.height; ++displayY) {
        const size_t imageY = displayY;
        for (size_t x = 0; x < input.width; ++x) {
            const auto& d00 = row0[x];
            const auto& d10 = row0[x + 1];
            const auto& d11 = row1[x + 1];
            const auto& d01 = row1[x];
            const auto centerRay = createViewPerspectiveRayDirection(
                viewInfo,
                forward,
                right,
                trueUp,
                (static_cast<double>(x) + 0.5) / static_cast<double>(input.width),
                (static_cast<double>(displayY) + 0.5) / static_cast<double>(input.height)
            );

            const double horizontalDegrees = 0.5 * (
                blurAngleDegreesBetween(d00, d10) +
                blurAngleDegreesBetween(d01, d11)
            );
            const double verticalDegrees = 0.5 * (
                blurAngleDegreesBetween(d00, d01) +
                blurAngleDegreesBetween(d10, d11)
            );
            const double ppdX = horizontalDegrees > 1e-9 ? 1.0 / horizontalDegrees : 0.0;
            const double ppdY = verticalDegrees > 1e-9 ? 1.0 / verticalDegrees : 0.0;
            const double localPpd = (ppdX > 0.0 && ppdY > 0.0) ? std::sqrt(ppdX * ppdY) : 0.0;
            const double eccentricityDegrees = blurAngleDegreesBetween(centerRay, gazeRay);

            const size_t index = imageY * input.width + x;
            double achromatic = static_cast<double>(channels.achromatic[index]);
            double redGreen = static_cast<double>(channels.redGreen[index]);
            double yellowViolet = static_cast<double>(channels.yellowViolet[index]);

            const auto applyChannel = [&](double value,
                                          const std::vector<BlurGrayPyramidLevel>& pyramid,
                                          BlurHumanVisionChannel channel,
                                          double maxLevel) {
                const double limit = blurHumanVisionPpdLimit(channel, eccentricityDegrees);
                if (!(localPpd > limit * 1.0001) || !(limit > 1e-9)) {
                    return value;
                }
                const double continuousLevel = std::clamp(std::log2(localPpd / limit), 0.0, maxLevel);
                const size_t level0 = static_cast<size_t>(std::floor(continuousLevel));
                const size_t level1 = std::min(pyramid.size() - 1, level0 + 1);
                const double t = continuousLevel - static_cast<double>(level0);
                const float low0 = sampleBlurGrayLevelBilinear(
                    pyramid[level0],
                    static_cast<double>(x),
                    static_cast<double>(imageY),
                    input.width,
                    input.height
                );
                const float low1 = sampleBlurGrayLevelBilinear(
                    pyramid[level1],
                    static_cast<double>(x),
                    static_cast<double>(imageY),
                    input.width,
                    input.height
                );
                return static_cast<double>(low0) * (1.0 - t) + static_cast<double>(low1) * t;
            };

            achromatic = applyChannel(achromatic, achromaticPyramid, BlurHumanVisionChannel::Achromatic, maxLevelA);
            redGreen = applyChannel(redGreen, redGreenPyramid, BlurHumanVisionChannel::RedGreen, maxLevelRG);
            yellowViolet = applyChannel(yellowViolet, yellowVioletPyramid, BlurHumanVisionChannel::YellowViolet, maxLevelYV);

            const std::array<double, 3> lmsNormalized{
                std::max(0.0, achromatic + redGreen),
                std::max(0.0, achromatic - redGreen),
                std::max(0.0, achromatic + yellowViolet),
            };
            const std::array<double, 3> lms{
                lmsNormalized[0] * channels.lmsWhite[0],
                lmsNormalized[1] * channels.lmsWhite[1],
                lmsNormalized[2] * channels.lmsWhite[2],
            };
            const auto xyz = colour::multiply(blurLmsToXyzMatrix(), lms);
            const auto rgb = channels.colorInfo.xyzIdentity ? xyz : colour::multiply(channels.colorInfo.xyzToSource, xyz);

            const size_t rgbIndex = index * 3;
            output.rgb[rgbIndex + 0] = static_cast<float>(std::max(0.0, rgb[0]));
            output.rgb[rgbIndex + 1] = static_cast<float>(std::max(0.0, rgb[1]));
            output.rgb[rgbIndex + 2] = static_cast<float>(std::max(0.0, rgb[2]));
        }

        if (displayY + 1 < input.height) {
            row0.swap(row1);
            row1 = buildRayRow(displayY + 2);
        }
    }

    return output;
}

static double computePerspectiveFullViewSolidAngle(const CreateViewViewInfo& viewInfo) {
    if (!viewInfo.valid || !createViewIsPerspectiveProjection(viewInfo) || viewInfo.vh <= 0.0 || viewInfo.vv <= 0.0) {
        return 0.0;
    }

    const auto forward = createViewVec3Normalize(viewInfo.direction, {0.0, -1.0, 0.0});
    auto right = createViewVec3Cross(forward, viewInfo.up);
    right = createViewVec3Normalize(right, {1.0, 0.0, 0.0});
    const auto trueUp = createViewVec3Normalize(createViewVec3Cross(right, forward), {0.0, 0.0, 1.0});

    const auto d00 = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 0.0, 0.0);
    const auto d10 = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 1.0, 0.0);
    const auto d11 = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 1.0, 1.0);
    const auto d01 = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, 0.0, 1.0);
    return createViewSphericalQuadSolidAngle(d00, d10, d11, d01);
}

BlurPerspectiveImageInfo parseBlurPerspectiveImageInfo(
    const HdrImage& image,
    const HdrLuminanceEvaluator& evaluator,
    const fs::path& imagePath,
    const std::string& projectionOverrideToken,
    double manualPpdX,
    double manualPpdY
) {
    BlurPerspectiveImageInfo info;
    info.imagePath = imagePath;
    info.sourceLabel = imagePath.empty() ? "--" : imagePath.filename().string();
    info.width = image.width;
    info.height = image.height;

    if (image.width == 0 || image.height == 0 || image.rgb.empty()) {
        info.note = "HDR image is empty.";
        return info;
    }

    info.valid = true;

    info.luminanceEvaluator = evaluator;

    if (manualPpdX > 0.0 && manualPpdY > 0.0) {
        CreateViewViewInfo parsedView;
        parsedView.valid = true;
        parsedView.sourceLabel = info.sourceLabel;
        parsedView.position = {0.0, 0.0, 0.0};
        parsedView.direction = {0.0, -1.0, 0.0};
        parsedView.up = {0.0, 0.0, 1.0};
        parsedView.projectionToken = projectionOverrideToken.empty() ? "-vtv" : projectionOverrideToken;
        parsedView.projectionLabel = radianceViewProjectionLabel(parsedView.projectionToken);
        info.viewInfo = parsedView;

        if (!createViewIsPerspectiveProjection(parsedView)) {
            info.note = "Blur ready. Manual PPD metrics currently support perspective projection only.";
            return info;
        }

        parsedView.vh = static_cast<double>(image.width) / manualPpdX;
        parsedView.vv = static_cast<double>(image.height) / manualPpdY;
        info.viewInfo = parsedView;

        // A perspective view spans less than 180°: tan(vh/2) changes sign beyond it.
        if (parsedView.vh <= 0.0 || parsedView.vv <= 0.0 || parsedView.vh >= 180.0 || parsedView.vv >= 180.0) {
            info.note = "Blur ready. Manual PPD must produce a valid perspective FoV.";
            return info;
        }
        if (!evaluator.valid) {
            info.note = evaluator.description.empty()
                ? "Blur ready. Luminance-based metrics are unavailable."
                : std::string("Blur ready. Luminance-based metrics unavailable: ") + evaluator.description;
            return info;
        }

        info.metricsAvailable = true;
        info.ppdX = manualPpdX;
        info.ppdY = manualPpdY;
        info.fullViewSolidAngleSteradians = computePerspectiveFullViewSolidAngle(parsedView);
        info.note = std::format(
            "{} · {} × {} · Manual PPD {:.2f} × {:.2f} · FoV {:.1f} × {:.1f}°",
            info.sourceLabel,
            image.width,
            image.height,
            info.ppdX,
            info.ppdY,
            parsedView.vh,
            parsedView.vv
        );
        return info;
    }

    const std::string viewLine = createViewHeaderValue(image, "VIEW");
    if (viewLine.empty()) {
        info.note = "Blur ready. VIEW metadata is missing, so FoV / PPD / solid-angle metrics are unavailable.";
        return info;
    }

    CreateViewViewInfo parsedView;
    parsedView.sourceLabel = info.sourceLabel;
    auto tokens = splitWhitespace(viewLine);
    if (!parseCreateViewViewTokens(tokens, parsedView)) {
        info.note = "Blur ready. VIEW header could not be parsed, so FoV / PPD / solid-angle metrics are unavailable.";
        return info;
    }
    if (!projectionOverrideToken.empty()) {
        parsedView.projectionToken = projectionOverrideToken;
        parsedView.projectionLabel = radianceViewProjectionLabel(projectionOverrideToken);
    }
    info.viewInfo = parsedView;

    if (!createViewIsPerspectiveProjection(parsedView)) {
        info.note = "Blur ready. FoV / PPD / solid-angle metrics currently support perspective views only.";
        return info;
    }
    if (parsedView.vh <= 0.0 || parsedView.vv <= 0.0 || parsedView.vh >= 180.0 || parsedView.vv >= 180.0) {
        info.note = "Blur ready. Perspective metrics need valid -vh and -vv values.";
        return info;
    }
    if (!evaluator.valid) {
        info.note = evaluator.description.empty()
            ? "Blur ready. Luminance-based metrics are unavailable."
            : std::string("Blur ready. Luminance-based metrics unavailable: ") + evaluator.description;
        return info;
    }

    info.metricsAvailable = true;
    info.ppdX = parsedView.vh > 1e-9 ? static_cast<double>(image.width) / parsedView.vh : 0.0;
    info.ppdY = parsedView.vv > 1e-9 ? static_cast<double>(image.height) / parsedView.vv : 0.0;
    info.fullViewSolidAngleSteradians = computePerspectiveFullViewSolidAngle(parsedView);
    info.note = std::format(
        "{} · {} × {} · FoV {:.1f} × {:.1f}° · PPD {:.2f} × {:.2f}",
        info.sourceLabel,
        image.width,
        image.height,
        parsedView.vh,
        parsedView.vv,
        info.ppdX,
        info.ppdY
    );
    return info;
}

BlurThresholdMetrics computeBlurThresholdMetrics(
    const HdrImage& image,
    const BlurPerspectiveImageInfo& imageInfo,
    double threshold
) {
    BlurThresholdMetrics metrics;
    metrics.threshold = threshold;

    if (!imageInfo.valid) {
        metrics.note = imageInfo.note.empty() ? "Perspective image info is unavailable" : imageInfo.note;
        return metrics;
    }
    if (!imageInfo.metricsAvailable) {
        metrics.note = imageInfo.note.empty() ? "FoV / solid-angle metrics are unavailable for this image" : imageInfo.note;
        return metrics;
    }
    if (!(threshold > 0.0)) {
        metrics.note = "Threshold must be positive.";
        return metrics;
    }

    const auto& viewInfo = imageInfo.viewInfo;
    const auto forward = createViewVec3Normalize(viewInfo.direction, {0.0, -1.0, 0.0});
    auto right = createViewVec3Cross(forward, viewInfo.up);
    right = createViewVec3Normalize(right, {1.0, 0.0, 0.0});
    const auto trueUp = createViewVec3Normalize(createViewVec3Cross(right, forward), {0.0, 0.0, 1.0});

    auto buildRayRow = [&](size_t rowIndex) {
        std::vector<std::array<double, 3>> row(image.width + 1);
        const double screenY = image.height > 0 ? static_cast<double>(rowIndex) / static_cast<double>(image.height) : 0.0;
        for (size_t x = 0; x <= image.width; ++x) {
            const double screenX = image.width > 0 ? static_cast<double>(x) / static_cast<double>(image.width) : 0.0;
            row[x] = createViewPerspectiveRayDirection(viewInfo, forward, right, trueUp, screenX, screenY);
        }
        return row;
    };

    auto row0 = buildRayRow(0);
    auto row1 = buildRayRow(1);

    bool haveAngles = false;
    double minHorizontal = 0.0;
    double maxHorizontal = 0.0;
    double minVertical = 0.0;
    double maxVertical = 0.0;
    double omegaSum = 0.0;
    double lumOmegaSum = 0.0;

    auto updateAnglesFromRay = [&](const std::array<double, 3>& ray) {
        const double camX = createViewVec3Dot(ray, right);
        const double camY = createViewVec3Dot(ray, trueUp);
        const double camZ = createViewVec3Dot(ray, forward);
        const double horizontal = std::atan2(camX, camZ) * 180.0 / M_PI;
        const double vertical = std::atan2(camY, camZ) * 180.0 / M_PI;
        if (!haveAngles) {
            minHorizontal = maxHorizontal = horizontal;
            minVertical = maxVertical = vertical;
            haveAngles = true;
        } else {
            minHorizontal = std::min(minHorizontal, horizontal);
            maxHorizontal = std::max(maxHorizontal, horizontal);
            minVertical = std::min(minVertical, vertical);
            maxVertical = std::max(maxVertical, vertical);
        }
    };

    for (size_t displayY = 0; displayY < image.height; ++displayY) {
        for (size_t x = 0; x < image.width; ++x) {
            const auto& d00 = row0[x];
            const auto& d10 = row0[x + 1];
            const auto& d11 = row1[x + 1];
            const auto& d01 = row1[x];
            const double pixelSolidAngle = createViewSphericalQuadSolidAngle(d00, d10, d11, d01);
            const size_t imageY = displayY;
            const double luminance = std::max(0.0, evaluateHdrLuminance(image, x, imageY, imageInfo.luminanceEvaluator));
            if (luminance < threshold) {
                continue;
            }

            ++metrics.activePixelCount;
            omegaSum += pixelSolidAngle;
            lumOmegaSum += luminance * pixelSolidAngle;
            metrics.minLuminance = metrics.activePixelCount == 1
                ? luminance
                : std::min(metrics.minLuminance, luminance);
            metrics.maxLuminance = std::max(metrics.maxLuminance, luminance);
            updateAnglesFromRay(d00);
            updateAnglesFromRay(d10);
            updateAnglesFromRay(d11);
            updateAnglesFromRay(d01);
        }

        if (displayY + 1 < image.height) {
            row0.swap(row1);
            row1 = buildRayRow(displayY + 2);
        }
    }

    if (metrics.activePixelCount == 0 || !haveAngles || omegaSum <= 1e-12) {
        metrics.note = std::format("No pixels reached the {:.3f} cd/m² threshold.", threshold);
        return metrics;
    }

    metrics.valid = true;
    metrics.solidAngleSteradians = omegaSum;
    metrics.solidAnglePercentOfView = imageInfo.fullViewSolidAngleSteradians > 1e-12
        ? (omegaSum / imageInfo.fullViewSolidAngleSteradians * 100.0)
        : 0.0;
    metrics.averageLuminance = lumOmegaSum / omegaSum;
    metrics.leftDegrees = std::max(0.0, -minHorizontal);
    metrics.rightDegrees = std::max(0.0, maxHorizontal);
    metrics.downDegrees = std::max(0.0, -minVertical);
    metrics.upDegrees = std::max(0.0, maxVertical);
    metrics.widthDegrees = maxHorizontal - minHorizontal;
    metrics.heightDegrees = maxVertical - minVertical;
    metrics.note = std::format(
        "{} active px · Ω {:.5f} sr ({:.2f}% of view) · Lavg {:.2f} cd/m²",
        metrics.activePixelCount,
        metrics.solidAngleSteradians,
        metrics.solidAnglePercentOfView,
        metrics.averageLuminance
    );
    return metrics;
}

BlurThresholdProfileData computeBlurThresholdProfileData(
    const HdrImage& image,
    const HdrLuminanceEvaluator& evaluator,
    double threshold
) {
    BlurThresholdProfileData data;
    if (image.width == 0 || image.height == 0 || image.rgb.empty()) {
        data.note = "HDR image is empty.";
        return data;
    }
    if (!evaluator.valid) {
        data.note = evaluator.description.empty() ? "Luminance is unavailable" : evaluator.description;
        return data;
    }
    if (!(threshold > 0.0)) {
        data.note = "Threshold must be positive.";
        return data;
    }

    std::vector<double> rowSums(image.height, 0.0);
    std::vector<size_t> rowCounts(image.height, 0);
    std::vector<double> colSums(image.width, 0.0);
    std::vector<size_t> colCounts(image.width, 0);

    for (size_t displayY = 0; displayY < image.height; ++displayY) {
        const size_t imageY = image.height - 1 - displayY;
        for (size_t x = 0; x < image.width; ++x) {
            const double luminance = std::max(0.0, evaluateHdrLuminance(image, x, imageY, evaluator));
            if (luminance < threshold) {
                continue;
            }
            rowSums[displayY] += luminance;
            ++rowCounts[displayY];
            colSums[x] += luminance;
            ++colCounts[x];
            ++data.activePixelCount;
        }
    }

    if (data.activePixelCount == 0) {
        data.note = std::format("No pixels reached the {:.3f} cd/m² threshold.", threshold);
        return data;
    }

    data.valid = true;
    data.rowMeans.resize(image.height, 0.0f);
    data.columnMeans.resize(image.width, 0.0f);
    for (size_t y = 0; y < image.height; ++y) {
        if (rowCounts[y] > 0) {
            data.rowMeans[y] = static_cast<float>(rowSums[y] / static_cast<double>(rowCounts[y]));
        }
    }
    for (size_t x = 0; x < image.width; ++x) {
        if (colCounts[x] > 0) {
            data.columnMeans[x] = static_cast<float>(colSums[x] / static_cast<double>(colCounts[x]));
        }
    }
    data.note = std::format("{} active px", data.activePixelCount);
    return data;
}

BlurOutcome runBlur(
    const HdrImage& input,
    const HdrLuminanceEvaluator& evaluator,
    const fs::path& inputPath,
    const BlurRequest& request
) {
    const BlurRunMode mode = request.mode;
    if (mode == BlurRunMode::PhysicalSizeGaussian) {
        if (!(request.mmPerPixel > 0.0) || !std::isfinite(request.mmPerPixel)) {
            throw std::runtime_error("mm/pixel must be a positive number.");
        }
        if (!(request.fwhmMm > 0.0) || !std::isfinite(request.fwhmMm)) {
            throw std::runtime_error("FWHM(mm) must be a positive number.");
        }
    }

    BlurOutcome outcome;
    outcome.imageInfo = parseBlurPerspectiveImageInfo(
        input,
        evaluator,
        inputPath,
        request.projectionOverrideToken,
        request.manualPpdX,
        request.manualPpdY
    );
    if ((mode == BlurRunMode::HumanVisionAchromaticExperimental || mode == BlurRunMode::HumanVisionDklColorExperimental) &&
        !outcome.imageInfo.metricsAvailable) {
        throw std::runtime_error(outcome.imageInfo.note.empty()
            ? "Experimental human-vision blur requires perspective FoV information"
            : outcome.imageInfo.note);
    }
    if (mode == BlurRunMode::HumanVisionDklColorExperimental) {
        const auto colorInfo = resolveBlurSourceColorInfo(input);
        if (!colorInfo.valid) {
            throw std::runtime_error(colorInfo.description.empty()
                ? "DKL-like color blur could not derive a usable source color space"
                : colorInfo.description);
        }
    }

    const bool hasThreshold = request.threshold > 0.0;
    if (hasThreshold) {
        outcome.preMetrics = computeBlurThresholdMetrics(input, outcome.imageInfo, request.threshold);
    }

    HdrImage& blurredImage = outcome.image;
    if (mode == BlurRunMode::PhysicalSizeGaussian) {
        const double fwhmPixels = request.fwhmMm / request.mmPerPixel;
        // FWHM = 2 sqrt(2 ln 2) sigma
        outcome.sigmaPixels = fwhmPixels / 2.3548;
        outcome.kernelSize = static_cast<int>(buildBlurGaussianKernel(outcome.sigmaPixels).size());
        blurredImage = applyHdrGaussianBlurReflect(input, outcome.sigmaPixels);
    } else if (mode == BlurRunMode::HumanVisionAchromaticExperimental) {
        blurredImage = applyHdrHumanVisionAchromaticExperimental(input, outcome.imageInfo);
    } else {
        blurredImage = applyHdrHumanVisionDklColorExperimental(input, outcome.imageInfo);
    }
    blurredImage.headerLines = radianceCopiedHeaderLines(input);
    auto& lines = blurredImage.headerLines;
    if (mode == BlurRunMode::PhysicalSizeGaussian) {
        lines.push_back("MERGEHDR_BLUR_MODE= physical_size");
    } else if (mode == BlurRunMode::HumanVisionAchromaticExperimental) {
        lines.push_back("MERGEHDR_BLUR_MODE= human_vision_achromatic_experimental");
        lines.push_back("MERGEHDR_BLUR_GAZE= center");
        lines.push_back("MERGEHDR_BLUR_MODEL= watson2018_achromatic_fit");
    } else {
        lines.push_back("MERGEHDR_BLUR_MODE= human_vision_dkl_color_experimental");
        lines.push_back("MERGEHDR_BLUR_GAZE= center");
        lines.push_back("MERGEHDR_BLUR_MODEL= watson2018_dkl_like_color_fit");
        lines.push_back("MERGEHDR_BLUR_CHANNELS= achromatic,red_green,yellow_violet");
        lines.push_back("MERGEHDR_BLUR_COLOR_BASIS= source_to_XYZ_to_LMS_opponent");
    }
    lines.push_back(std::format("MERGEHDR_BLUR_SOURCE= {}", inputPath.filename().string()));
    if (mode == BlurRunMode::PhysicalSizeGaussian) {
        lines.push_back(std::format("MERGEHDR_BLUR_MM_PER_PIXEL= {:.8f}", request.mmPerPixel));
        lines.push_back(std::format("MERGEHDR_BLUR_FWHM_MM= {:.8f}", request.fwhmMm));
        lines.push_back(std::format("MERGEHDR_BLUR_SIGMA_PX= {:.8f}", outcome.sigmaPixels));
    }

    if (hasThreshold) {
        outcome.postMetrics = computeBlurThresholdMetrics(blurredImage, outcome.imageInfo, request.threshold);
    }
    return outcome;
}

}
