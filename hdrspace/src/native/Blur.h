#pragma once

#include "colour.h"
#include "glareeval.h"
#include "hdrimage.h"
#include "native/createview/Types.h"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace hdrspace::blur {

enum class BlurRunMode {
    PhysicalSizeGaussian,
    HumanVisionAchromaticExperimental,
    HumanVisionDklColorExperimental,
};

enum class BlurHumanVisionChannel {
    Achromatic,
    RedGreen,
    YellowViolet,
};

struct BlurPerspectiveImageInfo {
    bool valid = false;
    bool metricsAvailable = false;
    std::filesystem::path imagePath;
    std::string sourceLabel;
    size_t width = 0;
    size_t height = 0;
    createview::CreateViewViewInfo viewInfo;
    HdrLuminanceEvaluator luminanceEvaluator;
    double ppdX = 0.0;
    double ppdY = 0.0;
    double fullViewSolidAngleSteradians = 0.0;
    std::string note;
};

struct BlurThresholdMetrics {
    bool valid = false;
    size_t activePixelCount = 0;
    double threshold = 0.0;
    double solidAngleSteradians = 0.0;
    double solidAnglePercentOfView = 0.0;
    double averageLuminance = 0.0;
    double minLuminance = 0.0;
    double maxLuminance = 0.0;
    double leftDegrees = 0.0;
    double rightDegrees = 0.0;
    double upDegrees = 0.0;
    double downDegrees = 0.0;
    double widthDegrees = 0.0;
    double heightDegrees = 0.0;
    std::string note;
};

struct BlurThresholdProfileData {
    bool valid = false;
    std::vector<float> rowMeans;
    std::vector<float> columnMeans;
    size_t activePixelCount = 0;
    std::string note;
};

struct BlurSourceColorInfo {
    bool valid = false;
    bool monochrome = false;
    bool xyzIdentity = false;
    colour::Matrix3 sourceToXyz{};
    colour::Matrix3 xyzToSource{};
    std::array<double, 2> whitePoint{colour::kSrgb[6], colour::kSrgb[7]};
    std::string description;
};

struct BlurRequest {
    BlurRunMode mode = BlurRunMode::PhysicalSizeGaussian;
    double mmPerPixel = 0.0;
    double fwhmMm = 0.0;
    double threshold = 0.0;  // cd/m²
    std::string projectionOverrideToken;
    double manualPpdX = 0.0;  // px/°
    double manualPpdY = 0.0;  // px/°
};

struct BlurOutcome {
    BlurPerspectiveImageInfo imageInfo;
    BlurThresholdMetrics preMetrics;
    BlurThresholdMetrics postMetrics;
    HdrImage image;
    double sigmaPixels = 0.0;
    int kernelSize = 0;
};

std::string blurModeLabel(BlurRunMode mode);

std::vector<double> buildBlurGaussianKernel(double sigmaPixels);

HdrImage applyHdrGaussianBlurReflect(const HdrImage& input, double sigmaPixels);

double blurHumanVisionPpdLimit(BlurHumanVisionChannel channel, double eccentricityDegrees);

BlurSourceColorInfo resolveBlurSourceColorInfo(const HdrImage& image);

HdrImage applyHdrHumanVisionAchromaticExperimental(const HdrImage& input, const BlurPerspectiveImageInfo& imageInfo);

HdrImage applyHdrHumanVisionDklColorExperimental(const HdrImage& input, const BlurPerspectiveImageInfo& imageInfo);

BlurPerspectiveImageInfo parseBlurPerspectiveImageInfo(
    const HdrImage& image,
    const HdrLuminanceEvaluator& evaluator,
    const std::filesystem::path& imagePath,
    const std::string& projectionOverrideToken = {},
    double manualPpdX = 0.0,
    double manualPpdY = 0.0
);

BlurThresholdMetrics computeBlurThresholdMetrics(
    const HdrImage& image,
    const BlurPerspectiveImageInfo& imageInfo,
    double threshold
);

BlurThresholdProfileData computeBlurThresholdProfileData(
    const HdrImage& image,
    const HdrLuminanceEvaluator& evaluator,
    double threshold
);

BlurOutcome runBlur(
    const HdrImage& input,
    const HdrLuminanceEvaluator& evaluator,
    const std::filesystem::path& inputPath,
    const BlurRequest& request
);

}
