/*
 * JPEG exposure brackets for mergehdrcore: a port of hdrgen's merge.
 *
 * Each 8-bit frame becomes relative irradiance through a camera response and is
 * divided by its exposure. The frames are then averaged with weights. The code
 * follows hdrgen (G. Ward, radiance-org/hdrgen v1.0.1, panlib src/phdrimg.cpp,
 * BSD 3-Clause) step by step:
 *
 *   response   an hdrgen .rsp file, the sRGB curve, or fitted from the bracket with
 *              hdrgen's solver (random 12 x 12 patches, polynomials of degree 1 to 5,
 *              the lowest RMS error up to 0.3)
 *   exposures  from EXIF; optionally re-estimated from the patches as hdrgen does
 *              unless it is run with -e (each step limited to 4-29 %)
 *   weights    the response divided by its slope, times the exposure, a softer start
 *              below code 30, a 12th-power hat between a lower and an upper limit, and
 *              no channel below 5 % of the largest weight. The longest frame keeps its
 *              dark end and the shortest its bright end.
 *   output     a channel without weight takes the mean of its left and lower
 *              neighbours, every value is raised to a floor, and optionally hdrgen's
 *              bad-pixel cleaning (which hdrgen runs whenever alignment is off)
 *
 * The two modes differ only in the upper limit of the hat:
 *
 *   clip    (default) the clip level of each channel in the whole bracket, less two
 *           codes. A frame is left out at a pixel when any channel within two pixels
 *           reaches that limit (except the shortest frame).
 *   hdrgen  hdrgen's own limit from each frame's histogram: the brightest 0.05 % of
 *           pixels, less 16 codes. A channel that clipped below that level keeps its
 *           weight.
 *
 * hdrgen's alignment, ghost and flare removal are not part of this.
 */

#include "mergehdrcore.h"
#include "jpeg_hdrgen_idct.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

#include <boost/algorithm/string.hpp>
#include <boost/format.hpp>

#include <jpeglib.h>

// The solver and the merge repeat hdrgen's float arithmetic step by step; fused multiply-add would
// round differently from hdrgen's x86_64 build
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif

namespace {

const int kNoiseCodes = 30;          // hdrgen P_MAXNOISE: weights fall off below this code
const int kLinearToe = 19;           // hdrgen P_LINRESP: the response is linear below this code
const int kSafeMax = 232;            // hdrgen P_SAFEMAX
const float kMinSlope = 0.2f;        // hdrgen minderi
const float kChannelFloor = 0.05f;   // hdrgen: no channel weighs less than 5 % of the largest
const int kClipMargin = 2;           // codes below the clip level that already count as clipped
const int kClipRadius = 2;           // a clipped pixel also removes its 5 x 5 neighbourhood

struct JpegErrorManager {
    jpeg_error_mgr pub;
    std::jmp_buf jump;
    char message[JMSG_LENGTH_MAX];
};

void jpegErrorExit(j_common_ptr cinfo) {
    JpegErrorManager *err = reinterpret_cast<JpegErrorManager *>(cinfo->err);
    (*cinfo->err->format_message)(cinfo, err->message);
    std::longjmp(err->jump, 1);
}

struct Rgb8Image {
    int width = 0, height = 0;
    std::vector<uint8_t> data;
};

/// Read an uncompressed 8-bit RGB TIFF (as dcraw -T writes it). hdrgen reads TIFF through libtiff
/// and uses the 8-bit values as they are; no noise is added, unlike its JPEG decoding.
Rgb8Image readTiffRgb(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("\"" + path + "\": could not open the TIFF file.");
    const std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto fail = [&](const std::string &why) -> void { throw std::runtime_error("\"" + path + "\": " + why); };
    if (buf.size() < 8 || !((buf[0] == 'I' && buf[1] == 'I') || (buf[0] == 'M' && buf[1] == 'M')))
        fail("not a TIFF file.");
    const bool le = buf[0] == 'I';
    auto u16 = [&](size_t o) -> uint32_t {
        if (o + 2 > buf.size())
            fail("truncated TIFF file.");
        return le ? (uint32_t) buf[o] | (uint32_t) buf[o + 1] << 8 : (uint32_t) buf[o] << 8 | buf[o + 1];
    };
    auto u32 = [&](size_t o) -> uint32_t {
        if (o + 4 > buf.size())
            fail("truncated TIFF file.");
        return le ? (uint32_t) buf[o] | (uint32_t) buf[o + 1] << 8 | (uint32_t) buf[o + 2] << 16 | (uint32_t) buf[o + 3] << 24
                  : (uint32_t) buf[o] << 24 | (uint32_t) buf[o + 1] << 16 | (uint32_t) buf[o + 2] << 8 | buf[o + 3];
    };
    if (u16(2) != 42)
        fail("not a classic TIFF file (BigTIFF is not read).");
    const size_t ifd = u32(4);
    const uint32_t entries = u16(ifd);
    // One IFD entry: tag, type (1 BYTE, 3 SHORT, 4 LONG), count, then the values or their offset
    auto values = [&](size_t e) {
        const uint32_t type = u16(e + 2), count = u32(e + 4);
        const size_t size = type == 1 ? 1 : type == 3 ? 2 : type == 4 ? 4 : 0;
        std::vector<uint32_t> v;
        if (!size || count > (1u << 24))
            return v;
        const size_t at = size * count <= 4 ? e + 8 : u32(e + 8);
        for (uint32_t i = 0; i < count; ++i)
            v.push_back(size == 1 ? (at + i < buf.size() ? buf[at + i] : 0) : size == 2 ? u16(at + 2 * i) : u32(at + 4 * i));
        return v;
    };
    uint32_t width = 0, height = 0, compression = 1, photometric = 2, samples = 1, planar = 1, rowsPerStrip = 0;
    std::vector<uint32_t> bits, offsets, counts;
    for (uint32_t i = 0; i < entries; ++i) {
        const size_t e = ifd + 2 + 12 * (size_t) i;
        const std::vector<uint32_t> v = values(e);
        if (v.empty())
            continue;
        switch (u16(e)) {
        case 256: width = v[0]; break;
        case 257: height = v[0]; break;
        case 258: bits = v; break;
        case 259: compression = v[0]; break;
        case 262: photometric = v[0]; break;
        case 273: offsets = v; break;
        case 277: samples = v[0]; break;
        case 278: rowsPerStrip = v[0]; break;
        case 279: counts = v; break;
        case 284: planar = v[0]; break;
        default: break;
        }
    }
    if (compression != 1)
        fail("compressed TIFF is not read; write it uncompressed, as dcraw -T does.");
    if (samples != 3 || photometric != 2 || planar != 1)
        fail("only RGB TIFF with interleaved samples is read.");
    for (const uint32_t b : bits)
        if (b != 8)
            fail("only 8 bits per sample are read (hdrgen takes 24-bit RGB); write the TIFF with 8 bits.");
    if (!width || !height || offsets.empty())
        fail("the TIFF file has no image data.");
    Rgb8Image image;
    image.width = (int) width;
    image.height = (int) height;
    image.data.resize((size_t) width * height * 3);
    const size_t rowBytes = (size_t) width * 3;
    if (rowsPerStrip == 0 || rowsPerStrip > height)
        rowsPerStrip = height;
    size_t row = 0;
    for (size_t s = 0; s < offsets.size() && row < height; ++s) {
        const size_t rows = std::min<size_t>(rowsPerStrip, height - row);
        if ((size_t) offsets[s] + rows * rowBytes > buf.size())
            fail("truncated TIFF file.");
        std::memcpy(image.data.data() + row * rowBytes, buf.data() + offsets[s], rows * rowBytes);
        row += rows;
    }
    if (row < height)
        fail("the TIFF strips do not cover the image.");
    return image;
}

/// Decode a JPEG file into 8-bit RGB; with noise, through hdrgen's noise-adding inverse DCT.
/// TIFF frames are read as they are.
Rgb8Image readJpegRgb(const std::string &path, HdrgenRandom *noise = nullptr) {
    if (isTiffPath(path))
        return readTiffRgb(path);
    FILE *file = std::fopen(path.c_str(), "rb");
    if (!file)
        throw std::runtime_error("\"" + path + "\": could not open the JPEG file.");

    // Created before setjmp; afterwards only the image it points to changes
    std::unique_ptr<Rgb8Image> holder(new Rgb8Image());
    Rgb8Image *const image = holder.get();
    HdrgenJpegIdct hdrgenIdct;
    jpeg_decompress_struct cinfo;
    JpegErrorManager err;
    cinfo.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = jpegErrorExit;
    err.message[0] = '\0';
    if (setjmp(err.jump)) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(file);
        throw std::runtime_error("\"" + path + "\": could not decode the JPEG file (" + std::string(err.message) + ").");
    }
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, file);
    jpeg_read_header(&cinfo, TRUE);
    cinfo.out_color_space = JCS_RGB;
    cinfo.dct_method = JDCT_FLOAT;   // as hdrgen (panlib readjpeg.cpp), so both decode the same pixel values
    jpeg_start_decompress(&cinfo);
    if (noise) {
        hdrgenIdct.rng = noise;
        if (const char *problem = hdrgenIdct.install(&cinfo)) {
            jpeg_destroy_decompress(&cinfo);
            std::fclose(file);
            throw std::runtime_error("\"" + path + "\": " + problem + ".");
        }
    }
    image->width = (int) cinfo.output_width;
    image->height = (int) cinfo.output_height;
    image->data.resize((size_t) image->width * image->height * 3);
    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW row = image->data.data() + (size_t) cinfo.output_scanline * image->width * 3;
        jpeg_read_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    std::fclose(file);
    return std::move(*image);
}

