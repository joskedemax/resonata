// Host-side behavioural tests for the Resonata DSP core.  Build with
// `make test` (needs a native g++).  No hardware involved: the DelayEngine is
// driven directly with synthetic signals.
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "dsp/delay_engine.h"
#include "dsp/rings_body.h"
#include "dsp/halo.h"
#include "panel_logic.h"
#include "rings/resources.h"
#include "beads/resources.h"

using namespace rdsp;

static int failures = 0;
#define CHECK(cond, ...)                                        \
    do                                                          \
    {                                                           \
        if(!(cond))                                             \
        {                                                       \
            failures++;                                         \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);       \
            printf(__VA_ARGS__);                                \
            printf("\n");                                       \
        }                                                       \
    } while(0)

static constexpr float  kSr    = 48000.0f;
static constexpr size_t kBlock = 48;

static float* g_mem_l = new float[cfg::kMaxDelaySamples];
static float* g_mem_r = new float[cfg::kMaxDelaySamples];

struct Rig
{
    DelayEngine* eng;
    Params       p;
    Rig()
    {
        eng = new DelayEngine;
        eng->Init(kSr, g_mem_l, g_mem_r, cfg::kMaxDelaySamples);
        p.mix = 1.0f;
    }
    ~Rig() { delete eng; }
    // Run n samples of (inL, inR) and append outputs.
    void Run(const std::vector<float>& inl, const std::vector<float>& inr,
             std::vector<float>& outl, std::vector<float>& outr)
    {
        float ol[kBlock], orr[kBlock];
        for(size_t i = 0; i + kBlock <= inl.size(); i += kBlock)
        {
            eng->Process(&inl[i], &inr[i], ol, orr, kBlock, p);
            p.clock_tick = p.tap = false;
            outl.insert(outl.end(), ol, ol + kBlock);
            outr.insert(outr.end(), orr, orr + kBlock);
        }
    }
    void Settle(size_t n)
    {
        std::vector<float> z(n, 0.0f), a, b;
        Run(z, z, a, b);
    }
};

static bool Finite(const std::vector<float>& v)
{
    for(float x : v)
        if(!std::isfinite(x))
            return false;
    return true;
}
static float Peak(const std::vector<float>& v, size_t from, size_t to)
{
    float m = 0;
    for(size_t i = from; i < to && i < v.size(); i++)
        m = std::max(m, fabsf(v[i]));
    return m;
}

static float Rms(const std::vector<float>& v, size_t from, size_t to)
{
    double acc = 0;
    for(size_t i = from; i < to && i < v.size(); i++)
        acc += double(v[i]) * v[i];
    return sqrtf(float(acc / double(to - from)));
}

static void TestEchoTiming()
{
    printf("echo timing\n");
    Rig r;
    r.p.time    = 1000;
    r.p.repeats = 0.5f;
    r.Settle(48000); // let the read head glide from its initial position
    const size_t       n     = 8000;
    const size_t       burst = 96; // 2 ms of 1 kHz, Hann windowed
    std::vector<float> il(n, 0.0f), ir(n, 0.0f), ol, orr;
    for(size_t i = 0; i < burst; i++)
        il[i] = ir[i] = sinf(2 * kPi * 1000.0f * i / kSr) * 0.5f * (1 - cosf(2 * kPi * i / burst));
    r.Run(il, ir, ol, orr);
    CHECK(Finite(ol) && Finite(orr), "non-finite output");
    // Each echo should occupy [t, t+burst): compare RMS inside vs. just before.
    const float e0 = Rms(il, 0, burst);
    const float e1 = Rms(ol, 1000, 1000 + burst), e2 = Rms(ol, 2000, 2000 + burst);
    const float gap = Rms(ol, 1000 + burst + 50, 2000 - 50);
    printf("  burst rms %.3f  echo1 %.3f  echo2 %.3f  between %.4f\n", e0, e1, e2, gap);
    CHECK(e1 > 0.9f * e0 && e1 < 1.1f * e0, "first echo level %.3f vs input %.3f", e1, e0);
    CHECK(e2 / e1 > 0.45f && e2 / e1 < 0.55f, "repeat ratio %.3f, expected ~0.5", e2 / e1);
    CHECK(gap < 0.02f, "signal between echoes: %.4f", gap);
    const float r1 = Rms(orr, 1000, 1000 + burst);
    CHECK(r1 > 0.9f * e0, "R first echo level %.3f", r1);
}

static void TestRunawayStability(BodyModel mode, const char* name)
{
    printf("runaway stability (%s)\n", name);
    Rig r;
    // L is consonant with the 220 Hz resonator (100 ms = 22 cycles), R is not;
    // only L is required to keep ringing.  See docs/DESIGN.md, "pitch vs time".
    r.p.time      = 4800;
    r.p.repeats   = cfg::kMaxRepeats;
    r.p.halo      = 1.0f;
    r.p.color     = 0.75f;
    r.p.model     = mode;
    r.p.reso_note = 57.0f;
    r.Settle(48000);
    const size_t       n = 48000 * 6;
    std::vector<float> il(n), ir(n), ol, orr;
    srand(1);
    for(size_t i = 0; i < n; i++)
    {
        // 2 s of loud noise, then silence: the loop must self-limit, not explode.
        const float g = i < 96000 ? 0.9f : 0.0f;
        il[i]         = g * (2.0f * rand() / RAND_MAX - 1.0f);
        ir[i]         = g * (2.0f * rand() / RAND_MAX - 1.0f);
    }
    r.Run(il, ir, ol, orr);
    CHECK(Finite(ol) && Finite(orr), "non-finite output");
    const float pk = std::max(Peak(ol, 0, n), Peak(orr, 0, n));
    printf("  peak %.3f, tail peak %.3f\n", pk, Peak(ol, n - 48000, n));
    CHECK(pk < 1.6f, "peak %.3f exceeds limiter ceiling", pk);
    CHECK(Peak(ol, n - 48000, n) > 0.05f, "runaway feedback should keep ringing");
}

