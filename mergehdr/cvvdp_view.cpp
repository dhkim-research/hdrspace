// Colour stages of ColorVideoVDP for View Visibility (see cvvdp_view.h). The steps follow pycvvdp
// (commit 4203357, parameters cvvdp_parameters.json version 0.4.1): the DKL conversion of
// display_model.py, the Weber-contrast Laplacian pyramid of lpyr_dec.py, castleCSF (csf.py,
// interp.py) and the mult-mutual masking and pooling of cvvdp_metric.py, still-image path.
#include "cvvdp_view.h"

#include "cvvdp_csf_lut.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

// cvvdp_parameters.json, version 0.4.1 ("cvvdp_mult_mutual").
constexpr double kMaskP = 2.264355182647705;
constexpr double kMaskC = -0.7954971194267273;
constexpr double kMaskQ[3] = {1.302622675895691, 2.8885908126831055, 3.6807713508605957};
constexpr double kSensitivityCorrectionDb = -0.2797423303127289;
constexpr double kJodA = 0.0439569391310215;
constexpr double kJodExp = 0.9302042722702026;
constexpr double kDMax = 2.5642454624176025;
constexpr double kImageIntegration = 0.577918291091919;
constexpr double kChromaWeight = 1.0;
constexpr double kBaseBandWeight[3] = {0.0036334486212581396, 1.6627724170684814, 4.11874532699585};
// Cross-channel masking weights (log2). Row: masking channel (A, RG, YV, transient); column: masked channel.
constexpr double kXcmWeights[4][4] = {
    {-0.18950104713439941, -5.962151050567627, -4.31834602355957, -1.9321587085723877},
    {2.5655593872070312, 0.34406712651252747, -2.719646453857422, -0.4970424771308899},
    {3.8118371963500977, -1.0051705837249756, -0.5193376541137695, -0.5653647780418396},
    {-7.054771423339844, -5.527150630950928, -3.5106418132781982, -2.08804988861084},
};
constexpr int kPuDilate = 3;      // phase-uncertainty blur: sigma in pixels of the band
constexpr double kBeta = 2.0;     // pooling over the pixels of a band
constexpr double kBetaBands = 4.0;
constexpr double kBetaChannels = 4.0;
constexpr double kChannelGain[3] = {1.0, 1.45, 1.0};  // apply_masking_model(), mult-mutual
constexpr double kKernelA = 0.4;
constexpr double kMinFrequency = 0.2;
constexpr double kBaseBandFrequency = 0.1;
constexpr double kXyzToLms2006[3][3] = {
    {0.187596268556126, 0.585168649077728, -0.026384263306304},
    {-0.133397430663221, 0.405505777260049, 0.034502127690364},
    {0.000244379021663, -0.000542995890619, 0.019406849066323},
};
constexpr double kLms2006ToDkl[3][3] = {
    {1.0, 1.0, 0.0},
    {1.0, -2.311130179947035, 0.0},
    {-1.0, -1.0, 50.977571328718781},
};
// The colour maps turn threshold-scaled contrast into a detection probability with HDR-VDP 3's
// psychometric function (slope 3.5, P = 0.5 at threshold); ColorVideoVDP has none per pixel.
constexpr double kPsychometricSlope = 3.5;
constexpr double kLogEpsilon = 1e-8;

struct Plane {
    size_t w = 0;
    size_t h = 0;
    std::vector<float> v;
    Plane() = default;
    Plane(size_t width, size_t height) : w(width), h(height), v(width * height, 0.0f) {}
};

// safe_pow(): (x + 1e-5)^p - (1e-5)^p
struct SafePow {
    double p;
    double offset;
    explicit SafePow(double exponent) : p(exponent), offset(std::pow(1e-5, exponent)) {}
    double operator()(double x) const { return std::pow(x + 1e-5, p) - offset; }
};

// clamp_diffs(), "soft"
double softClamp(double d) {
    static const double maxValue = std::pow(10.0, kDMax);
    return maxValue * d / (maxValue + d);
}