void cropRgb(Rgb8Image &image, const std::vector<int> &crop, const std::string &path) {
    if (crop.empty())
        return;
    const int x = crop[0], y = crop[1], w = crop[2], h = crop[3];
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > image.width || y + h > image.height)
        throw std::runtime_error((boost::format("\"%1%\": the crop %2%,%3%,%4%,%5% lies outside the %6% x %7% frame.")
            % path % x % y % w % h % image.width % image.height).str());
    std::vector<uint8_t> out((size_t) w * h * 3);
    for (int row = 0; row < h; ++row)
        std::copy_n(image.data.begin() + ((size_t) (y + row) * image.width + x) * 3, (size_t) w * 3,
                    out.begin() + (size_t) row * w * 3);
    image.data.swap(out);
    image.width = w;
    image.height = h;
}

/// hdrgen PbyteVal: code value v in [0, 256) as a fraction
inline double byteValue(int v) {
    return (v + 0.5) / 256.0;
}

double evalPolynomial(const JpegResponse &r, int c, double x) {
    int i = r.degree[c];
    double value = r.coef[c][i];
    while (i-- > 0)
        value = x * value + r.coef[c][i];
    return value;
}

double evalSlope(const JpegResponse &r, int c, double x) {
    int i = r.degree[c];
    if (i == 0)
        return 0.0;
    double value = i * r.coef[c][i];
    while (--i > 0)
        value = x * value + i * r.coef[c][i];
    return value;
}

/// Response and slope for the 256 code values of one channel (as hdrgen GetResponse)
void responseTables(const JpegResponse &r, int c, float resp[256], float slope[256]) {
    if (r.srgb) {
        for (int v = 0; v < 256; ++v) {
            const double x = v / 255.0;
            resp[v] = (float) (x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4));
            slope[v] = (float) (x <= 0.04045 ? 1.0 / 12.92 : 2.4 / 1.055 * std::pow((x + 0.055) / 1.055, 1.4));
        }
    } else {
        // The polynomial down to code 19, or to where it stops being positive and rising; linear below
        int toe = 256;
        while (toe > kLinearToe) {
            --toe;
            const double x = byteValue(toe);
            resp[toe] = (float) evalPolynomial(r, c, x);
            slope[toe] = (float) evalSlope(r, c, x);
            if (resp[toe] <= 0.0f || slope[toe] <= 0.0f) {
                ++toe;
                break;
            }
        }
        if (toe >= 256)
            throw std::runtime_error("The camera response in \"" + r.source
                + "\" is not positive and rising at code 255.");
        const float toeSlope = (float) (resp[toe] / byteValue(toe));
        for (int v = 0; v < toe; ++v) {
            resp[v] = (float) (byteValue(v) * toeSlope);
            slope[v] = toeSlope;
        }
    }
    for (int v = 0; v < 256; ++v)
        slope[v] = std::max(slope[v], kMinSlope);
}

struct FrameRange {
    int minv[3], maxv[3];
};

