#ifndef MERGEHDR_GLAREEVAL_H
#define MERGEHDR_GLAREEVAL_H

#include "cvvdp_view.h"
#include "hdrimage.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

struct EvalGlareMultiImage {
    std::string path;
    int x = 0;
    int y = 0;
    std::vector<double> scales;
};

// Options of the glare analysis (Radiance evalglare V3.06). All angles are in radians except
// patchAngleDegrees (the original -z angle is in degrees).
struct EvalGlareOptions {
    bool help = false;
    bool detailed = false;
    bool simple = false;
    bool force = false;
    bool equivLuminance = false;
    bool disableSplit = false;
    bool thresholdExplicit = false;
    bool localOnly = false;
    bool taskActive = false;
    bool taskColor = false;
    double lumThreshold = 2000.0;
    double maxAngle = 0.2;
    double bandAngle = 0.0;
    double splitLimit = 50000.0;
    std::string maskPath;
    std::string checkPath;
    int cutViewType = 0;
    int taskX = 0;
    int taskY = 0;
    double taskAngle = 0.0;
    int zoneCount = 0;
    int zoneCenterX = 0;
    int zoneCenterY = 0;
    double zoneAngle1 = 0.0;
    double zoneAngle2 = 0.0;
    std::string inputPath;

    // Pixel y coordinates (taskY, zoneCenterY, diskY, fillYMax/fillYMin, multi-image y) are
    // Radiance picture rows counted from the bottom (original evalglare/CLI) when true, and
    // top-down rows (GUI) when false; they are converted with y' = height-1-y in the engine.
    bool yFromBottom = false;
    std::vector<std::string> viewOptions;
    bool bandRequested = false;
    bool cutViewRequested = false;
    bool cutViewWriteOnly = false;
    bool smoothing = false;
    bool applyDisabilityThreshold = false;
    double disabilityThreshold = 0.0;
    bool positionIndexPicture = false;
    int positionIndexModel = 0;
    bool externalIlluminance = false;
    double externalVerticalIlluminance = 0.0;
    bool fillRows = false;
    int fillYMax = 0;
    int fillYMin = 0;
    bool clipLuminance = false;
    int luminanceCorrection = 0;
    double correctionLuminanceLimit = 0.0;
    double correctionNewLuminance = 0.0;
    int diskX = 0;
    int diskY = 0;
    double diskAngle = 0.0;
    double replacementLuminance = 0.0;
    std::string correctionOutputPath;
    int backgroundMode = 0;                // -q (0: (E_v-E_dir)/pi, 1: average, 2: E_v/pi)
    double dgpA1 = 2.0, dgpA2 = 1.0, dgpA3 = 1.87, dgpA4 = 2.0, dgpA5 = 1.0;
    double dgpC1 = 5.87e-05, dgpC2 = 0.092, dgpC3 = 0.159;
    bool verticalIlluminanceOnly = false;
    bool lowLightCorrection = false;
    int outputMode = 0;
    double directIlluminance = 0.0;
    bool detailedShort = false;
    bool uniformSourceColor = false;
    double uniformRed = 0.33333, uniformGreen = 0.33333, uniformBlue = 0.33333;
    double patchAngleDegrees = 25.0;       // -z angle (degrees, as in the original)
    int patchMode = 0;
    bool multiImageMode = false;
    int multiImageExtraScans = 0;
    std::vector<EvalGlareMultiImage> multiImages;
    std::string commandLine;
    bool cacheGeometry = false;
};

struct EvalGlareCliParseResult {
    EvalGlareOptions options;
    bool showHelp = false;
    bool showProgramVersion = false;
    bool terminate = false;
    int exitCode = 0;
    std::string stdoutText;
    std::string stderrText;
};

struct EvalGlareMaskStats {
    bool active = false;
    int pixelCount = 0;
    double solidAngle = 0.0;
    double averageLuminance = 0.0;
    double medianLuminance = 0.0;
    double stdLuminance = 0.0;
    double percentile75 = 0.0;
    double percentile95 = 0.0;
    double minLuminance = 0.0;
    double maxLuminance = 0.0;
    double pgsvCon = -99.0;
    double pgsvSat = -99.0;
    double pgsv = -99.0;
    double verticalIlluminance = 0.0;
};

struct EvalGlareZoneStats {
    bool active = false;
    int pixelCount = 0;
    double solidAngle = 0.0;
    double averageLuminance = 0.0;
    double medianLuminance = 0.0;
    double stdLuminance = 0.0;
    double percentile75 = 0.0;
    double percentile95 = 0.0;
    double minLuminance = 0.0;
    double maxLuminance = 0.0;
    double verticalIlluminance = 0.0;
};