static void TestHold()
{
    printf("hold\n");
    Rig r;
    r.p.time    = 2400;
    r.p.repeats = 0.3f;
    r.Settle(48000);
    // 1 s of a 440 Hz tone, then HOLD with silence for 4 s.
    std::vector<float> il(48000), ir(48000), ol, orr;
    for(size_t i = 0; i < il.size(); i++)
        il[i] = ir[i] = 0.5f * sinf(2 * kPi * 440.0f * i / kSr);
    r.Run(il, ir, ol, orr);
    r.p.hold = true;
    std::vector<float> z(48000 * 4, 0.0f), hl, hr;
    r.Run(z, z, hl, hr);
    const float early = Peak(hl, 0, 24000), late = Peak(hl, hl.size() - 24000, hl.size());
    printf("  held level early %.3f late %.3f\n", early, late);
    CHECK(late > 0.6f * early, "HOLD decays too much: %.3f -> %.3f", early, late);
    CHECK(late < 1.3f, "HOLD level grew: %.3f", late);
    // Release: with repeats 0.3 it should die away within 2 s.
    r.p.hold = false;
    std::vector<float> z2(96000, 0.0f), rl, rr;
    r.Run(z2, z2, rl, rr);
    CHECK(Peak(rl, 72000, 96000) < 0.05f, "did not decay after HOLD release: %.3f", Peak(rl, 72000, 96000));
}

// ---- the Rings wrapper: do the figures it reports match what it does? -------
static RingsBody* MakeBody(BodyModel m, float note, float structure, float damping, float brightness)
{
    RingsBody* b = new RingsBody;
    b->Init(kSr);
    b->SetInputHighpass(cfg::kBodyHpHz);
    b->SetModel(m);
    b->SetNote(note);
    b->SetStructure(structure);
    b->SetBrightness(brightness);
    b->SetDamping(damping);
    b->SetPosition(cfg::kBodyPosition);
    float z[kBlock] = {0}, l[kBlock], r[kBlock];
    for(int i = 0; i < 4; i++)
        b->Process(z, l, r, kBlock); // let it report its figures
    return b;
}

/** Steady-state gain of (L+R) * peak_scale for a sine at `f` cycles/sample. */
static float ReturnGain(BodyModel m, float note, float structure, float damping, float f)
{
    RingsBody*   b = MakeBody(m, note, structure, damping, 0.6f);
    const size_t n = static_cast<size_t>(kSr * 8.0f);
    float        in[kBlock], l[kBlock], r[kBlock], pk = 0;
    for(size_t i = 0; i + kBlock <= n; i += kBlock)
    {
        for(size_t k = 0; k < kBlock; k++)
            in[k] = sinf(2 * kPi * f * static_cast<float>(i + k));
        b->Process(in, l, r, kBlock);
        if(i > n - 9600)
            for(size_t k = 0; k < kBlock; k++)
                pk = std::max(pk, fabsf((l[k] + r[k]) * b->peak_scale()));
    }
    delete b;
    return pk;
}

static const char* ModelName(BodyModel m)
{
    return m == BodyModel::MODAL ? "modal" : (m == BodyModel::SYMPATHETIC ? "sympathetic" : "string");
}

// What goes back into the loop is the body scaled by peak_scale().  It must be
// about 1 at the frequency the delay is tuned to and must not exceed it nearby,
// or the loop gain is not what config.h says.
static void TestBodyReturn()
{
    printf("resonator: band returned to the loop\n");
    struct Case { BodyModel m; float structure; };
    const Case cases[] = {{BodyModel::MODAL, 0.25f}, {BodyModel::MODAL, 0.6f}, {BodyModel::SYMPATHETIC, 0.0f},
                          {BodyModel::SYMPATHETIC, 0.6f}, {BodyModel::STRING, 0.25f}};
    for(const Case& c : cases)
        for(float note : {40.0f, 69.0f})
        {
            const float damping = 0.42f;
            RingsBody*  b       = MakeBody(c.m, note, c.structure, damping, 0.6f);
            const float f       = b->align_freq();
            delete b;
            const float at = ReturnGain(c.m, note, c.structure, damping, f);
            // half a cent either side: the resonance must really be where it says
            const float below = ReturnGain(c.m, note, c.structure, damping, f * powf(2.0f, -0.5f / 1200.0f));
            const float above = ReturnGain(c.m, note, c.structure, damping, f * powf(2.0f, 0.5f / 1200.0f));
            const float far   = ReturnGain(c.m, note, c.structure, damping, f * powf(2.0f, 50.0f / 1200.0f));
            printf("  %-11s structure %.2f note %2.0f: tuned to %7.2f Hz, gain there %.2f (half a cent off: %.2f / %.2f, 50 cents off: %.2f)\n",
                   ModelName(c.m), c.structure, note, f * kSr, at, below, above, far);
            CHECK(at > 0.7f && at < 1.3f, "%s: gain at the tuned frequency is %.2f, want about 1", ModelName(c.m), at);
            CHECK(below < at * 1.1f && above < at * 1.1f, "%s: the resonance is not where the wrapper says", ModelName(c.m));
            CHECK(far < 0.5f * at, "%s: no resonance at the tuned frequency", ModelName(c.m));
        }
}