/// hdrgen PHDExposure::ComputeUsability: the usable code range of each channel from its histogram
FrameRange usableRange(const std::array<std::array<size_t, 256>, 3> &hist, size_t pixels) {
    FrameRange range;
    for (int j = 0; j < 3; ++j) {
        const std::array<size_t, 256> &h = hist[j];
        long cnt = long(0.002f * pixels + 0.5f);
        int i;
        for (i = 0; i < kNoiseCodes; ++i)
            if ((cnt -= (long) h[i]) <= 0)
                break;
        range.minv[j] = i + 2;
        cnt = long(0.01f * 0.002f * pixels + 1.0f);
        for (i = 0; i < 256; ++i)
            if ((cnt -= (long) h[i]) <= 0)
                break;
        if (i > range.minv[j])
            range.minv[j] = i;
        cnt = long(0.0005f * pixels + 0.5f);
        for (i = 255; i > kSafeMax; --i)
            if ((cnt -= (long) h[i]) <= 0)
                break;
        range.maxv[j] = i - 16;
        cnt = long(0.01f * 0.0005f * pixels + 1.0f);
        for (i = 256; i--; )
            if ((cnt -= (long) h[i]) <= 0)
                break;
        if (i < range.maxv[j])
            range.maxv[j] = i;
    }
    return range;
}

/// Mark pixels where any channel reaches its limit, grown by kClipRadius in both directions
std::vector<uint8_t> clippedNeighbourhood(const Rgb8Image &image, const int limit[3]) {
    const int w = image.width, h = image.height;
    std::vector<uint8_t> mask((size_t) w * h, 0), tmp((size_t) w * h, 0);
    for (size_t p = 0; p < mask.size(); ++p) {
        const uint8_t *px = &image.data[3 * p];
        mask[p] = (px[0] >= limit[0] || px[1] >= limit[1] || px[2] >= limit[2]) ? 1 : 0;
    }
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = &mask[(size_t) y * w];
        uint8_t *dst = &tmp[(size_t) y * w];
        for (int x = 0; x < w; ++x) {
            if (!src[x])
                continue;
            const int x0 = std::max(0, x - kClipRadius), x1 = std::min(w - 1, x + kClipRadius);
            for (int k = x0; k <= x1; ++k)
                dst[k] = 1;
        }
    }
    std::fill(mask.begin(), mask.end(), 0);
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = &tmp[(size_t) y * w];
        for (int x = 0; x < w; ++x) {
            if (!src[x])
                continue;
            const int y0 = std::max(0, y - kClipRadius), y1 = std::min(h - 1, y + kClipRadius);
            for (int k = y0; k <= y1; ++k)
                mask[(size_t) k * w + x] = 1;
        }
    }
    return mask;
}


// ---- hdrgen's response and exposure solver (panlib phdrimg.cpp: Add2Patches, FindPoly,
// FindExposures, FindSoln, CompErr, Compute) ----

const int kPatchTarget = 50;                 // P_PTARGET
const int kMaxPatches = 8 * kPatchTarget;    // P_MAXPATCH
const int kPatchWidth = 12;                  // P_PWIDTH
const double kPatchVariance = 0.5;           // P_PVARIANCE
const double kMaxSolveError = 0.3;           // P_MAXERR
const int kMaxPolyDegree = 5;                // P_MAXEXP
const double kLumCoef[3] = { .256, .678, .066 };

inline int rgbBright(const uint8_t rgb[3]) {
    return (54 * rgb[0] + 183 * rgb[1] + 19 * rgb[2]) >> 8;
}

struct PatchRect {
    int xleft, ytop, xright, ybottom;
};

inline bool patchOverlap(const PatchRect &a, const PatchRect &b) {
    return !(a.xright <= b.xleft || a.ybottom <= b.ytop || b.xright <= a.xleft || b.ybottom <= a.ytop);
}

/// Patch averages of every frame (hdrgen PPatchSet); exposure index = rank (longest first)
struct PatchSet {
    std::vector<PatchRect> pos;
    std::vector<std::vector<std::array<uint8_t, 3>>> avg;   // [patch][exposure]
    std::vector<std::vector<uint8_t>> valid;                 // [patch][exposure]
    int nexp = 0;
    int count() const { return (int) pos.size(); }
};

struct Polynomial {
    int degree = 1;
    double coef[kMaxPolyDegree + 1] = { 0.0, 1.0 };
    double eval(double x) const {
        int i = degree;
        double v = coef[i];
        while (i-- > 0)
            v = x * v + coef[i];
        return v;
    }
};

bool samePoly(const Polynomial &p1, const Polynomial &p2, double eps = .005) {
    if (p1.degree != p2.degree)
        return false;
    for (int i = 256; i--; ) {
        const double v1 = p1.eval(byteValue(i));
        if (std::fabs(p2.eval(byteValue(i)) - v1) > eps * (v1 > eps ? v1 : eps))
            return false;
    }
    return true;
}

/// Gauss-Jordan elimination with partial pivoting (panlib gaussjord.h)
bool solveLinear(int dim, const double *a, const double *b, double *x) {
    const int n1 = dim + 1;
    if (dim <= 0)
        return false;
    std::vector<double> m((size_t) dim * n1);
    for (int i = 0; i < dim; i++) {
        for (int j = 0; j < dim; j++)
            m[i * n1 + j] = a[i * dim + j];
        m[i * n1 + dim] = b[i];
    }
    int pivot = 0;
    for (int k = 0; k < dim; k++) {
        const int kn1 = k * n1;
        double pvval = 0;
        for (int i = k; i < dim; i++)
            if (std::fabs(m[i * n1 + k]) > std::fabs(pvval)) {
                pivot = i;
                pvval = m[i * n1 + k];
            }
        if (pvval == 0)
            return false;
        const int pn1 = pivot * n1;
        for (int j = 0; j < n1; j++)
            std::swap(m[pn1 + j], m[kn1 + j]);
        for (int j = k; j < n1; j++)
            m[kn1 + j] /= pvval;
        for (int i = 0; i < dim; i++)
            if (i != k) {
                const int in1 = i * n1;
                pvval = m[in1 + k];
                for (int j = k; j < n1; j++)
                    m[in1 + j] -= m[kn1 + j] * pvval;
            }
    }
    for (int i = 0; i < dim; i++)
        x[i] = m[i * n1 + dim];
    return true;
}

class ResponseSolver {
public:
    ResponseSolver(const std::vector<float> &stonits, const std::vector<double> &exptime,
                   const std::vector<double> &aperture, HdrgenRandom &rng)
        : stonits_(stonits), exptime_(exptime), aperture_(aperture), n_((int) stonits.size()), rng_(&rng) {}