// met2jod()
double metricToJod(double q) {
    constexpr double qt = 0.1;
    if (q <= qt)
        return 10.0 - kJodA * std::pow(qt, kJodExp - 1.0) * q;
    return 10.0 - kJodA * std::pow(q, kJodExp);
}

// log(1 - P + 1e-8) for a contrast in threshold units.
double logUndetected(double contrast) {
    static const double a = std::pow(std::log(2.0), 1.0 / kPsychometricSlope);
    const double p = 1.0 - std::exp(-std::pow(std::abs(a * contrast), kPsychometricSlope));
    return std::log(1.0 - p + kLogEpsilon);
}

// interp.py get_interpolants_v1() + interp1(): the first value below the first node, linear
// extrapolation from the last two nodes above the last one.
double interpolateLikeTorch(const double *x, const double *v, int n, double xq) {
    int upper = static_cast<int>(std::lower_bound(x, x + n, xq) - x);
    if (upper >= n)
        upper = n - 1;
    const int lower = std::max(upper - 1, 0);
    double fraction = 0.0;
    if (upper != lower) {
        fraction = (xq - x[lower]) / (x[upper] - x[lower] + 0.000001);
        if (fraction < 0.0)
            fraction = 0.0;
    }
    return v[lower] * (1.0 - fraction) + v[upper] * fraction;
}

struct CsfNodes {
    double logL[cvvdp_lut::kLbkgCount];
    double logRho[cvvdp_lut::kRhoCount];
    CsfNodes() {
        for (int k = 0; k < cvvdp_lut::kLbkgCount; ++k)
            logL[k] = std::log10(cvvdp_lut::kLbkg[k]);
        for (int j = 0; j < cvvdp_lut::kRhoCount; ++j)
            logRho[j] = std::log10(cvvdp_lut::kRho[j]);
    }
};

const CsfNodes &csfNodes() {
    static const CsfNodes nodes;
    return nodes;
}

// castleCSF.sensitivity() of the sustained channels at one spatial frequency, times the
// sensitivity correction: first along frequency for every luminance node, then along luminance.
struct BandCsf {
    double logS[3][cvvdp_lut::kLbkgCount];
    double factor = 1.0;
    explicit BandCsf(double rho) {
        const CsfNodes &nodes = csfNodes();
        const double logRho = std::log10(rho);
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < cvvdp_lut::kLbkgCount; ++k)
                logS[c][k] = interpolateLikeTorch(nodes.logRho, cvvdp_lut::kLogS[c][k], cvvdp_lut::kRhoCount, logRho);
        factor = std::pow(10.0, kSensitivityCorrectionDb / 20.0);
    }
    double sensitivity(int channel, double logL) const {
        return std::pow(10.0, interpolateLikeTorch(csfNodes().logL, logS[channel], cvvdp_lut::kLbkgCount, logL)) * factor;
    }
};

const double kKernel[5] = {0.25 - kKernelA / 2.0, 0.25, kKernelA, 0.25, 0.25 - kKernelA / 2.0};

