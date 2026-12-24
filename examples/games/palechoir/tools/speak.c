/*
** SPDX-License-Identifier: MIT
**
** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.
** Provided under the MIT License; copy it into your own projects freely.
** See the LICENSE file in the examples directory.
*/

/* speak.c - the voices of Pale Choir: a formant synthesiser and a 4-bit ADPCM
** coder. No recordings are used.
**
**   speak OUTDIR [WAVDIR]     writes OUTDIR/voice.bin and game/voice.inc, .h;
**                             with WAVDIR also what the Lynx plays, as files
**
** A line is a row of phonemes, each with formant frequencies, a length and
** amounts of voice, breath and hiss. The tracks between them are smoothed, a
** glottal pulse or noise is sent through four resonators, and the result is
** brought down to 5555 Hz. s and sh are hissed lower than people do, because
** nothing above 2.7 kHz survives.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define OUTRATE 5555    /* timer reload 179 at 1 us, see speech.s */
#define OVER    4
#define FS      (OUTRATE * OVER)
#define MS1     (FS / 1000)     /* samples in a millisecond */

typedef struct { const char *n; int ms; double f1, f2, f3, av, ah, af, ff, fb; int stop; } Ph;
/*                    ms   F1    F2    F3   voice breath hiss at  width, stop */
static const Ph PH[] = {
    { "IY", 130,  280, 2250, 2890, 1.0, 0, 0,    0,    0, 0 },
    { "IH",  90,  400, 1920, 2560, 1.0, 0, 0,    0,    0, 0 },
    { "EH", 110,  550, 1770, 2490, 1.0, 0, 0,    0,    0, 0 },
    { "AE", 150,  690, 1660, 2490, 1.0, 0, 0,    0,    0, 0 },
    { "AA", 150,  710, 1100, 2540, 1.0, 0, 0,    0,    0, 0 },
    { "AO", 150,  570,  840, 2410, 1.0, 0, 0,    0,    0, 0 },
    { "AH", 100,  620, 1220, 2550, 1.0, 0, 0,    0,    0, 0 },
    { "AX",  60,  500, 1400, 2300, 0.8, 0, 0,    0,    0, 0 },
    { "UH", 100,  450, 1030, 2380, 1.0, 0, 0,    0,    0, 0 },
    { "UW", 140,  310,  870, 2250, 1.0, 0, 0,    0,    0, 0 },
    { "ER", 140,  470, 1270, 1540, 1.0, 0, 0,    0,    0, 0 },
    { "W",   70,  290,  610, 2150, 0.7, 0, 0,    0,    0, 0 },
    { "Y",   60,  260, 2200, 3000, 0.7, 0, 0,    0,    0, 0 },
    { "R",   75,  310, 1060, 1380, 0.7, 0, 0,    0,    0, 0 },
    { "L",   75,  310, 1050, 2880, 0.7, 0, 0,    0,    0, 0 },
    { "M",   80,  250, 1000, 2200, 0.45, 0, 0,   0,    0, 0 },
    { "N",   75,  250, 1500, 2500, 0.45, 0, 0,   0,    0, 0 },
    { "NG",  90,  250, 2000, 2700, 0.45, 0, 0,   0,    0, 0 },
    { "HH",  70,  500, 1500, 2500, 0, 0.5, 0,    0,    0, 0 },
    { "F",  100,  340, 1100, 2080, 0, 0, 0.16, 1500, 1600, 0 },
    { "TH", 100,  320, 1290, 2540, 0, 0, 0.15, 2000, 1400, 0 },
    { "S",  120,  320, 1390, 2530, 0, 0, 0.55, 2500,  350, 0 },
    { "SH", 120,  300, 1840, 2750, 0, 0, 0.60, 2150,  450, 0 },
    { "V",   65,  220, 1100, 2080, 0.45, 0, 0.06, 1500, 1600, 0 },
    { "DH",  50,  270, 1290, 2540, 0.5, 0, 0.05, 2000, 1400, 0 },
    { "Z",   90,  240, 1390, 2530, 0.35, 0, 0.45, 2500, 350, 0 },
    /* stops: silence (or a hum), then a burst of the hiss */
    { "P",   95,  200,  900, 2200, 0, 0, 0.40,  800,  900, 45 },
    { "T",   95,  200, 1700, 2600, 0, 0, 0.90, 2450,  600, 45 },
    { "K",  100,  200, 1500, 2300, 0, 0, 0.90, 1700,  500, 50 },
    { "B",   75,  200,  900, 2200, 0.25, 0, 0.35,  800, 900, 10 },
    { "D",   70,  200, 1700, 2600, 0.25, 0, 0.50, 2400, 600, 12 },
    { "G",   80,  200, 1500, 2300, 0.25, 0, 0.50, 1700, 500, 18 },
    { "CH", 130,  250, 1840, 2750, 0, 0, 0.90, 2200,  450, 75 },
    { "JH", 100,  250, 1840, 2750, 0.2, 0, 0.70, 2200, 450, 50 },
    { "_",   90,  400, 1400, 2400, 0, 0, 0,    0,    0, 0 },
    { 0 }
};