    /// hdrgen PHDExposure::Add2Patches for the next (shorter) frame
    void addFrame(const Rgb8Image &image, const std::vector<uint8_t> &usable, const FrameRange &range) {
        int nappended = 0, lightlvl = 0;
        for (int i = 0; i < patches_.count(); i++) {
            patches_.avg[i].push_back({ 0, 0, 0 });
            patches_.valid[i].push_back(0);
            if ((patches_.valid[i][patches_.nexp] = avgPatch(image, usable, patches_.pos[i], patches_.avg[i][patches_.nexp].data()))) {
                const int v = rgbBright(patches_.avg[i][patches_.nexp].data());
                if (v > lightlvl)
                    lightlvl = v;
                ++nappended;
            }
        }
        int ptarget = kPatchTarget - nappended;
        if (nappended > kPatchTarget * lightlvl / 256)
            ptarget = kPatchTarget - kPatchTarget * lightlvl / 256;
        int nnew = 0;
        while (patches_.count() < kMaxPatches && nnew < ptarget) {
            uint8_t rgb[3];
            PatchRect r;
            if (!newLightPatch(image, usable, range, lightlvl, rgb, &r)) {
                std::cerr << "Warning: trouble finding HDR patches" << std::endl;
                break;
            }
            patches_.pos.push_back(r);
            patches_.avg.push_back(std::vector<std::array<uint8_t, 3>>(patches_.nexp + 1, { 0, 0, 0 }));
            patches_.valid.push_back(std::vector<uint8_t>(patches_.nexp + 1, 0));
            patches_.avg.back()[patches_.nexp] = { rgb[0], rgb[1], rgb[2] };
            patches_.valid.back()[patches_.nexp] = 1;
            ++nnew;
        }
        patches_.nexp++;
    }

    int patchCount() const { return patches_.count(); }

    /// hdrgen Compute(): fit the polynomials of degree 1..5 and keep the best; exposures fixed or re-estimated
    bool fitResponse(bool adjustExposures, Polynomial ply[3], std::vector<float> &expadj, double &bestErr, int &bestDegree) {
        bestErr = 1.0;
        bestDegree = 0;
        bool found = false;
        for (int n = 1; n <= kMaxPolyDegree; n++) {
            Polynomial thisPly[3];
            std::vector<float> thisAdj(n_, 1.0f);
            const bool ok = adjustExposures ? findSoln(thisPly, thisAdj, n) : findPoly(thisPly, thisAdj, n);
            if (!ok) {
                std::cerr << "Warning: no response solution of degree " << n << std::endl;
                continue;
            }
            const double err = compErr(thisPly, thisAdj);
            std::cout << "Response fit, degree " << n << ": RMS error " << err << std::endl;
            if (err < bestErr) {
                bestErr = err;
                bestDegree = n;
                for (int c = 0; c < 3; ++c)
                    ply[c] = thisPly[c];
                expadj = thisAdj;
                found = true;
            }
        }
        return found && bestErr <= kMaxSolveError;
    }

    /// hdrgen FindExposures() with a known response
    void findExposures(const std::function<double(int, int)> &resp, std::vector<float> &expadj) const {
        std::vector<float> erat(n_, 1.0f);
        int q0 = 0;
        for (int q1 = n_; --q1 > 0; ) {
            double sum = 0.;
            int cnt = 0;
            q0 = q1 - 1;
            for (int p = patches_.count(); p--; ) {
                if (!patches_.valid[p][q1] || !patches_.valid[p][q0])
                    continue;
                for (int i = 3; i--; ) {
                    sum += resp(i, patches_.avg[p][q1][i]) / resp(i, patches_.avg[p][q0][i]);
                    ++cnt;
                }
            }
            if (cnt > 0)
                erat[q1] = (float) (sum / (double) cnt);
            else
                erat[q1] = expadj[q0] * stonits_[q0] / (expadj[q1] * stonits_[q1]);
        }
        for (int q1 = 1; q1 < n_; q1++) {
            const double maxadj = maxExpAdj(q1, q0);   // as hdrgen: q0 is updated only afterwards
            q0 = q1 - 1;
            expadj[q1] = expadj[q0] * stonits_[q0] / (erat[q1] * stonits_[q1]);
            if (expadj[q1] > maxadj)
                expadj[q1] = maxadj;
            else if (expadj[q1] < 1. / maxadj)
                expadj[q1] = 1. / maxadj;
        }
    }

private:
    const std::vector<float> stonits_;   // hdrgen's sample-to-nits factors, in float as in hdrgen
    const std::vector<double> exptime_, aperture_;
    const int n_;
    HdrgenRandom *rng_;   // hdrgen's rand() sequence: patch positions and the brightness bias
    PatchSet patches_;

    bool avgPatch(const Rgb8Image &image, const std::vector<uint8_t> &usable, const PatchRect &r, uint8_t rgb[3]) const {
        PatchRect m = r;
        m.xleft = std::max(m.xleft, 0);
        m.xright = std::min(m.xright, image.width);
        m.ytop = std::max(m.ytop, 0);
        m.ybottom = std::min(m.ybottom, image.height);
        const int cnt = (m.xright - m.xleft) * (m.ybottom - m.ytop);
        if (cnt <= kPatchWidth * kPatchWidth / 2)
            return false;
        int sum[3] = { 0, 0, 0 };
        for (int y = m.ytop; y < m.ybottom; y++)
            for (int x = m.xleft; x < m.xright; x++) {
                const size_t p = (size_t) y * image.width + x;
                if (!usable[p])
                    return false;
                for (int c = 0; c < 3; ++c)
                    sum[c] += image.data[3 * p + c];
            }
        for (int c = 0; c < 3; ++c)
            rgb[c] = (uint8_t) ((sum[c] + (cnt >> 1)) / cnt);
        return true;
    }