// lpyr_dec.py gausspyr_reduce(): 5-tap kernel with stride 2 and zero padding, then the
// symmetric-edge terms. As in pycvvdp, the last column takes the parity of the number of rows.
Plane gaussReduce(const Plane &x) {
    const size_t H = x.h;
    const size_t W = x.w;
    const size_t h2 = (H + 1) / 2;
    const size_t w2 = (W + 1) / 2;
    std::vector<double> ya(h2 * W, 0.0);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long i = 0; i < static_cast<long long>(h2); ++i) {
        double *out = &ya[static_cast<size_t>(i) * W];
        for (int k = 0; k < 5; ++k) {
            const long long r = 2 * i + k - 2;
            if (r < 0 || r >= static_cast<long long>(H))
                continue;
            const float *in = &x.v[static_cast<size_t>(r) * W];
            for (size_t c = 0; c < W; ++c)
                out[c] += kKernel[k] * in[c];
        }
    }
    for (size_t c = 0; c < W; ++c) {
        ya[c] += x.v[c] * kKernel[1] + x.v[W + c] * kKernel[0];
        double &last = ya[(h2 - 1) * W + c];
        if (H % 2 == 1)
            last += x.v[(H - 1) * W + c] * kKernel[3] + x.v[(H - 2) * W + c] * kKernel[4];
        else
            last += x.v[(H - 1) * W + c] * kKernel[4];
    }
    Plane y(w2, h2);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long r = 0; r < static_cast<long long>(h2); ++r) {
        const double *in = &ya[static_cast<size_t>(r) * W];
        float *out = &y.v[static_cast<size_t>(r) * w2];
        for (size_t j = 0; j < w2; ++j) {
            double s = 0.0;
            for (int k = 0; k < 5; ++k) {
                const long long c = 2 * static_cast<long long>(j) + k - 2;
                if (c >= 0 && c < static_cast<long long>(W))
                    s += kKernel[k] * in[c];
            }
            if (j == 0)
                s += in[0] * kKernel[1] + in[1] * kKernel[0];
            if (j == w2 - 1) {
                if (H % 2 == 1)
                    s += in[W - 1] * kKernel[3] + in[W - 2] * kKernel[4];
                else
                    s += in[W - 1] * kKernel[4];
            }
            out[j] = static_cast<float>(s);
        }
    }
    return y;
}

// Taps of lpyr_dec.py gausspyr_expand() along one axis: the source samples go to every second
// place of a zero row padded by 2, the first sample is repeated in front and the last one behind,
// and the 5-tap kernel times 2 is applied without padding.
struct ExpandTap {
    size_t source;
    double weight;
};

std::vector<std::vector<ExpandTap>> expandTaps(size_t sourceCount, size_t outCount) {
    std::vector<std::vector<ExpandTap>> taps(outCount);
    const size_t lastMirror = outCount + 2 + (outCount % 2);
    for (size_t r = 0; r < outCount; ++r) {
        for (size_t k = 0; k < 5; ++k) {
            const size_t j = r + k;
            long long source = -1;
            if (j == 0)
                source = 0;
            else if (j == lastMirror)
                source = static_cast<long long>(sourceCount) - 1;
            else if (j >= 2 && j % 2 == 0 && j <= outCount + 1)
                source = static_cast<long long>((j - 2) / 2);
            if (source >= 0 && source < static_cast<long long>(sourceCount))
                taps[r].push_back({static_cast<size_t>(source), 2.0 * kKernel[k]});
        }
    }
    return taps;
}

Plane gaussExpand(const Plane &x, size_t outH, size_t outW) {
    const std::vector<std::vector<ExpandTap>> rowTaps = expandTaps(x.h, outH);
    const std::vector<std::vector<ExpandTap>> colTaps = expandTaps(x.w, outW);
    std::vector<double> ya(outH * x.w, 0.0);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long r = 0; r < static_cast<long long>(outH); ++r) {
        double *out = &ya[static_cast<size_t>(r) * x.w];
        for (const ExpandTap &tap : rowTaps[static_cast<size_t>(r)]) {
            const float *in = &x.v[tap.source * x.w];
            for (size_t c = 0; c < x.w; ++c)
                out[c] += tap.weight * in[c];
        }
    }
    Plane y(outW, outH);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long r = 0; r < static_cast<long long>(outH); ++r) {
        const double *in = &ya[static_cast<size_t>(r) * x.w];
        float *out = &y.v[static_cast<size_t>(r) * outW];
        for (size_t c = 0; c < outW; ++c) {
            double s = 0.0;
            for (const ExpandTap &tap : colTaps[c])
                s += tap.weight * in[tap.source];
            out[c] = static_cast<float>(s);
        }
    }
    return y;
}