/* pitch, formant scale, length scale, breath, roughness, fall of the pitch */
typedef struct { const char *n; double f0, fs, len, br, rough, fall; } Voice;
static const Voice VOICES[] = {
    { "sister",   178, 1.10, 0.88, 0.05, 0.01, 0.22 },
    { "acolyte",  118, 1.00, 1.00, 0.06, 0.03, 0.18 },
    { "penitent", 145, 0.97, 1.15, 0.22, 0.10, 0.30 },
    { "warden",    74, 0.88, 1.10, 0.05, 0.06, 0.12 },
    { "cantor",    62, 0.82, 1.25, 0.10, 0.05, 0.10 },
    { 0 }
};

/* The lines. A quote marks the stressed sounds, a number after it stretches a
** sound by so many tenths. */
static const struct { const char *id, *voice, *ph; } LINES[] = {
    /* one for each pick-up, in the order of T_SOUP ... T_HALO; they wait for the
    ** jingle to end */
    { "SOUP",       "sister",   "_19 S 'UW P" },
    { "DRESSING",   "sister",   "_19 F 'IY L D _3 D R 'EH S IH NG" },
    { "ROUNDS",     "sister",   "_19 S 'EH N S ER _2 R 'AA UH N D Z" },
    { "FORK",       "sister",   "_19 DH AX T 'UW N IH NG _2 F 'AO R K" },
    { "SMG",        "sister",   "_19 S 'AH B M AX SH IY N _2 G 'AH N" },
    { "THURIBLE",   "sister",   "_19 DH AX TH 'UH R IH B AX L" },
    { "RELIC",      "sister",   "_19 AX R 'EH L IH K" },
    { "DIVINITY",   "sister",   "_19 D IH V 'IH N IH T IY" },
    /* what else she has to say */
    { "LOCKED",     "sister",   "IH T W 'AA N T S DH AX F 'AO R K" },
    { "HIDDEN",     "sister",   "AX HH 'IH D AX N W 'EH IY" },
    { "ASHES",      "sister",   "'AE SH AX Z T UW 'AE SH AX Z" },
    { "STIRS",      "sister",   "S 'AH M TH IH NG S T 'ER Z" },
    /* the choir, four for each: seen, seen, falls, falls */
    { "ACOLYTE",    "acolyte",  "HH 'EH R AX T IH K" },
    { "ACOLYTE2",   "acolyte",  "S 'AA IY L EH N S HH 'ER" },
    { "ACOLYTE3",   "acolyte",  "M 'AH DH ER15" },
    { "ACOLYTE4",   "acolyte",  "N 'AO UW16" },
    { "PENITENT",   "penitent", "F AO R G 'IH V M IY" },
    { "PENITENT2",  "penitent", "'EH N D IH T" },
    { "PENITENT3",  "penitent", "TH 'AE NG K Y UW15" },
    { "PENITENT4",  "penitent", "AE T L 'AE S T" },
    { "WARDEN",     "warden",   "N 'IY L" },
    { "WARDEN2",    "warden",   "S 'IH NG F AO R AH S" },
    { "WARDEN3",    "warden",   "DH AX B 'EH L15" },
    { "WARDEN4",    "warden",   "AA IY F 'AO L" },
    { "CANTOR",     "cantor",   "S 'IH NG W IH DH M 'IY" },
    { "CANTOR2",    "cantor",   "L 'AA UH D ER" },
    { "CANTOR3",    "cantor",   "DH AX S 'AO NG IH Z OH V ER" },
    { 0 }
};