// What you hear is the body scaled by send_scale(): for noise in, the output
// should carry about half the input's power (see rings_body.h).
static void TestBodySendLevel()
{
    printf("resonator: send level for broadband input\n");
    for(BodyModel m : {BodyModel::MODAL, BodyModel::SYMPATHETIC, BodyModel::STRING})
    {
        double lo = 99, hi = -99;
        for(float note : {40.0f, 57.0f, 76.0f})
            for(float damping : {0.2f, 0.42f})
                for(float structure : {0.25f, 0.6f})
                    for(float brightness : {0.3f, 0.8f})
                    {
                        if(m == BodyModel::STRING && structure != 0.25f)
                            continue;
                        RingsBody*   b = MakeBody(m, note, structure, damping, brightness);
                        const size_t n = static_cast<size_t>(kSr * 4.0f);
                        float        in[kBlock], l[kBlock], r[kBlock];
                        double       pin = 0, pout = 0;
                        srand(11);
                        for(size_t i = 0; i + kBlock <= n; i += kBlock)
                        {
                            for(size_t k = 0; k < kBlock; k++)
                                in[k] = 2.0f * rand() / RAND_MAX - 1.0f;
                            b->Process(in, l, r, kBlock);
                            if(i >= n / 2)
                            {
                                const float sc = b->send_scale();
                                for(size_t k = 0; k < kBlock; k++)
                                {
                                    pin += in[k] * in[k];
                                    pout += (l[k] * l[k] + r[k] * r[k]) * sc * sc;
                                }
                            }
                        }
                        delete b;
                        const double db = 10 * log10(pout / (0.5 * pin));
                        lo = std::min(lo, db);
                        hi = std::max(hi, db);
                    }
        printf("  %-11s %+.1f .. %+.1f dB from target\n", ModelName(m), lo, hi);
        CHECK(lo > -8.0 && hi < 8.0, "%s send level strays %.1f .. %.1f dB", ModelName(m), lo, hi);
    }
}

static std::vector<float> DrumHits(size_t n, int hits)
{
    std::vector<float> v(n, 0.0f);
    srand(5);
    for(int h = 0; h < hits; h++)
    {
        const size_t t0 = 24000 + h * 19200;
        for(size_t i = 0; i < 4800 && t0 + i < n; i++)
            v[t0 + i] = 0.6f * expf(-static_cast<float>(i) / 800.0f) * (2.0f * rand() / RAND_MAX - 1.0f);
    }
    return v;
}

// The point of the whole design: with a resonator on, the loop must drone at
// any pitch and any delay time once REPEATS is high enough, and must not when
// it is low.  Delay times and pitches here are deliberately unrelated.
static void TestDrone(BodyModel model)
{
    printf("resonator: drone (%s)\n", ModelName(model));
    const float structure = model == BodyModel::MODAL ? 0.25f : (model == BodyModel::SYMPATHETIC ? 0.3f : 0.25f);
    int         n = 0, high = 0, low = 0;
    for(float halo : {0.0f, 0.6f})
        for(float time_ms : {37.0f, 139.5f, 430.0f})
            for(float note : {41.0f, 57.0f, 66.0f, 80.0f})
            {
                for(int pass = 0; pass < 2; pass++)
                {
                    Rig r;
                    r.p.model     = model;
                    r.p.structure = structure;
                    r.p.halo      = halo;
                    r.p.reso_note = note;
                    r.p.time      = time_ms * 48.0f;
                    r.p.color     = 0.55f;
                    r.p.repeats   = pass == 0 ? 0.92f : 0.5f;
                    std::vector<float> in = DrumHits(48000 * 10, 3), ol, orr;
                    r.Run(in, in, ol, orr);
                    CHECK(Finite(ol) && Finite(orr), "non-finite");
                    CHECK(Peak(ol, 0, ol.size()) < 1.2f, "drone exceeds the output ceiling");
                    const float mid = Rms(ol, 48000 * 4, 48000 * 6), late = Rms(ol, 48000 * 8, 48000 * 10);
                    if(pass == 0 && late > 0.7f * mid && late > 0.02f)
                        high++;
                    if(pass == 1 && late < 0.3f * mid)
                        low++;
                }
                n++;
            }
    // Rings POSITION changes which partials ring (and so the modal body's peak
    // gain): the drone must still lock and still fade across its range.
    for(float position : {0.05f, 0.5f, 0.95f})
    {
        for(int pass = 0; pass < 2; pass++)
        {
            Rig r;
            r.p.model     = model;
            r.p.structure = structure;
            r.p.position  = position;
            r.p.reso_note = 57.0f;
            r.p.time      = 139.5f * 48.0f;
            r.p.color     = 0.55f;
            r.p.repeats   = pass == 0 ? 0.92f : 0.5f;
            std::vector<float> in = DrumHits(48000 * 10, 3), ol, orr;
            r.Run(in, in, ol, orr);
            CHECK(Finite(ol) && Finite(orr), "non-finite");
            const float mid = Rms(ol, 48000 * 4, 48000 * 6), late = Rms(ol, 48000 * 8, 48000 * 10);
            if(pass == 0 && late > 0.7f * mid && late > 0.02f)
                high++;
            if(pass == 1 && late < 0.3f * mid)
                low++;
            // neither side of the send may go silent
            if(pass == 1)
            {
                const float l = Rms(ol, 24000, 96000), rr = Rms(orr, 24000, 96000);
                CHECK(l > 0.25f * rr && rr > 0.25f * l, "%s at POSITION %.2f: lopsided send, L %.4f R %.4f",
                      ModelName(model), position, l, rr);
            }
        }
        n++;
    }
    printf("  sustains at REPEATS 0.92 in %d of %d cases, fades at 0.50 in %d of %d\n", high, n, low, n);
    CHECK(high >= n - 1, "%s drone locked in only %d of %d cases", ModelName(model), high, n);
    CHECK(low == n, "%s loop failed to fade at REPEATS 0.5 in %d of %d cases", ModelName(model), n - low, n);
}

