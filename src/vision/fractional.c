/* Axis-aligned desktop lattice recognizer. Native C99 helper linked by Zig.
 * Port of the connected-component, lattice fitting and sprite matching ideas
 * from the working screenshot recognizer. No HWND, network or process memory. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "../assets/fractional_assets.h"

#define LEN(x) (sizeof(x) / sizeof((x)[0]))
#define MAXP 5000
#define NC 1200
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

typedef struct { const uint32_t *p; int x, y, w, h, stride; } Image;
typedef struct { double x, y, sx, sy, ax, ay, fx, fy; int w, h, theme, mode; } Geo;
typedef struct { int clue, flag; uint64_t hash; double err, margin; } Cell;
typedef struct { int remaining[4], blank, width; } Counter;
typedef struct { int components, groups, grid, flags, led, face, board; double best_error; } Stats;

static uint32_t at(const Image *im, int x, int y) {
    if (x < im->x || y < im->y || x >= im->x + im->w || y >= im->y + im->h)
        return 0x1000000;
    return im->p[(size_t)(y - im->y) * im->stride + x - im->x] & 0xffffff;
}

static int inside(const Image *im, double x, double y, double w, double h) {
    return x >= im->x - .15 && y >= im->y - .15 &&
           x + w <= im->x + im->w + .15 && y + h <= im->y + im->h + .15;
}

static void sample(const Image *im, double x, double y, double sx, double sy,
                   int w, int h, unsigned char *out, int filt) {
    // The overwhelmingly common desktop path is nearest-neighbour. Compute
    // the fractional lattice once per axis and avoid floor/bounds checks per pixel.
    if (!filt && w <= 24 && h <= 24) {
        int xs[24], ys[24], valid = 1;
        for (int i = 0; i < w; i++) {
            xs[i] = (int)floor(x + (i + .5) * sx) - im->x;
            if (xs[i] < 0 || xs[i] >= im->w) valid = 0;
        }
        for (int j = 0; j < h; j++) {
            ys[j] = (int)floor(y + (j + .5) * sy) - im->y;
            if (ys[j] < 0 || ys[j] >= im->h) valid = 0;
        }
        if (valid) {
            for (int j = 0; j < h; j++) {
                const uint32_t *row = im->p + (size_t)ys[j] * im->stride;
                for (int i = 0; i < w; i++) {
                    uint32_t p = row[xs[i]];
                    *out++ = p >> 16;
                    *out++ = p >> 8;
                    *out++ = p;
                }
            }
            return;
        }
    }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        double a = x + (i + .5) * sx, b = y + (j + .5) * sy;
        int q = (j * w + i) * 3;
        if (!filt) {
            uint32_t p = at(im, (int)floor(a), (int)floor(b));
            out[q] = p >> 16; out[q + 1] = p >> 8; out[q + 2] = p;
        } else {
            a -= .5; b -= .5;
            int ix = (int)floor(a), iy = (int)floor(b);
            double u = a - ix, v = b - iy;
            uint32_t p[4] = { at(im, ix, iy), at(im, ix + 1, iy), at(im, ix, iy + 1), at(im, ix + 1, iy + 1) };
            for (int c = 0; c < 3; c++) {
                int s = 16 - c * 8;
                double z = ((p[0] >> s) & 255) * (1 - u) * (1 - v) +
                           ((p[1] >> s) & 255) * u * (1 - v) +
                           ((p[2] >> s) & 255) * (1 - u) * v +
                           ((p[3] >> s) & 255) * u * v;
                out[q + c] = (unsigned char)(z + .5);
            }
        }
    }
}

static double sad(const unsigned char *p, const unsigned char *q, int n) {
    unsigned s = 0;
    for (int i = 0; i < n; i++) s += abs((int)p[i] - q[i]);
    return (double)s / n;
}

static double tile_score(const Image *im, double x, double y, double sx, double sy, int k) {
    unsigned char p[768];
    sample(im, x, y, sx / 16, sy / 16, 16, 16, p, 0);
    double e = sad(p, tiles_data + tiles_meta[k].offset, 768);
    if (e > 0) {
        sample(im, x, y, sx / 16, sy / 16, 16, 16, p, 1);
        e = MIN(e, sad(p, tiles_data + tiles_meta[k].offset, 768));
    }
    return e;
}

static int flag_index(int theme, int mode, int f) {
    for (int k = 0; k < (int)LEN(tiles_meta); k++)
        if (tiles_meta[k].theme == theme &&
            (tiles_meta[k].mode == 2 || tiles_meta[k].mode == mode) &&
            tiles_meta[k].clue == -101 && tiles_meta[k].flag == f)
            return k;
    return -1;
}

uint64_t cw_fractional_hash(const Image *im, const Geo *g, int i) {
    double x = g->x + (i % g->w) * g->sx, y = g->y + (i / g->w) * g->sy;
    if (!inside(im, x, y, g->sx, g->sy)) return 0;
    unsigned char p[768];
    sample(im, x, y, g->sx / 16, g->sy / 16, 16, 16, p, 0);
    uint64_t hash = 14695981039346656037ULL;
    for (int k = 0; k < 768; k++) hash = (hash ^ p[k]) * 1099511628211ULL;
    return hash;
}

int cw_fractional_cell(const Image *im, const Geo *g, int i, Cell *out) {
    double x = g->x + (i % g->w) * g->sx, y = g->y + (i / g->w) * g->sy;
    if (!inside(im, x, y, g->sx, g->sy)) return 0;
    unsigned char p[768], q[768];
    sample(im, x, y, g->sx / 16, g->sy / 16, 16, 16, p, 0);
    uint64_t hash = 14695981039346656037ULL;
    for (int k = 0; k < 768; k++) hash = (hash ^ p[k]) * 1099511628211ULL;
    double best = 1e9, second = 1e9;
    int win = -1;

    // Exact byte match first; then nearest-neighbour and bilinear samples.
    for (int k = 0; k < (int)LEN(tiles_meta); k++) {
        if (tiles_meta[k].theme != g->theme ||
            (tiles_meta[k].mode != 2 && tiles_meta[k].mode != g->mode)) continue;
        if (!memcmp(p, tiles_data + tiles_meta[k].offset, 768)) {
            out->err = 0; out->margin = 1; out->hash = hash;
            out->clue = tiles_meta[k].clue; out->flag = tiles_meta[k].flag;
            return 1;
        }
    }
    sample(im, x, y, g->sx / 16, g->sy / 16, 16, 16, q, 1);
    for (int k = 0; k < (int)LEN(tiles_meta); k++) {
        if (tiles_meta[k].theme != g->theme ||
            (tiles_meta[k].mode != 2 && tiles_meta[k].mode != g->mode)) continue;
        const unsigned char *a = tiles_data + tiles_meta[k].offset;
        double e = MIN(sad(p, a, 768), sad(q, a, 768));
        int same = win >= 0 && tiles_meta[win].clue == tiles_meta[k].clue &&
                   tiles_meta[win].flag == tiles_meta[k].flag;
        if (e < best) {
            if (!same) second = best;
            best = e; win = k;
        } else if (!same && e < second) second = e;
    }
    if (win < 0) return 0;
    out->err = best; out->margin = second - best; out->hash = hash;
    out->clue = tiles_meta[win].clue; out->flag = tiles_meta[win].flag;
    return best <= 13 && second - best >= .60;
}

static double face_score(const Image *im, const Geo *g, int *state, double *margin) {
    *state = -1; *margin = 0;
    double sx = g->sx / 16, sy = g->sy / 16;
    if (!inside(im, g->fx, g->fy, 24 * sx, 24 * sy)) return 1e9;
    unsigned char p[1728], q[1728];
    sample(im, g->fx, g->fy, sx, sy, 24, 24, p, 0);
    for (int k = 0; k < (int)LEN(faces_meta); k++) {
        if (faces_meta[k].theme == g->theme &&
            !memcmp(p, faces_data + faces_meta[k].offset, 1728)) {
            *state = faces_meta[k].state; *margin = 1; return 0;
        }
    }
    sample(im, g->fx, g->fy, sx, sy, 24, 24, q, 1);
    double best = 1e9, second = 1e9;
    int win = -1;
    for (int k = 0; k < (int)LEN(faces_meta); k++) {
        if (faces_meta[k].theme != g->theme) continue;
        const unsigned char *a = faces_data + faces_meta[k].offset;
        double e = MIN(sad(p, a, 1728), sad(q, a, 1728));
        if (e < best) { second = best; best = e; win = faces_meta[k].state; }
        else if (e < second) second = e;
    }
    *state = win; *margin = second - best; return best;
}

int cw_fractional_face(const Image *im, const Geo *g) {
    int st = -1;
    double m;
    double e = face_score(im, g, &st, &m);
    return e <= 12 && m >= .7 ? st : -1;
}

/* LED red-channel atlas matching, including dark all-blank counters before first click. */
static int glyph(const Image *im, double x, double y, double sx, double sy, int theme, double *err) {
    if (!inside(im, x, y, 13 * sx, 23 * sy)) return -1;
    unsigned char p[897], q[897];
    sample(im, x, y, sx, sy, 13, 23, p, 0);
    int exact = -1;
    for (int k = 0; k < (int)LEN(leds_meta); k++) {
        if (leds_meta[k].theme != theme) continue;
        const unsigned char *a = led_data + leds_meta[k].offset;
        int j = 0;
        for (; j < 299 && p[j * 3] == a[j]; j++);
        if (j == 299) {
            if (exact >= 0) { exact = -1; break; }
            exact = leds_meta[k].value;
        }
    }
    if (exact >= 0) { *err = 0; return exact; }
    sample(im, x, y, sx, sy, 13, 23, q, 1);
    double best = 1e9, second = 1e9;
    int win = -1;
    for (int k = 0; k < (int)LEN(leds_meta); k++) {
        if (leds_meta[k].theme != theme) continue;
        const unsigned char *a = led_data + leds_meta[k].offset;
        int e = 0, f = 0;
        for (int j = 0; j < 299; j++) {
            e += abs((int)p[j * 3] - a[j]);
            f += abs((int)q[j * 3] - a[j]);
        }
        double z = MIN(e, f) / 299.;
        if (z < best) { second = best; best = z; win = leds_meta[k].value; }
        else if (z < second) second = z;
    }
    *err = best;
    return best <= 17 && second - best >= .65 ? win : -1;
}

