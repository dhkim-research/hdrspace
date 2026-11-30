// Colour stages of ColorVideoVDP (Mantiuk et al., ACM TOG 2024) for View Visibility, ported from
// pycvvdp (MIT License, Copyright (c) 2024 Graphics and Displays group; licence text in
// hdrspace/assets/licenses/). Still images only: the transient channel of video is not used.
#ifndef CVVDP_VIEW_H
#define CVVDP_VIEW_H

#include <array>
#include <cstddef>
#include <vector>

struct CvvdpViewBand {
    double frequencyCpd = 0.0;                 // centre frequency; ColorVideoVDP gives the base band 0.1 cpd
    bool baseBand = false;
    std::array<double, 3> qualityPerChannel{};
    std::array<double, 3> referenceResponse{};
    std::array<double, 3> testResponse{};
};

struct CvvdpViewResult {
    double jod = 10.0;
    std::array<double, 3> referenceResponse{};
    std::array<double, 3> testResponse{};
    double colourReferenceTotal = 0.0;
    double colourVisibilityTotal = 0.0;
    double colourVisibilityRatio = 0.0;
    std::vector<CvvdpViewBand> bands;
    std::vector<float> colourTestContrastMap;
    std::vector<float> colourVisibilityMap;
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