struct EvalGlareSourceDetail {
    int index = 0;
    int pixelCount = 0;
    int glareZone = 0;
    double avgPosX = 0.0;
    double avgPosY = 0.0;
    double avgLum = 0.0;
    double omega = 0.0;
    double posIndex = 0.0;
    double sigma = 0.0;
    double xdir = 0.0;
    double ydir = 0.0;
    double zdir = 0.0;
    double eGlare = 0.0;
    double lveilCie = 0.0;
    double theta = 0.0;
    double rContrast = 0.0;
    double rDgp = 0.0;
};

struct EvalGlareAnalysisResult {
    size_t width = 0;
    size_t height = 0;
    int sourceCount = 0;
    double averageLuminance = 0.0;
    double averageLuminancePos = 0.0;
    double averageLuminancePos2 = 0.0;
    double medianLuminance = 0.0;
    double medianLuminancePos = 0.0;
    double medianLuminancePos2 = 0.0;
    double verticalIlluminance = 0.0;
    double directVerticalIlluminance = 0.0;
    double backgroundLuminance = 0.0;
    double sourceAverageLuminance = 0.0;
    double sourceSolidAngle = 0.0;
    double dgp = 0.0;
    double dgm = 0.0;
    double dgi = 0.0;
    double ugr = 0.0;
    double vcp = 100.0;
    double cgi = 0.0;
    double dgr = 0.0;
    double ugp = 0.0;
    double ugp2 = 0.0;
    double ugrExp = 0.0;
    double dgiMod = 0.0;
    double disabilityGlare = 0.0;
    double lveilCieSum = 0.0;
    double maxLuminance = 0.0;
    double taskLuminance = 0.0;
    double totalSolidAngle = 0.0;
    double glareTerm = 0.0;
    double dgmGlareTerm = 0.0;
    bool hasBand = false;
    double bandSolidAngle = 0.0;
    double bandAverageLuminance = 0.0;
    double bandMedianLuminance = 0.0;
    double bandStdLuminance = 0.0;
    double bandPercentile75 = 0.0;
    double bandPercentile95 = 0.0;
    double bandMinLuminance = 0.0;
    double bandMaxLuminance = 0.0;
    EvalGlareMaskStats mask;
    int zoneCount = 0;
    int zoneCenterX = 0;
    int zoneCenterY = 0;
    double zoneAngle1 = 0.0;
    double zoneAngle2 = 0.0;
    EvalGlareZoneStats zone1;
    EvalGlareZoneStats zone2;
    std::vector<EvalGlareSourceDetail> sources;
    std::vector<int> sourceAssignments;
    std::vector<int> zoneAssignments;
    std::vector<unsigned char> bandAssignments;
    std::vector<unsigned char> taskAssignments;
    std::string outputText;
    std::string messages;
    int exitStatus = 0;
    bool completed = false;
    bool outputDetailed = false;
    bool outputSimple = false;
};

// Name that selects the built-in spectrum (Mallett & Yuksel 2019 sRGB primaries x CIE D65)
// instead of an emission CSV file, wherever a spectral emission path is given.
inline constexpr const char *kHdrvdpMallettSpectrum = "srgb-mallett2019-d65";

struct ViewVisibilitySummaryOptions {
    enum class DetailMode {
        HdrvdpSubset,
        ContrastProxy
    };

    enum class InputColor {
        Rad,
        Srgb,
        Xyz,     // XYZ in Radiance units (cd/m² / 179), as mergehdr and Radiance write it
        XyzCdm2  // XYZ already stored in cd/m²
    };

    // Cone spectral sensitivities that turn the display's light into L, M and S responses.
    // SmithPokorny1975 is HDR-VDP 3's own choice. Cie2006 uses the
    // CIE 2006 2-deg cone fundamentals of Stockman & Sharpe (2000), weighted as in ColorVideoVDP
    // so that L+M is the CIE 2006 luminance.
    enum class ConeFundamentals {
        SmithPokorny1975,
        Cie2006
    };

    enum class XyzToDisplay {
        Direct,
        Convert
    };

    std::string referencePath;
    std::string testPath;
    std::string maskPath;
    double pixelsPerDegree = 30.0;
    double sensitivityCorrection = -1.0;
    std::string spectralEmissionPath;
    ConeFundamentals coneFundamentals = ConeFundamentals::SmithPokorny1975;
    XyzToDisplay xyzToDisplay = XyzToDisplay::Direct;
    DetailMode detailMode = DetailMode::HdrvdpSubset;
    InputColor inputColor = InputColor::Rad;
    bool colourMetrics = false;
    bool pixelsPerDegreeFromView = false;
};

