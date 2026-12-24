/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/*
** render.c - paints all of Pale Choir's artwork (host program).
**
** Every picture in the game is original and comes out of this file: figures,
** weapons and pictures are modelled as signed distance fields and rendered in
** greys, wall textures are drawn as height maps and lit. Output is one binary
** PGM per image in the directory given on the command line. Pixel values:
**   0-7   greys the engine darkens with distance (0 = black)
**   8-15  greys that glow: never darkened
**   255   transparent
** mkassets.py turns the PGMs into Suzy sprite data.
**
**   cc -O2 -o render render.c -lm && ./render art
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct { double x, y, z; } V;
static V v3 (double x, double y, double z) { V r = { x, y, z }; return r; }
static V add (V a, V b) { return v3 (a.x + b.x, a.y + b.y, a.z + b.z); }
static V sub (V a, V b) { return v3 (a.x - b.x, a.y - b.y, a.z - b.z); }
static V mul (V a, double s) { return v3 (a.x * s, a.y * s, a.z * s); }
static double dot (V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double len (V a) { return sqrt (dot (a, a)); }
static V norm (V a) { return mul (a, 1 / (len (a) + 1e-12)); }
static double clamp (double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static double mix (double a, double b, double t) { return a + (b - a) * t; }

static const char *outdir;
static void pgm (const char *name, const unsigned char *p, int w, int h)
{
    char fn[512]; FILE *f;
    snprintf (fn, sizeof fn, "%s/%s.pgm", outdir, name);
    f = fopen (fn, "wb"); if (!f) { perror (fn); exit (1); }
    fprintf (f, "P5\n%d %d\n255\n", w, h); fwrite (p, 1, w * h, f); fclose (f);
}

/* ---- noise --------------------------------------------------------- */
static unsigned hsh (int x, int y, int s) { unsigned h = x * 374761393u + y * 668265263u + s * 2147483647u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static double rnd (int x, int y, int s) { return (hsh (x, y, s) & 0xFFFF) / 65535.0; }
/* value noise with period px, py */
static double noise (double x, double y, int px, int py, int s)
{
    int ix = (int)floor (x), iy = (int)floor (y); double fx = x - ix, fy = y - iy;
#define G(a,b) rnd ((((a) % px) + px) % px, (((b) % py) + py) % py, s)
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return mix (mix (G (ix, iy), G (ix + 1, iy), fx), mix (G (ix, iy + 1), G (ix + 1, iy + 1), fx), fy);
}

/* ---- distance-field scenes ----------------------------------------- */
enum { CAP, ELL, BOX, CONE, TORUS, CYL };
typedef struct { int k; V a, b; double r, r2, alb, glow, sm; } Prim;
static Prim P[80]; static int np;
static double rotc = 1, rots = 0;
static Prim *cap (V a, V b, double r, double r2, double alb) { Prim *p = &P[np++]; memset (p, 0, sizeof *p); p->k = CAP; p->a = a; p->b = b; p->r = r; p->r2 = r2; p->alb = alb; p->sm = 0.02; return p; }
static Prim *ell (V c, V r, double alb) { Prim *p = cap (c, r, 0, 0, alb); p->k = ELL; return p; }
static Prim *box (V c, V h, double round, double alb) { Prim *p = cap (c, h, round, 0, alb); p->k = BOX; p->sm = 0.004; return p; }
static Prim *torus (V c, double R, double r, double alb) { Prim *p = cap (c, c, R, r, alb); p->k = TORUS; return p; }  /* ring facing z */
static Prim *cyl (V a, V b, double r, double alb) { Prim *p = cap (a, b, r, r, alb); p->k = CYL; p->sm = 0.004; return p; }
static double pd (const Prim *p, V q)
{
    switch (p->k) {
        case CAP: { V ab = sub (p->b, p->a), aq = sub (q, p->a); double t = clamp (dot (aq, ab) / (dot (ab, ab) + 1e-12), 0, 1);
                    return (len (sub (aq, mul (ab, t))) - mix (p->r, p->r2, t)) * 0.85; }
        case ELL: { V c = sub (q, p->a), s = v3 (c.x / p->b.x, c.y / p->b.y, c.z / p->b.z), t = v3 (s.x / p->b.x, s.y / p->b.y, s.z / p->b.z);
                    double k0 = len (s), k1 = len (t); return k1 < 1e-9 ? -0.01 : k0 * (k0 - 1) / k1; }
        case BOX: { V c = sub (q, p->a); double x = fabs (c.x) - p->b.x + p->r, y = fabs (c.y) - p->b.y + p->r, z = fabs (c.z) - p->b.z + p->r;
                    double m = fmax (x, fmax (y, z)); return len (v3 (fmax (x, 0), fmax (y, 0), fmax (z, 0))) + fmin (m, 0) - p->r; }
        case TORUS: { V c = sub (q, p->a); double k = sqrt (c.x * c.x + c.y * c.y) - p->r; return sqrt (k * k + c.z * c.z) - p->r2; }
        case CYL: { V ab = sub (p->b, p->a), aq = sub (q, p->a); double l = len (ab), t = dot (aq, ab) / l;
                    double r = len (sub (aq, mul (ab, t / l))) - p->r, e = fmax (-t, t - l); return fmin (fmax (r, e), 0) + sqrt (fmax (r, 0) * fmax (r, 0) + fmax (e, 0) * fmax (e, 0)); }
    }
    return 1;
}
static int hitp, seen;    /* nearest part to a point; part a ray met */
static double field (V q)
{
    double d = 1e9, bd = 1e9; int i;
    V r = v3 (q.x * rotc + q.z * rots, q.y, -q.x * rots + q.z * rotc);
    for (i = 0; i < np; i++) {
        double e = pd (&P[i], r), k = P[i].sm;
        if (e < bd) { bd = e; hitp = i; }
        if (k > 0) { double h = clamp (0.5 + 0.5 * (d - e) / k, 0, 1); d = mix (d, e, h) - k * h * (1 - h); } else d = fmin (d, e);
    }
    return d;
}
/* orthographic view from +z; the window is x0..x0+w*px, top y1 downwards */
static V LIGHT = { -0.45, 0.62, 0.65 };
static double noisy = 0.10; static double persp = 0;
static int trace (double x, double y, double *lum, int *glow)
{
    double z = 3; int i;
    for (i = 0; i < 110 && z > -3; i++) {
        double s = persp ? (persp - z) / persp : 1; V q = v3 (x * s, y * s, z); double d = field (q);
        if (d < 0.002) {
            double e = 0.004, a, dif, rim, ao, sh; V n, L = norm (LIGHT); int m; Prim *p;
            field (q); seen = m = hitp; p = &P[m];
            n = norm (v3 (field (add (q, v3 (e, 0, 0))) - field (sub (q, v3 (e, 0, 0))), field (add (q, v3 (0, e, 0))) - field (sub (q, v3 (0, e, 0))), field (add (q, v3 (0, 0, e))) - field (sub (q, v3 (0, 0, e)))));
            dif = fmax (0, dot (n, L)); rim = pow (1 - fmax (0, n.z), 3) * 0.25;
            ao = clamp (field (add (q, mul (n, 0.09))) / 0.09, 0.15, 1);
            sh = 1; { double t = 0.03; int j; for (j = 0; j < 26; j++) { double h = field (add (q, mul (L, t))); if (h < 0.002) { sh = 0.25; break; } t += fmax (h, 0.015); if (t > 1.2) break; } }
            a = p->alb * (1 + noisy * (noise (q.x * 22 + 50, q.y * 22 + 50, 9999, 9999, 7) - 0.5) * 2);
            { V hv = norm (add (L, v3 (0, 0, 1))); double sp = pow (fmax (0, dot (n, hv)), 24) * (p->alb < 0.35 ? 0.35 : 0.15);
              *lum = a * (0.22 + 0.95 * dif * sh) * ao + rim * a + sp * sh; }
            *glow = p->glow > 0; if (p->glow > 0) *lum = p->glow * (0.75 + 0.25 * n.z);
            return 1;
        }
        z -= d * 0.9;
    }
    return 0;
}
static double GAIN = 1.0;
static int q7 (double l) { int v = (int)floor (l * 7 + 0.5); return v < 1 ? 1 : v > 7 ? 7 : v; }
static void figure (const char *name, double ang, int w, int h, double wx, double wy)
{
    /* window: width wx, height wy, feet at y = 0, centred on x = 0 */
    unsigned char *o = malloc (w * h); int x, y, i, j; const int S = 5;
    rotc = cos (ang); rots = sin (ang);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        double s = 0; int n = 0, g = 0;
        for (j = 0; j < S; j++) for (i = 0; i < S; i++) { double l; int gl;
            if (trace (((x + (i + 0.5) / S) / w - 0.5) * wx, (1 - (y + (j + 0.5) / S) / h) * wy, &l, &gl)) { n++; s += l; g += gl; } }
        if (n * 2 < S * S) o[y * w + x] = 255;
        else { double l = s / n * GAIN; o[y * w + x] = g * 2 > n ? 8 + (int)clamp (l * 7 + 0.5, 0, 7) : q7 (l); }
    }
    pgm (name, o, w, h); free (o);
    rotc = 1; rots = 0;
}