static double PitchedShare(const std::vector<float>& v, size_t from, size_t n, double f0)
{
    double tot = 0, tonal = 0;
    for(size_t i = 0; i < n; i++)
        tot += v[from + i] * v[from + i];
    for(int h = 1; h <= 12; h++)
    {
        double re = 0, im = 0;
        for(size_t i = 0; i < n; i++)
        {
            re += v[from + i] * cos(2 * M_PI * f0 * h * i / kSr);
            im += v[from + i] * sin(2 * M_PI * f0 * h * i / kSr);
        }
        tonal += (re * re + im * im) * 2 / n;
    }
    return tonal / (tot + 1e-20);
}

// At an ordinary REPEATS setting the resonator must be plainly audible: the
// echoes of one drum hit should carry the note, and be about as loud as plain
// echoes or louder.  And what is not on the note must still repeat as usual.
static void TestTunedEchoes()
{
    printf("resonator: ordinary echoes\n");
    const float time = 281.9f * 48.0f;
    std::vector<float> plain;
    {
        Rig r;
        r.p.time = time;
        r.p.repeats = 0.6f;
        std::vector<float> in = DrumHits(48000 * 3, 1), orr;
        r.Run(in, in, plain, orr);
    }
    const size_t e1 = 24000 + static_cast<size_t>(time), e3 = 24000 + static_cast<size_t>(3 * time);
    for(BodyModel m : {BodyModel::MODAL, BodyModel::SYMPATHETIC, BodyModel::STRING})
    {
        Rig r;
        r.p.model     = m;
        r.p.structure = 0.25f;
        r.p.halo      = 0.3f;
        r.p.color     = 0.55f;
        r.p.reso_note = 57.0f; // 220 Hz
        r.p.time      = time;
        r.p.repeats   = 0.6f;
        std::vector<float> in = DrumHits(48000 * 3, 1), ol, orr;
        r.Run(in, in, ol, orr);
        const double s1 = PitchedShare(ol, e1, 9600, 220.0), s3 = PitchedShare(ol, e3, 9600, 220.0);
        const float  l3 = Rms(ol, e3, e3 + 9600), p3 = Rms(plain, e3, e3 + 9600);
        printf("  %-11s first echo %2.0f%% on the note, third echo %2.0f%%; third echo level %.4f (plain delay %.4f)\n",
               ModelName(m), 100 * s1, 100 * s3, l3, p3);
        CHECK(s3 > 0.12, "%s: third echo is only %.0f%% on the note", ModelName(m), 100 * s3);
        CHECK(l3 > 0.8f * p3, "%s: echoes are quieter than plain ones (%.4f vs %.4f)", ModelName(m), l3, p3);
        if(m != BodyModel::MODAL)
            CHECK(s1 > 0.25, "%s: first echo is only %.0f%% on the note", ModelName(m), 100 * s1);
    }
    CHECK(PitchedShare(plain, e1, 9600, 220.0) < 0.05, "plain echo should not be pitched");

    // Off the note: a 1 kHz tone burst (between the 880 and 1100 Hz harmonics
    // of the string, and long enough to be narrow) must still come back at
    // REPEATS times its previous level, as it does without a resonator.
    Rig r;
    r.p.model     = BodyModel::STRING;
    r.p.structure = 0.25f;
    r.p.reso_note = 57.0f;
    r.p.time      = 4800;
    r.p.repeats   = 0.5f;
    r.Settle(48000);
    const size_t       burst = 960; // 20 ms
    std::vector<float> il(14400, 0.0f), ol, orr;
    for(size_t i = 0; i < burst; i++)
        il[i] = sinf(2 * kPi * 1000.0f * i / kSr) * 0.5f * (1 - cosf(2 * kPi * i / burst));
    r.Run(il, il, ol, orr);
    // the delay is rounded to the note's period, so look for the echoes
    size_t p1 = 4300, p2 = 9100;
    for(size_t i = 4300; i < 5300; i += 8)
        if(Rms(ol, i, i + burst) > Rms(ol, p1, p1 + burst))
            p1 = i;
    for(size_t i = p1 + 4300; i < p1 + 5300 && i + burst < ol.size(); i += 8)
        if(Rms(ol, i, i + burst) > Rms(ol, p2, p2 + burst))
            p2 = i;
    const float ratio = Rms(ol, p2, p2 + burst) / Rms(ol, p1, p1 + burst);
    printf("  off the note: echoes at %zu and %zu samples, ratio %.2f (REPEATS 0.50)\n", p1, p2, ratio);
    CHECK(ratio > 0.4f && ratio < 0.6f, "off-note content should repeat at REPEATS: ratio %.2f", ratio);
}