// torchvision GaussianBlur(kernel 4 * pu_dilate + 1, sigma pu_dilate) as phase_uncertainty() uses
// it: normalised Gaussian taps and reflect padding (the edge sample is not repeated).
Plane phaseUncertaintyBlur(const Plane &src) {
    constexpr int radius = 2 * kPuDilate;
    double kernel[2 * radius + 1];
    double sum = 0.0;
    for (int i = -radius; i <= radius; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(kPuDilate);
        kernel[i + radius] = std::exp(-0.5 * t * t);
        sum += kernel[i + radius];
    }
    for (double &k : kernel)
        k /= sum;
    const long long W = static_cast<long long>(src.w);
    const long long H = static_cast<long long>(src.h);
    const auto reflect = [](long long i, long long n) {
        if (i < 0)
            return -i;
        if (i >= n)
            return 2 * (n - 1) - i;
        return i;
    };
    std::vector<double> tmp(src.v.size(), 0.0);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long y = 0; y < H; ++y) {
        for (long long x = 0; x < W; ++x) {
            double s = 0.0;
            for (int k = -radius; k <= radius; ++k)
                s += kernel[k + radius] * src.v[static_cast<size_t>(y * W + reflect(x + k, W))];
            tmp[static_cast<size_t>(y * W + x)] = s;
        }
    }
    Plane out(src.w, src.h);
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long y = 0; y < H; ++y) {
        for (long long x = 0; x < W; ++x) {
            double s = 0.0;
            for (int k = -radius; k <= radius; ++k)
                s += kernel[k + radius] * tmp[static_cast<size_t>(reflect(y + k, H) * W + x)];
            out.v[static_cast<size_t>(y * W + x)] = static_cast<float>(s);
        }
    }
    return out;
}

// Sum of the plane, expanded level by level to full resolution (lpyr reconstruct without bands).
Plane collapseToFullResolution(std::vector<Plane> &levels, size_t first, size_t last) {
    Plane acc = levels[last];
    for (size_t b = last; b-- > first;) {
        acc = gaussExpand(acc, levels[b].h, levels[b].w);
        for (size_t i = 0; i < acc.v.size(); ++i)
            acc.v[i] += levels[b].v[i];
    }
    return acc;
}

}  // namespace

double cvvdpContrastRetention(double testResponse, double referenceResponse) {
    if (!(referenceResponse > 0.0) || !std::isfinite(testResponse))
        return std::numeric_limits<double>::quiet_NaN();
    return std::pow(std::max(0.0, testResponse) / referenceResponse, 1.0 / kMaskP);
}

