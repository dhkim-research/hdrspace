// Colour stages of ColorVideoVDP (Mantiuk et al., ACM TOG 2024) for View Visibility, ported from
// pycvvdp (MIT License, Copyright (c) 2024 Graphics and Displays group; licence text in
// hdrspace/assets/licenses/). Still images only: the transient channel of video is not used.
#ifndef CVVDP_VIEW_H
#define CVVDP_VIEW_H

#include <array>
#include <cstddef>
#include <vector>

// One band of the contrast pyramid. Channels: 0 achromatic (A), 1 red-green (RG), 2 yellow-violet (YV).
struct CvvdpViewBand {
    double frequencyCpd = 0.0;                 // centre frequency; ColorVideoVDP gives the base band 0.1 cpd
    bool baseBand = false;
    std::array<double, 3> qualityPerChannel{}; // pycvvdp Q_per_ch of the band (whole picture, no mask)
    std::array<double, 3> referenceResponse{}; // mean response inside the mask (detail bands only)
    std::array<double, 3> testResponse{};
};

struct CvvdpViewResult {
    double jod = 10.0;                          // ColorVideoVDP quality of the whole picture, as pycvvdp
    std::array<double, 3> referenceResponse{};  // sums over the detail bands
    std::array<double, 3> testResponse{};
    double colourReferenceTotal = 0.0;
    double colourVisibilityTotal = 0.0;
    double colourVisibilityRatio = 0.0;
    std::vector<CvvdpViewBand> bands;           // finest band first, base band last
    std::vector<float> colourTestContrastMap;   // full resolution, multiplied by the mask weight
    std::vector<float> colourVisibilityMap;     // undetected colour difference x reference colour contrast x mask^2
    std::vector<float> colourReferenceContrastMap;
};

// referenceXyz, testXyz: CIE 1931 XYZ in cd/m^2, three floats per pixel, rows from the top.
// maskWeights: the View Visibility mask weight of each pixel.
CvvdpViewResult computeCvvdpView(const std::vector<float> &referenceXyz, const std::vector<float> &testXyz,
                                 const std::vector<double> &maskWeights, size_t width, size_t height,
                                 double pixelsPerDegree);

// Contrast retention from two responses: (test / reference)^(1/p) with ColorVideoVDP's masking
// exponent p, so that a test with k times the reference contrast gives k (below saturation).
// NaN when the reference has no response.
double cvvdpContrastRetention(double testResponse, double referenceResponse);

#endif