/* ---- the Choir ------------------------------------------------------ */
/* pose: stride -1..1, arm 0 walk, 1 aim, 2 hurt */
static void acolyte (double st, int arm)
{
    double lean = arm == 2 ? -0.10 : 0.0;
    np = 0;
    cap (v3 (-0.07, 0.02, 0.12 * st), v3 (-0.07, 0.36, 0.02 * st), 0.055, 0.07, 0.25);       /* boots */
    cap (v3 (0.07, 0.02, -0.12 * st), v3 (0.07, 0.36, -0.02 * st), 0.055, 0.07, 0.25);
    ell (v3 (-0.07, 0.03, 0.12 * st + 0.03), v3 (0.05, 0.035, 0.09), 0.12);
    ell (v3 (0.07, 0.03, -0.12 * st + 0.03), v3 (0.05, 0.035, 0.09), 0.12);
    cap (v3 (0, 0.27, 0), v3 (0, 0.60, lean), 0.135, 0.130, 0.72)->sm = 0.04;                 /* long coat */
    cap (v3 (0, 0.62, lean), v3 (0, 0.70, lean), 0.16, 0.10, 0.72);
    box (v3 (0, 0.42, 0.10 + lean / 2), v3 (0.05, 0.22, 0.045), 0.02, 0.95);                  /* tabard */
    box (v3 (0, 0.455, 0), v3 (0.155, 0.018, 0.15), 0.01, 0.10);                              /* belt */
    ell (v3 (0, 0.80, lean), v3 (0.080, 0.095, 0.085), 0.30);                                 /* head */
    ell (v3 (0, 0.785, lean + 0.055), v3 (0.066, 0.085, 0.065), 1.15)->glow = 0.85;               /* blank white mask */
    cap (v3 (0, 0.865, lean), v3 (0, 0.95, lean), 0.120, 0.075, 0.42)->sm = 0;                /* bell-shaped helmet */
    cyl (v3 (0, 0.850, lean), v3 (0, 0.872, lean), 0.150, 0.28)->sm = 0;
    ell (v3 (0, 1.02, lean), v3 (0.022, 0.028, 0.022), 0.8);
    ell (v3 (-0.026, 0.80, lean + 0.118), v3 (0.019, 0.017, 0.016), 0.02)->sm = 0;
    ell (v3 (0.026, 0.80, lean + 0.118), v3 (0.019, 0.017, 0.016), 0.02)->sm = 0;
    box (v3 (0, 0.745, lean + 0.112), v3 (0.024, 0.007, 0.016), 0.002, 0.02)->sm = 0;
    if (arm == 2) {
        cap (v3 (-0.15, 0.64, lean), v3 (-0.30, 0.78, 0.05), 0.05, 0.035, 0.5);
        cap (v3 (0.15, 0.64, lean), v3 (0.31, 0.60, 0.05), 0.05, 0.035, 0.5);
        ell (v3 (0.32, 0.60, 0.05), v3 (0.035, 0.035, 0.035), 0.8);
        ell (v3 (-0.31, 0.80, 0.05), v3 (0.035, 0.035, 0.035), 0.8);
    } else {
        double gy = arm ? 0.63 : 0.50, gz = arm ? 0.30 : 0.20;
        cap (v3 (-0.15, 0.64, 0), v3 (-0.13, gy, gz * 0.7), 0.05, 0.04, 0.5);
        cap (v3 (0.15, 0.64, 0), v3 (0.06, gy - 0.03, gz), 0.05, 0.04, 0.5);
        ell (v3 (-0.11, gy, gz * 0.8), v3 (0.035, 0.035, 0.035), 0.8);
        if (arm) cyl (v3 (-0.06, gy + 0.02, 0.05), v3 (-0.05, gy + 0.02, 0.55), 0.028, 0.14);
        if (arm == 3) { ell (v3 (-0.05, gy + 0.02, 0.60), v3 (0.11, 0.11, 0.08), 1)->glow = 1.0; cap (v3 (-0.05, gy + 0.02, 0.6), v3 (-0.05, gy + 0.19, 0.6), 0.03, 0.004, 1)->glow = 0.8; cap (v3 (-0.05, gy + 0.02, 0.6), v3 (-0.20, gy - 0.05, 0.6), 0.03, 0.004, 1)->glow = 0.8; cap (v3 (-0.05, gy + 0.02, 0.6), v3 (0.10, gy - 0.05, 0.6), 0.03, 0.004, 1)->glow = 0.8; }
        if (!arm) { cyl (v3 (-0.20, 0.44, 0.17), v3 (0.24, 0.62, 0.21), 0.026, 0.14); box (v3 (-0.12, 0.45, 0.18), v3 (0.07, 0.035, 0.022), 0.01, 0.35); }
    }
}
static void penitent (double st, int arm)
{
    double lean = arm == 2 ? -0.08 : 0.09;
    np = 0;
    cap (v3 (-0.08, 0.03, 0.18 * st), v3 (-0.06, 0.22, 0.12 * st + 0.05), 0.038, 0.045, 0.75);
    cap (v3 (-0.06, 0.22, 0.12 * st + 0.05), v3 (-0.05, 0.42, 0), 0.045, 0.06, 0.75);
    cap (v3 (0.08, 0.03, -0.18 * st), v3 (0.06, 0.22, -0.06 * st + 0.05), 0.038, 0.045, 0.75);
    cap (v3 (0.06, 0.22, -0.06 * st + 0.05), v3 (0.05, 0.42, 0), 0.045, 0.06, 0.75);
    cap (v3 (0, 0.40, 0), v3 (0, 0.44, 0), 0.11, 0.10, 0.20);                                 /* wrap */
    cap (v3 (0, 0.46, 0), v3 (0, 0.66, lean), 0.085, 0.13, 0.80);                             /* bare chest */
    box (v3 (0, 0.60, lean + 0.10), v3 (0.11, 0.012, 0.03), 0.004, 0.10)->sm = 0;             /* straps */
    box (v3 (0, 0.52, lean * 0.6 + 0.09), v3 (0.09, 0.012, 0.03), 0.004, 0.10)->sm = 0;
    ell (v3 (0, 0.84, lean + 0.05), v3 (0.075, 0.095, 0.085), 0.22);                          /* iron head cage */
    box (v3 (0, 0.845, lean + 0.12), v3 (0.052, 0.012, 0.03), 0.003, 0.9)->glow = 0.9;        /* glowing slit */
    { int i; for (i = -2; i <= 2; i++) cap (v3 (i * 0.032, 0.90, lean + 0.04), v3 (i * 0.055, 1.0 - abs (i) * 0.02, lean + 0.02), 0.014, 0.004, 0.35); }
    if (arm == 1) {
        cap (v3 (-0.14, 0.68, lean), v3 (-0.24, 0.86, 0.12), 0.045, 0.035, 0.75);
        cap (v3 (0.14, 0.68, lean), v3 (0.22, 0.88, 0.14), 0.045, 0.035, 0.75);
        cap (v3 (-0.24, 0.86, 0.12), v3 (-0.10, 0.98, 0.40), 0.022, 0.006, 1.0);
        cap (v3 (0.22, 0.88, 0.14), v3 (0.09, 0.99, 0.42), 0.022, 0.006, 1.0);
    } else if (arm == 3) {                                                                    /* the claws come down */
        cap (v3 (-0.14, 0.68, lean), v3 (-0.13, 0.52, 0.30), 0.045, 0.035, 0.75);
        cap (v3 (0.14, 0.68, lean), v3 (0.13, 0.50, 0.30), 0.045, 0.035, 0.75);
        cap (v3 (-0.13, 0.52, 0.30), v3 (0.03, 0.34, 0.48), 0.028, 0.006, 1.0);
        cap (v3 (0.13, 0.50, 0.30), v3 (-0.05, 0.30, 0.50), 0.028, 0.006, 1.0);
    } else {
        double d = arm == 2 ? 0.25 : 0.06 * st;
        cap (v3 (-0.14, 0.68, lean), v3 (-0.23, 0.50 + d, 0.06 - d), 0.045, 0.035, 0.75);
        cap (v3 (0.14, 0.68, lean), v3 (0.23, 0.50 - d, 0.06 + d), 0.045, 0.035, 0.75);
        cap (v3 (-0.23, 0.50 + d, 0.06 - d), v3 (-0.25, 0.36 + d, 0.30), 0.022, 0.006, 1.0);
        cap (v3 (0.23, 0.50 - d, 0.06 + d), v3 (0.25, 0.36 - d, 0.32), 0.022, 0.006, 1.0);
    }
}
static void warden (double st, int arm)
{
    double lean = arm == 2 ? -0.09 : 0;
    np = 0;
    cap (v3 (-0.11, 0.04, 0.11 * st), v3 (-0.10, 0.40, 0), 0.085, 0.095, 0.35);
    cap (v3 (0.11, 0.04, -0.11 * st), v3 (0.10, 0.40, 0), 0.085, 0.095, 0.35);
    box (v3 (-0.11, 0.21, 0.07 * st + 0.075), v3 (0.05, 0.05, 0.03), 0.02, 0.75);             /* knee plates */
    box (v3 (0.11, 0.21, -0.07 * st + 0.075), v3 (0.05, 0.05, 0.03), 0.02, 0.75);
    box (v3 (0, 0.42, 0), v3 (0.19, 0.045, 0.13), 0.02, 0.15);
    cap (v3 (0, 0.50, lean / 2), v3 (0, 0.68, lean), 0.17, 0.20, 0.45);
    box (v3 (0, 0.62, lean + 0.14), v3 (0.15, 0.11, 0.06), 0.04, 0.80);                       /* breastplate */
    torus (v3 (0, 0.63, lean + 0.20), 0.055, 0.014, 0.12)->sm = 0;                            /* the Bell-ring */
    ell (v3 (-0.24, 0.74, lean), v3 (0.10, 0.09, 0.11), 0.85);                                /* pauldrons */
    ell (v3 (0.24, 0.74, lean), v3 (0.10, 0.09, 0.11), 0.85);
    cap (v3 (0, 0.86, lean + 0.02), v3 (0, 0.93, lean + 0.02), 0.095, 0.085, 0.60);           /* great helm */
    box (v3 (0, 0.875, lean + 0.105), v3 (0.07, 0.014, 0.03), 0.004, 0.05)->sm = 0;
    box (v3 (0, 0.835, lean + 0.11), v3 (0.010, 0.05, 0.03), 0.003, 0.05)->sm = 0;
    if (arm == 1) {
        cap (v3 (-0.25, 0.68, lean), v3 (-0.17, 0.60, 0.28), 0.065, 0.05, 0.45);
        cap (v3 (0.25, 0.68, lean), v3 (0.17, 0.60, 0.28), 0.065, 0.05, 0.45);
        ell (v3 (0, 0.60, 0.36), v3 (0.10, 0.10, 0.10), 1)->glow = 1.0;                       /* gathering fire */
    } else if (arm == 3) {                                                                    /* thrown */
        cap (v3 (-0.25, 0.68, lean), v3 (-0.13, 0.70, 0.34), 0.065, 0.05, 0.45);
        cap (v3 (0.25, 0.68, lean), v3 (0.13, 0.70, 0.34), 0.065, 0.05, 0.45);
        ell (v3 (-0.13, 0.71, 0.40), v3 (0.055, 0.055, 0.055), 1)->glow = 0.7;
        ell (v3 (0.13, 0.71, 0.40), v3 (0.055, 0.055, 0.055), 1)->glow = 0.7;
    } else {
        double d = arm == 2 ? 0.16 : 0;
        cap (v3 (-0.27, 0.68, lean), v3 (-0.29, 0.44 + d, 0.07 + 0.08 * st), 0.065, 0.05, 0.45);
        cap (v3 (0.27, 0.68, lean), v3 (0.29, 0.44 + d, 0.07 - 0.08 * st), 0.065, 0.05, 0.45);
        ell (v3 (-0.29, 0.40 + d, 0.09 + 0.08 * st), v3 (0.055, 0.055, 0.055), 1)->glow = arm == 2 ? 0 : 0.8;
        ell (v3 (0.29, 0.40 + d, 0.09 - 0.08 * st), v3 (0.055, 0.055, 0.055), 1)->glow = arm == 2 ? 0 : 0.8;
    }
}
static void cantor (double st, int arm)
{
    int i;
    np = 0;
    cap (v3 (0, 0.05, 0), v3 (0, 0.58, 0), 0.25, 0.11, 0.42)->sm = 0.05;                      /* great robe */
    for (i = 0; i < 7; i++) { double a = i * 0.9 + st * 0.2; cap (v3 (0.23 * sin (a), 0.02, 0.23 * cos (a)), v3 (0.08 * sin (a), 0.52, 0.08 * cos (a)), 0.05, 0.03, i & 1 ? 0.30 : 0.55); }
    box (v3 (0, 0.34, 0.17), v3 (0.045, 0.30, 0.05), 0.02, 1.0);                              /* stole */
    cap (v3 (0, 0.62, 0), v3 (0, 0.67, 0), 0.17, 0.12, 0.70);
    ell (v3 (0, 0.80, 0.06), v3 (0.070, 0.095, 0.08), 1.2)->sm = 0;                                 /* long pale face */
    ell (v3 (-0.026, 0.815, 0.128), v3 (0.018, 0.016, 0.018), 0.02)->sm = 0;
    ell (v3 (0.026, 0.815, 0.128), v3 (0.018, 0.016, 0.018), 0.02)->sm = 0;
    ell (v3 (0, 0.752, 0.118), v3 (0.020, 0.026, 0.020), 0.02)->sm = 0;                       /* singing mouth */
    torus (v3 (0, 0.86, -0.06), 0.125, 0.013, 1)->glow = 1.0;                                 /* halo */
    for (i = 0; i < 8; i++) { double a = i * M_PI / 4 + st * 0.2; cap (v3 (0.13 * cos (a), 0.86 + 0.13 * sin (a), -0.06), v3 (0.165 * cos (a), 0.86 + 0.165 * sin (a), -0.06), 0.012, 0.005, 1)->glow = 0.9; }
    if (arm == 1) {
        cap (v3 (-0.15, 0.64, 0), v3 (-0.34, 0.80, 0.08), 0.06, 0.05, 0.42);
        cap (v3 (0.15, 0.64, 0), v3 (0.34, 0.80, 0.08), 0.06, 0.05, 0.42);
        ell (v3 (-0.36, 0.86, 0.10), v3 (0.07, 0.07, 0.07), 1)->glow = 1.0;
        ell (v3 (0.36, 0.86, 0.10), v3 (0.07, 0.07, 0.07), 1)->glow = 1.0;
    } else if (arm == 3) {
        cap (v3 (-0.15, 0.64, 0), v3 (-0.22, 0.60, 0.34), 0.06, 0.05, 0.42);
        cap (v3 (0.15, 0.64, 0), v3 (0.22, 0.60, 0.34), 0.06, 0.05, 0.42);
        ell (v3 (-0.22, 0.60, 0.42), v3 (0.045, 0.05, 0.045), 1)->glow = 0.8;
        ell (v3 (0.22, 0.60, 0.42), v3 (0.045, 0.05, 0.045), 1)->glow = 0.8;
    } else {
        cap (v3 (-0.15, 0.64, 0), v3 (-0.27, 0.42, 0.10), 0.06, 0.07, 0.42);
        cap (v3 (0.15, 0.64, 0), v3 (0.27, 0.42 + 0.05 * st, 0.10), 0.06, 0.07, 0.42);
        ell (v3 (-0.28, 0.37, 0.12), v3 (0.03, 0.045, 0.03), 1.0);
        ell (v3 (0.28, 0.37 + 0.05 * st, 0.12), v3 (0.03, 0.045, 0.03), 1.0);
    }
}
/* a figure toppling backwards: rotate the standing model about its feet */
static void topple (double a, double sink)
{
    int i; double c = cos (a), s = sin (a);
    for (i = 0; i < np; i++) {
        V *q[2]; int k; q[0] = &P[i].a; q[1] = &P[i].b;
        for (k = 0; k < (P[i].k == CAP || P[i].k == CYL ? 2 : 1); k++) { double y = q[k]->y, x = q[k]->x; q[k]->y = y * c + x * s * 0.4 - sink; q[k]->x = -y * s + x * c + s * 0.42; }
        if (P[i].k == ELL && s > 0.7) { double t = P[i].b.x; P[i].b.x = P[i].b.y; P[i].b.y = t; }
        if (P[i].k == BOX && s > 0.7) { double t = P[i].b.x; P[i].b.x = P[i].b.y; P[i].b.y = t; }
        P[i].glow = 0;
    }
}
/* seen from the front a stride hardly shows: raise the foot, sway the body */
static void lift (int second, double st)
{
    int i, foot = st > 0 ? 0 : second; double up = st == 0 ? 0 : 0.09;
    for (i = 2 * second; i < np; i++) { P[i].a.x += st * 0.018; if (P[i].k == CAP || P[i].k == CYL) P[i].b.x += st * 0.018; }
    P[foot].a.y += up; if (second == 2) { P[foot + 1].a.y += up; if (P[foot + 1].k == CAP) P[foot + 1].b.y += up * 0.4; }
}
static void actor (const char *id, void (*f)(double, int), int w, int h, double wx, double wy)
{
    /* five views (the other three are mirrored) of three steps; aim, fire, hit; falling, dead */
    char n[64]; int i, k; static const char *vw = "fdseb"; static const double st[3] = { 1, 0, -1 };
    for (i = 0; i < 5; i++) for (k = 0; k < 3; k++) { f (st[k], 0); if (f != cantor) lift (f == warden ? 1 : 2, st[k]); sprintf (n, "%s_%c%d", id, vw[i], k + 1); figure (n, i * M_PI / 4, w, h, wx, wy); }
    f (0.3, 1); sprintf (n, "%s_aim", id); figure (n, 0, w, h, wx, wy);
    f (0.3, 3); sprintf (n, "%s_fire", id); figure (n, 0, w, h, wx, wy);
    f (0.3, 2); sprintf (n, "%s_hit", id); figure (n, 0, w, h, wx, wy);
    for (i = 1; i < 4; i++) { f (0.3, 2); topple (i * 0.36, 0.05 * i / 2 - (i == 3 ? 0.04 : 0)); sprintf (n, "%s_die%d", id, i); figure (n, 0, w + 8, h, wx * (w + 8) / w, wy); }
    f (0.3, 2); topple (1.5, -0.08); sprintf (n, "%s_dead", id); figure (n, 0, w + 12, h * 2 / 5, wx * (w + 12) / w, wy * 2 / 5);
}