CvvdpViewResult computeCvvdpView(const std::vector<float> &referenceXyz, const std::vector<float> &testXyz,
                                 const std::vector<double> &maskWeights, size_t width, size_t height,
                                 double pixelsPerDegree) {
    const size_t pixelCount = width * height;
    if (width == 0 || height == 0 || referenceXyz.size() != pixelCount * 3 || testXyz.size() != pixelCount * 3 ||
            maskWeights.size() != pixelCount)
        throw std::runtime_error("ColorVideoVDP: the reference, test and mask sizes differ.");
    if (!(pixelsPerDegree > 0.0) || !std::isfinite(pixelsPerDegree))
        throw std::runtime_error("ColorVideoVDP: pixels per degree must be positive.");
    if (std::min(width, height) < 8)
        throw std::runtime_error("ColorVideoVDP needs a picture of at least 8 x 8 pixels.");

    // lpyr_dec.__init__(): the bands stop at the first one at or below 0.2 cpd, or at the size limit.
    const int maxLevels = static_cast<int>(std::floor(std::log2(static_cast<double>(std::min(width, height))))) - 1;
    const auto nominalFrequency = [pixelsPerDegree](int index) {
        return (index == 0 ? 1.0 : 0.3228 * std::pow(2.0, -(index - 1))) * pixelsPerDegree / 2.0;
    };
    int maxBand = maxLevels;
    for (int i = 0; i < 15; ++i) {
        if (nominalFrequency(i) <= kMinFrequency) {
            maxBand = i;
            break;
        }
    }
    const int levels = std::clamp(maxBand + 1, 0, maxLevels);
    if (levels < 1)
        throw std::runtime_error("ColorVideoVDP: the picture is too small for this pixels-per-degree value.");
    const int bandCount = levels + 1;
    const int baseBand = bandCount - 1;
    std::vector<double> frequency(static_cast<size_t>(bandCount));
    for (int b = 0; b < bandCount; ++b)
        frequency[static_cast<size_t>(b)] = nominalFrequency(b);
    frequency[static_cast<size_t>(baseBand)] = kBaseBandFrequency;

    // XYZ (cd/m^2) -> LMS (CIE 2006) -> DKL. Planes: 0/1 A test/reference, 2/3 RG, 4/5 YV.
    double toDkl[3][3];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) {
            toDkl[r][c] = 0.0;
            for (int k = 0; k < 3; ++k)
                toDkl[r][c] += kLms2006ToDkl[r][k] * kXyzToLms2006[k][c];
        }
    std::array<std::vector<Plane>, 6> gauss;
    for (std::vector<Plane> &pyramid : gauss) {
        pyramid.resize(static_cast<size_t>(bandCount));
        pyramid[0] = Plane(width, height);
    }
    #if defined(_OPENMP)
    #pragma omp parallel for schedule(static)
    #endif
    for (long long i = 0; i < static_cast<long long>(pixelCount); ++i) {
        const size_t idx = static_cast<size_t>(i);
        const float *t = &testXyz[idx * 3];
        const float *r = &referenceXyz[idx * 3];
        for (int c = 0; c < 3; ++c) {
            gauss[static_cast<size_t>(2 * c)][0].v[idx] =
                static_cast<float>(toDkl[c][0] * t[0] + toDkl[c][1] * t[1] + toDkl[c][2] * t[2]);
            gauss[static_cast<size_t>(2 * c + 1)][0].v[idx] =
                static_cast<float>(toDkl[c][0] * r[0] + toDkl[c][1] * r[1] + toDkl[c][2] * r[2]);
        }
    }
    for (int l = 1; l < bandCount; ++l)
        for (std::vector<Plane> &pyramid : gauss)
            pyramid[static_cast<size_t>(l)] = gaussReduce(pyramid[static_cast<size_t>(l - 1)]);

    // The mask, reduced like the pictures, weights the responses of each detail band.
    std::vector<Plane> maskPyramid(static_cast<size_t>(baseBand));
    maskPyramid[0] = Plane(width, height);
    for (size_t i = 0; i < pixelCount; ++i)
        maskPyramid[0].v[i] = static_cast<float>(maskWeights[i]);
    for (int l = 1; l < baseBand; ++l)
        maskPyramid[static_cast<size_t>(l)] = gaussReduce(maskPyramid[static_cast<size_t>(l - 1)]);

    const SafePow powP(kMaskP);
    const SafePow powBeta(kBeta);
    const SafePow rootBeta(1.0 / kBeta);
    const SafePow powQ[3] = {SafePow(kMaskQ[0]), SafePow(kMaskQ[1]), SafePow(kMaskQ[2])};
    double crossMask[3][3];
    for (int from = 0; from < 3; ++from)
        for (int to = 0; to < 3; ++to)
            crossMask[from][to] = std::pow(2.0, kXcmWeights[from][to]);
    const double maskScale = std::pow(10.0, kMaskC);

    CvvdpViewResult result;
    result.bands.resize(static_cast<size_t>(bandCount));
    std::vector<Plane> referenceLog(static_cast<size_t>(baseBand));
    std::vector<Plane> testLog(static_cast<size_t>(baseBand));
    std::vector<Plane> differenceLog(static_cast<size_t>(bandCount));

    for (int b = 0; b < baseBand; ++b) {
        const size_t bi = static_cast<size_t>(b);
        const size_t w = gauss[0][bi].w;
        const size_t h = gauss[0][bi].h;
        const size_t n = w * h;
        const BandCsf csf(frequency[bi]);
        const double bandGain = (b == 0) ? 1.0 : 2.0;  // lpyr_dec.get_band()

        // weber_contrast_pyr.decompose() (weber_g1): band / max(expanded coarser A level, 0.01) of
        // each picture; the CSF takes the reference's background. The expanded planes are replaced
        // by T_p and R_p (contrast x sensitivity x channel gain).
        std::array<Plane, 6> e;
        for (size_t p = 0; p < 6; ++p)
            e[p] = gaussExpand(gauss[p][bi + 1], h, w);
        std::array<Plane, 3> mutualMin = {Plane(w, h), Plane(w, h), Plane(w, h)};
        referenceLog[bi] = Plane(w, h);
        testLog[bi] = Plane(w, h);
        const Plane &mask = maskPyramid[bi];
        std::vector<std::array<double, 7>> rowSums(h, std::array<double, 7>{});  // mask, reference x3, test x3
        #if defined(_OPENMP)
        #pragma omp parallel for schedule(static)
        #endif
        for (long long y = 0; y < static_cast<long long>(h); ++y) {
            std::array<double, 7> &sums = rowSums[static_cast<size_t>(y)];
            for (size_t x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                double ex[6];
                double g[6];
                for (size_t p = 0; p < 6; ++p) {
                    ex[p] = e[p].v[i];
                    g[p] = gauss[p][bi].v[i];
                }
                const double backgroundTest = std::max(ex[0], 0.01);
                const double backgroundReference = std::max(ex[1], 0.01);
                const double logTest = std::log10(backgroundTest);
                const double logReference = std::log10(backgroundReference);
                double tp[3], rp[3], tOwn[3];
                for (int c = 0; c < 3; ++c) {
                    const double t = std::min((g[2 * c] - ex[2 * c]) / backgroundTest, 1000.0) * bandGain;
                    const double r = std::min((g[2 * c + 1] - ex[2 * c + 1]) / backgroundReference, 1000.0) * bandGain;
                    const double s = csf.sensitivity(c, logReference);
                    tp[c] = static_cast<float>(t * s * kChannelGain[c]);
                    rp[c] = static_cast<float>(r * s * kChannelGain[c]);
                    // The test's own perceived contrast: the CSF at the test's background.
                    tOwn[c] = t * csf.sensitivity(c, logTest) * kChannelGain[c];
                }
                const double m = mask.v[i];
                sums[0] += m;
                for (int c = 0; c < 3; ++c) {
                    sums[1 + static_cast<size_t>(c)] += m * softClamp(powP(std::abs(rp[c])));
                    sums[4 + static_cast<size_t>(c)] += m * softClamp(powP(std::abs(tOwn[c])));
                }
                referenceLog[bi].v[i] = static_cast<float>(logUndetected(rp[1]) + logUndetected(rp[2]));
                testLog[bi].v[i] = static_cast<float>(logUndetected(tOwn[1]) + logUndetected(tOwn[2]));
                for (int c = 0; c < 3; ++c) {
                    mutualMin[static_cast<size_t>(c)].v[i] = static_cast<float>(std::min(std::abs(tp[c]), std::abs(rp[c])));
                    e[static_cast<size_t>(2 * c)].v[i] = static_cast<float>(tp[c]);
                    e[static_cast<size_t>(2 * c + 1)].v[i] = static_cast<float>(rp[c]);
                }
            }
        }
        std::array<double, 7> total{};
        for (const std::array<double, 7> &row : rowSums)
            for (size_t k = 0; k < 7; ++k)
                total[k] += row[k];
        CvvdpViewBand &band = result.bands[bi];
        band.frequencyCpd = frequency[bi];
        for (int c = 0; c < 3; ++c) {
            band.referenceResponse[static_cast<size_t>(c)] = total[0] > 0.0 ? total[1 + static_cast<size_t>(c)] / total[0] : 0.0;
            band.testResponse[static_cast<size_t>(c)] = total[0] > 0.0 ? total[4 + static_cast<size_t>(c)] / total[0] : 0.0;
        }

        // apply_masking_model(), mult-mutual: the smaller of the two contrasts, blurred
        // (phase uncertainty) and pooled across channels, masks the difference.
        const bool blur = h > static_cast<size_t>(2 * kPuDilate) && w > static_cast<size_t>(2 * kPuDilate);
        for (Plane &plane : mutualMin)
            if (blur)
                plane = phaseUncertaintyBlur(plane);
        differenceLog[bi] = Plane(w, h);
        std::vector<std::array<double, 3>> rowQuality(h, std::array<double, 3>{});
        #if defined(_OPENMP)
        #pragma omp parallel for schedule(static)
        #endif
        for (long long y = 0; y < static_cast<long long>(h); ++y) {
            std::array<double, 3> &q = rowQuality[static_cast<size_t>(y)];
            for (size_t x = 0; x < w; ++x) {
                const size_t i = static_cast<size_t>(y) * w + x;
                double pooled[3];
                for (int c = 0; c < 3; ++c)
                    pooled[c] = powQ[c](std::abs(static_cast<double>(mutualMin[static_cast<size_t>(c)].v[i]) * maskScale));
                double logSum = 0.0;
                for (int c = 0; c < 3; ++c) {
                    const double masking = pooled[0] * crossMask[0][c] + pooled[1] * crossMask[1][c] + pooled[2] * crossMask[2][c];
                    const double difference = std::abs(static_cast<double>(e[static_cast<size_t>(2 * c)].v[i]) -
                                                       static_cast<double>(e[static_cast<size_t>(2 * c + 1)].v[i]));
                    const double unclamped = powP(difference) / (1.0 + masking);
                    q[static_cast<size_t>(c)] += powBeta(softClamp(unclamped));
                    if (c > 0)
                        logSum += logUndetected(std::pow(unclamped, 1.0 / kMaskP));
                }
                differenceLog[bi].v[i] = static_cast<float>(logSum);
            }
        }
        for (int c = 0; c < 3; ++c) {
            double sum = 0.0;
            for (const std::array<double, 3> &row : rowQuality)
                sum += row[static_cast<size_t>(c)];
            band.qualityPerChannel[static_cast<size_t>(c)] = rootBeta(sum / static_cast<double>(n));
        }
        for (std::vector<Plane> &pyramid : gauss)
            std::vector<float>().swap(pyramid[bi].v);
        std::vector<float>().swap(maskPyramid[bi].v);
    }

    // Base band: A against the picture's mean, colour against the local A; the CSF at 0.1 cpd and
    // the reference's mean luminance; no masking.
    {
        const size_t bi = static_cast<size_t>(baseBand);
        const size_t w = gauss[0][bi].w;
        const size_t h = gauss[0][bi].h;
        const size_t n = w * h;
        double meanTest = 0.0;
        double meanReference = 0.0;
        for (size_t i = 0; i < n; ++i) {
            meanTest += std::max(static_cast<double>(gauss[0][bi].v[i]), 0.01);
            meanReference += std::max(static_cast<double>(gauss[1][bi].v[i]), 0.01);
        }
        meanTest /= static_cast<double>(n);
        meanReference /= static_cast<double>(n);
        const BandCsf csf(kBaseBandFrequency);
        double sensitivity[3];
        for (int c = 0; c < 3; ++c)
            sensitivity[c] = csf.sensitivity(c, std::log10(meanReference));
        differenceLog[bi] = Plane(w, h);
        std::array<double, 3> q{};
        for (size_t i = 0; i < n; ++i) {
            const double testA = gauss[0][bi].v[i];
            const double referenceA = gauss[1][bi].v[i];
            double t[3], r[3];
            t[0] = std::min(testA / meanTest, 1000.0);
            r[0] = std::min(referenceA / meanReference, 1000.0);
            for (int c = 1; c < 3; ++c) {
                t[c] = std::min(gauss[static_cast<size_t>(2 * c)][bi].v[i] / std::max(testA, 0.01), 1000.0);
                r[c] = std::min(gauss[static_cast<size_t>(2 * c + 1)][bi].v[i] / std::max(referenceA, 0.01), 1000.0);
            }
            double logSum = 0.0;
            for (int c = 0; c < 3; ++c) {
                const double d = std::abs(static_cast<double>(static_cast<float>(t[c])) - static_cast<double>(static_cast<float>(r[c]))) * sensitivity[c];
                q[static_cast<size_t>(c)] += powBeta(d);
                if (c > 0)
                    logSum += logUndetected(d);
            }
            differenceLog[bi].v[i] = static_cast<float>(logSum);
        }
        CvvdpViewBand &band = result.bands[bi];
        band.frequencyCpd = kBaseBandFrequency;
        band.baseBand = true;
        for (int c = 0; c < 3; ++c)
            band.qualityPerChannel[static_cast<size_t>(c)] = rootBeta(q[static_cast<size_t>(c)] / static_cast<double>(n));
    }

    // do_pooling_and_jods(): bands (base band weighted), then channels, then the image correction.
    const SafePow powBands(kBetaBands);
    const SafePow rootBands(1.0 / kBetaBands);
    const SafePow powChannels(kBetaChannels);
    const SafePow rootChannels(1.0 / kBetaChannels);
    const double channelWeight[3] = {1.0, kChromaWeight, kChromaWeight};
    double channelSum = 0.0;
    for (int c = 0; c < 3; ++c) {
        double sum = 0.0;
        for (int b = 0; b < bandCount; ++b) {
            const double bandWeight = (b == baseBand) ? kBaseBandWeight[c] : 1.0;
            sum += powBands(result.bands[static_cast<size_t>(b)].qualityPerChannel[static_cast<size_t>(c)] * channelWeight[c] * bandWeight);
        }
        channelSum += powChannels(rootBands(sum));
    }
    result.jod = metricToJod(rootChannels(channelSum) * kImageIntegration);

    for (int b = 0; b < baseBand; ++b)
        for (size_t c = 0; c < 3; ++c) {
            result.referenceResponse[c] += result.bands[static_cast<size_t>(b)].referenceResponse[c];
            result.testResponse[c] += result.bands[static_cast<size_t>(b)].testResponse[c];
        }

    // Colour maps: the log non-detection probabilities of all bands summed at full resolution.
    gauss = {};
    const Plane referenceSum = collapseToFullResolution(referenceLog, 0, static_cast<size_t>(baseBand - 1));
    std::vector<Plane>().swap(referenceLog);
    const Plane testSum = collapseToFullResolution(testLog, 0, static_cast<size_t>(baseBand - 1));
    std::vector<Plane>().swap(testLog);
    const Plane differenceSum = collapseToFullResolution(differenceLog, 0, static_cast<size_t>(baseBand));
    std::vector<Plane>().swap(differenceLog);
    result.colourTestContrastMap.assign(pixelCount, 0.0f);
    result.colourVisibilityMap.assign(pixelCount, 0.0f);
    result.colourReferenceContrastMap.assign(pixelCount, 0.0f);
    for (size_t i = 0; i < pixelCount; ++i) {
        const double m = maskWeights[i];
        const double referenceDetectable = std::clamp(1.0 - std::exp(static_cast<double>(referenceSum.v[i])), 0.0, 1.0);
        const double testDetectable = std::clamp(1.0 - std::exp(static_cast<double>(testSum.v[i])), 0.0, 1.0);
        const double undetected = std::clamp(std::exp(static_cast<double>(differenceSum.v[i])), 0.0, 1.0);
        result.colourReferenceContrastMap[i] = static_cast<float>(referenceDetectable * m);
        result.colourTestContrastMap[i] = static_cast<float>(testDetectable * m);
        result.colourVisibilityMap[i] = static_cast<float>(undetected * referenceDetectable * m * m);
        result.colourReferenceTotal += referenceDetectable * m;
        result.colourVisibilityTotal += undetected * referenceDetectable * m * m;
    }
    result.colourVisibilityRatio = result.colourVisibilityTotal / std::max(result.colourReferenceTotal, 1e-9);
    return result;
}