static int parse_row(const Image *im, const Geo *g, int t, double dx, double dy,
                     int *val, int *blank, int *wide, double *score) {
    double sx = g->sx / 16, sy = g->sy / 16;
    double x = g->ax + 17 * sx + dx, y = g->ay + (28 * t - 3.5) * sy + dy;
    int chars[5], n = t < 2 ? 4 : 3;
    double sum = 0, e;
    int unit = 0;
    for (int j = 0; j < n; j++) {
        chars[j] = glyph(im, x + 13 * j * sx, y, sx, sy, g->theme, &e);
        if (chars[j] < 0) return 0;
        sum += e;
    }
    if (t >= 2) {
        unit = glyph(im, x + 13 * n * sx, y, sx, sy, g->theme, &e);
        if (unit >= '0' && unit <= '9') {
            chars[n++] = unit; sum += e;
            unit = glyph(im, x + 13 * n * sx, y, sx, sy, g->theme, &e);
            *wide = 1;
        }
        if (unit != '_' && unit != (g->mode ? 'j' : 'i')) return 0;
        sum += e;
    }
    if (t < 2 && chars[0] == '-') {
        int ch = glyph(im, x + 13 * 4 * sx, y, sx, sy, g->theme, &e);
        if (ch >= '0' && ch <= '9' && e < 8) { chars[n++] = ch; *wide = 1; sum += e; }
    }
    if (chars[0] == '_') {
        for (int j = 0; j < n; j++) if (chars[j] != '_') return 0;
        if (t >= 2 && unit != '_') return 0;
        *blank = 1; *val = 0;
    } else {
        if (t >= 2 && unit == '_') return 0;
        int neg = chars[0] == '-', v = 0;
        for (int j = neg; j < n; j++) {
            if (chars[j] < '0' || chars[j] > '9') return 0;
            v = v * 10 + chars[j] - '0';
        }
        if (neg) v = -v;
        *val = (t % 2) ? -v : v;
        *blank = 0;
    }
    *score = sum / (n + (t >= 2));
    return 1;
}