    bool newLightPatch(const Rgb8Image &image, const std::vector<uint8_t> &usable, const FrameRange &range,
                       int lvl, uint8_t rgb[3], PatchRect *r) const {
        if (lvl >= range.maxv[1])
            return false;
        const int w = image.width, h = image.height;
        long long nIter = (long long) (w / kPatchWidth - 1) * (h / kPatchWidth - 1);
        while (nIter-- > 0) {
            const int xleft = rng_->next() % (w - kPatchWidth);
            const int ytop = rng_->next() % (h - kPatchWidth);
            r->xleft = xleft;
            r->xright = xleft + kPatchWidth;
            r->ytop = ytop;
            r->ybottom = ytop + kPatchWidth;
            bool reject = false;
            for (int i = patches_.count(); i-- && !reject; )
                reject = patchOverlap(*r, patches_.pos[i]);
            if (reject)
                continue;
            long sum[3] = { 0, 0, 0 }, sum2[3] = { 0, 0, 0 };
            for (int j = ytop + kPatchWidth; j-- > ytop && !reject; )
                for (int i = xleft; i < xleft + kPatchWidth; i++) {
                    const size_t p = (size_t) j * w + i;
                    if (!usable[p]) {
                        reject = true;
                        break;
                    }
                    for (int c = 0; c < 3; ++c) {
                        const int v = image.data[3 * p + c];
                        sum[c] += v;
                        sum2[c] += v * v;
                    }
                }
            if (reject)
                continue;
            if (sum[0] <= 0 || sum[1] <= 0 || sum[2] <= 0)
                continue;
            const int area = kPatchWidth * kPatchWidth;
            for (int c = 0; c < 3; ++c)
                rgb[c] = (uint8_t) ((sum[c] + area / 2) / area);
            if (rgbBright(rgb) - lvl < rng_->next() % (range.maxv[1] - lvl))
                continue;   // bias towards brighter patches
            bool tooVaried = false;
            for (int c = 0; c < 3; ++c)
                if ((double) sum2[c] / sum[c] - (double) sum[c] / area > kPatchVariance)
                    tooVaried = true;
            if (tooVaried)
                continue;
            return true;
        }
        return false;
    }

    double maxExpAdj(int i1, int i0) const {
        if (i1 == i0)
            return 1.;
        if (!(exptime_[i1] > 0) || !(exptime_[i0] > 0) || !(aperture_[i1] > 0) || !(aperture_[i0] > 0))
            return 1.12;
        double ma = 1.04;
        if (exptime_[i1] != exptime_[i0])
            ma += .04;
        if (aperture_[i1] != aperture_[i0])
            ma += .25;
        return ma;
    }

    bool findPoly(Polynomial ply[3], const std::vector<float> &expadj, int n) const {
        for (int i = 3; i--; ) {
            double mat[kMaxPolyDegree * kMaxPolyDegree], rhs[kMaxPolyDegree];
            std::fill(mat, mat + n * n, 0.0);
            std::fill(rhs, rhs + n, 0.0);
            for (int q1 = n_; --q1 > 0; )
                for (int q0 = q1; q0-- > 0; ) {
                    const double erat = expadj[q1] * stonits_[q1] / (expadj[q0] * stonits_[q0]);
                    for (int p = patches_.count(); p--; ) {
                        if (!patches_.valid[p][q1] || !patches_.valid[p][q0])
                            continue;
                        const double m0 = byteValue(patches_.avg[p][q0][i]);
                        const double m1 = byteValue(patches_.avg[p][q1][i]);
                        double e0 = 1., e1 = 1., dvec[kMaxPolyDegree + 1];
                        for (int k = 0; k < n; k++) {
                            dvec[k] = e0 - erat * e1;
                            e0 *= m0;
                            e1 *= m1;
                        }
                        dvec[n] = e0 - erat * e1;
                        for (int j = 0; j < n; j++)
                            for (int k = 0; k < n; k++)
                                mat[j * n + k] += dvec[j] * (dvec[k] - dvec[n]);
                        for (int j = 0; j < n; j++)
                            rhs[j] -= dvec[j] * dvec[n];
                    }
                }
            ply[i].degree = n;
            if (!solveLinear(n, mat, rhs, ply[i].coef))
                return false;
            ply[i].coef[n] = 1.;
            for (int j = n; j--; )
                ply[i].coef[n] -= ply[i].coef[j];
        }
        return true;
    }

    bool findSoln(Polynomial ply[3], std::vector<float> &expadj, int n) const {
        std::fill(expadj.begin(), expadj.end(), 1.0f);
        for (int c = 0; c < 3; ++c)
            ply[c] = Polynomial();
        int niter = 50;
        Polynomial last[3];
        do {
            for (int c = 0; c < 3; ++c)
                last[c] = ply[c];
            if (!findPoly(ply, expadj, n))
                return false;
            findExposures([&](int c, int code) { return ply[c].eval(byteValue(code)); }, expadj);
            if (!niter--) {
                std::cerr << "Warning: poor convergence for the degree " << n << " response fit" << std::endl;
                break;
            }
        } while (!(samePoly(ply[0], last[0]) && samePoly(ply[1], last[1]) && samePoly(ply[2], last[2])));
        return true;
    }

    double compErr(const Polynomial ply[3], const std::vector<float> &expadj) const {
        double err = 0.;
        int cnt = 0;
        for (int q = n_; --q > 0; ) {
            const double s2n1 = expadj[q] * stonits_[q];
            const double s2n0 = expadj[q - 1] * stonits_[q - 1];
            for (int p = patches_.count(); p--; ) {
                if (!patches_.valid[p][q] || !patches_.valid[p][q - 1])
                    continue;
                double rgb1[3], rgb0[3];
                for (int i = 3; i--; ) {
                    rgb1[i] = s2n1 * ply[i].eval(byteValue(patches_.avg[p][q][i]));
                    rgb0[i] = s2n0 * ply[i].eval(byteValue(patches_.avg[p][q - 1][i]));
                }
                const double rf = 2. / (kLumCoef[0] * (rgb1[0] + rgb0[0]) + kLumCoef[1] * (rgb1[1] + rgb0[1])
                                        + kLumCoef[2] * (rgb1[2] + rgb0[2]));
                const double rr = rf * (rgb1[0] - rgb0[0]), gg = rf * (rgb1[1] - rgb0[1]), bb = rf * (rgb1[2] - rgb0[2]);
                err += kLumCoef[0] * rr * rr + kLumCoef[1] * gg * gg + kLumCoef[2] * bb * bb;
                ++cnt;
            }
        }
        return cnt > 0 ? std::sqrt(err / (double) cnt) : 1e30;
    }
};

