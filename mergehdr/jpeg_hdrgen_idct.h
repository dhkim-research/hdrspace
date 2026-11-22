/*
 * jpeg_hdrgen_idct.h: hdrgen's random sequence and its JPEG decoding, for JPEG brackets
 */
#ifndef JPEG_HDRGEN_IDCT_H
#define JPEG_HDRGEN_IDCT_H

#include <cstdint>

struct jpeg_decompress_struct;

/// The random sequence that hdrgen uses on macOS. rand() there is the Park-Miller generator
/// (x <- 16807 x mod 2^31 - 1), and hdrgen never seeds it, so it starts from 1. hdrgen draws its
/// patch positions and the noise of its JPEG decoding from this one sequence. hdrspace uses the
/// same sequence on every platform, so a bracket gives the same result on macOS and Windows.
class HdrgenRandom {
public:
    explicit HdrgenRandom(uint32_t seed = 1) : state_(seed) {}
    /// The next value, 1 .. 2^31 - 2 (macOS rand() with RAND_MAX 2^31 - 1)
    int next() {
        const int64_t s = state_ == 0 ? 123459876 : state_;
        const int64_t hi = s / 127773, lo = s % 127773;
        int64_t x = 16807 * lo - 2836 * hi;
        if (x < 0)
            x += 0x7fffffff;
        state_ = (uint32_t) x;
        return (int) x;
    }
    uint32_t state() const { return state_; }
    void setState(uint32_t state) { state_ = state; }

private:
    uint32_t state_;
};

/// hdrgen's JPEG decoding (panlib jsfidctflt.cpp): a floating-point inverse DCT that adds random
/// noise to the dequantized luminance coefficients, so that JPEG blocking shows less. Call install()
/// after jpeg_start_decompress() with dct_method JDCT_FLOAT; the object must outlive the decoding.
struct HdrgenJpegIdct {
    HdrgenRandom *rng = nullptr;
    float table[10][64];   // libjpeg 6b multipliers per component (MAX_COMPONENTS x DCTSIZE2)
    /// Route every component through hdrgen's inverse DCT. Returns an error message, or nullptr.
    const char *install(jpeg_decompress_struct *cinfo);
};

#endif