#ifndef Q0
#define Q0      1.5     /* smallest step, and how the 8 of them grow */
#define QG      1.75
#define UP      1       /* how eagerly they do */
#define SHAPE   0.5     /* how far the coding noise is pushed to low frequencies */
#endif
#define TILT    0.85    /* brightness: the console's speaker is tiny */

static unsigned seed = 1;
static double rnd (void) { seed = seed * 1103515245u + 12345u; return ((seed >> 16) & 0x7FFF) / 16383.5 - 1; }

typedef struct { double y1, y2; } Res;
/* two-pole resonator with gain 1 at 0 Hz */
static double res (Res *r, double x, double f, double b)
{
    double c = -exp (-2 * M_PI * b / FS), q = 2 * exp (-M_PI * b / FS) * cos (2 * M_PI * f / FS);
    double y = (1 - q - c) * x + q * r->y1 + c * r->y2;
    r->y2 = r->y1; r->y1 = y; return y;
}
/* band-pass of the same shape, gain 1 at its peak */
static double band (Res *r, double x, double f, double b)
{
    double e = exp (-M_PI * b / FS), q = 2 * e * cos (2 * M_PI * f / FS);
    double y = (1 - e * e) * x + q * r->y1 - e * e * r->y2;
    r->y2 = r->y1; r->y1 = y; return y;
}

#define MAXT (FS * 3)
static double tr[8][MAXT / 20];         /* tracks, one value a millisecond */
enum { F1, F2, F3, AV, AH, AF, FF, FB };

static void smooth (double *a, int n, int w)
{
    static double t[MAXT / 20]; int i, j, p;
    for (p = 0; p < 2; p++) {
        for (i = 0; i < n; i++) { double s = 0; int c = 0; for (j = i - w; j <= i + w; j++) if (j >= 0 && j < n) { s += a[j]; c++; } t[i] = s / c; }
        memcpy (a, t, n * sizeof *a);
    }
}