// Shift layer: ring level (FSU + Blend) and ring time (FSU + Regen).
static void TestRingLevelAndTime()
{
    printf("resonator: ring level and ring time\n");
    const float  time = 281.9f * 48.0f;
    const size_t e1   = 24000 + static_cast<size_t>(time);
    // Ring level: from plain echo, through the default, to resonator only.
    double share[3];
    int    k = 0;
    for(float level : {0.0f, 0.5f, 1.0f})
    {
        Rig r;
        r.p.model      = BodyModel::SYMPATHETIC;
        r.p.structure  = 0.25f;
        r.p.reso_note  = 57.0f;
        r.p.time       = time;
        r.p.repeats    = 0.6f;
        r.p.ring_level = level;
        std::vector<float> in = DrumHits(48000 * 3, 1), ol, orr;
        r.Run(in, in, ol, orr);
        CHECK(Finite(ol) && Finite(orr), "non-finite");
        CHECK(Peak(ol, 0, ol.size()) < 1.2f, "ring level %.1f exceeds the output ceiling", level);
        share[k++] = PitchedShare(ol, e1, 9600, 220.0);
    }
    printf("  first echo on the note at ring level 0 / 0.5 / 1: %.0f%% / %.0f%% / %.0f%%\n", 100 * share[0],
           100 * share[1], 100 * share[2]);
    CHECK(share[0] < 0.15, "ring level 0 should leave the plain echo: %.0f%% on the note", 100 * share[0]);
    // (Even with the plain echo gone the strings' own attack is noisy, so the
    // share levels off around a half.)
    CHECK(share[1] > share[0] + 0.2 && share[2] > share[1] + 0.04, "ring level should bring the note in step by step");

    // Ring time: one echo (REPEATS 0), how much is still ringing half a second later?
    for(BodyModel m : {BodyModel::MODAL, BodyModel::SYMPATHETIC})
    {
        float late[3];
        k = 0;
        for(float bias : {-1.0f, 0.0f, 1.0f})
        {
            Rig r;
            r.p.model     = m;
            r.p.structure = 0.25f;
            r.p.reso_note = 57.0f;
            r.p.time      = time;
            r.p.repeats   = 0.3f;
            r.p.ring_bias = bias;
            std::vector<float> in = DrumHits(48000 * 3, 1), ol, orr;
            r.Run(in, in, ol, orr);
            CHECK(Finite(ol), "non-finite");
            late[k++] = Rms(ol, e1 + 48000, e1 + 72000); // 1.0 to 1.5 s after the first echo
        }
        printf("  %-11s level 1 to 1.5 s after the first echo, ring time short / default / long: %.5f / %.5f / %.5f\n",
               ModelName(m), late[0], late[1], late[2]);
        CHECK(late[2] > 3.0f * late[0], "%s: ring time has too little effect", ModelName(m));
        CHECK(late[1] >= late[0] && late[2] >= late[1], "%s: ring time is not monotonic", ModelName(m));
    }

    // The drone must still lock, and the loop must still fade, at both extremes.
    for(BodyModel m : {BodyModel::MODAL, BodyModel::SYMPATHETIC, BodyModel::STRING})
    {
        int n = 0, high = 0, low = 0;
        for(float bias : {-1.0f, 1.0f})
            for(float structure : {0.05f, 0.25f})
                for(float note : {45.0f, 62.0f})
                {
                    if(m == BodyModel::STRING && structure != 0.25f)
                        continue;
                    for(int pass = 0; pass < 2; pass++)
                    {
                        Rig r;
                        r.p.model     = m;
                        r.p.structure = structure;
                        r.p.reso_note = note;
                        r.p.time      = 139.5f * 48.0f;
                        r.p.halo      = 0.3f;
                        r.p.color     = 0.55f;
                        r.p.ring_bias = bias;
                        r.p.repeats   = pass == 0 ? 0.92f : 0.5f;
                        std::vector<float> in = DrumHits(48000 * 10, 3), ol, orr;
                        r.Run(in, in, ol, orr);
                        CHECK(Finite(ol) && Finite(orr), "non-finite");
                        const float mid = Rms(ol, 48000 * 4, 48000 * 6), late = Rms(ol, 48000 * 8, 48000 * 10);
                        if(pass == 0 && late > 0.7f * mid && late > 0.02f)
                            high++;
                        if(pass == 1 && late < 0.3f * mid)
                            low++;
                    }
                    n++;
                }
        printf("  %-11s at the shortest and longest ring: sustains at REPEATS 0.92 in %d of %d, fades at 0.50 in %d of %d\n",
               ModelName(m), high, n, low, n);
        CHECK(high >= n - 1, "%s: drone locked in only %d of %d cases at the ring-time extremes", ModelName(m), high, n);
        CHECK(low == n, "%s: loop failed to fade in %d of %d cases at the ring-time extremes", ModelName(m), n - low, n);
    }
}