/* ---- things --------------------------------------------------------- */
static void things (void)
{
    int i; noisy = 0.05;
    /* soup: the Rock's one honest comfort */
    np = 0; cyl (v3 (0, 0.0, 0), v3 (0, 0.16, 0), 0.20, 0.75); cap (v3 (0, 0.17, 0), v3 (0, 0.18, 0), 0.17, 0.15, 0.35);
    cap (v3 (0.10, 0.20, 0.02), v3 (0.24, 0.36, 0), 0.02, 0.02, 1.0); figure ("it_soup", 0, 20, 14, 0.55, 0.38);
    /* medical satchel */
    np = 0; box (v3 (0, 0.16, 0), v3 (0.24, 0.16, 0.12), 0.04, 0.95); box (v3 (0, 0.17, 0.12), v3 (0.09, 0.03, 0.02), 0.005, 0.12)->sm = 0; box (v3 (0, 0.17, 0.12), v3 (0.03, 0.09, 0.02), 0.005, 0.12)->sm = 0;
    figure ("it_med", 0, 24, 17, 0.55, 0.38);
    /* shells for the thurible */
    np = 0; for (i = -1; i <= 1; i++) { cyl (v3 (i * 0.13, 0, 0), v3 (i * 0.13, 0.24, 0), 0.052, 0.40); cap (v3 (i * 0.13, 0.25, 0), v3 (i * 0.13, 0.36, 0), 0.05, 0.008, 1.0); box (v3 (i * 0.13, 0.08, 0), v3 (0.056, 0.02, 0.056), 0.01, 0.10)->sm = 0; }
    figure ("it_ammo", 0, 22, 18, 0.50, 0.41);
    /* key: a tuning fork */
    np = 0; cap (v3 (0, 0.05, 0), v3 (0, 0.2, 0), 0.03, 0.03, 1)->glow = 0.7; torus (v3 (0, 0.30, 0), 0.10, 0.03, 1)->glow = 0.95; cap (v3 (0, 0.05, 0), v3 (0.10, 0.05, 0), 0.025, 0.025, 1)->glow = 0.7; cap (v3 (0, 0.12, 0), v3 (0.08, 0.12, 0), 0.02, 0.02, 1)->glow = 0.7;
    figure ("it_key", 0, 14, 20, 0.30, 0.44);
    /* relic bell */
    np = 0; cap (v3 (0, 0.10, 0), v3 (0, 0.26, 0), 0.13, 0.07, 1)->glow = 0.75; cap (v3 (0, 0.05, 0), v3 (0, 0.06, 0), 0.16, 0.15, 1)->glow = 0.55; ell (v3 (0, 0.01, 0.08), v3 (0.04, 0.04, 0.04), 1)->glow = 0.25; torus (v3 (0, 0.36, 0), 0.04, 0.015, 1)->glow = 0.9;
    figure ("it_relic", 0, 14, 16, 0.36, 0.42);
    /* halo: godhood for half a minute */
    np = 0; torus (v3 (0, 0.24, 0), 0.17, 0.035, 1)->glow = 1.0; for (i = 0; i < 8; i++) { double a = i * M_PI / 4; cap (v3 (0.19 * cos (a), 0.24 + 0.19 * sin (a), 0), v3 (0.25 * cos (a), 0.24 + 0.25 * sin (a), 0), 0.016, 0.006, 1)->glow = 0.8; }
    figure ("it_halo", 0, 24, 24, 0.52, 0.50);
    /* weapons lying on the ground */
    np = 0; cyl (v3 (-0.25, 0.16, 0), v3 (0.30, 0.16, 0), 0.035, 0.40); box (v3 (-0.08, 0.15, 0), v3 (0.17, 0.055, 0.04), 0.01, 0.65); box (v3 (0.0, 0.05, 0), v3 (0.03, 0.09, 0.02), 0.01, 0.30); box (v3 (-0.22, 0.08, 0), v3 (0.03, 0.06, 0.02), 0.01, 0.30);
    figure ("it_smg", 0, 26, 11, 0.62, 0.26);
    np = 0; cyl (v3 (-0.28, 0.14, 0), v3 (0.22, 0.14, 0), 0.075, 0.55); cap (v3 (0.22, 0.14, 0), v3 (0.30, 0.14, 0), 0.10, 0.13, 0.80); box (v3 (-0.05, 0.05, 0), v3 (0.03, 0.07, 0.02), 0.01, 0.2); cyl (v3 (-0.12, 0.14, 0), v3 (-0.06, 0.14, 0), 0.09, 0.15);
    figure ("it_thur", 0, 28, 13, 0.70, 0.33);
    /* furniture: brazier (glows), pillar candle stand, barrel, pillar */
    np = 0; cap (v3 (0, 0, 0), v3 (0, 0.36, 0), 0.035, 0.03, 0.30); cap (v3 (0, 0.02, 0), v3 (0, 0.03, 0), 0.13, 0.12, 0.30); cap (v3 (0, 0.42, 0), v3 (0, 0.48, 0), 0.10, 0.17, 0.40);
    cap (v3 (-0.05, 0.56, 0), v3 (-0.08, 0.72, 0), 0.07, 0.01, 1)->glow = 0.8; cap (v3 (0.05, 0.56, 0), v3 (0.06, 0.78, 0), 0.07, 0.01, 1)->glow = 0.9; cap (v3 (0, 0.56, 0.04), v3 (0, 0.68, 0.04), 0.08, 0.02, 1)->glow = 1.0;
    figure ("dc_fire1", 0, 18, 34, 0.42, 0.80);
    P[3].b = v3 (-0.03, 0.78, 0); P[4].b = v3 (0.09, 0.70, 0); P[5].b = v3 (0.02, 0.73, 0.04);
    figure ("dc_fire2", 0, 18, 34, 0.42, 0.80);
    np = 0; cap (v3 (0, 0.10, 0), v3 (0, 0.24, 0), 0.165, 0.18, 0.45); cap (v3 (0, 0.24, 0), v3 (0, 0.38, 0), 0.18, 0.165, 0.45); cyl (v3 (0, 0, 0), v3 (0, 0.46, 0), 0.16, 0.45);
    for (i = 0; i < 3; i++) cyl (v3 (0, 0.07 + i * 0.15, 0), v3 (0, 0.10 + i * 0.15, 0), 0.187, 0.12)->sm = 0;
    figure ("dc_barrel", 0, 20, 23, 0.42, 0.48);
    /* fire orbs, puffs, blasts, gibs */
    np = 0; ell (v3 (0, 0.15, 0), v3 (0.13, 0.13, 0.13), 1)->glow = 1.0; for (i = 0; i < 5; i++) { double a = i * 1.257; cap (v3 (0.09 * cos (a), 0.15 + 0.09 * sin (a), 0), v3 (0.16 * cos (a + .5), 0.15 + 0.16 * sin (a + .5), 0), 0.04, 0.004, 1)->glow = 0.55; }
    figure ("fx_orb", 0, 14, 14, 0.32, 0.32);
    np = 0; ell (v3 (0, 0.10, 0), v3 (0.06, 0.06, 0.06), 1)->glow = 1; cap (v3 (0, 0.10, 0), v3 (0.09, 0.17, 0), 0.03, 0.005, 1)->glow = 0.6; cap (v3 (0, 0.10, 0), v3 (-0.09, 0.14, 0), 0.03, 0.005, 1)->glow = 0.6; cap (v3 (0, 0.10, 0), v3 (0.02, 0.01, 0), 0.03, 0.005, 1)->glow = 0.6;
    figure ("fx_puff", 0, 10, 10, 0.22, 0.20);
    for (i = 0; i < 3; i++) { int j; double R = 0.16 + 0.10 * i; char n[16]; np = 0;
        for (j = 0; j < 11; j++) { double a = j * 0.571 * 2 + i, d = R * (0.35 + 0.65 * rnd (j, i, 5)); ell (v3 (d * cos (a), 0.42 + d * sin (a), 0.1 * rnd (j, i, 6)), mul (v3 (1, 1, 1), 0.07 + 0.09 * rnd (j, i, 9)), 1)->glow = i == 0 ? 1.0 : i == 1 ? 0.5 + 0.5 * rnd (j, i, 3) : 0.15 + 0.35 * rnd (j, i, 3); }
        sprintf (n, "fx_boom%d", i + 1); figure (n, 0, 26, 26, 0.86, 0.86); }
    np = 0; ell (v3 (-0.08, 0.10, 0), v3 (0.07, 0.05, 0.05), 0.6); cap (v3 (0.02, 0.05, 0), v3 (0.13, 0.14, 0), 0.035, 0.025, 0.95); ell (v3 (0.05, 0.19, 0), v3 (0.05, 0.05, 0.05), 0.4); ell (v3 (-0.04, 0.22, 0), v3 (0.035, 0.05, 0.03), 0.8);
    figure ("fx_gib", 0, 14, 13, 0.32, 0.29);
    noisy = 0.10;
}
static void hand (double x, double y, double z) /* gloved fist round a grip */
{
    int i; cap (v3 (x + 0.10, y - 0.55, z + 0.1), v3 (x + 0.02, y - 0.12, z), 0.13, 0.10, 0.34);
    ell (v3 (x, y, z), v3 (0.10, 0.11, 0.10), 0.55);
    for (i = 0; i < 4; i++) cap (v3 (x - 0.09, y + 0.07 - i * 0.05, z + 0.04), v3 (x + 0.04, y + 0.08 - i * 0.05, z + 0.10), 0.028, 0.028, 0.65);
}
/* recoil: everything moves down, and the front part back into the hand */
static void kick (double k, int f)
{
    int i; if (!f) return;
    for (i = 0; i < np; i++) { P[i].a.y -= k; if (P[i].k == CAP || P[i].k == CYL) P[i].b.y -= k; if (P[i].a.y > 0.5) { P[i].a.x += 0.03; if (P[i].k == CAP || P[i].k == CYL) P[i].b.x += 0.03; } }
}
static void weapon_set (int f)          /* f = 1: firing, thrown back by it */
{
    double k = f * 0.05;
    /* seen from behind and above: muzzle up the screen, tilted away */
    np = 0; box (v3 (-0.02, 0.66, 0.02), v3 (0.060, 0.24, 0.07), 0.02, 0.50); box (v3 (-0.02, 0.86, 0.09), v3 (0.012, 0.03, 0.03), 0.004, 0.95); box (v3 (-0.02, 0.48, 0.10), v3 (0.035, 0.02, 0.02), 0.004, 0.95);
    cyl (v3 (-0.02, 0.86, 0.0), v3 (-0.02, 0.95, -0.02), 0.035, 0.15); box (v3 (0.02, 0.46, 0.12), v3 (0.05, 0.06, 0.05), 0.02, 0.2);
    hand (0.02, 0.36, 0.14); kick (k, f); figure (f ? "wp_pistol2" : "wp_pistol1", 0, 34, 46, 0.72, 0.98);
    np = 0; cyl (v3 (-0.04, 0.55, 0), v3 (-0.04, 1.02, -0.02), 0.045, 0.30); { int i; for (i = 0; i < 5; i++) cyl (v3 (-0.04, 0.66 + i * 0.07, 0), v3 (-0.04, 0.69 + i * 0.07, 0), 0.066, 0.60); }
    box (v3 (-0.03, 0.46, 0.05), v3 (0.085, 0.17, 0.09), 0.02, 0.50); box (v3 (-0.17, 0.46, 0.05), v3 (0.08, 0.045, 0.04), 0.01, 0.75); box (v3 (-0.03, 0.62, 0.14), v3 (0.014, 0.03, 0.03), 0.004, 0.95);
    hand (0.05, 0.28, 0.16); kick (k, f); figure (f ? "wp_smg2" : "wp_smg1", 0, 40, 48, 0.80, 1.04);
    np = 0; cyl (v3 (-0.02, 0.10, 0), v3 (-0.02, 0.74, 0), 0.13, 0.42); cap (v3 (-0.02, 0.76, 0), v3 (-0.02, 0.90, 0), 0.15, 0.21, 0.68); ell (v3 (-0.02, 0.965, 0.03), v3 (0.17, 0.07, 0.17), 0.04)->sm = 0; if (f) P[np - 1].glow = 1;
    { int i; for (i = 0; i < 3; i++) torus (v3 (-0.02, 0.28 + i * 0.17, 0.115), 0.045, 0.014, 0.95)->sm = 0; for (i = 0; i < 4; i++) cyl (v3 (-0.02, 0.19 + i * 0.17, 0), v3 (-0.02, 0.215 + i * 0.17, 0), 0.142, 0.75)->sm = 0; }
    hand (0.17, 0.30, 0.14); kick (k, f); figure (f ? "wp_thur2" : "wp_thur1", 0, 44, 50, 0.90, 1.05);
}
static void weapons (void)
{
    GAIN = 0.95; persp = 4;
    weapon_set (0); weapon_set (1);
    np = 0; { int i; ell (v3 (0, 0.30, 0), v3 (0.13, 0.13, 0.1), 1)->glow = 1; for (i = 0; i < 9; i++) { double a = i * M_PI * 2 / 9 + 0.2, l = i & 1 ? 0.30 : 0.19; cap (v3 (0, 0.30, 0), v3 (l * cos (a), 0.30 + l * sin (a), 0), 0.055, 0.004, 1)->glow = 0.75; } }
    figure ("wp_flash", 0, 28, 28, 0.60, 0.60);
    persp = 0; GAIN = 1;
}
/* The face on the status bar has real colours: the values are pens of raster.s.
** The parts of face () in order: neck, coat, head, hair, nose, eye, patch, strap,
** mouth, blood. */
static void portrait (const char *n, int god)
{
    enum { W = 18, S = 5 }; unsigned char o[W * W]; int x, y, i, j;
    static const char part[] = "scshseeemb";
    for (y = 0; y < W; y++) for (x = 0; x < W; x++) {
        int cnt[10] = { 0 }, in = 0, m = 0; double sum[10] = { 0 }, l;
        for (j = 0; j < S; j++) for (i = 0; i < S; i++) { double v; int gl;
            if (trace (((x + (i + 0.5) / S) / W - 0.5) * 0.66, (1 - (y + (j + 0.5) / S) / W) * 0.70, &v, &gl)) { int k = seen > 9 ? 9 : seen; in++; cnt[k]++; sum[k] += v / P[seen].alb; } }
        if (in * 2 < S * S) { o[y * W + x] = 255; continue; }
        for (i = 1; i < 10; i++) if (cnt[i] * (i > 3 && i != 4 ? 2 : 1) > cnt[m] * (m > 3 && m != 4 ? 2 : 1)) m = i;    /* small parts count double */
        l = sum[m] / cnt[m];
        switch (part[m]) {
            case 's': o[y * W + x] = l < 0.30 ? 5 : l < 0.62 ? 6 : l < 0.95 ? 7 : 8; break;
            case 'h': o[y * W + x] = l < 0.45 ? 4 : 10; break;
            case 'c': o[y * W + x] = l < 0.45 ? 4 : 12; break;
            case 'e': o[y * W + x] = god && m < 7 ? 15 : 4; break;
            case 'm': o[y * W + x] = 11; break;
            default:  o[y * W + x] = 11;
        }
    }
    pgm (n, o, W, W);
}
/* the player: Sister-Captain, short hair, scar, eyepatch */
static void face (const char *n, int hurt, double look, int god, int blood)
{
    np = 0; noisy = 0.03;
    cap (v3 (0, 0.10, -0.05), v3 (0, 0.26, 0), 0.16, 0.13, 0.65); cap (v3 (-0.40, 0.02, -0.1), v3 (0.40, 0.02, -0.1), 0.14, 0.14, 0.22);
    ell (v3 (look * 0.05, 0.53, 0), v3 (0.235, 0.30, 0.24), 0.92); ell (v3 (look * 0.02, 0.68, -0.05), v3 (0.265, 0.20, 0.25), 0.22);
    ell (v3 (look * 0.10, 0.50, 0.24), v3 (0.035, 0.075, 0.05), 0.95);
    ell (v3 (-0.09 + look * 0.10, 0.58, 0.215), v3 (0.05, hurt ? 0.012 : 0.028, 0.03), 0.05)->sm = 0;
    ell (v3 (0.10 + look * 0.10, 0.58, 0.20), v3 (0.075, 0.055, 0.05), 0.05)->sm = 0; cap (v3 (-0.20, 0.72, 0.16), v3 (0.2, 0.60, 0.17), 0.014, 0.014, 0.05)->sm = 0;
    if (god) { P[np - 3].glow = 1; P[np - 2].glow = 1; }
    ell (v3 (look * 0.08, 0.37, 0.205), v3 (hurt ? 0.07 : 0.075, hurt ? 0.045 : 0.014, 0.03), 0.10)->sm = 0;
    if (hurt || blood) { cap (v3 (-0.17, 0.52, 0.19), v3 (-0.11, 0.34, 0.20), 0.016, 0.022, 0.15)->sm = 0; cap (v3 (-0.02, 0.72, 0.21), v3 (-0.05, 0.62, 0.22), 0.016, 0.01, 0.15)->sm = 0; }
    { int i; for (i = 0; i < np; i++) { P[i].a.y -= 0.17; if (P[i].k == CAP) P[i].b.y -= 0.17; } }
    portrait (n, god); noisy = 0.10;
}