int cw_fractional_counters(const Image *im, const Geo *g, Counter *out) {
    int blanks = 0, wide = 0;
    double sx = g->sx / 16, sy = g->sy / 16;
    for (int t = 0; t < 4; t++) {
        int fi = flag_index(g->theme, g->mode, t + 1);
        if (fi < 0 ||
            !inside(im, g->ax, g->ay + t * 28 * sy, g->sx, g->sy) ||
            tile_score(im, g->ax, g->ay + t * 28 * sy, g->sx, g->sy, fi) > 13)
            return 0;
        double best = 1e9;
        int bv = 0, bb = 0, bw = 0;
        int v0, b0, w0 = 0;
        double e0;
        if (parse_row(im, g, t, 0, 0, &v0, &b0, &w0, &e0) && e0 < .25) {
            out->remaining[t] = v0;
            blanks += b0;
            wide |= w0;
            continue;
        }
        for (int iy = -2; iy <= 2; iy++) for (int ix = -2; ix <= 2; ix++) {
            int v, b, w = 0;
            double sc;
            if (parse_row(im, g, t, ix * .4 * sx, iy * .4 * sy, &v, &b, &w, &sc)) {
                sc += .1 * (abs(ix) + abs(iy));
                if (sc < best) { best = sc; bv = v; bb = b; bw = w; }
            }
        }
        if (best > 15) return 0;
        out->remaining[t] = bv;
        blanks += bb;
        wide |= bw;
    }
    if (blanks != 0 && blanks != 4) return 0;
    out->blank = blanks == 4;
    out->width = (int)ceil((wide ? 85 : 72) * sx);
    return 1;
}