/* Synthesises a line at FS; returns the number of samples */
static int synth (const char *line, const Voice *v, double *out)
{
    static double pitch[MAXT / 20]; char buf[200], *w; int n = 0, i, k, N; double phase = 0, per = 0, amp = 1;
    Res r1 = { 0 }, r2 = { 0 }, r3 = { 0 }, r4 = { 0 }, n1 = { 0 }, n2 = { 0 }, g = { 0 }; double last = 0;
    strcpy (buf, line);
    memset (tr, 0, sizeof tr);
    for (i = 0; i < 12; i++, n++) { tr[F1][n] = 400; tr[F2][n] = 1400; tr[F3][n] = 2400; tr[FF][n] = 2000; tr[FB][n] = 800; pitch[n] = 1; }
    for (w = strtok (buf, " "); w; w = strtok (0, " ")) {
        int st = *w == '\''; char nm[8]; const Ph *p; int ms; double x = 1;
        w += st; for (k = 0; w[k] && (w[k] < '0' || w[k] > '9'); k++) nm[k] = w[k]; nm[k] = 0;
        if (w[k]) x = atoi (w + k) / 10.0;
        if (!strcmp (nm, "OH")) strcpy (nm, "AO");
        for (p = PH; p->n && strcmp (p->n, nm); p++) ;
        if (!p->n) { fprintf (stderr, "no phoneme %s\n", nm); exit (1); }
        ms = (int)(p->ms * v->len * x * (st ? 1.25 : 1));
        for (i = 0; i < ms; i++, n++) {
            int hold = (int)(p->stop * v->len);
            tr[F1][n] = p->f1; tr[F2][n] = p->f2; tr[F3][n] = p->f3; tr[AV][n] = p->av * (st ? 1.15 : 0.9); tr[AH][n] = p->ah;
            tr[FF][n] = p->ff ? p->ff : 2000; tr[FB][n] = p->fb ? p->fb : 800;
            tr[AF][n] = p->stop ? (i < hold ? 0 : p->af * exp (-(i - hold) / (nm[1] == 'H' ? 60.0 : 16.0))) : p->af;
            if (p->stop && !p->av && i > hold + 12) tr[AH][n] = 0.35;      /* breath after p, t, k */
            pitch[n] = st ? 1.16 : 1;
        }
    }
    for (i = 0; i < 40; i++, n++) { tr[F1][n] = tr[F1][n - 1]; tr[F2][n] = tr[F2][n - 1]; tr[F3][n] = tr[F3][n - 1]; tr[FF][n] = tr[FF][n - 1]; tr[FB][n] = 800; pitch[n] = 1; }
    for (k = F1; k <= F3; k++) smooth (tr[k], n, 22);
    smooth (tr[AV], n, 6); smooth (tr[AH], n, 5); smooth (tr[AF], n, 2); smooth (pitch, n, 45);
    N = n * MS1;
    for (i = 0; i < N; i++) {
        int m = i / MS1; double s, e, x, y, f0, asp, t;
        f0 = v->f0 * pitch[m] * (1 + v->fall * (0.5 - (double)m / n));
        phase += 1.0 / FS;
        if (phase >= per) { phase -= per; per = 1 / (f0 * (1 + v->rough * rnd ())); amp = 1 + 3 * v->rough * rnd (); }
        t = phase / per;                                /* open for 60 % of the period */
        s = t < 0.6 ? t * t * (0.6 - t) * 46 : 0;
        e = (s - last) * 18 * amp; last = s;            /* with the lips' differentiation */
        asp = rnd () * (tr[AH][m] + v->br * tr[AV][m] * (t < 0.6 ? 1.3 : 0.4));
        x = e * tr[AV][m] + asp * 0.6;
        y = res (&r1, x, tr[F1][m] * v->fs, 70);
        y = res (&r2, y, tr[F2][m] * v->fs, 95);
        y = res (&r3, y, fmin (tr[F3][m] * v->fs, 2700), 140);
        y = res (&r4, y, 3500 * v->fs, 250);
        x = rnd () * tr[AF][m];
        y += band (&n1, x, tr[FF][m], tr[FB][m]) * 2.2 + band (&n2, x, tr[FF][m], tr[FB][m] * 2) * 0.5;
        out[i] = y;
    }
    (void)g;
    return N;
}

/* ---- to the rate of the Lynx ---------------------------------------------- */

static int resample (double *in, int n, double *out)
{
    enum { L = 64 }; static double h[2 * L + 1]; int i, j, m = n / OVER; double sum = 0, pk = 0, env = 0, prev = 0;
    for (i = -L; i <= L; i++) { double c = 2600.0 / FS * 2, x = i * c * M_PI; h[i + L] = (i ? sin (x) / x : 1) * (0.54 + 0.46 * cos (M_PI * i / L)); sum += h[i + L]; }
    for (i = 0; i < m; i++) { double s = 0; for (j = -L; j <= L; j++) if (i * OVER + j >= 0 && i * OVER + j < n) s += in[i * OVER + j] * h[j + L]; out[i] = s / sum; }
    for (i = 0; i < m; i++) { double x = out[i]; out[i] = x - TILT * prev; prev = x; }      /* brighter: a tiny speaker */
    /* even out the loudness, quick to fall and slow to rise */
    for (i = 0; i < m; i++) if (fabs (out[i]) > pk) pk = fabs (out[i]);
    { double *g = malloc (m * sizeof *g);
      for (i = 0; i < m; i++) { double a = fabs (out[i]) / pk; env = a > env ? a : env * exp (-1.0 / (0.030 * OUTRATE)); g[i] = 1 / pow (fmax (env, 0.06), 0.55); }
      for (i = 0; i < m; i++) out[i] *= g[i < m - 12 ? i + 12 : i];
      free (g); }
    for (pk = 0, i = 0; i < m; i++) if (fabs (out[i]) > pk) pk = fabs (out[i]);
    for (i = 0; i < m; i++) out[i] *= 112 / pk;
    return m;
}