/* ---- wall textures: height maps, lit from the upper left ------------ */
static double H[32][32], K[32][32]; static int L[32][32];
static void tclear (double h, double k) { int x, y; for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) { H[y][x] = h; K[y][x] = k; L[y][x] = 0; } }
static void rect (int x0, int y0, int x1, int y1, double h, double k) { int x, y; for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) if (x >= 0 && x < 32 && y >= 0 && y < 32) { H[y][x] = h; K[y][x] = k; } }
static void bright (int x0, int y0, int x1, int y1, int v) { int x, y; for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) if (x >= 0 && x < 32 && y >= 0 && y < 32) L[y][x] = v; }
static void disc (double cx, double cy, double r, double h, double k) { int x, y; for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) { H[y][x] = h; K[y][x] = k; } }
static void tex (const char *name, int px, double grain, int sym)
{
    unsigned char o[1024]; int x, y;
    for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) {
        int xs = sym && x > 15 ? 31 - x : x;
        double n = noise (xs * 0.5, y * 0.5, px / 2, 16, 3) * 0.6 + rnd (xs % px, y, 11) * 0.4;
        double gy = H[y][x] - H[(y + 31) & 31][x], gx = H[y][x] - H[y][(x + 31) & 31], l;
        if (sym) gx = 0.5 * fabs (gx) * (H[y][x] > H[y][(x + 31) & 31] ? 1 : -1);
        l = K[y][x] * (0.80 + 0.20 * H[y][x]) + 0.16 * gy + 0.12 * gx + grain * (n - 0.5);
        o[y * 32 + x] = L[y][x] ? L[y][x] : (int)clamp (l * 7 + 0.5, 0, 7);
        /* the cache in stream.s keeps 16 columns: the rest mirror or repeat them */
        if (x > 15) o[y * 32 + x] = o[y * 32 + (sym ? 31 - x : x - 16)];
    }
    pgm (name, o, 32, 32);
}
static void textures (void)
{
    int i, x, y;
    /* ashlar: 16-texel blocks in offset courses */
    tclear (0, 0.22); for (y = 0; y < 4; y++) for (x = -1; x < 5; x++) { double k = 0.62 + 0.13 * rnd ((x + 2) & 1, y, 2); int o = (y & 1) * 8; rect (x * 16 + o, y * 8, x * 16 + o + 14, y * 8 + 6, 1, k); }
    tex ("tx_stone", 16, 0.30, 0);
    /* dressed stone with the Bell sigil */
    tclear (1, 0.60); rect (0, 0, 31, 1, 0, 0.2); rect (0, 30, 31, 31, 0, 0.2); rect (0, 0, 1, 31, 0, 0.3); rect (30, 0, 31, 31, 0, 0.3);
    disc (15.5, 15, 12.2, 0, 0.15); disc (15.5, 15, 10.8, 1, 0.70);
    for (y = 7; y < 22; y++) { double w = y < 10 ? 2.5 + (y - 7) * 0.7 : y < 18 ? 4.3 + (y - 10) * 0.16 : 5.6 + (y - 18) * 0.8; for (x = 0; x < 32; x++) if (fabs (x - 15.5) < w) { H[y][x] = 2; K[y][x] = 0.12; } }
    rect (15, 22, 16, 23, 2, 0.12); rect (15, 5, 16, 6, 2, 0.12); rect (15, 10, 16, 18, 1, 0.75);
    tex ("tx_sigil", 32, 0.22, 1);
    /* riveted iron with a lamp strip */
    tclear (1, 0.38); for (i = 0; i < 4; i++) rect (0, i * 8 + 7, 31, i * 8 + 7, 0, 0.08); rect (0, 0, 0, 31, 0, 0.08); rect (31, 0, 31, 31, 0, 0.08);
    for (y = 0; y < 4; y++) for (x = 0; x < 4; x++) rect (3 + x * 8 + (x > 1), y * 8 + 3, 3 + x * 8 + (x > 1), y * 8 + 3, 2, 0.85);
    tex ("tx_iron", 32, 0.14, 1);
    rect (9, 8, 22, 15, 0, 0.1); bright (11, 10, 20, 13, 14); bright (13, 11, 18, 12, 15); bright (11, 10, 20, 10, 11);
    tex ("tx_lamp", 32, 0.14, 1);
    /* door: pale plates in a black frame, lamps above, and two arrows that glow in
    ** the dark (pens above 7 are not shaded), so that nothing else looks like it */
    for (i = 0; i < 2; i++) {
        tclear (1, 0.78); rect (0, 0, 31, 31, 0, 0.02); rect (2, 1, 29, 30, 2, 0.95); rect (4, 3, 27, 28, 1, 0.66); rect (15, 1, 16, 30, 0, 0.02);
        rect (4, 2, 27, 6, 0, 0.02); bright (6, 3, 13, 5, 13); bright (18, 3, 25, 5, 13); bright (7, 4, 12, 4, 15); bright (19, 4, 24, 4, 15);
        for (y = 24; y < 29; y++) for (x = 4; x < 28; x++) if (x != 15 && x != 16) { int d = (x < 16 ? 15 - x : x - 16) + y; K[y][x] = (d % 6) < 3 ? 0.98 : 0.04; }
        if (!i) {
            for (y = 8; y < 23; y++) for (x = 5; x < 27; x++) { int d = x < 16 ? 15 - x : x - 16, v = y - 8 - d * 3 / 4; if (v >= 0 && v < 14 && v % 7 < 3) bright (x, y, x, y, v % 7 == 1 ? 15 : 13); else if (v >= -1 && v < 14 && v % 7 == 3) { H[y][x] = 0; K[y][x] = 0.05; } }
            tex ("tx_door", 32, 0.10, 1);
        } else {                        /* locked: barred, with the tuning fork it wants */
            rect (4, 8, 27, 22, 0, 0.04); rect (4, 10, 27, 11, 2, 0.90); rect (4, 19, 27, 20, 2, 0.90); rect (9, 8, 22, 22, 0, 0.02);
            bright (11, 9, 12, 14, 15); bright (19, 9, 20, 14, 15); bright (11, 14, 20, 15, 14); bright (15, 16, 16, 21, 15);
            tex ("tx_lock", 32, 0.10, 1);
        }
    }
    /* organ pipes */
    tclear (0, 0.05); for (x = 0; x < 32; x++) { int p = x & 7; static const double r[8] = { 0.10, 0.45, 0.80, 0.98, 0.80, 0.55, 0.32, 0.12 }; for (y = 0; y < 32; y++) { H[y][x] = 1; K[y][x] = r[p]; } if (p > 1 && p < 6) { K[22][x] = 0.05; K[23][x] = 0.05; K[24][x] = 1.0; } K[0][x] = K[1][x] = 0.15; K[30][x] = 0.55; K[31][x] = 0.25; }
    tex ("tx_pipes", 8, 0.05, 0);
    /* lancet window, lit from behind */
    tclear (1, 0.55); rect (0, 0, 31, 0, 0, 0.2); rect (0, 31, 31, 31, 0, 0.2);
    for (y = 3; y < 29; y++) for (x = 0; x < 32; x++) { double w = y < 13 ? 8.5 * sqrt (clamp ((y - 2) / 11.0, 0, 1)) : 8.5, d = fabs (x - 15.5); if (d < w + 1.5) { H[y][x] = 0; K[y][x] = 0.12; } if (d < w && !(d < 0.9) && (y % 7) != 0) L[y][x] = 10 + (int)(clamp (1.2 - (y - 5) * 0.035, 0, 1) * 4 + 0.6 * ((x + y) & 1)); }
    tex ("tx_window", 32, 0.25, 1);
    /* ossuary: skulls in rows */
    tclear (0, 0.10); for (y = 0; y < 4; y++) for (x = -1; x < 5; x++) { int cx = x * 8 + (y & 1) * 4 + 3, cy = y * 8 + 3; disc (cx + 0.5, cy, 3.3, 1, 0.80); rect (cx - 1, cy + 3, cx + 2, cy + 4, 1, 0.62); rect (cx - 1, cy, cx - 1, cy + 1, 0, 0.0); rect (cx + 2, cy, cx + 2, cy + 1, 0, 0.0); }
    tex ("tx_skulls", 8, 0.14, 0);
    /* riser / trim: a moulded course every 8 rows, so any height looks built */
    tclear (1, 0.60); for (y = 0; y < 4; y++) { rect (0, y * 8, 31, y * 8, 2, 0.95); rect (0, y * 8 + 1, 31, y * 8 + 1, 2, 0.75); rect (0, y * 8 + 7, 31, y * 8 + 7, 0, 0.12); rect ((y & 1) * 8, y * 8 + 2, (y & 1) * 8, y * 8 + 6, 0, 0.25); rect ((y & 1) * 8 + 16, y * 8 + 2, (y & 1) * 8 + 16, y * 8 + 6, 0, 0.25); }
    tex ("tx_trim", 16, 0.16, 0);
    /* crates */
    tclear (1, 0.50); for (i = 0; i < 4; i++) rect (0, i * 8 + 7, 31, i * 8 + 7, 0, 0.18); rect (0, 0, 31, 3, 2, 0.72); rect (0, 28, 31, 31, 2, 0.72); rect (0, 0, 3, 31, 2, 0.72); rect (28, 0, 31, 31, 2, 0.72);
    for (i = 4; i < 28; i++) { rect (i, i - 1, i, i + 1, 2, 0.70); rect (31 - i, i - 1, 31 - i, i + 1, 2, 0.70); } rect (0, 0, 31, 0, 0, 0.1); rect (0, 31, 31, 31, 0, 0.1); rect (0, 0, 0, 31, 0, 0.1); rect (31, 0, 31, 31, 0, 0.1);
    tex ("tx_crate", 32, 0.16, 1);
    /* narrow brick */
    tclear (0, 0.16); for (y = 0; y < 8; y++) for (x = -1; x < 5; x++) { double k = 0.42 + 0.30 * rnd ((x + 2) & 1, y, 21); int o = (y & 1) * 4; rect (x * 8 + o, y * 4, x * 8 + o + 6, y * 4 + 2, 1, k); }
    tex ("tx_brick", 16, 0.22, 0);
    /* oak panelling */
    tclear (1, 0.42); for (i = 0; i < 4; i++) { rect (i * 8, 0, i * 8, 31, 0, 0.10); rect (i * 8 + 1, 0, i * 8 + 1, 31, 2, 0.60); } for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) K[y][x] *= 0.82 + 0.36 * noise ((x & 15) * 1.2, y * 0.22, 32, 16, 31);
    rect (0, 0, 31, 1, 2, 0.68); rect (0, 2, 31, 2, 0, 0.1); rect (0, 20, 31, 21, 2, 0.64); rect (0, 22, 31, 22, 0, 0.1); rect (0, 29, 31, 31, 2, 0.55);
    tex ("tx_wood", 16, 0.14, 0);
    /* bookshelves */
    tclear (0, 0.06); for (y = 0; y < 4; y++) { rect (0, y * 8 + 7, 31, y * 8 + 7, 2, 0.60); for (x = 0; x < 16; x += 2) { int t = y * 8 + 1 + (int)(3 * rnd (x, y, 41)); double k = 0.25 + 0.65 * rnd (x, y, 42); for (i = 0; i < 2; i++) { rect (x + i * 16, t, x + i * 16 + 1, y * 8 + 6, 1, k); rect (x + i * 16 + 1, t, x + i * 16 + 1, y * 8 + 6, 1, k * 0.6); rect (x + i * 16, t + 1, x + i * 16, t + 1, 1, 0.98); } } }
    tex ("tx_books", 16, 0.08, 0);
    /* a banner of the Choir over stone */
    tclear (1, 0.46); for (y = 0; y < 4; y++) rect (0, y * 8 + 7, 31, y * 8 + 7, 0, 0.18);
    rect (5, 1, 26, 2, 2, 0.95); for (y = 3; y < 29; y++) for (x = 7; x < 25; x++) { double d = fabs (x - 15.5); if (y > 23 + (int)(d * 0.6)) continue; H[y][x] = 1; K[y][x] = 0.20 + 0.05 * sin (x * 1.4); if (d > 7) K[y][x] = 0.85; }
    for (y = 7; y < 18; y++) { double q = y < 14 ? 1.5 + (y - 7) * 0.4 : 4.5 + (y - 14) * 0.5; for (x = 0; x < 32; x++) if (fabs (x - 15.5) < q) K[y][x] = 0.92; } rect (15, 18, 16, 20, 1, 0.92);
    tex ("tx_banner", 32, 0.10, 1);
    /* burial niches with name plates */
    tclear (1, 0.50); for (i = 0; i < 2; i++) { rect (0, i * 16, 31, i * 16, 0, 0.15); rect (3, i * 16 + 3, 28, i * 16 + 10, 0, 0.07); rect (3, i * 16 + 10, 28, i * 16 + 10, 2, 0.75); rect (6, i * 16 + 7, 25, i * 16 + 9, 1, 0.55); disc (15.5, i * 16 + 7, 2.4, 1, 0.85); rect (10, i * 16 + 12, 21, i * 16 + 14, 2, 0.82); rect (12, i * 16 + 13, 19, i * 16 + 13, 1, 0.15); }
    tex ("tx_tomb", 32, 0.18, 1);
    /* sea wall: weed and barnacles below the tide line */
    tclear (0, 0.18); for (y = 0; y < 4; y++) for (x = -1; x < 5; x++) { double k = 0.50 + 0.13 * rnd ((x + 2) & 1, y, 2); int o = (y & 1) * 8; rect (x * 16 + o, y * 8, x * 16 + o + 14, y * 8 + 6, 1, k); }
    for (x = 0; x < 32; x++) { int t = 10 + (int)(12 * rnd (x & 15, 0, 51)); for (y = t; y < 32; y++) K[y][x] *= 0.35 + 0.35 * rnd (x & 15, y / 3, 52); if (rnd (x & 15, 1, 53) > 0.7) { y = 24 + (int)(6 * rnd (x & 15, 2, 53)); H[y][x] = 2; K[y][x] = 0.95; } }
    tex ("tx_weed", 16, 0.24, 0);
    /* cell bars over the dark */
    tclear (0, 0.03); for (i = 0; i < 4; i++) for (y = 0; y < 32; y++) { H[y][i * 8 + 3] = 2; K[y][i * 8 + 3] = 0.80; H[y][i * 8 + 4] = 1; K[y][i * 8 + 4] = 0.40; } rect (0, 0, 31, 2, 2, 0.55); rect (0, 15, 31, 16, 2, 0.62); rect (0, 29, 31, 31, 2, 0.50);
    tex ("tx_bars", 8, 0.06, 0);
    /* candle shrine */
    tclear (1, 0.48); for (y = 0; y < 4; y++) rect (0, y * 8 + 7, 31, y * 8 + 7, 0, 0.18); for (y = 6; y < 27; y++) for (x = 0; x < 32; x++) { double d = fabs (x - 15.5); if (y > 13 || d * d + (y - 13) * (y - 13) < 64) if (d < 9) { H[y][x] = 0; K[y][x] = 0.10 + (y > 9 ? 0.18 : 0.05); } } rect (6, 26, 25, 27, 2, 0.80);
    for (i = 0; i < 3; i++) { int c = 8 + i * 3, t = 19 - i * 2; rect (c, t, c + 1, 25, 1, 0.85); rect (31 - c - 1, t, 31 - c, 25, 1, 0.85); bright (c, t - 3, c, t - 1, 15); bright (31 - c, t - 3, 31 - c, t - 1, 15); bright (c + 1, t - 2, c + 1, t - 1, 12); bright (30 - c, t - 2, 30 - c, t - 1, 12); }
    tex ("tx_shrine", 32, 0.14, 1);
    /* a carved singing face */
    tclear (1, 0.50); rect (0, 0, 31, 0, 0, 0.15); rect (0, 31, 31, 31, 0, 0.15); rect (0, 0, 0, 31, 0, 0.2); rect (31, 0, 31, 31, 0, 0.2);
    for (y = 3; y < 29; y++) for (x = 0; x < 32; x++) { double a = (x - 15.5) / 10.5, c = (y - 15.5) / 13; if (a * a + c * c < 1) { H[y][x] = 1.4; K[y][x] = 0.92 - 0.30 * (a * a + c * c); } }
    disc (11, 12, 2.7, 0, 0.05); disc (20, 12, 2.7, 0, 0.05); rect (8, 8, 13, 8, 2, 0.98); rect (18, 8, 23, 8, 2, 0.98); rect (15, 12, 16, 17, 2, 0.98); for (y = 19; y < 27; y++) for (x = 11; x < 21; x++) { double a = (x - 15.5) / 4.6, c = (y - 22.5) / 3.8; if (a * a + c * c < 1) { H[y][x] = 0; K[y][x] = 0.04; } }
    tex ("tx_mask", 32, 0.16, 1);
    /* bell-works: cogs */
    tclear (0, 0.10); { int c; for (c = 0; c < 2; c++) { double cy = c ? 25 : 9, R = c ? 6 : 9; for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) { double dx = x - 15.5, dy = y - cy, d = sqrt (dx * dx + dy * dy), a = atan2 (dy, fabs (dx)); if (d < R + (sin (a * (c ? 8 : 10)) > 0 ? 2 : 0) && d > 2) { H[y][x] = 1 + c; K[y][x] = d < R - 3 && fabs (sin (a * 3)) > 0.35 ? 0.16 : 0.55 + 0.25 * c; } } } }
    rect (0, 0, 2, 31, 2, 0.55); rect (29, 0, 31, 31, 2, 0.55);
    tex ("tx_cogs", 32, 0.08, 1);
    /* exit gate: bars with light behind */
    tclear (0, 0.05); for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) L[y][x] = 9 + (int)(5.9 * clamp (1 - (fabs (x - 15.5) + fabs (y - 15.5)) / 26, 0, 1));
    for (i = 0; i < 4; i++) { int c = i < 2 ? 3 + i * 8 : 20 + (i - 2) * 8; for (y = 0; y < 32; y++) for (x = c; x < c + 2; x++) { L[y][x] = 0; H[y][x] = 1; K[y][x] = 0.25; } }
    for (i = 0; i < 3; i++) for (y = 5 + i * 10; y < 7 + i * 10; y++) for (x = 0; x < 32; x++) { L[y][x] = 0; H[y][x] = 1; K[y][x] = 0.32; }
    tex ("tx_exit", 32, 0.05, 1);
}

