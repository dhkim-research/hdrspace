#if !defined(MERGEHDRCORE_H)
#define MERGEHDRCORE_H

#include "platform.h"
#include <string>
#include <vector>
#include <map>
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <stdint.h>
#include <memory>
#include <utility>
#include <cctype>

#ifndef MERGEHDR_ENABLE_OPENEXR
#define MERGEHDR_ENABLE_OPENEXR 1
#endif

using std::cout;
using std::cerr;
using std::endl;

typedef std::map<std::string, std::string> StringMap;

typedef float float3[3];

enum EDemosaicMethod {
    EDemosaicAHD,
    EDemosaicDHT
};

enum EMergeMethod {
    EMergePixel,
    EMergeNeighborhood
};

class ReconstructionFilter {
public:
    virtual float getRadius() const = 0;
    virtual float eval(float x) const = 0;
};

struct Exposure {
    std::string filename;
    float exposure;
    float shown_exposure;
    float iso;
    float aperture;
    float mergeTime;
    float mergeAperture;
    uint16_t *image;

    inline Exposure(const std::string &filename)
     : filename(filename), exposure(-1), shown_exposure(-1), iso(-1), aperture(-1), mergeTime(-1), mergeAperture(-1),
       image(NULL) { }

    inline ~Exposure() {
        release();
    }

    inline void release() {
        if (image) {
            delete[] image;
            image = NULL;
        }
    }

    std::string toString() const {
        char buf[10];
        if (exposure < 1)
            snprintf(buf, sizeof(buf), "1/%.4g", 1/exposure);
        else
            snprintf(buf, sizeof(buf), "%.4g", exposure);
        return buf;
    }
};

struct RawChannelSampleStats {
    double average = 0.0;
    double fraction = 0.0;
    size_t validSamples = 0;
    size_t totalSamples = 0;
};

inline bool isFrameNumberPattern(const std::string &name) {
    int conversions = 0;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] != '%')
            continue;
        if (i + 1 < name.size() && name[i + 1] == '%') {
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < name.size() && (name[j] == '-' || name[j] == '+' || name[j] == ' ' || name[j] == '#' || name[j] == '0'))
            ++j;
        while (j < name.size() && name[j] >= '0' && name[j] <= '9')
            ++j;
        if (j < name.size() && name[j] == '.') {
            ++j;
            while (j < name.size() && name[j] >= '0' && name[j] <= '9')
                ++j;
        }
        if (j >= name.size() || (name[j] != 'd' && name[j] != 'i' && name[j] != 'u'))
            return false;
        ++conversions;
        i = j;
    }
    return conversions == 1;
}

enum EJpegLimits {
    EJpegLimitsClip = 0,
    EJpegLimitsHdrgen
};

struct JpegResponse {
    static const int MaxDegree = 10;
    bool srgb = false;
    bool fit = false;
    int degree[3] = { 0, 0, 0 };
    double coef[3][MaxDegree + 1] = {};   /* coef[c][i] multiplies x^i, x = (code + 0.5) / 256 */
    std::string source;
};

inline bool isJpegPath(const std::string &path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos)
        return false;
    std::string ext = path.substr(dot);
    for (char &ch : ext)
        ch = (char) std::tolower((unsigned char) ch);
    return ext == ".jpg" || ext == ".jpeg";
}

inline bool isTiffPath(const std::string &path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos)
        return false;
    std::string ext = path.substr(dot);
    for (char &ch : ext)
        ch = (char) std::tolower((unsigned char) ch);
    return ext == ".tif" || ext == ".tiff";
}

inline bool isRgb8Path(const std::string &path) {
    return isJpegPath(path) || isTiffPath(path);
}

struct JpegSolveOptions {
    bool adjustExposures = false;
    bool cleanBadPixels = false;
    std::string writeResponse;
    bool hdrgenDecode = false;
};

JpegResponse loadJpegResponse(const std::string &spec);

void writeJpegResponse(const JpegResponse &response, const std::string &path);

struct ExposureSeries {
    std::vector<Exposure> exposures;
    StringMap metadata;

    size_t width, height;

    int blacklevel, whitepoint;

    float *image_merged;

    float3 *image_demosaiced;

    int filter;

    std::vector<std::pair<int, int>> badpixels;

    float saturation;

    EMergeMethod merge_method;
    float underexposed;

    float white_saturation[3];

    float weight_tbl[0x10000], value_tbl[0x10000];

    inline ExposureSeries() : 
        image_merged(NULL), image_demosaiced(NULL),
        merge_method(EMergePixel), underexposed(0.0f) {
        white_saturation[0] = white_saturation[1] = white_saturation[2] = 1.0f;
    }

    ~ExposureSeries() {
        if (image_merged)
            delete[] image_merged;
        if (image_demosaiced)
            delete[] image_demosaiced;
    }