/* ---- 4 bits a sample -------------------------------------------------------
** A code moves the output by an odd number of half steps, up or down; large
** moves lengthen the next steps, small ones shorten them. The coder keeps the
** best 24 ways to have come this far. The output must stay within a signed byte,
** since the player does not check. */

enum { NS = 8, NC = 16 };
static int delta[NS * NC], nexts[NS * NC];

static void tables (void)
{
    static const int grow[2][8] = { { -1, -1, -1, 0, 0, 1, 1, 2 }, { -1, -1, 0, 0, 1, 1, 2, 2 } };
    int s, c;
    for (s = 0; s < NS; s++) for (c = 0; c < NC; c++) {
        int m = c & 7, d = (int)(Q0 * pow (QG, s) * (m + 0.5) + 0.5), t = s + grow[UP][m];
        if (d < m) d = m;
        if (d > 127) d = 127;
        delta[s * NC + c] = c & 8 ? -d : d;
        nexts[s * NC + c] = (t < 0 ? 0 : t >= NS ? NS - 1 : t) * NC;
    }
}

typedef struct { double err, e1; int y, s, from; unsigned char c; } Node;
static int nodecmp (const void *a, const void *b) { double x = ((const Node*)a)->err, y = ((const Node*)b)->err; return x < y ? -1 : x > y; }

static int encode (const double *x, int n, unsigned char *out, double *dec)
{
    enum { W = 24 }; Node *h = malloc ((size_t)(n + 1) * W * sizeof *h), cand[W * NC]; int *cnt = malloc ((n + 1) * sizeof *cnt); int i, j, k, m, b;
    memset (h, 0, W * sizeof *h); cnt[0] = 1;
    for (i = 0; i < n; i++) {
        m = 0;
        for (j = 0; j < cnt[i]; j++) for (k = 0; k < NC; k++) {
            Node *f = &h[i * W + j], *t = &cand[m]; int y = f->y + delta[f->s + k]; double e;
            if (y > 127 || y < -128) continue;
            e = x[i] - y; t->e1 = e; t->y = y; t->s = nexts[f->s + k]; t->from = j; t->c = k;
            { double w = e - SHAPE * f->e1; t->err = f->err + w * w; m++; }      /* rumble hides better than hiss */
        }
        qsort (cand, m, sizeof *cand, nodecmp);
        for (cnt[i + 1] = 0, j = 0; j < m && cnt[i + 1] < W; j++) {             /* drop twins */
            for (k = 0; k < cnt[i + 1]; k++) if (h[(i + 1) * W + k].y == cand[j].y && h[(i + 1) * W + k].s == cand[j].s) break;
            if (k == cnt[i + 1]) h[(i + 1) * W + cnt[i + 1]++] = cand[j];
        }
    }
    memset (out, 0, n / 2 + 1);
    for (b = 0, i = n; i > 0; i--) { Node *t = &h[i * W + b]; dec[i - 1] = t->y; out[(i - 1) / 2] |= t->c << (((i - 1) & 1) * 4); b = t->from; }
    free (h); free (cnt);
    return n / 2;
}

