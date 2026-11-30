/* -*- C++ -*-
 * Copyright 2023 Stephen Wasilewski
 * Modified from:
 *
 * File: dht_demosaic.cpp
 * Copyright 2013 Anton Petrusevich
 * Created: Tue Apr  9, 2013
 *
 * This code is licensed under one of two licenses as you choose:
 *
 * 1. GNU LESSER GENERAL PUBLIC LICENSE version 2.1
 *    (See file LICENSE.LGPL provided in LibRaw distribution archive for
 * details).
 *
 * 2. COMMON DEVELOPMENT AND DISTRIBUTION LICENSE (CDDL) Version 1.0
 *    (See file LICENSE.CDDL provided in LibRaw distribution archive for
 * details).
 *
 */

/*
 * Copyright (c) 2023 Stephen Wasilewski, EPFL
 * primary modification is to make compatible with pfsarray data type rather than libraw
 *  =======================================================================
 *  This program is free software: you can redistribute it and/or
 *  modify it under the terms of theGNU Lesser General Public License
 *  as published by the Free Software Foundation, either version 3 of
 *  the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 *  =======================================================================
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <pfs.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

static inline float calc_dist(float c1, float c2) {
    return c1 > c2 ? c1 / c2 : c2 / c1;
}

typedef float float3[3];
int first_non_zero_row(pfs::Array2D *X) {
    for (int i = 0; i < X->getRows(); i++) {
        for (int j = 0; j < X->getCols(); j++)
            if ((*X)(j, i) > 1e-6)
                return i % 2;
    }
    return 0;
}

int first_non_zero(pfs::Array2D *X) {
    for (int i = 0; i < X->getRows(); i++) {
        for (int j = 0; j < X->getCols(); j++)
            if ((*X)(j, i) > 1e-6)
                return (j + (i % 2)) % 2;
    }
    return 0;
}

static const float FLOOR = 0.000008;

struct DHT {
    int nr_height, nr_width, iwidth, iheight;
    int r0, g0;
    static const int nr_topmargin = 4, nr_leftmargin = 4;

    float (*nraw)[3];
    float channel_maximum[3];
    float channel_minimum[3];

    enum {
        HVSH = 1,
        HOR = 2,
        VER = 4,
        HORSH = HOR | HVSH,
        VERSH = VER | HVSH,
        DIASH = 8,
        LURD = 16,
        RULD = 32,
        LURDSH = LURD | DIASH,
        RULDSH = RULD | DIASH,
    };

    const float Tg = 256.0f;

    const float T = 1.4f;

    char *ndir;

   inline unsigned long k(int row, int col) const noexcept {
        return (row * nr_width + col);
    }

    char get_hv_grb(int x, int y, int kc) const {
        float hv1 = 2 * nraw[k(y - 1, x)][1] /
                    (nraw[k(y - 2, x)][kc] + nraw[k(y, x)][kc]);
        float hv2 = 2 * nraw[k(y + 1, x)][1] /
                    (nraw[k(y + 2, x)][kc] + nraw[k(y, x)][kc]);
        float kv = calc_dist(hv1, hv2) *
                calc_dist(nraw[k(y, x)][kc] * nraw[k(y, x)][kc],
                          (nraw[k(y - 2, x)][kc] * nraw[k(y + 2, x)][kc]));
        kv *= kv * kv * kv;
        float dv = kv * calc_dist(nraw[k(y - 3, x)][1] * nraw[k(y + 3, x)][1],
                                  nraw[k(y - 1, x)][1] * nraw[k(y + 1, x)][1]);

        float hh1 = 2 * nraw[k(y, x - 1)][1] /
                    (nraw[k(y, x - 2)][kc] + nraw[k(y, x)][kc]);
        float hh2 = 2 * nraw[k(y, x + 1)][1] /
                    (nraw[k(y, x + 2)][kc] + nraw[k(y, x)][kc]);
        float kh = calc_dist(hh1, hh2) *
                calc_dist(nraw[k(y, x)][kc] * nraw[k(y, x)][kc],
                          (nraw[k(y, x - 2)][kc] * nraw[k(y, x + 2)][kc]));
        kh *= kh * kh * kh;
        float dh = kh * calc_dist(nraw[k(y, x - 3)][1] * nraw[k(y, x + 3)][1],
                                  nraw[k(y, x - 1)][1] * nraw[k(y, x + 1)][1]);
        float e = calc_dist(dh, dv);
        char d;
        if (dh < dv) {
            if (e > Tg) {
                d = HORSH;
            } else {
                d = HOR;
            }
        } else {
            if (e > Tg) {
                d = VERSH;
            } else {
                d = VER;
            }
        }
        return d;
    }

    char get_hv_rbg(int x, int y, int hc) const {
        float hv1 = 2 * nraw[k(y - 1, x)][hc ^ 2] /
                    (nraw[k(y - 2, x)][1] + nraw[k(y, x)][1]);
        float hv2 = 2 * nraw[k(y + 1, x)][hc ^ 2] /
                    (nraw[k(y + 2, x)][1] + nraw[k(y, x)][1]);
        float kv = calc_dist(hv1, hv2) * calc_dist(nraw[k(y, x)][1] * nraw[k(y, x)][1],
                                                   (nraw[k(y - 2, x)][1] * nraw[k(y + 2, x)][1]));

        kv *= kv * kv * kv;
        float dv = kv * calc_dist(nraw[k(y - 3, x)][hc ^ 2] * nraw[k(y + 3, x)][hc ^ 2],
                                  nraw[k(y - 1, x)][hc ^ 2] * nraw[k(y + 1, x)][hc ^ 2]);

        float hh1 = 2 * nraw[k(y, x - 1)][hc] / (nraw[k(y, x - 2)][1] + nraw[k(y, x)][1]);
        float hh2 = 2 * nraw[k(y, x + 1)][hc] / (nraw[k(y, x + 2)][1] + nraw[k(y, x)][1]);
        float kh = calc_dist(hh1, hh2) * calc_dist(nraw[k(y, x)][1] * nraw[k(y, x)][1],
                                                   (nraw[k(y, x - 2)][1] * nraw[k(y, x + 2)][1]));
        kh *= kh * kh * kh;
        float dh = kh * calc_dist(nraw[k(y, x - 3)][hc] * nraw[k(y, x + 3)][hc],
                                  nraw[k(y, x - 1)][hc] * nraw[k(y, x + 1)][hc]);
        float e = calc_dist(dh, dv);
        char d;
        if (dh < dv) {
            d = e > Tg ? HORSH : HOR;
        } else {
            d = e > Tg ? VERSH : VER;
        }
        return d;
    }

    char get_diag_grb(int x, int y, int kc) const {
        float hlu = nraw[k(y - 1, x - 1)][1] / nraw[k(y - 1, x - 1)][kc];
        float hrd = nraw[k(y + 1, x + 1)][1] / nraw[k(y + 1, x + 1)][kc];
        float dlurd = calc_dist(hlu, hrd) *
                      calc_dist(nraw[k(y - 1, x - 1)][1] * nraw[k(y + 1, x + 1)][1],
                                nraw[k(y, x)][1] * nraw[k(y, x)][1]);

        float hld = nraw[k(y + 1, x - 1)][1] / nraw[k(y + 1, x - 1)][kc];
        float hru = nraw[k(y - 1, x + 1)][1] / nraw[k(y - 1, x + 1)][kc];
        float druld = calc_dist(hld, hru) *
                      calc_dist(nraw[k(y - 1, x + 1)][1] * nraw[k(y + 1, x - 1)][1],
                                nraw[k(y, x)][1] * nraw[k(y, x)][1]);
        float e = calc_dist(dlurd, druld);
        char d;
        if (druld < dlurd) {
            d = e > T ? RULDSH : RULD;
        } else {
            d = e > T ? LURDSH : LURD;
        }
        return d;
    }

    char get_diag_rbg(int x, int y, int ) const {
        float dlurd = calc_dist(nraw[k(y - 1, x - 1)][1] * nraw[k(y + 1, x + 1)][1],
                                nraw[k(y, x)][1] * nraw[k(y, x)][1]);
        float druld = calc_dist(nraw[k(y - 1, x + 1)][1] * nraw[k(y + 1, x - 1)][1],
                                nraw[k(y, x)][1] * nraw[k(y, x)][1]);
        float e = calc_dist(dlurd, druld);
        char d;
        if (druld < dlurd) {
            d = e > T ? RULDSH : RULD;
        } else {
            d = e > T ? LURDSH : LURD;
        }
        return d;
    }

    static inline float scale_over(float ec, float base) {
        float s = base * .4f;
        float o = ec - base;
        return base + sqrt(s * (o + s)) - s;
    }

    static inline float scale_under(float ec, float base) {
        float s = base * .6f;
        float o = base - ec;
        return base - sqrt(s * (o + s)) + s;
    }

    inline int COLOR(int i, int j) const {
        if (j % 2 == ((g0 + i) % 2))
            return 1;
        if (i % 2 == r0)
            return 0;
        return 2;
    }

    ~DHT();
    explicit DHT(pfs::Array2D *imgdata[]);

    void make_hv_dirs() const;
    void make_greens();
    void make_diag_dirs() const;
    void make_rb();
    void copy_to_image(pfs::Array2D *imgdata[]) const;
    void copy_to_image_median(pfs::Array2D *imgdata[]) const;
    void refine_hv_dirs(int i, int js) const;
    void refine_ihv_dirs(int i) const;
    void refine_idiag_dirs(int i) const;
    void make_hv_dline(int i) const;
    void make_diag_dline(int i) const;
    void make_gline(int i);
    void make_rbdiag(int i);
    void make_rbhv(int i);

};

DHT::DHT(pfs::Array2D *imgdata[]) {
    iwidth = imgdata[0]->getCols();
    iheight = imgdata[0]->getRows();
    g0 = first_non_zero(imgdata[1]);
    r0 = first_non_zero_row(imgdata[0]);
    nr_height = iheight + nr_topmargin * 2;
    nr_width = iwidth + nr_leftmargin * 2;
    unsigned long rsize = nr_height * nr_width;
    nraw = (float3 *) malloc(rsize  * sizeof(float3));
    ndir = (char *) calloc(rsize, 1);
    channel_maximum[0] = channel_maximum[1] = channel_maximum[2] = 0;
    channel_minimum[0] = (*imgdata[0])(0);
    channel_minimum[1] = (*imgdata[1])(0);
    channel_minimum[2] = (*imgdata[2])(0);
    for (int i = 0; i < nr_height * nr_width; ++i)
        nraw[i][0] = nraw[i][1] = nraw[i][2] = FLOOR;
    for (int i = 0; i < iheight; ++i) {
        int col_cache[24];
        for (int j = 0; j < 24; ++j) {
            int l = COLOR(i, j);
            col_cache[j] = l;
        }
        for (int j = 0; j < iwidth; ++j) {
            int l = col_cache[j % 24];
            float c = (*imgdata[l])(j, i) + FLOOR;
            if (c != 0) {
                if (channel_maximum[l] < c)
                    channel_maximum[l] = c;
                if (channel_minimum[l] > c)
                    channel_minimum[l] = c;
                nraw[k(i + nr_topmargin, j + nr_leftmargin)][l] = c;
            }
        }
    }
    int rmargin = nr_leftmargin*2+iwidth-1;
    for (int i = nr_topmargin; i < iheight + nr_topmargin; ++i) {
        for (int j = 0; j < nr_leftmargin; ++j) {
            nraw[k(i, j)][0] = nraw[k(i, nr_leftmargin * 2 - j)][0];
            nraw[k(i, j)][1] = nraw[k(i, nr_leftmargin * 2 - j)][1];
            nraw[k(i, j)][2] = nraw[k(i, nr_leftmargin * 2 - j)][2];
            nraw[k(i, rmargin - j)][0] = nraw[k(i, j + iwidth - 1)][0];
            nraw[k(i, rmargin - j)][1] = nraw[k(i, j + iwidth - 1)][1];
            nraw[k(i, rmargin - j)][2] = nraw[k(i, j + iwidth - 1)][2];
        }
    }
    rmargin = nr_topmargin*2+iheight-1;
    for (int i = 0; i < nr_topmargin; ++i) {
        for (int j = 0; j < nr_width; ++j) {
            nraw[k(i, j)][0] = nraw[k(nr_topmargin * 2 - i, j)][0];
            nraw[k(i, j)][1] = nraw[k(nr_topmargin * 2 - i, j)][1];
            nraw[k(i, j)][2] = nraw[k(nr_topmargin * 2 - i, j)][2];
            nraw[k(rmargin - i, j)][0] = nraw[k(i + iheight - 1, j)][0];
            nraw[k(rmargin - i, j)][1] = nraw[k(i + iheight - 1, j)][1];
            nraw[k(rmargin - i, j)][2] = nraw[k(i + iheight - 1, j)][2];
        }
    }
}

void DHT::make_hv_dirs() const {
    for (int i = 0; i < iheight; ++i) {
        make_hv_dline(i);
    }
    for (int i = 0; i < iheight; ++i) {
        refine_hv_dirs(i, i & 1);
    }
    for (int i = 0; i < iheight; ++i) {
        refine_hv_dirs(i, (i & 1) ^ 1);
    }
    for (int i = 0; i < iheight; ++i) {
        refine_ihv_dirs(i);
    }
}

void DHT::make_hv_dline(int i) const {
    int js = COLOR(i, 0) & 1;
    int kc = COLOR(i, js);
    for (int j = 0; j < iwidth; j++) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        char d;
        if ((j & 1) == js) {
            d = get_hv_grb(x, y, kc);
        } else {
            d = get_hv_rbg(x, y, kc);
        }
        ndir[k(y, x)] |= d;
    }
}

void DHT::refine_hv_dirs(int i, int js) const {
    for (int j = js; j < iwidth; j += 2) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        if (ndir[k(y, x)] & HVSH)
            continue;
        int nv = (ndir[k(y - 1, x)] & VER) + (ndir[k(y + 1, x)] & VER) +
                 (ndir[k(y, x - 1)] & VER) + (ndir[k(y, x + 1)] & VER);
        int nh = (ndir[k(y - 1, x)] & HOR) + (ndir[k(y + 1, x)] & HOR) +
                 (ndir[k(y, x - 1)] & HOR) + (ndir[k(y, x + 1)] & HOR);
        bool codir = (ndir[k(y, x)] & VER) ? ((ndir[k(y - 1, x)] & VER) ||
                                              (ndir[k(y + 1, x)] & VER)) : (
                             (ndir[k(y, x - 1)] & HOR) || (ndir[k(y, x + 1)] & HOR));
        nv /= VER;
        nh /= HOR;
        if ((ndir[k(y, x)] & VER) && (nh > 2 && !codir)) {
            ndir[k(y, x)] &= ~VER;
            ndir[k(y, x)] |= HOR;
        }
        if ((ndir[k(y, x)] & HOR) && (nv > 2 && !codir)) {
            ndir[k(y, x)] &= ~HOR;
            ndir[k(y, x)] |= VER;
        }
    }
}

void DHT::refine_ihv_dirs(int i) const {
    for (int j = 0; j < iwidth; j++) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        if (ndir[k(y, x)] & HVSH)
            continue;
        int nv = (ndir[k(y - 1, x)] & VER) + (ndir[k(y + 1, x)] & VER) +
                 (ndir[k(y, x - 1)] & VER) + (ndir[k(y, x + 1)] & VER);
        int nh = (ndir[k(y - 1, x)] & HOR) + (ndir[k(y + 1, x)] & HOR) +
                 (ndir[k(y, x - 1)] & HOR) + (ndir[k(y, x + 1)] & HOR);
        nv /= VER;
        nh /= HOR;
        if ((ndir[k(y, x)] & VER) && nh > 3) {
            ndir[k(y, x)] &= ~VER;
            ndir[k(y, x)] |= HOR;
        }
        if ((ndir[k(y, x)] & HOR) && nv > 3) {
            ndir[k(y, x)] &= ~HOR;
            ndir[k(y, x)] |= VER;
        }
    }
}

void DHT::make_greens() {
    for (int i = 0; i < iheight; ++i) {
        make_gline(i);
    }
}

void DHT::make_gline(int i) {
    int js = COLOR(i, 0) & 1;
    int kc = COLOR(i, js);
    for (int j = js; j < iwidth; j += 2) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        int dx, dy, dx2, dy2;
        float h1, h2;
        if (ndir[k(y, x)] & VER) {
            dx = dx2 = 0;
            dy = -1;
            dy2 = 1;
            h1 = 2 * nraw[k(y - 1, x)][1] / (nraw[k(y - 2, x)][kc] + nraw[k(y, x)][kc]);
            h2 = 2 * nraw[k(y + 1, x)][1] / (nraw[k(y + 2, x)][kc] + nraw[k(y, x)][kc]);
        } else {
            dy = dy2 = 0;
            dx = 1;
            dx2 = -1;
            h1 = 2 * nraw[k(y, x + 1)][1] / (nraw[k(y, x + 2)][kc] + nraw[k(y, x)][kc]);
            h2 = 2 * nraw[k(y, x - 1)][1] / (nraw[k(y, x - 2)][kc] + nraw[k(y, x)][kc]);
        }
        float b1 = 1 / calc_dist(nraw[k(y, x)][kc], nraw[k(y + dy * 2, x + dx * 2)][kc]);
        float b2 = 1 / calc_dist(nraw[k(y, x)][kc], nraw[k(y + dy2 * 2, x + dx2 * 2)][kc]);
        b1 *= b1;
        b2 *= b2;
        float eg = nraw[k(y, x)][kc] * (b1 * h1 + b2 * h2) / (b1 + b2);
        float min, max;
        min = MIN(nraw[k(y + dy, x + dx)][1], nraw[k(y + dy2, x + dx2)][1]);
        max = MAX(nraw[k(y + dy, x + dx)][1], nraw[k(y + dy2, x + dx2)][1]);
        min /= 1.2f;
        max *= 1.2f;
        if (eg < min)
            eg = scale_under(eg, min);
        else if (eg > max)
            eg = scale_over(eg, max);
        if (eg > channel_maximum[1])
            eg = channel_maximum[1];
        else if (eg < channel_minimum[1])
            eg = channel_minimum[1];
        nraw[k(y, x)][1] = eg;
    }
}

void DHT::make_diag_dirs() const {
    for (int i = 0; i < iheight; ++i) {
        make_diag_dline(i);
    }
    for (int i = 0; i < iheight; ++i) {
        refine_idiag_dirs(i);
    }
}

void DHT::make_diag_dline(int i) const {
    int js = COLOR(i, 0) & 1;
    int kc = COLOR(i, js);
    for (int j = 0; j < iwidth; j++) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        char d;
        if ((j & 1) == js) {
            d = get_diag_grb(x, y, kc);
        } else {
            d = get_diag_rbg(x, y, kc);
        }
        ndir[k(y, x)] |= d;
    }
}

void DHT::refine_idiag_dirs(int i) const {
    for (int j = 0; j < iwidth; j++) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        if (ndir[k(y, x)] & DIASH)
            continue;
        int nv = (ndir[k(y - 1, x)] & LURD) + (ndir[k(y + 1, x)] & LURD) +
                 (ndir[k(y, x - 1)] & LURD) + (ndir[k(y, x + 1)] & LURD) +
                 (ndir[k(y - 1, x - 1)] & LURD) + (ndir[k(y - 1, x + 1)] & LURD) +
                 (ndir[k(y + 1, x - 1)] & LURD) + (ndir[k(y + 1, x + 1)] & LURD);
        int nh = (ndir[k(y - 1, x)] & RULD) + (ndir[k(y + 1, x)] & RULD) +
                 (ndir[k(y, x - 1)] & RULD) + (ndir[k(y, x + 1)] & RULD) +
                 (ndir[k(y - 1, x - 1)] & RULD) + (ndir[k(y - 1, x + 1)] & RULD) +
                 (ndir[k(y + 1, x - 1)] & RULD) + (ndir[k(y + 1, x + 1)] & RULD);
        nv /= LURD;
        nh /= RULD;
        if ((ndir[k(y, x)] & LURD) && nh > 7) {
            ndir[k(y, x)] &= ~LURD;
            ndir[k(y, x)] |= RULD;
        }
        if ((ndir[k(y, x)] & RULD) && nv > 7) {
            ndir[k(y, x)] &= ~RULD;
            ndir[k(y, x)] |= LURD;
        }
    }
}

void DHT::make_rb() {
    for (int i = 0; i < iheight; ++i) {
        make_rbdiag(i);
    }
    for (int i = 0; i < iheight; ++i) {
        make_rbhv(i);
    }
}

void DHT::make_rbdiag(int i) {
    int js = COLOR(i, 0) & 1;
    int uc = COLOR(i, js);
    int cl = uc ^ 2;

    for (int j = js; j < iwidth; j += 2) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        int dx, dy, dx2, dy2;
        if (ndir[k(y, x)] & LURD) {
            dx = -1;
            dx2 = 1;
            dy = -1;
            dy2 = 1;
        } else {
            dx = -1;
            dx2 = 1;
            dy = 1;
            dy2 = -1;
        }
        float g1 = 1 / calc_dist(nraw[k(y, x)][1], nraw[k(y + dy, x + dx)][1]);
        float g2 = 1 / calc_dist(nraw[k(y, x)][1], nraw[k(y + dy2, x + dx2)][1]);
        g1 *= g1 * g1;
        g2 *= g2 * g2;

        float eg;
        eg = nraw[k(y, x)][1] * (g1 * nraw[k(y + dy, x + dx)][cl] / nraw[k(y + dy, x + dx)][1] +
                                 g2 * nraw[k(y + dy2, x + dx2)][cl] /
                                 nraw[k(y + dy2, x + dx2)][1]) / (g1 + g2);
        float min, max;
        min = MIN(nraw[k(y + dy, x + dx)][cl], nraw[k(y + dy2, x + dx2)][cl]);
        max = MAX(nraw[k(y + dy, x + dx)][cl], nraw[k(y + dy2, x + dx2)][cl]);
        min /= 1.2f;
        max *= 1.2f;
        if (eg < min)
            eg = scale_under(eg, min);
        else if (eg > max)
            eg = scale_over(eg, max);
        if (eg > channel_maximum[cl])
            eg = channel_maximum[cl];
        else if (eg < channel_minimum[cl])
            eg = channel_minimum[cl];
        nraw[k(y, x)][cl] = eg;
    }
}

void DHT::make_rbhv(int i) {
    int js = (COLOR(i, 0) & 1) ^ 1;
    for (int j = js; j < iwidth; j += 2) {
        int x = j + nr_leftmargin;
        int y = i + nr_topmargin;
        int dx, dy, dx2, dy2;
        if (ndir[k(y, x)] & VER) {
            dx = dx2 = 0;
            dy = -1;
            dy2 = 1;
        } else {
            dy = dy2 = 0;
            dx = 1;
            dx2 = -1;
        }
        float g1 = 1 / calc_dist(nraw[k(y, x)][1], nraw[k(y + dy, x + dx)][1]);
        float g2 = 1 / calc_dist(nraw[k(y, x)][1], nraw[k(y + dy2, x + dx2)][1]);
        g1 *= g1;
        g2 *= g2;
        float eg_r, eg_b;
        eg_r = nraw[k(y, x)][1] *
               (g1 * nraw[k(y + dy, x + dx)][0] / nraw[k(y + dy, x + dx)][1] +
                g2 * nraw[k(y + dy2, x + dx2)][0] / nraw[k(y + dy2, x + dx2)][1]) / (g1 + g2);
        eg_b = nraw[k(y, x)][1] *
               (g1 * nraw[k(y + dy, x + dx)][2] / nraw[k(y + dy, x + dx)][1] +
                g2 * nraw[k(y + dy2, x + dx2)][2] / nraw[k(y + dy2, x + dx2)][1]) / (g1 + g2);
        float min_r, max_r;
        min_r = MIN(nraw[k(y + dy, x + dx)][0], nraw[k(y + dy2, x + dx2)][0]);
        max_r = MAX(nraw[k(y + dy, x + dx)][0], nraw[k(y + dy2, x + dx2)][0]);
        float min_b, max_b;
        min_b = MIN(nraw[k(y + dy, x + dx)][2], nraw[k(y + dy2, x + dx2)][2]);
        max_b = MAX(nraw[k(y + dy, x + dx)][2], nraw[k(y + dy2, x + dx2)][2]);
        min_r /= 1.2f;
        max_r *= 1.2f;
        min_b /= 1.2f;
        max_b *= 1.2f;

        if (eg_r < min_r)
            eg_r = scale_under(eg_r, min_r);
        else if (eg_r > max_r)
            eg_r = scale_over(eg_r, max_r);
        if (eg_b < min_b)
            eg_b = scale_under(eg_b, min_b);
        else if (eg_b > max_b)
            eg_b = scale_over(eg_b, max_b);

        if (eg_r > channel_maximum[0])
            eg_r = channel_maximum[0];
        else if (eg_r < channel_minimum[0])
            eg_r = channel_minimum[0];
        if (eg_b > channel_maximum[2])
            eg_b = channel_maximum[2];
        else if (eg_b < channel_minimum[2])
            eg_b = channel_minimum[2];
        nraw[k(y, x)][0] = eg_r;
        nraw[k(y, x)][2] = eg_b;
    }
}

void DHT::copy_to_image_median(pfs::Array2D *imgdata[]) const {
    unsigned long neighbors[9];
    unsigned long pidx;
    std::fill(neighbors, neighbors + 9, 0.0);
    float nvals[9];

    for (int i = 0; i < iheight; ++i)
        for (int j = 0; j < iwidth; ++j) {
            pidx = k(i + nr_topmargin, j + nr_leftmargin);
            for (int bi = -1; bi < 2; bi++)
                for (int bj = -1; bj < 2; bj++) {
                    neighbors[(bi + 1) * 3 + bj + 1] = k(i + bi + nr_topmargin, j + bj + nr_leftmargin);
                }
            for (int cc = 0; cc < 3; cc++) {
                for (int m = 0; m < 9; m++){
                    nvals[m] = nraw[neighbors[m]][cc];
                }
                std::sort(nvals, nvals + 9);
                if (nraw[pidx][cc] < nvals[2])
                    (*imgdata[cc])(j, i) = nvals[2] - FLOOR;
                else if (nraw[pidx][cc] > nvals[6])
                    (*imgdata[cc])(j, i) = nvals[6] - FLOOR;
                else
                    (*imgdata[cc])(j, i) = nraw[pidx][cc] - FLOOR;
            }

        }
}
void DHT::copy_to_image(pfs::Array2D *imgdata[]) const {
    unsigned long pidx;
    for (int i = 0; i < iheight; ++i)
        for (int j = 0; j < iwidth; ++j) {
            pidx = k(i + nr_topmargin, j + nr_leftmargin);
            for (int cc = 0; cc < 3; cc++)
                (*imgdata[cc])(j, i) = nraw[pidx][cc] - FLOOR;
        }
}

DHT::~DHT() {
    free(nraw);
    free(ndir);
}

void dht_interpolate(pfs::Array2D *imgdata[], const bool median) {
    DHT dht(imgdata);
    dht.make_hv_dirs();
    dht.make_greens();
    dht.make_diag_dirs();
    dht.make_rb();
    if (median) {
        dht.copy_to_image_median(imgdata);
    } else {
        dht.copy_to_image(imgdata);
    }

}