typedef struct { double x, y, w, h; int seen, i, j; } Point;
typedef struct { double x, y, sx, sy, quality; int w, h, n, theme; } Candidate;

static int compare_candidate(const void *a, const void *b) {
    double x = ((const Candidate *)a)->quality, y = ((const Candidate *)b)->quality;
    return x > y ? -1 : x < y ? 1 : 0;
}

static int isgray(uint32_t p, int level) {
    return p <= 0xffffff &&
           abs((int)((p >> 16) & 255) - level) <= 4 &&
           abs((int)((p >> 8) & 255) - level) <= 4 &&
           abs((int)(p & 255) - level) <= 4;
}

static int components(const Image *im, int step, int level, Point *pts) {
    int w = (im->w + step - 1) / step, h = (im->h + step - 1) / step;
    size_t n = (size_t)w * h;
    uint8_t *mask = malloc(n);
    int *q = malloc(n * sizeof(int));
    if (!mask || !q) { free(mask); free(q); return 0; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        mask[y * w + x] = isgray(at(im, im->x + x * step, im->y + y * step), level);
    int count = 0;
    for (int p = 0; p < (int)n; p++) {
        if (!mask[p]) continue;
        int head = 0, tail = 1, x0 = p % w, x1 = x0, y0 = p / w, y1 = y0;
        q[0] = p; mask[p] = 0;
        while (head < tail) {
            int k = q[head++], x = k % w, y = k / w;
            x0 = MIN(x0, x); x1 = MAX(x1, x);
            y0 = MIN(y0, y); y1 = MAX(y1, y);
            int nb[4] = { x ? k - 1 : -1, x + 1 < w ? k + 1 : -1,
                          y ? k - w : -1, y + 1 < h ? k + w : -1 };
            for (int j = 0; j < 4; j++) {
                int z = nb[j];
                if (z >= 0 && mask[z]) { mask[z] = 0; q[tail++] = z; }
            }
        }
        int sx = (x1 - x0 + 1) * step, sy = (y1 - y0 + 1) * step;
        if (sx < 5 || sy < 5 || sx > 220 || sy > 220 ||
            sx < .58 * sy || sy < .58 * sx || tail * step * step < .38 * sx * sy)
            continue;
        if (count >= MAXP) { count = 0; break; }
        pts[count++] = (Point){ im->x + (x0 + x1) * step * .5 + .5,
                                im->y + (y0 + y1) * step * .5 + .5,
                                sx, sy, 0, 0, 0 };
    }
    free(mask); free(q);
    return count;
}

static int make_candidates(Point *p, int n, int theme, Candidate *out, int capacity) {
    int queue[MAXP], found = 0;
    for (int seed = 0; seed < n; seed++) {
        if (p[seed].seen) continue;
        int head = 0, tail = 1;
        p[seed].seen = 1;
        p[seed].i = p[seed].j = 0;
        queue[0] = seed;
        int i0 = 0, i1 = 0, j0 = 0, j1 = 0;
        while (head < tail) {
            Point a = p[queue[head++]];
            for (int d = 0; d < 4; d++) {
                int di = (d == 0) - (d == 1), dj = (d == 2) - (d == 3);
                int ii = a.i + di, jj = a.j + dj, occupied = 0;
                for (int k = 0; k < tail; k++)
                    if (p[queue[k]].i == ii && p[queue[k]].j == jj) { occupied = 1; break; }
                if (occupied) continue;
                double best = 1e9;
                int win = -1;
                for (int k = 0; k < n; k++) {
                    Point b = p[k];
                    if (b.seen || b.w > a.w * 1.55 || a.w > b.w * 1.55 ||
                        b.h > a.h * 1.55 || a.h > b.h * 1.55) continue;
                    double dx = b.x - a.x, dy = b.y - a.y,
                           along = di ? dx * di : dy * dj,
                           cross = di ? dy : dx,
                           sz = di ? (a.w + b.w) / 2 : (a.h + b.h) / 2;
                    if (along < .85 * sz || along > 1.55 * sz || fabs(cross) > .32 * along) continue;
                    double e = fabs(along / sz - 1.24) + fabs(cross / along);
                    if (e < best) { best = e; win = k; }
                }
                if (win >= 0) {
                    p[win].seen = 1; p[win].i = ii; p[win].j = jj;
                    queue[tail++] = win;
                    i0 = MIN(i0, ii); i1 = MAX(i1, ii);
                    j0 = MIN(j0, jj); j1 = MAX(j1, jj);
                }
            }
        }
        int w = i1 - i0 + 1, h = j1 - j0 + 1;
        if (tail < 12 || w < 3 || h < 3 || w > 40 || h > 30 || tail < .35 * w * h) continue;
        double si = 0, sj = 0, sx = 0, sy = 0, sii = 0, sjj = 0, six = 0, sjy = 0;
        for (int k = 0; k < tail; k++) {
            Point a = p[queue[k]];
            si += a.i; sj += a.j; sx += a.x; sy += a.y;
            sii += a.i * a.i; sjj += a.j * a.j;
            six += a.i * a.x; sjy += a.j * a.y;
        }
        double dx = (six - si * sx / tail) / (sii - si * si / tail),
               dy = (sjy - sj * sy / tail) / (sjj - sj * sj / tail);
        if (dx < 7 || dy < 7 || dx > 220 || dy > 220 || dx < .85 * dy || dy < .85 * dx) continue;
        double x = (sx - si * dx) / tail, y = (sy - sj * dy) / tail, err = 0;
        for (int k = 0; k < tail; k++) {
            Point a = p[queue[k]];
            err += hypot(a.x - x - a.i * dx, a.y - y - a.j * dy);
        }
        err /= tail * MIN(dx, dy);
        if (err > .17) continue;
        if (found < capacity)
            out[found++] = (Candidate){ x + (i0 - .5) * dx, y + (j0 - .5) * dy,
                                        dx, dy, tail / (1 + err * 10), w, h, tail, theme };
    }
    return found;
}

static double contrast(const Image *im, double x, double y, int axis, double step) {
    double lo = 255, hi = 0;
    for (int k = -3; k <= 3; k++) {
        uint32_t p = at(im, (int)floor(x + (axis ? 0 : k * step)),
                        (int)floor(y + (axis ? k * step : 0)));
        if (p > 0xffffff) return 0;
        double v = ((p >> 16 & 255) + (p >> 8 & 255) + (p & 255)) / 3.;
        lo = MIN(lo, v); hi = MAX(hi, v);
    }
    return hi - lo;
}

static int line_good(const Image *im, Geo g, int dir) {
    int n = (dir < 2) ? g.h : g.w;
    double sum = 0, seam = 0;
    int ok = 0;
    if (dir == 0) { g.x -= g.sx; g.w = 1; }
    else if (dir == 1) { g.x += g.w * g.sx; g.w = 1; }
    else if (dir == 2) { g.y -= g.sy; g.h = 1; }
    else { g.y += g.h * g.sy; g.h = 1; }
    for (int k = 0; k < n; k++) {
        Cell c;
        int ret = cw_fractional_cell(im, &g, k, &c);
        if (ret) { ok++; sum += c.err; }
        if (k + 1 < n) {
            for (int s = -1; s <= 1; s++)
                seam += dir < 2
                    ? contrast(im, g.x + g.sx * (.5 + .22 * s), g.y + (k + 1) * g.sy, 1, g.sy * .037)
                    : contrast(im, g.x + (k + 1) * g.sx, g.y + g.sy * (.5 + .22 * s), 0, g.sx * .037);
        }
    }
    return ok == n && sum / n < 10 && n > 1 && seam / (3 * (n - 1)) > 20;
}

static void expand(const Image *im, Geo *g) {
    for (int z = 0; z < 5; z++) {
        int change = 0;
        for (int d = 0; d < 4; d++) {
            if ((d < 2 && g->w >= 40) || (d >= 2 && g->h >= 30)) continue;
            if (!line_good(im, *g, d)) continue;
            if (d == 0) { g->x -= g->sx; g->w++; }
            if (d == 1) g->w++;
            if (d == 2) { g->y -= g->sy; g->h++; }
            if (d == 3) g->h++;
            change = 1;
        }
        if (!change) break;
    }
}

static int header(const Image *im, Geo *g, Counter *ct, Stats *stats) {
    double sx = g->sx / 16, sy = g->sy / 16,
           bw = g->w * 16 + 6, inner = MAX(bw, 174),
           off = floor((inner - bw) / 2),
           ax = g->x + (3 - off) * sx, ay = g->y - 119 * sy;
    double best = 1e9;
    Geo win = *g;
    int good = 0;
    for (int mode = 0; mode < 2; mode++) {
        Geo a = *g;
        a.mode = mode;
        for (int iy = -2; iy <= 2; iy++) for (int ix = -2; ix <= 2; ix++) {
            a.ax = ax + ix * .5 * sx;
            a.ay = ay + iy * .5 * sy;
            double score = 0;
            for (int t = 0; t < 4; t++) {
                int fi = flag_index(a.theme, mode, t + 1);
                if (fi < 0 || !inside(im, a.ax, a.ay + t * 28 * sy, a.sx, a.sy)) {
                    score = 1e9; break;
                }
                double e = tile_score(im, a.ax, a.ay + t * 28 * sy, a.sx, a.sy, fi);
                if (e > 13) { score = 1e9; break; }
                score += e;
            }
            if (score < best) { best = score; win = a; good = 1; }
        }
    }
    if (!good) return 0;
    stats->flags++;
    *g = win;
    if (!cw_fractional_counters(im, g, ct)) return 0;
    stats->led++;
    double hx = g->x - (3 + off) * sx,
           fx = hx + MIN(MAX(inner / 2 - 12, 82), inner - 88) * sx,
           fy = g->y - 81 * sy;
    double be = 1e9;
    Geo fg = *g;
    for (int ix = 0; ix < 3; ix++) for (int iy = 0; iy < 3; iy++)
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
            Geo q = *g;
            q.fx = fx + (ix == 0 ? -2 : ix == 1 ? -2 * sx : 0) + dx;
            q.fy = fy + (iy == 0 ? -2 : iy == 1 ? -2 * sy : 0) + dy;
            int state;
            double margin;
            double e = face_score(im, &q, &state, &margin);
            if (e < be && margin >= .7) { be = e; fg = q; }
            if (be < .01) goto face_done;
        }
face_done:
    if (be > 12) return 0;
    stats->face++;
    *g = fg;
    return 1;
}