static void put4 (FILE *f, unsigned v, int n) { while (n--) { fputc (v & 255, f); v >>= 8; } }
static void wav (const char *name, const double *x, int n, double scale)
{
    FILE *f = fopen (name, "wb"); int i;
    if (!f) { perror (name); exit (1); }
    fwrite ("RIFF", 1, 4, f); put4 (f, 36 + n * 2, 4); fwrite ("WAVEfmt ", 1, 8, f); put4 (f, 16, 4); put4 (f, 1, 2); put4 (f, 1, 2);
    put4 (f, OUTRATE, 4); put4 (f, OUTRATE * 2, 4); put4 (f, 2, 2); put4 (f, 16, 2); fwrite ("data", 1, 4, f); put4 (f, n * 2, 4);
    for (i = 0; i < n; i++) put4 (f, (unsigned)(int)(x[i] * scale) & 0xFFFF, 2);
    fclose (f);
}

static void row (FILE *f, const char *label, const int *v, int n)
{
    int i;
    fprintf (f, "%s:\n", label);
    for (i = 0; i < n; i++) fprintf (f, "%s%d%s", i % 16 ? "," : "        .byte   ", v[i] & 255, i % 16 == 15 || i == n - 1 ? "\n" : "");
}

int main (int argc, char **argv)
{
    static double a[MAXT], b[MAXT], d[MAXT]; static unsigned char o[MAXT]; char nm[300]; const char *lic = " Generated by tools/speak.c - do not edit.";
    FILE *bin, *inc, *h; int i, n, at = 0, blk[64], off[64], len[64];
    if (argc < 2) return 1;
    tables ();
    sprintf (nm, "%s/voice.bin", argv[1]); bin = fopen (nm, "wb"); inc = fopen ("game/voice.inc", "w"); h = fopen ("game/voice.h", "w");
    if (!bin || !inc || !h) { perror ("speak"); return 1; }
    fprintf (h, "/*\n** SPDX-License-Identifier: MIT\n**\n** Lynx Game Development SDK example/template, (c) 2026 the lynxcc authors.\n** Provided under the MIT License; copy it into your own projects freely.\n** See the LICENSE file in the examples directory.\n**\n**%s\n*/\n\n", lic);
    for (i = 0; LINES[i].id; i++) {
        const Voice *v = VOICES; double e = 0, s = 0; int j;
        while (v->n && strcmp (v->n, LINES[i].voice)) v++;
        seed = 77 + i;
        n = resample (a, synth (LINES[i].ph, v, a), b);
        /* whole groups of 16 bytes, ending in silence */
        while (n % 32) b[n++] = 0;
        for (j = 0; j < 32; j++) b[n - 1 - j] *= j / 32.0;
        encode (b, n, o, d);
        for (j = 0; j < n; j++) { s += b[j] * b[j]; e += (b[j] - d[j]) * (b[j] - d[j]); }
        fwrite (o, 1, n / 2, bin);
        blk[i] = at / 1024; off[i] = at % 1024 / 4; len[i] = n / 32; at += n / 2;
        if (n / 32 > 255) { fprintf (stderr, "%s is too long\n", LINES[i].id); return 1; }
        fprintf (h, "#define V_%-15s %d\n", LINES[i].id, i + 1);
        printf ("%-10s %4.2f s, %4d bytes, signal %4.1f dB over the coding noise\n", LINES[i].id, (double)n / OUTRATE, n / 2, 10 * log10 (s / e));
        if (argc > 2) { sprintf (nm, "%s/%02d_%s.wav", argv[2], i + 1, LINES[i].id); wav (nm, d, n, 250); }
    }
    fprintf (inc, ";%s\n        .rodata\n", lic);
    row (inc, "v_block", blk, i); row (inc, "v_offset", off, i); row (inc, "v_length", len, i);
    row (inc, "v_delta", delta, NS * NC); row (inc, "v_next", nexts, NS * NC);
    printf ("voices: %d lines, %d bytes\n", i, at);
    fclose (bin); fclose (inc); fclose (h);
    return 0;
}