struct ViewVisibilitySummaryResult {
    size_t width = 0;
    size_t height = 0;
    double viewSize = 0.0;
    size_t viewPixelCount = 0;
    double referenceTotal = 0.0;
    double visibilityTotal = 0.0;
    double referenceBaseline = 0.0;
    double visibilityRatio = 0.0;
    double qualityScore = 0.0;
    std::string detailLabel;
    std::string inputColor;
    std::string coneFundamentals;
    std::string xyzToDisplay;
    std::string builtinSpectrum;
    std::vector<float> testContrastMap;
    std::vector<float> visibilityMap;
    std::vector<float> referenceContrastMap;
    double pixelsPerDegree = 0.0;
    bool pixelsPerDegreeFromView = false;
    double viewPpdRadial = 0.0;
    double viewPpdTangential = 0.0;
    double viewOffAxisDegrees = 0.0;
    bool hasColourMetrics = false;
    CvvdpViewResult colour;
};

enum class PerceptualMapKind {
    L,
    M,
    Rod,
    LPlusM,
    Adaptation,
    DetectableContrast,
    EqvLuminance
};

struct PerceptualMapOptions {
    std::string inputPath;
    double pixelsPerDegree = 30.0;
    double sensitivityCorrection = -1.0;
    std::string spectralEmissionPath;
    ViewVisibilitySummaryOptions::ConeFundamentals coneFundamentals =
        ViewVisibilitySummaryOptions::ConeFundamentals::SmithPokorny1975;
    ViewVisibilitySummaryOptions::XyzToDisplay xyzToDisplay =
        ViewVisibilitySummaryOptions::XyzToDisplay::Direct;
    ViewVisibilitySummaryOptions::InputColor inputColor = ViewVisibilitySummaryOptions::InputColor::Rad;
};

struct PerceptualMapResult {
    size_t width = 0;
    size_t height = 0;
    PerceptualMapKind kind = PerceptualMapKind::L;
    std::string label;
    std::vector<float> values;
};

struct HdrLuminanceEvaluator {
    bool valid = false;
    bool monochrome = false;
    std::array<double, 3> weights{{0.0, 0.0, 0.0}};
    double exposureScale = 1.0;
    std::string description;
};

std::string evalGlareHelp(const std::string &command);
EvalGlareCliParseResult parseEvalGlareArguments(const std::vector<std::string> &args);
EvalGlareAnalysisResult analyzeEvalGlare(const EvalGlareOptions &opts);
void clearEvalGlareCaches();
ViewVisibilitySummaryResult analyzeViewVisibilitySummary(const ViewVisibilitySummaryOptions &opts);
PerceptualMapResult analyzePerceptualMap(const PerceptualMapOptions &opts, PerceptualMapKind kind);
HdrLuminanceEvaluator resolveHdrLuminanceEvaluator(const HdrImage &image);
HdrLuminanceEvaluator resolveHeaderLuminanceEvaluator(const std::vector<std::string> &rawHeaderLines);
void writeViewVisibilityResultHdr(const std::string &path, const ViewVisibilitySummaryResult &result);
void writeViewVisibilityColourHdr(const std::string &path, const ViewVisibilitySummaryResult &result);
void writePerceptualMapHdr(const std::string &path, const PerceptualMapResult &result);

void writeViewVisibilityDebugDump(const ViewVisibilitySummaryOptions &opts, const std::string &outDir);
std::string formatEvalGlare(const EvalGlareAnalysisResult &result, bool detailed, bool simple);

struct RadianceDerivedView {
    bool sourceHasView = false;
    std::string sourceView;
    std::string view;
    std::string note;
};
RadianceDerivedView radianceCropView(const HdrImage &source, int left, int top, int width, int height);
RadianceDerivedView radianceRotatedView(const HdrImage &source, double angleDegrees);
int printEvalGlare(const EvalGlareOptions &opts);

inline double evaluateHdrLuminance(const HdrImage &image, size_t x, size_t y, const HdrLuminanceEvaluator &evaluator) {
    const size_t index = (y * image.width + x) * 3;
    double luminance = 0.0;
    if (evaluator.monochrome) {
        luminance = image.rgb[index + 1];
    } else {
        luminance =
            image.rgb[index + 0] * evaluator.weights[0] +
            image.rgb[index + 1] * evaluator.weights[1] +
            image.rgb[index + 2] * evaluator.weights[2];
    }
    luminance *= colour::kWhiteEfficacy;
    luminance *= evaluator.exposureScale;
    return luminance;
}

#endif