static int attempt(const Image *im, Candidate c, Geo *g, Cell *cells, Counter *ct, Stats *stats) {
    /* Lattice center bias from revealed tiles is corrected by testing small
     * origin shifts. Optimize average sprite error on a sparse sample first. */
    Geo best = {0};
    double be = 1e9;
    for (int iy = -2; iy <= 2; iy++) for (int ix = -2; ix <= 2; ix++) {
        Geo a = { .x = c.x + ix * c.sx / 32, .y = c.y + iy * c.sy / 32,
                  .sx = c.sx, .sy = c.sy, .w = c.w, .h = c.h, .theme = c.theme };
        for (int mode = 0; mode < 2; mode++) {
            a.mode = mode;
            double score = 0;
            int nn = 0;
            for (int i = 0; i < a.w * a.h; i += MAX(1, a.w * a.h / 24)) {
                Cell q = {0};
                if (!cw_fractional_cell(im, &a, i, &q)) score += 30;
                else score += q.err;
                nn++;
            }
            score /= nn;
            if (score < be) { be = score; best = a; }
        }
    }
    if (be > 12) return 0;
    stats->grid++;
    expand(im, &best);
    if (best.w < 5 || best.h < 5) return 0;
    if (!header(im, &best, ct, stats)) return 0;
    int flags[4] = {0}, unopened = 0;
    double error = 0;
    for (int i = 0; i < best.w * best.h; i++) {
        if (!cw_fractional_cell(im, &best, i, &cells[i])) {
            stats->best_error = cells[i].err;
            return 0;
        }
        error += cells[i].err;
        if (cells[i].clue == -101) {
            unopened++;
            if (cells[i].flag > 0 && cells[i].flag <= 4) flags[cells[i].flag - 1]++;
        }
    }
    stats->best_error = error / (best.w * best.h);
    int state = cw_fractional_face(im, &best);
    if (state != 2 && state != 3) {
        if (ct->blank && unopened != best.w * best.h) return 0;
        if (!ct->blank) {
            int sum = 0;
            for (int i = 0; i < 4; i++) {
                int count = ct->remaining[i] + flags[i];
                if (count < 0) return 0;
                sum += count;
            }
            if (sum < 1 || sum > unopened) return 0;
        }
    }
    stats->board++;
    *g = best;
    return 1;
}