static void FFT(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for(size_t i = 1, j = 0; i < n; i++)
    {
        size_t bit = n >> 1;
        for(; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if(i < j)
            std::swap(a[i], a[j]);
    }
    for(size_t len = 2; len <= n; len <<= 1)
    {
        const double               ang = -2 * M_PI / len;
        const std::complex<double> wl(cos(ang), sin(ang));
        for(size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1);
            for(size_t j = 0; j < len / 2; j++)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j]           = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// The reverb in HALO must keep to its gain ceiling at every frequency, or the
// loop's tipping point moves with the decay setting.  Measure |H_L + H_R| of the reverb part from the
// impulse response (the diffusers are allpass and do not change it).
static void TestHaloReverbGain()
{
    printf("halo reverb gain\n");
    const size_t N = 1 << 17;
    for(float halo : {0.7f, 1.0f})
        for(float color : {0.1f, 0.9f})
        {
            Halo* h = new Halo;
            h->Init(kSr);
            h->Set(halo, color);
            std::vector<float> l(N, 0.0f), r(N, 0.0f);
            // Let the blend settle on silence, then fire the impulse.
            for(size_t i = 0; i < 9600; i += kBlock)
                h->Process(&l[i], &r[i], kBlock);
            std::fill(l.begin(), l.end(), 0.0f);
            std::fill(r.begin(), r.end(), 0.0f);
            l[0] = r[0] = 0.5f;
            for(size_t i = 0; i + kBlock <= N; i += kBlock)
                h->Process(&l[i], &r[i], kBlock);
            CHECK(Finite(l) && Finite(r), "non-finite");
            std::vector<std::complex<double>> a(N);
            for(size_t i = 0; i < N; i++)
                a[i] = l[i] + r[i];
            FFT(a);
            double pk = 0, e = 0;
            for(size_t i = 1; i < N / 2; i++)
            {
                pk = std::max(pk, std::abs(a[i]));
                e += std::norm(a[i]);
            }
            const double rms = sqrt(e / (N / 2));
            const float  rv  = (halo - cfg::kHaloReverbStart) / (1.0f - cfg::kHaloReverbStart) * cfg::kHaloReverbBlend;
            // Whole-HALO ceiling: dry share + reverb share at its peak.
            const double ceiling = (1.0 - rv) + rv * cfg::kReverbPeakGain;
            printf("  halo %.1f color %.1f: peak %.2f (ceiling %.2f), average %.2f\n", halo, color, pk, ceiling, rms);
            CHECK(pk < ceiling * 1.2, "HALO peak gain %.2f exceeds ceiling %.2f", pk, ceiling);
            CHECK(rms > 0.3, "HALO average gain %.2f: the wash is too quiet", rms);
            delete h;
        }
}

static void TestReverbInLoop()
{
    printf("halo reverb in loop\n");
    // Full HALO, no resonator: the wash must die below the tipping point
    // (REPEATS ~0.78) and sustain above it.
    for(int pass = 0; pass < 2; pass++)
    {
        Rig r;
        r.p.time    = 9600;
        r.p.halo    = 1.0f;
        r.p.repeats = pass == 0 ? 0.6f : 0.95f;
        r.Settle(48000);
        std::vector<float> il(48000 * 12, 0.0f), ir(il.size(), 0.0f), ol, orr;
        srand(3);
        for(size_t i = 0; i < 4800; i++)
            il[i] = ir[i] = 0.5f * (2.0f * rand() / RAND_MAX - 1.0f);
        r.Run(il, ir, ol, orr);
        CHECK(Finite(ol) && Finite(orr), "non-finite");
        const float early = Rms(ol, 48000 * 2, 48000 * 4), late = Rms(ol, ol.size() - 96000, ol.size());
        printf("  repeats %.2f: wash rms at 2-4 s %.4f, at 10-12 s %.5f\n", r.p.repeats, early, late);
        if(pass == 0)
        {
            CHECK(Rms(ol, 9600, 33600) > 0.01f, "no wash audible");
            CHECK(late < 0.1f * early, "wash should die below the tipping point: %.4f -> %.5f", early, late);
        }
        else
        {
            CHECK(late > 0.5f * early, "wash should sustain above the tipping point: %.4f -> %.5f", early, late);
            CHECK(Peak(ol, 0, ol.size()) < 1.6f, "sustained wash exceeds the limiter ceiling");
        }
        // Mono in, stereo out.
        double diff = 0, sum = 0;
        for(size_t i = 9600; i < 96000; i++)
        {
            diff += (ol[i] - orr[i]) * (ol[i] - orr[i]);
            sum += (ol[i] + orr[i]) * (ol[i] + orr[i]);
        }
        if(pass == 0)
        {
            printf("  side/mid energy %.2f\n", diff / sum);
            CHECK(diff / sum > 0.1, "wash is not stereo: side/mid %.3f", diff / sum);
        }
    }
}

// Synced to a clock, the echo must land on the beat times the ratio, and a new
// tempo must be followed.
static void TestClockSync()
{
    printf("clock sync\n");
    Rig r;
    r.p.sync    = true;
    r.p.repeats = 0.0f;
    auto run_with_clock = [&](size_t period, size_t beats, bool burst_on_last, std::vector<float>& ol) {
        std::vector<float> orr;
        for(size_t b = 0; b < beats; b++)
        {
            std::vector<float> il(period, 0.0f);
            if(burst_on_last && b == beats - 3)
                for(size_t i = 0; i < 96; i++)
                    il[i] = sinf(2 * kPi * 1000.0f * i / kSr) * 0.5f * (1 - cosf(2 * kPi * i / 96));
            r.p.clock_tick = true;
            r.Run(il, il, ol, orr);
        }
    };
    // Start free-running at 500 ms, as the module does, and let the panel logic's
    // behaviour play out: the first pulse arrives unsynced, sync begins with the
    // second.  250 ms beat, ratio 1 (8th entry of 12).
    r.p.sync      = false;
    r.p.time      = 24000;
    r.p.ratio_pos = 7.0f / 11.0f;
    r.Settle(48000);
    std::vector<float> a;
    run_with_clock(12000, 1, false, a);
    r.p.sync = true;
    a.clear();
    run_with_clock(12000, 16, true, a);
    {
        const size_t t0 = 13 * 12000; // burst position
        const float  e  = Rms(a, t0 + 12000, t0 + 12000 + 96), off = Rms(a, t0 + 6000, t0 + 6000 + 96);
        printf("  250 ms clock x1: echo at +250 ms rms %.3f, at +125 ms %.4f\n", e, off);
        CHECK(e > 0.3f, "no echo one beat later: %.3f", e);
        CHECK(off < 0.02f, "unexpected echo half a beat later: %.4f", off);
    }
    // Same clock, ratio 1/2 (5th entry).
    r.p.ratio_pos = 4.0f / 11.0f;
    std::vector<float> b;
    run_with_clock(12000, 16, true, b);
    {
        const size_t t0 = 13 * 12000;
        const float  e  = Rms(b, t0 + 6000, t0 + 6000 + 96), off = Rms(b, t0 + 12000, t0 + 12000 + 96);
        printf("  250 ms clock x1/2: echo at +125 ms rms %.3f, at +250 ms %.4f\n", e, off);
        CHECK(e > 0.3f, "no echo half a beat later: %.3f", e);
        CHECK(off < 0.02f, "unexpected echo a full beat later: %.4f", off);
    }
    // Tempo change to a 400 ms beat, ratio 1: the clock follower must catch up.
    r.p.ratio_pos = 7.0f / 11.0f;
    std::vector<float> c;
    run_with_clock(19200, 12, true, c);
    {
        const size_t t0 = 9 * 19200;
        const float  e  = Rms(c, t0 + 19200, t0 + 19200 + 96), off = Rms(c, t0 + 12000, t0 + 12000 + 96);
        printf("  400 ms clock x1: echo at +400 ms rms %.3f, at +250 ms %.4f\n", e, off);
        CHECK(e > 0.3f, "did not follow the new tempo: %.3f", e);
        CHECK(off < 0.02f, "still echoing at the old tempo: %.4f", off);
    }
}

static void TestWowAndWideners()
{
    printf("wow and flutter, chorus, ensemble\n");
    const size_t burst = 96;
    auto make_in = [&](std::vector<float>& il) {
        il.assign(48000, 0.0f);
        for(size_t i = 0; i < burst; i++)
            il[i] = sinf(2 * kPi * 1000.0f * i / kSr) * 0.5f * (1 - cosf(2 * kPi * i / burst));
    };
    {
        Rig r;
        r.p.time = 12000;
        r.p.wow  = 1.0f;
        r.Settle(48000);
        std::vector<float> il, ol, orr;
        make_in(il);
        r.Run(il, il, ol, orr);
        CHECK(Finite(ol), "non-finite with wow");
        // The echo wanders by up to +-61 samples around the knob's time.
        const float e = Rms(ol, 12000 - 80, 12000 + burst + 80), off = Rms(ol, 6000, 9000);
        printf("  wow: echo near 250 ms rms %.3f, before it %.4f\n", e, off);
        CHECK(e > 0.15f, "echo missing with wow and flutter: %.3f", e);
        CHECK(off < 0.02f, "echo arrived early: %.4f", off);
    }
    // Chorus widens a mono signal.  Rings' ensemble keeps whatever stereo it is
    // given (mono stays mono) but thickens it, so compare it with the plain echo.
    std::vector<float> plain;
    for(int which = 0; which < 3; which++)
    {
        Rig r;
        r.p.time = 12000;
        if(which == 1)
            r.p.chorus = 1.0f;
        if(which == 2)
            r.p.ensemble = 1.0f;
        r.Settle(48000);
        std::vector<float> il, ol, orr;
        make_in(il);
        r.Run(il, il, ol, orr);
        CHECK(Finite(ol) && Finite(orr), "non-finite");
        double diff = 0, sum = 0, changed = 0;
        if(which == 0)
            plain = ol;
        for(size_t i = 0; i < ol.size(); i++)
        {
            diff += (ol[i] - orr[i]) * (ol[i] - orr[i]);
            sum += (ol[i] + orr[i]) * (ol[i] + orr[i]);
            changed += (ol[i] - plain[i]) * (ol[i] - plain[i]);
        }
        const char* name = which == 0 ? "off" : (which == 1 ? "chorus" : "ensemble");
        printf("  %s: side/mid energy %.4f, changed vs plain %.3f, peak %.3f\n", name, diff / sum,
               changed / (sum * 0.25), Peak(ol, 0, ol.size()));
        if(which == 0)
            CHECK(diff / sum < 1e-6, "mono in should stay mono without chorus: %.5f", diff / sum);
        if(which == 1)
            CHECK(diff / sum > 0.01, "chorus does not widen: %.5f", diff / sum);
        if(which == 2)
            CHECK(changed / (sum * 0.25) > 0.1, "ensemble has no effect");
        CHECK(Peak(ol, 0, ol.size()) < 1.2f, "%s too loud", name);
    }
}

// ---- panel logic: FSU as tap / hold / shift ------------------------------------
static void Step(PanelLogic& pl, PanelInput& in, Params& p, float ms, bool* saw_tap = nullptr)
{
    const int blocks = static_cast<int>(ms); // 1 ms per block
    for(int i = 0; i < blocks; i++)
    {
        pl.Update(in, p);
        if(saw_tap && p.tap)
            *saw_tap = true;
    }
}

static void TestPanelLogic()
{
    printf("panel logic\n");
    PanelLogic pl;
    pl.Init(kSr, kBlock);
    PanelInput in;
    Params     p;
    in.knob[PanelLogic::TIME]      = 0.5f;
    in.knob[PanelLogic::STRUCTURE] = 0.3f;
    in.knob[PanelLogic::RESONATE]  = 0.6f;
    in.sw_zone                     = 1;
    Step(pl, in, p, 50);
    const float time0 = p.time, struct0 = p.structure, note0 = p.reso_note;
    CHECK(fabsf(time0 - 0.001f * kSr * sqrtf(60.0f * 1000.0f)) < 5.0f, "mid zone at noon should be ~245 ms, got %.1f samples", time0);
    CHECK(p.wow == 0.0f && p.chorus == 0.0f && p.ensemble == 0.0f, "shift layer should start off");

    // --- hold: freeze after kHoldMs, release ends it, no tap, nothing locked
    in.button = true;
    Step(pl, in, p, 200);
    CHECK(!p.hold, "hold too early");
    Step(pl, in, p, 300);
    CHECK(p.hold, "hold did not engage");
    bool tap = false;
    in.button = false;
    Step(pl, in, p, 20, &tap);
    CHECK(!p.hold && !tap && !p.sync, "releasing a hold must not tap");

    // --- shift: hold FSU, turn Size -> wow; TIME stays put
    in.button = true;
    Step(pl, in, p, 100);
    in.knob[PanelLogic::TIME] = 0.9f;
    Step(pl, in, p, 100);
    CHECK(p.wow > 0.8f, "Size with FSU held should set wow, got %.2f", p.wow);
    CHECK(fabsf(p.time - time0) < 1.0f, "TIME moved while shifting: %.1f -> %.1f", time0, p.time);
    // Index to the left -> chorus, to the right -> ensemble
    in.knob[PanelLogic::STRUCTURE] = 0.05f;
    Step(pl, in, p, 50);
    CHECK(p.chorus > 0.8f && p.ensemble == 0.0f, "Index left with FSU should be chorus (%.2f / %.2f)", p.chorus, p.ensemble);
    in.knob[PanelLogic::STRUCTURE] = 0.95f;
    Step(pl, in, p, 50);
    CHECK(p.ensemble > 0.8f && p.chorus == 0.0f, "Index right with FSU should be ensemble (%.2f / %.2f)", p.chorus, p.ensemble);
    CHECK(fabsf(p.structure - struct0) < 1e-4f, "STRUCTURE moved while shifting");
    // Tone -> Rings POSITION, COLOR stays
    CHECK(fabsf(p.position - cfg::kBodyPosition) < 1e-4f, "POSITION should start at its default");
    const float color0 = p.color;
    in.knob[PanelLogic::COLOR] = 0.85f;
    Step(pl, in, p, 50);
    CHECK(fabsf(p.position - 0.85f) < 1e-4f, "Tone with FSU should set POSITION, got %.2f", p.position);
    CHECK(fabsf(p.color - color0) < 1e-4f, "COLOR moved while shifting");
    // Blend -> ring level, MIX stays.  Regen -> ring time offset, REPEATS stays.
    CHECK(fabsf(p.ring_level - 0.5f) < 1e-4f && p.ring_bias == 0.0f, "ring level and time should start neutral");
    const float mix0 = p.mix, rep0 = p.repeats;
    in.knob[PanelLogic::MIX] = 0.9f;
    in.knob[PanelLogic::REPEATS] = 1.0f;
    Step(pl, in, p, 50);
    CHECK(fabsf(p.ring_level - 0.9f) < 1e-4f, "Blend with FSU should set the ring level, got %.2f", p.ring_level);
    CHECK(p.ring_bias > 0.95f, "Regen fully right with FSU should give the longest ring, got %.2f", p.ring_bias);
    CHECK(fabsf(p.mix - mix0) < 1e-4f && fabsf(p.repeats - rep0) < 1e-4f, "MIX or REPEATS moved while shifting");
    in.knob[PanelLogic::REPEATS] = 0.0f;
    Step(pl, in, p, 50);
    CHECK(p.ring_bias < -0.95f, "Regen fully left with FSU should give the shortest ring, got %.2f", p.ring_bias);
    in.knob[PanelLogic::MIX]     = 0.5f; // back where they were, so they pick up on release
    in.knob[PanelLogic::REPEATS] = 0.5f;
    Step(pl, in, p, 50);
    CHECK(fabsf(p.reso_note - note0) < 1e-3f, "RESONATE moved although its knob was not touched");
    tap = false;
    in.button = false;
    Step(pl, in, p, 20, &tap);
    CHECK(!tap, "a shift edit must not count as a tap");
    // --- pick-up: main values stay until the knob comes back
    CHECK(fabsf(p.time - time0) < 1.0f, "TIME jumped on release: %.1f", p.time);
    CHECK(fabsf(p.structure - struct0) < 1e-4f, "STRUCTURE jumped on release");
    CHECK(p.wow > 0.8f && p.ensemble > 0.8f, "shift values must persist after release");
    in.knob[PanelLogic::TIME] = 0.7f;
    Step(pl, in, p, 20);
    CHECK(fabsf(p.time - time0) < 1.0f, "TIME should still be parked at 0.7");
    in.knob[PanelLogic::TIME] = 0.51f;
    Step(pl, in, p, 20);
    in.knob[PanelLogic::TIME] = 0.4f;
    Step(pl, in, p, 20);
    CHECK(p.time < time0 * 0.9f, "TIME should follow the knob again after pick-up: %.1f", p.time);

    // --- tap tempo: two short presses -> sync; zone flip -> free again
    auto press = [&](float ms) {
        in.button = true;
        Step(pl, in, p, ms);
        in.button = false;
    };
    tap = false;
    press(60);
    Step(pl, in, p, 440, &tap);
    CHECK(tap && !p.sync, "first tap should register without syncing");
    tap = false;
    press(60);
    Step(pl, in, p, 100, &tap);
    CHECK(tap && p.sync, "second tap should start sync");
    in.sw_zone = 2;
    Step(pl, in, p, 10);
    CHECK(!p.sync, "flipping the zone switch should leave tap tempo");

    // --- clock: present -> sync; knob keeps choosing the ratio; stops -> free
    for(int beat = 0; beat < 4; beat++)
    {
        in.gate = true;
        Step(pl, in, p, 10);
        in.gate = false;
        Step(pl, in, p, 240);
    }
    CHECK(p.sync && pl.ClockPresent(), "clock should give sync");
    in.knob[PanelLogic::TIME] = 0.9f;
    in.gate = true;
    Step(pl, in, p, 10);
    in.gate = false;
    Step(pl, in, p, 240);
    CHECK(p.sync && fabsf(p.ratio_pos - 0.9f) < 1e-4f, "TIME should pick the ratio while clocked");
    Step(pl, in, p, 1500);
    CHECK(!p.sync, "sync should end when the clock stops");
}

int main()
{
    rings::InitResources();
    beads::InitResources();
    TestEchoTiming();
    TestRunawayStability(BodyModel::OFF, "off");
    TestRunawayStability(BodyModel::MODAL, "modal");
    TestRunawayStability(BodyModel::SYMPATHETIC, "sympathetic");
    TestRunawayStability(BodyModel::STRING, "string");
    TestHold();
    TestBodyReturn();
    TestBodySendLevel();
    TestDrone(BodyModel::MODAL);
    TestDrone(BodyModel::SYMPATHETIC);
    TestDrone(BodyModel::STRING);
    TestTunedEchoes();
    TestRingLevelAndTime();
    TestHaloReverbGain();
    TestReverbInLoop();
    TestClockSync();
    TestWowAndWideners();
    TestPanelLogic();
    if(failures)
    {
        printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
