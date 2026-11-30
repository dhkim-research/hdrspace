#ifndef JPEG_HDRGEN_IDCT_H
#define JPEG_HDRGEN_IDCT_H

#include <cstdint>

struct jpeg_decompress_struct;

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

struct HdrgenJpegIdct {
    HdrgenRandom *rng = nullptr;
    float table[10][64];
    const char *install(jpeg_decompress_struct *cinfo);
};

#endif