    inline int fc(int x, int y) const {
        int color = (filter >> (((y << 1 & 14) + (x & 1)) << 1) & 3);
        return color == 3 ? 1 : color;
    }

    void add(const std::string &filename);

    void check(bool allowVariableIso = false);

    void load(int commonBlackOverride = -1, int fixedWhiteOverride = -1);

    void initTables(float saturation, EMergeMethod method = EMergePixel,
        float underexposed = 0.0f);

    void repairBadPixels();

    void applyRawMultipliers(const float multipliers[3]);

    void merge();

    void mergeJpeg(const JpegResponse &response, const std::vector<int> &crop,
        EJpegLimits limits = EJpegLimitsClip, const JpegSolveOptions &solve = JpegSolveOptions());

    void mergeDemosaicFirst(const float *cam2rgb, bool median = false);

    RawChannelSampleStats sampleRawChannel(int channel);

    void fitExposureTimes();

    void demosaic(float *sensor2xyz, EDemosaicMethod method = EDemosaicAHD);

    void rawgrid();

    void transform_color(float *sensor2xyz, bool xyz);

    void transform_color_matrix(float *matrix, const std::string &label);

    void solid2ang();

    void scale(float factor);

    void resample(const ReconstructionFilter &filter, size_t w, size_t h);

    void crop(int x, int y, int w, int h);

    void crop_raw(int x, int y, int w, int h);

    void whitebalance(float *scale);

    void whitebalance(int xoffs, int yoffs, int w, int h);

    void vcal();

    /// Correct for vignetting using a radial polynomial 1+ax^2+bx^4+cx^6
    void vcorr(float a, float b, float c);

    inline size_t size() const {
        return exposures.size();
    }

    float eval(int img, int x, int y) const {
        return value_tbl[exposures[img].image[x + y*width]];
    }
};

class LanczosSincFilter : public ReconstructionFilter {
public:
    LanczosSincFilter(float radius = 3) : m_radius(radius) { }

    float getRadius() const { return m_radius; }

    float eval(float x) const;
private:
    float m_radius;
};

class TentFilter : public ReconstructionFilter {
public:
    TentFilter(float radius = 1) : m_radius(radius) { }

    float getRadius() const { return m_radius; }

    float eval(float x) const;
private:
    float m_radius;
};

extern int getProcessorCount();

extern void writeOpenEXR(const std::string &filename, size_t w, size_t h,
    int channels, float *data, const StringMap &metadata, bool writeHalf);

void writeJPEG(const std::string &filename, size_t w, size_t h, float *data, int quality = 100);

void writeRGBE(const std::string &filename, size_t w, size_t h, float *data,
    const std::vector<std::string> &headerLines = std::vector<std::string>(),
    bool radianceCompatibility = true);

inline float randf() {
    #define RS_SCALE (1.0f / (1.0f + static_cast<float>(RAND_MAX)))
    float f;
    do {
       f = (((rand () * RS_SCALE) + rand ()) * RS_SCALE + rand()) * RS_SCALE;
    } while (f >= 1);

    return f;
}

inline float clamp(float value, float min, float max) {
    if (min > max)
        std::swap(min, max);
    return std::min(std::max(value, min), max);
}

inline float square(float value) {
    return value*value;
}

bool fexists(const std::string& name);

enum ERotateFlipType {
    ERotateNoneFlipNone = 0,
    ERotate180FlipXY    = ERotateNoneFlipNone,
    ERotate90FlipNone   = 1,
    ERotate270FlipXY    = ERotate90FlipNone,
    ERotate180FlipNone  = 2,
    ERotateNoneFlipXY   = ERotate180FlipNone,
    ERotate270FlipNone  = 3,
    ERotate90FlipXY     = ERotate270FlipNone,
    ERotateNoneFlipX    = 4,
    ERotate180FlipY     = ERotateNoneFlipX,
    ERotate90FlipX      = 5,
    ERotate270FlipY     = ERotate90FlipX,
    ERotate180FlipX     = 6,
    ERotateNoneFlipY    = ERotate180FlipX,
    ERotate270FlipX     = 7,
    ERotate90FlipY      = ERotate270FlipX
};

extern void rotateFlip(
        uint8_t *src,  size_t  s_width, size_t  s_height,
        uint8_t *&dst, size_t &t_width, size_t &t_height,
        int bypp, ERotateFlipType type);

extern ERotateFlipType flipTypeFromString(int rotation, std::string axes);

enum EColorMode {
    ENative,
    ESRGB,
    EXYZ
};

extern std::istream& operator>>(std::istream& in, EColorMode& unit);
extern std::istream& operator>>(std::istream& in, EDemosaicMethod& unit);
extern std::istream& operator>>(std::istream& in, EMergeMethod& unit);

extern void demosaicDHT(ExposureSeries &series, bool median, bool announce = true);

#endif