/// hdrgen pLinterp: replace the inner pixels of a row or column (note: steps of 1/wid)
void linearFill(float *pp, int wid, int step, int nc) {
    const float *p0 = pp;
    const float *p1 = pp + (wid - 1) * step;
    const float mul = 1.f / float(wid);
    for (int i = 1; i < wid - 1; i++) {
        pp += step;
        const float sf = mul * float(i);
        for (int j = nc; j--; )
            pp[j] = (1.f - sf) * p0[j] + sf * p1[j];
    }
}

/// hdrgen cleanBadPixels: a spike in the variance image replaces its 5 x 5 block by interpolation
int cleanBadPixels(float *img, const std::vector<float> &variance, int w, int h) {
    const int rad = 2, wid = 2 * rad + 1;
    static const float kernel[5][5] = {
        { -8.f, -4.f, .0f, -4.f, -8.f },
        { -4.f,  .0f, .0f,  .0f, -4.f },
        {  .0f,  .0f, 1.f,  .0f,  .0f },
        { -4.f,  .0f, .0f,  .0f, -4.f },
        { -8.f, -4.f, .0f, -4.f, -8.f },
    };
    const float threshold = 0.1f;
    std::vector<float> yv((size_t) w * h);
    // Luminance as panlib converts hdrgen's RGB709 variance image to Y: Radiance's RGB->XYZ matrix with
    // the von Kries adaptation from D65 to equal energy white (comprgb2xyzWBmat), in float
    const float yr = 0x1.d2293cp-3f, yg = 0x1.6762aap-1f, yb = 0x1.205bc6p-4f;   // 0.2276177, 0.7019246, 0.0704000
    for (size_t p = 0; p < yv.size(); ++p)
        yv[p] = yr * variance[3 * p] + yg * variance[3 * p + 1] + yb * variance[3 * p + 2];
    auto at = [&](int x, int y) {
        x = std::min(std::max(x, 0), w - 1);
        y = std::min(std::max(y, 0), h - 1);
        return yv[(size_t) y * w + x];
    };
    std::vector<float> spike((size_t) w * h, 0.0f);
    #pragma omp parallel for schedule(static)
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float s = 0.0f;
            for (int ky = 0; ky < wid; ++ky)
                for (int kx = 0; kx < wid; ++kx)
                    if (kernel[ky][kx] != 0.0f)
                        s += kernel[ky][kx] * at(x + kx - rad, y + ky - rad);
            spike[(size_t) y * w + x] = s;
        }
    int nBad = 0;
    const int rowlen = 3 * w;
    for (int y = rad; y < h - rad; y++)
        for (int x = rad; x < w - rad; x++)
            if (spike[(size_t) y * w + x] >= threshold) {
                linearFill(img + 3 * ((size_t) (y - rad) * w + (x - rad)), wid, rowlen, 3);
                linearFill(img + 3 * ((size_t) (y - rad) * w + (x + rad)), wid, rowlen, 3);
                for (int i = -rad; i <= rad; i++)
                    linearFill(img + 3 * ((size_t) (y + i) * w + (x - rad)), wid, 3, 3);
                ++nBad;
            }
    return nBad;
}

} // namespace

JpegResponse loadJpegResponse(const std::string &spec) {
    JpegResponse response;
    const std::string trimmed = boost::trim_copy(spec);
    if (trimmed.empty())
        throw std::runtime_error("JPEG input needs a camera response: --response FILE (an hdrgen .rsp file), srgb or fit.");
    const std::string lowered = boost::to_lower_copy(trimmed);
    if (lowered == "srgb" || lowered == "fit") {
        response.srgb = (lowered == "srgb");
        response.fit = (lowered == "fit");
        response.source = lowered;
        return response;
    }
    std::ifstream in(trimmed.c_str());
    if (!in)
        throw std::runtime_error("\"" + trimmed + "\": could not open the camera response file.");
    for (int c = 0; c < 3; ++c) {
        int degree = -1;
        if (!(in >> degree) || degree < 0 || degree > JpegResponse::MaxDegree)
            throw std::runtime_error("\"" + trimmed + "\": expected three polynomials (degree, then the coefficients from the highest power down), as hdrgen writes them.");
        response.degree[c] = degree;
        for (int i = degree; i >= 0; --i)
            if (!(in >> response.coef[c][i]))
                throw std::runtime_error("\"" + trimmed + "\": a polynomial has fewer coefficients than its degree says.");
    }
    response.source = trimmed;
    return response;
}

void writeJpegResponse(const JpegResponse &response, const std::string &path) {
    if (response.srgb || response.fit)
        throw std::runtime_error("Only a polynomial response can be written to a .rsp file.");
    std::ofstream out(path.c_str(), std::ios::out | std::ios::trunc);
    if (!out)
        throw std::runtime_error("\"" + path + "\": could not write the camera response.");
    for (int c = 0; c < 3; ++c) {   // as hdrgen: degree, then the coefficients from the highest power down
        out << response.degree[c];
        for (int i = response.degree[c]; i >= 0; i--)
            out << ' ' << response.coef[c][i];
        out << std::endl;
    }
}