/* ---- pictures ------------------------------------------------------- */
static unsigned char pic[102 * 160];
static double fbm (double x, double y, int px, int s) { return 0.55 * noise (x, y, px, 999, s) + 0.28 * noise (x * 2, y * 2, px * 2, 999, s + 1) + 0.17 * noise (x * 4, y * 4, px * 4, 999, s + 2); }
static double skycol (double x, double y, double mx, double my, double mr, int px)     /* x wraps every px*16 */
{
    double c = fbm (x / 16, y / 7, px, 21), d = sqrt ((x - mx) * (x - mx) + (y - my) * (y - my)), l = 0.10 + 0.0016 * y;
    c = clamp ((c - 0.42) * 2.6, 0, 1);
    if (d < mr) l = 0.98 - 0.25 * noise (x * 0.45 + 40, y * 0.45, 999, 999, 31); else l += 0.42 * exp (-(d - mr) / 13);
    return l * (1 - 0.55 * c) + c * (0.10 + 0.32 * exp (-fmax (0, d - mr) / 22));
}
static int dith (double l, int n, int x, int y) { static const int b[4][4] = { {0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5} }; return (int)clamp (l * n + (b[y & 3][x & 3] + 0.5) / 16 * 0.9 + 0.05, 0, n); }
static void sky (void)
{
    static unsigned char o[52 * 128]; int x, y;
    for (y = 0; y < 52; y++) for (x = 0; x < 128; x++) {
        double crag = 41 - 9 * noise (x / 16.0, 0, 8, 1, 41) - 5 * noise (x / 5.3334, 0, 24, 1, 42) - 2 * rnd (x, 0, 43), l = skycol (x, y, 88, 15, 8, 8) * 0.95;
        o[y * 128 + x] = y > crag ? (y > crag + 1.5 ? 0 : 1) : (int)clamp (floor (l * 7 + 0.5 + 0.35 * (((x ^ y) & 1) - 0.5)), 1, 7);
    }
    pgm ("sky", o, 128, 52);
}
static void plot (int x, int y, double l) { if (x >= 0 && x < 160 && y >= 0 && y < 102) pic[y * 160 + x] = dith (clamp (l, 0, 1), 15, x, y); }
/* the Rock: abbey and bell tower on a crag above the sea */
static int broken;
static double tower (double x, double y, double cx, double base, double s)
{   /* >0 inside; value is brightness */
    double u = (x - cx) / s, v = (base - y) / s, l;
    if (v < 0) return -1;
    if (broken && fabs (u) < 6 && v > 19 + 7 * noise (u * 0.6 + 20, 1, 99, 9, 71)) return -1;
    #define IN(c, w, h) (fabs (u - (c)) < (w) && v < (h))
    #define SPIRE(c, w, h0, h1) (v >= (h0) && v < (h1) && fabs (u - (c)) < (w) * (1 - (v - (h0)) / ((h1) - (h0))))
    if (IN (0, 5.0, 40) || SPIRE (0, 6.0, 40, 58)) {
        l = 0.16 + 0.30 * clamp ((u + 5) / 10, 0, 1);
        if (v > 28 && v < 37 && fabs (u) < 3.2 * sqrt (clamp ((37 - v) / 5, 0, 1))) {      /* belfry and bell */
            double b = 34.5 - v; l = 0.95; if (b > 0 && b < 5 && fabs (u) < 0.8 + b * 0.32) l = 0.05; }
        else if (fmod (v, 4) < 0.6) l *= 0.6;
        return l; }
    if (IN (-13, 8.5, 15) || SPIRE (-13, 9.5, 15, 25) || IN (12, 7.5, 12) || SPIRE (12, 8.5, 12, 20) || IN (-23, 2.0, 22) || SPIRE (-23, 2.6, 22, 32) || IN (21, 1.8, 18) || SPIRE (21, 2.4, 18, 27)) {
        l = 0.10 + 0.14 * clamp ((u + 25) / 50, 0, 1);
        if (v > 4 && v < 11 && fabs (fmod (u + 60, 5) - 2.5) < 0.8) l = 0.85;
        return l; }
    return -1;
}
static void rock (double cx, double base, double s, double mx, double my, double mr)
{
    int x, y;
    for (y = 0; y < 102; y++) for (x = 0; x < 160; x++) {
        double l = skycol (x + 0.5, y + 0.5, mx, my, mr, 999), t = tower (x + 0.5, y + 0.5, cx, base, s);
        double e = base - 1 + pow (fmax (0, fabs (x - cx) - 22 * s) / (13 * s), 1.5) * 15 + 5 * (noise (x / 6.0, 3, 999, 9, 51) - 0.4) * clamp (fabs (x - cx) / (22 * s), 0, 1), sea = 92;
        if (t >= 0) l = t;
        if (y >= e) { double f = noise (x / 3.0 - y / 7.0, y / 6.0, 999, 999, 52); l = 0.05 + 0.26 * f * clamp (1 - (y - e) / 34, 0.25, 1) + (y < e + 1.5 ? 0.14 : 0); }
        if (y >= sea) { l = 0.07 + 0.10 * noise (x / 5.0, y * 1.1, 999, 999, 53); if (fabs (x - mx) < 5 + (y - sea) * 1.4 && noise (x / 2.5, y * 1.7, 999, 999, 54) > 0.45) l = 0.62; }
        plot (x, y, l);
    }
}
/* carved capitals for the title: strokes on a 5 x 7 grid */
static const char *glyph (char c)
{
    switch (c) {
        case 'P': return "0006 0040 4042 4203 "; case 'A': return "0620 2046 1434 "; case 'L': return "0006 0646 ";
        case 'E': return "0006 0040 0333 0646 "; case 'C': return "4000 0006 0646 "; case 'H': return "0006 4046 0343 ";
        case 'O': return "0040 4046 4606 0600 "; case 'I': return "2026 1030 1636 "; case 'R': return "0006 0040 4042 4203 2346 ";
        case 'T': return "0040 2026 "; case 'N': return "0600 0046 4640 "; case 'D': return "0006 0030 3042 4244 4436 3606 "; }
    return "";
}
static double sdword (const char *w, double x, double y, double sx, double sy, double gap)
{
    double best = 99; int i;
    for (i = 0; w[i]; i++) { const char *g = glyph (w[i]); double ox = i * (4 * sx + gap);
        for (; *g; g += 5) { double ax = ox + (g[0] - '0') * sx, ay = (g[1] - '0') * sy, bx = ox + (g[2] - '0') * sx, by = (g[3] - '0') * sy, dx = bx - ax, dy = by - ay, t = clamp (((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1), d = hypot (x - ax - dx * t, y - ay - dy * t); if (d < best) best = d; } }
    return best;
}
static void word (const char *w, double ox, double oy, double sx, double sy, double gap, double th)
{
    int x, y;
    for (y = 0; y < 102; y++) for (x = 0; x < 160; x++) {
        double d = sdword (w, x + 0.5 - ox, y + 0.5 - oy, sx, sy, gap);
        if (d < th) plot (x, y, 0.98 - 0.40 * (y - oy) / (7 * sy) - 0.25 * clamp (d / th, 0, 1) + (noise (x / 2.0, y / 2.0, 999, 999, 61) - 0.5) * 0.18);
        else if (d < th + 1.3 || sdword (w, x - 0.8 - ox, y - 1.0 - oy, sx, sy, gap) < th + 0.4) plot (x, y, 0.0);
    }
}
static void panel (void (*f)(double, int), double pose, int arm, double cx, double scale, double ylo, double ang)
{   /* figure in front of whatever is in pic: height 1 unit = scale pixels */
    int x, y, i, j;
    f (pose, arm); rotc = cos (ang); rots = sin (ang);
    for (y = 0; y < 102; y++) for (x = 0; x < 160; x++) { double s = 0; int n = 0;
        for (j = 0; j < 3; j++) for (i = 0; i < 3; i++) { double l; int g; if (trace ((x + (i + .5) / 3 - cx) / scale, ylo + (102 - (y + (j + .5) / 3)) / scale, &l, &g)) { n++; s += l; } }
        if (n > 4) plot (x, y, s / n); }
    rotc = 1; rots = 0;
}
static void pictures (void)
{
    int x, y;
    rock (131, 76, 1.05, 60, 34, 20); word ("PALE", 7, 6, 4.9, 4.0, 9, 1.9); word ("CHOIR", 7, 40, 3.7, 3.4, 7.6, 1.8); pgm ("pc_title", pic, 160, 102);
    rock (80, 66, 1.25, 124, 22, 11); pgm ("pc_rock", pic, 160, 102);
    /* the Cantor before the great Bell */
    for (y = 0; y < 102; y++) for (x = 0; x < 160; x++) { double d = hypot ((x - 80) / 1.1, y - 34), l = 0.05 + 0.40 * exp (-d / 34) * (0.8 + 0.2 * cos (atan2 (y - 34, x - 80) * 14)); double v = y - 2, w = v < 0 ? 0 : v < 50 ? 26 + v * 0.45 + 9 * exp (-v / 7) * -1 : 48 + (v - 50) * 1.4; if (v < 62 && fabs (x - 80) < w) l = 0.13 + 0.22 * clamp (1 - fabs (x - 80 + 14) / 40, 0, 1) + ((y > 50 && y < 54) ? 0.12 : 0); plot (x, y, l); }
    panel (cantor, 0, 1, 80, 104, 0.10, 0); pgm ("pc_cantor", pic, 160, 102);
    /* three acolytes in a doorway of light */
    for (y = 0; y < 102; y++) for (x = 0; x < 160; x++) { double w = y < 40 ? 34 * sqrt (clamp ((y - 6) / 34.0, 0, 1)) : 34, d = fabs (x - 80); double l = d < w ? 0.88 - 0.003 * y : 0.06 + 0.16 * (((x / 14 + (y / 9 & 1) * 7) % 14 != 0) && y % 9 != 0) * exp (-(d - w) / 30) + 0.05 * rnd (x, y, 5); if (y > 90) l = 0.10 + 0.35 * exp (-fmax (0, d - w) / 14) * noise (x / 3.0, y / 2.0, 999, 999, 9); plot (x, y, l); }
    panel (acolyte, 1, 0, 42, 78, -0.02, 0.35); panel (acolyte, -1, 0, 119, 78, -0.02, -0.35); panel (acolyte, 0, 1, 80, 92, -0.02, 0); pgm ("pc_choir", pic, 160, 102);
    /* dawn: the tower broken */
    broken = 1; rock (80, 66, 1.25, 80, 40, 24); pgm ("pc_dawn", pic, 160, 102);
}

int main (int argc, char **argv)
{
    outdir = argc > 1 ? argv[1] : ".";
    GAIN = 1.2;
    actor ("ac", acolyte, 26, 40, 0.68, 1.06);
    actor ("pe", penitent, 26, 40, 0.65, 1.02);
    actor ("wa", warden, 30, 40, 0.80, 1.05);
    actor ("ca", cantor, 36, 44, 0.86, 1.05);
    GAIN = 1;
    things (); weapons (); textures (); sky ();
face ("face_1", 0, 0, 0, 0); face ("face_2", 0, -1, 0, 0); face ("face_3", 0, 1, 0, 0);
    face ("face_4", 0, 0, 0, 1); face ("face_5", 0, -1, 0, 1); face ("face_6", 0, 1, 0, 1);
    face ("face_7", 1, 0, 0, 1); face ("face_8", 0, 0, 1, 0);
    pictures ();
    return 0;
}