/* Monochrome atlas has a connected dark grid rather than gray cell interiors.
 * Use its bounding rectangle, then resolve the cell count by atlas evidence. */
static int dark_grid(const Image *im, Geo *g, Cell *cells, Counter *ct, Stats *stats) {
    int w = im->w, h = im->h;
    size_t n = (size_t)w * h;
    uint8_t *mask = malloc(n);
    int *q = malloc(n * sizeof(int));
    if (!mask || !q) { free(mask); free(q); return 0; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint32_t p = at(im, im->x + x, im->y + y);
        mask[y * w + x] = ((p >> 16) & 255) < 40 && ((p >> 8) & 255) < 40 && (p & 255) < 40;
    }
    Candidate boxes[24];
    int nb = 0;
    for (int p = 0; p < (int)n; p++) {
        if (!mask[p]) continue;
        int head = 0, tail = 1, x0 = p % w, x1 = x0, y0 = p / w, y1 = y0;
        q[0] = p; mask[p] = 0;
        while (head < tail) {
            int k = q[head++], x = k % w, y = k / w;
            x0 = MIN(x0, x); x1 = MAX(x1, x);
            y0 = MIN(y0, y); y1 = MAX(y1, y);
            int nn[4] = { x ? k - 1 : -1, x + 1 < w ? k + 1 : -1,
                          y ? k - w : -1, y + 1 < h ? k + w : -1 };
            for (int j = 0; j < 4; j++) {
                int z = nn[j];
                if (z >= 0 && mask[z]) { mask[z] = 0; q[tail++] = z; }
            }
        }
        int dx = x1 - x0 + 1, dy = y1 - y0 + 1;
        double area = (double)dx * dy, fill = tail / area;
        if (dx < 35 || dy < 35 || dx > 8 * dy || dy > 6 * dx ||
            fill < .035 || fill > .9) continue;
        Candidate c = { im->x + x0, im->y + y0, dx, dy, area, 0, 0, tail, 1 };
        if (nb < 24) boxes[nb++] = c;
        else {
            int z = 0;
            for (int k = 1; k < nb; k++) if (boxes[k].quality < boxes[z].quality) z = k;
            if (c.quality > boxes[z].quality) boxes[z] = c;
        }
    }
    free(mask); free(q);
    qsort(boxes, nb, sizeof(*boxes), compare_candidate);
    for (int i = 0; i < nb && i < 8; i++) {
        Candidate box = boxes[i], cand[80];
        int nc = 0;
        for (int ww = 5; ww <= 40; ww++) {
            int center = (int)round(box.sy * ww / box.sx);
            for (int hh = MAX(5, center - 1); hh <= MIN(30, center + 1); hh++) {
                double dx = box.sx / ww, dy = box.sy / hh;
                if (dx < 7 || dy < 7 || dx > 220 || dy > 220 || dx < .9 * dy || dy < .9 * dx) continue;
                Geo p = { .x = box.x, .y = box.y, .sx = dx, .sy = dy,
                          .w = ww, .h = hh, .theme = 1 };
                double best = 1e9;
                for (int mode = 0; mode < 2; mode++) {
                    p.mode = mode;
                    double e = 0;
                    int count = 0;
                    for (int k = 0; k < ww * hh; k += MAX(1, ww * hh / 19)) {
                        Cell cell = {0};
                        if (!cw_fractional_cell(im, &p, k, &cell)) e += 30;
                        else e += cell.err;
                        count++;
                    }
                    e /= count;
                    best = MIN(best, e);
                }
                if (best < 12 && nc < 80)
                    cand[nc++] = (Candidate){ box.x, box.y, dx, dy, 100 - best, ww, hh, ww * hh, 1 };
            }
        }
        qsort(cand, nc, sizeof(*cand), compare_candidate);
        for (int k = 0; k < nc && k < 4; k++)
            if (attempt(im, cand[k], g, cells, ct, stats)) return 1;
    }
    return 0;
}

int cw_fractional_locate(const Image *im, Geo *g, Cell *cells, Counter *ct, Stats *stats) {
    memset(stats, 0, sizeof(*stats));
    Point *p = malloc(MAXP * sizeof(Point));
    if (!p) return 0;
    Candidate cand[64];
    int start = im->w > 1800 || im->h > 1500 ? 2 : 1;
    for (int step = start; step >= 1; step--) {
        int n = 0;
        for (int theme = 0; theme < 2; theme++) {
            int np = components(im, step, theme ? 253 : 192, p);
            stats->components += np;
            if (np >= 12) n += make_candidates(p, np, theme, cand + n, 64 - n);
        }
        stats->groups += n;
        qsort(cand, n, sizeof(*cand), compare_candidate);
        for (int i = 0; i < n && i < 12; i++) {
            if (attempt(im, cand[i], g, cells, ct, stats)) { free(p); return 1; }
        }
    }
    free(p);
    return dark_grid(im, g, cells, ct, stats);
}