void ExposureSeries::mergeJpeg(const JpegResponse &responseIn, const std::vector<int> &crop, EJpegLimits limits,
                               const JpegSolveOptions &solve) {
    const size_t n = exposures.size();
    if (n == 0)
        throw std::runtime_error("No JPEG frames to merge.");
    JpegResponse response = responseIn;
    const bool solving = response.fit || solve.adjustExposures;
    if (solving && n < 2)
        throw std::runtime_error("Fitting the response or the exposures needs at least two frames.");

    // Rank 0 is the longest exposure, rank n-1 the shortest (hdrgen's order)
    std::vector<size_t> rank(n);
    std::iota(rank.begin(), rank.end(), 0);
    std::stable_sort(rank.begin(), rank.end(), [&](size_t a, size_t b) {
        return exposures[a].exposure > exposures[b].exposure;
    });
    // hdrgen's sample-to-nits factor of each frame (exif.cpp), in float as hdrgen computes it:
    // 87 N^2 / (t ISO), from the exposure time and f-number this frame is merged with
    std::vector<float> stonits(n);
    std::vector<double> exptime(n), aperture(n);
    for (size_t r = 0; r < n; ++r) {
        const Exposure &exp = exposures[rank[r]];
        if (!(exp.exposure > 0.0f))
            throw std::runtime_error("\"" + exp.filename + "\": the exposure must be greater than zero.");
        const float t = exp.mergeTime > 0.0f ? exp.mergeTime : exp.exposure;
        const float fnumber = exp.mergeAperture > 0.0f ? exp.mergeAperture : (exp.aperture > 0.0f ? exp.aperture : 1.0f);
        const float iso = exp.iso > 0.0f ? exp.iso : 100.0f;
        const float kFactor = 87.f;   // hdrgen's empirical constant
        stonits[r] = kFactor * fnumber * fnumber / (t * iso);
        exptime[r] = exp.shown_exposure;
        aperture[r] = exp.aperture;
    }

    // Pass 1: size, histograms, the clip level of each channel and (when solving) hdrgen's patches.
    // hdrgen draws its patch positions, and with its own JPEG decoding the decoding noise, from one
    // rand() sequence that starts at 1. It decodes each frame once: longest first in the solver, or
    // shortest first while merging when there is nothing to solve. The merge below decodes each frame
    // again from the random state it had here, so it sees the same pixels, as hdrgen's image cache does.
    std::vector<std::array<std::array<size_t, 256>, 3>> hist(n);
    std::vector<FrameRange> ranges(n);
    int clipLevel[3] = { 0, 0, 0 };
    int w = 0, h = 0;
    HdrgenRandom rng(1);
    std::vector<uint32_t> decodeState(n, 1);
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    if (solve.hdrgenDecode && !solving)
        std::reverse(order.begin(), order.end());
    ResponseSolver solver(stonits, exptime, aperture, rng);
    bool firstFrame = true;
    for (const size_t r : order) {
        const Exposure &exp = exposures[rank[r]];
        decodeState[r] = rng.state();
        Rgb8Image image = readJpegRgb(exp.filename, solve.hdrgenDecode ? &rng : nullptr);
        cropRgb(image, crop, exp.filename);
        if (firstFrame) {
            w = image.width;
            h = image.height;
            firstFrame = false;
        } else if (image.width != w || image.height != h) {
            throw std::runtime_error((boost::format("\"%1%\": the frame is %2% x %3% pixels, the others %4% x %5%.")
                % exp.filename % image.width % image.height % w % h).str());
        }
        for (int c = 0; c < 3; ++c)
            hist[r][c].fill(0);
        for (size_t p = 0; p < image.data.size(); p += 3)
            for (int c = 0; c < 3; ++c)
                ++hist[r][c][image.data[p + c]];
        for (int c = 0; c < 3; ++c)
            for (int v = 255; v >= 0; --v)
                if (hist[r][c][v]) {
                    clipLevel[c] = std::max(clipLevel[c], v);
                    break;
                }
        ranges[r] = usableRange(hist[r], (size_t) w * h);
        if (solving) {
            std::vector<uint8_t> usable((size_t) w * h);
            for (size_t p = 0; p < usable.size(); ++p) {
                const uint8_t *px = &image.data[3 * p];
                bool ok = true;
                for (int c = 0; c < 3; ++c)
                    ok = ok && px[c] >= ranges[r].minv[c] && px[c] <= ranges[r].maxv[c];
                usable[p] = ok ? 1 : 0;
            }
            solver.addFrame(image, usable, ranges[r]);
        }
    }
    const size_t pixels = (size_t) w * h;

    // Response and exposure adjustments (hdrgen Compute)
    std::vector<float> expadj(n, 1.0f);
    if (response.fit) {
        Polynomial ply[3];
        double err;
        int degree;
        if (!solver.fitResponse(solve.adjustExposures, ply, expadj, err, degree))
            throw std::runtime_error((boost::format("Cannot solve for the camera response (best RMS error %1$.3g, limit 0.3; %2% patches).")
                % err % solver.patchCount()).str());
        response.fit = false;
        response.source = (boost::format("fitted from the bracket (degree %1%, RMS error %2$.4g, %3% patches)") % degree % err % solver.patchCount()).str();
        for (int c = 0; c < 3; ++c) {
            response.degree[c] = ply[c].degree;
            for (int i = 0; i <= ply[c].degree; ++i)
                response.coef[c][i] = ply[c].coef[i];
        }
        std::cout << "Camera response " << response.source << std::endl;
        if (solver.patchCount() < kPatchTarget)
            std::cerr << "Warning: the response fit rests on only " << solver.patchCount() << " patches (hdrgen aims for "
                      << kPatchTarget << " per frame), so the curve is unreliable. Use --response srgb or a response file "
                      << "fitted on another bracket." << std::endl;
    }

    float resp[3][256], slope[3][256];
    for (int c = 0; c < 3; ++c)
        responseTables(response, c, resp[c], slope[c]);

    if (solve.adjustExposures && !responseIn.fit) {
        // exposures only, with the given response (hdrgen with a response file and without -e)
        if (response.srgb)
            solver.findExposures([&](int c, int code) { return (double) resp[c][code]; }, expadj);
        else
            solver.findExposures([&](int c, int code) { return evalPolynomial(response, c, byteValue(code)); }, expadj);
    }
    if (solve.adjustExposures) {
        std::cout << "Exposure adjustments (longest to shortest):";
        for (size_t r = 0; r < n; ++r)
            std::cout << ' ' << expadj[r];
        std::cout << std::endl;
    }
    if (!solve.writeResponse.empty()) {
        writeJpegResponse(response, solve.writeResponse);
        std::cout << "Wrote the camera response to " << solve.writeResponse << std::endl;
    }

    // hdrgen's calibration factors (GetStoNits): each frame's adjusted sample-to-nits over the middle frame's
    const size_t midRank = n / 2;
    const float midStonits = stonits[midRank] * expadj[midRank];
    std::vector<float> mult(n);
    for (size_t r = 0; r < n; ++r)
        mult[r] = stonits[r] * expadj[r] / midStonits;

    int clipLimit[3];
    for (int c = 0; c < 3; ++c)
        clipLimit[c] = std::max(2, clipLevel[c] - kClipMargin);

    // Top of the usable code range of frame r, channel j: hdrgen's histogram limit, or the clip limit
    auto usableTop = [&](size_t r, int j) {
        return limits == EJpegLimitsHdrgen ? ranges[r].maxv[j] : clipLimit[j];
    };

    // Weight tables (hdrgen PHDImageMaker::GetHDImage); rank r is hdrgen's exposure n
    const float kWeightFloor = 1.05f * 1e-4f;   // hdrgen 1.05f * P_WTMIN
    std::vector<std::array<std::array<float, 256>, 3>> weight(n);
    for (size_t r = 0; r < n; ++r) {
        const bool longest = (r == 0), shortest = (r == n - 1);
        for (int j = 0; j < 3; ++j) {
            // Lower limit as in hdrgen: above the noise floor, but low enough to overlap the next
            // longer frame below its top. The top is the only thing the two modes change.
            float lastceil = 0.0f;
            if (r > 0) {
                int prev = usableTop(r - 1, j) - kNoiseCodes / 2;
                prev *= (prev > 0);
                lastceil = mult[r - 1] * resp[j][prev];
            }
            int minv;
            for (minv = kNoiseCodes; minv > ranges[r].minv[j]; minv--)
                if (mult[r] * resp[j][minv + kNoiseCodes / 2] < lastceil)
                    break;
            if (minv < ranges[r].minv[j])
                minv = ranges[r].minv[j];
            const int lo = minv;
            int hi = usableTop(r, j);
            if (hi <= lo)
                hi = lo + 1;   // hdrgen would divide by zero here
            const int mid = (hi + lo) / 2;
            std::array<float, 256> &swt = weight[r][j];
            for (int i = 255; i >= 0; --i) {
                // longer exposures contribute less noise
                float wv = resp[j][i] * mult[n - 1] / (slope[j][i] * mult[r]);
                if (i <= kNoiseCodes && wv > 0.95f * swt[i + 1])
                    wv = 0.95f * swt[i + 1];
                if (wv < kWeightFloor)
                    wv = kWeightFloor;
                if ((longest && i <= mid) || (shortest && i >= mid)) {
                    swt[i] = wv;
                    continue;
                }
                float f = float(i - lo) / float(hi - lo);
                f = 2.0f * f - 1.0f;
                f *= f;
                f *= f;
                f *= f * f;
                wv *= 1.0f - f;
                swt[i] = wv < 0.0f ? 0.0f : wv;
            }
        }
    }

    std::cout << "Merging " << n << " JPEG frames (" << w << " x " << h << "), response "
              << response.source << ", limits " << (limits == EJpegLimitsHdrgen ? "hdrgen" : "clip");
    if (limits == EJpegLimitsClip)
        std::cout << " (clip level R " << clipLevel[0] << ", G " << clipLevel[1] << ", B " << clipLevel[2] << ")";
    std::cout << std::endl;

    // Pass 2: weighted average of response / exposure (and, for the bad-pixel cleaning, of its square)
    std::vector<float> wsum(3 * pixels, 0.0f);
    std::vector<float> sum2;
    if (solve.cleanBadPixels)
        sum2.assign(3 * pixels, 0.0f);
    float3 *sum = new float3[pixels];
    std::fill(&sum[0][0], &sum[0][0] + 3 * pixels, 0.0f);
    for (size_t r = n; r-- > 0; ) {   // shortest first, as hdrgen adds them
        const Exposure &exp = exposures[rank[r]];
        HdrgenRandom noise(decodeState[r]);
        Rgb8Image image = readJpegRgb(exp.filename, solve.hdrgenDecode ? &noise : nullptr);
        cropRgb(image, crop, exp.filename);
        const float frameMult = mult[r];
        const bool shortest = (r == n - 1);
        std::vector<uint8_t> excluded;
        if (limits == EJpegLimitsClip && !shortest)
            excluded = clippedNeighbourhood(image, clipLimit);
        const std::array<std::array<float, 256>, 3> &swt = weight[r];

        #pragma omp parallel for schedule(static)
        for (long long pl = 0; pl < (long long) pixels; ++pl) {
            const size_t p = (size_t) pl;
            if (!excluded.empty() && excluded[p])
                continue;
            const uint8_t *px = &image.data[3 * p];
            float wt[3], pc[3], wtlim = 0.0f;
            for (int c = 3; c--; ) {
                pc[c] = frameMult * resp[c][px[c]];
                if ((wt[c] = swt[c][px[c]]) > wtlim)
                    wtlim = wt[c];
            }
            wtlim *= kChannelFloor;   // ameliorates primary bias
            for (int c = 3; c--; ) {
                if (wt[c] < wtlim)
                    wt[c] = wtlim;
                wsum[3 * p + c] += wt[c];
                sum[p][c] += wt[c] * pc[c];
            }
            if (!sum2.empty())   // sum of squares, for the variance
                for (int c = 0; c < 3; ++c)
                    sum2[3 * p + c] += wt[c] * pc[c] * pc[c];
        }
    }

    // Divide by the weights (hdrgen): a channel without weight takes the mean of its left and lower
    // neighbours, every value is raised to the floor (half the darkest usable green of the longest
    // frame), and the relative variance is kept for the bad-pixel cleaning
    const float floorValue = 0.5f * mult[0] * resp[1][ranges[0].minv[1]];
    const float minWeight = 1e-4f;   // hdrgen P_WTMIN
    std::vector<float> variance;
    if (solve.cleanBadPixels)
        variance.assign(3 * pixels, 0.0f);
    float *img = &sum[0][0];
    const size_t rowFloats = 3 * (size_t) w;
    for (int y = h; y--; ) {   // bottom to top, as hdrgen
        float *dp = img + (size_t) y * rowFloats;
        const float *wp = wsum.data() + (size_t) y * rowFloats;
        for (size_t x = 0; x < rowFloats; ++x) {
            if (wp[x] > minWeight)
                dp[x] /= wp[x];
            else if (x >= 3 && y < h - 1)
                dp[x] = .495f * (dp[x - 3] + dp[x + rowFloats]);
            if (dp[x] < floorValue) {
                dp[x] = floorValue;
                continue;
            }
            if (!variance.empty() && wp[x] > minWeight) {
                const size_t k = (size_t) y * rowFloats + x;
                variance[k] = sum2[k] / (wp[x] * dp[x] * dp[x]) - 1.f;
            }
        }
    }
    if (solve.cleanBadPixels) {
        const int nBad = cleanBadPixels(img, variance, w, h);
        std::cout << "Cleaned " << nBad << " bad pixels (hdrgen)" << std::endl;
    }

    // From hdrgen's units (relative to the middle frame) to this program's: response over exposure
    const float toProgramUnits = (float) ((double) expadj[midRank] / (double) exposures[rank[midRank]].exposure);
    for (size_t k = 0; k < 3 * pixels; ++k)
        img[k] *= toProgramUnits;

    if (image_demosaiced)
        delete[] image_demosaiced;
    image_demosaiced = sum;
    width = (size_t) w;
    height = (size_t) h;
}
