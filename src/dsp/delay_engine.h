#pragma once
// The stereo delay.  Per block:
//
//   in ─┬──────────────────────────────────────────────────────────────────────────────┬─ dry
//       │                                        ┌───────── x 1.3 ─────────┐          ▼
//       └▶(+)▶ memory ▶ taps ▶ wow/flutter ┬▶ Rings body ─────────────────┼─▶ send ─▶(+)▶ chorus/ens ▶ MIX ▶ out
//          ▲                               └▶(−)▶ COLOR ▶ diffuser ▶ reverb ▶(+)▶ limiter ─┘
//          └──────────────────────────────── × REPEATS ─────────────────────────┘
//
// Delay core: the tap/clock follower, taps and wow-and-flutter come from Beads'
// delay mode (third_party/mi/beads).  Free-running, the delay time glides like
// tape.  Synced to a tapped tempo or a clock, Beads' DelayClock follows the beat
// and crossfades between the old and new delay time, and between neighbouring
// clock ratios, instead of bending the pitch.
//
// The resonator.  The Rings body is excited by the taps.  Scaled so that its
// strongest resonance passes at unity it is a band-pass; that band (in mono) is
// taken out of the plain path (−) and put back after it with a gain of
// kResoLoopGain, and
// the delay time is rounded to a whole number of the resonator's periods so the
// band returns in phase.  Resonant content sees a loop gain of REPEATS x 1.3,
// everything else the plain REPEATS.  For listening, the same body output is
// scaled to the level of the echo that excited it, limited, and added to the
// wet signal ("send").
//
// HALO is an allpass diffuser plus the Rings/Clouds/Elements reverb, on the
// plain path.  HOLD mutes the input and forces the loop gain to kHoldFeedback.
// Chorus and ensemble (from Rings) sit after the loop, on the wet signal only.
#include <cstddef>
#include "beads/dsp/delay_clock.h"
#include "beads/dsp/tap.h"
#include "beads/dsp/fx/wow_and_flutter.h"
#include "rings/dsp/fx/chorus.h"
#include "rings/dsp/fx/ensemble.h"
#include "rings/dsp/limiter.h"
#include "stmlib/dsp/dsp.h"
#include "config.h"
#include "dsp/util.h"
#include "dsp/color_filter.h"
#include "dsp/halo.h"
#include "dsp/rings_body.h"
#include "dsp/stereo_line.h"

namespace rdsp
{
struct Params
{
    // delay time
    float time       = 24000.0f; // free-running delay in samples
    bool  sync       = false;    // follow the tapped / clocked beat instead
    float ratio_pos  = 0.5f;     // TIME knob 0..1: picks the clock ratio when synced
    bool  clock_tick = false;    // a clock pulse arrived during this block
    bool  tap        = false;    // a tempo tap arrived during this block
    // the loop
    float repeats   = 0.4f;  // 0..kMaxRepeats
    float color     = 0.5f;  // 0..1
    float halo      = 0.0f;  // 0..1
    float wow       = 0.0f;  // 0..1 wow and flutter (shift layer)
    bool  hold      = false;
    // resonator
    float     structure = 0.5f;  // 0..1 (Rings STRUCTURE)
    float     reso_note = 60.0f; // MIDI
    BodyModel model     = BodyModel::OFF;
    // output
    float mix       = 0.5f; // 0..1
    float chorus    = 0.0f; // 0..1 (shift layer)
    float ensemble  = 0.0f; // 0..1 (shift layer)
    float mod_depth = 0.5f; // 0..1 (shift layer)
    float position  = cfg::kBodyPosition; // 0..1 Rings POSITION (shift layer)
    float ring_level = 0.5f; // 0 = plain echo only, 0.5 = default balance, 1 = resonator only (shift layer)
    float ring_bias  = 0.0f; // -1..1 added to the ring time REPEATS gives (shift layer)
};

class DelayEngine
{
  public:
    /** The delay memory lives in SDRAM and is passed in from main. */
    void Init(float sr, float* mem_l, float* mem_r, size_t mem_size)
    {
        sr_ = sr;
        line_.Init(mem_l, mem_r, mem_size);
        max_delay_ = static_cast<float>(mem_size) - 8.0f;
        clock_.Init(sr);
        for(int i = 0; i < kNumTaps; i++)
            tap_[i].Init();
        wow_.Init(sr);
        for(int c = 0; c < 2; c++)
            color_[c].Init(sr);
        halo_.Init(sr);
        body_.Init(sr);
        for(int k = 0; k < 2; k++)
        {
            body_hp_[k].Init(sr);
            body_hp_[k].SetFreq(cfg::kBodyHpHz);
        }
        body_.SetInputHighpass(cfg::kBodyHpHz);
        send_limiter_.Init();
        peak_scale_ = send_scale_ = 0.0f;
        align_k_    = 0.0f;
        {
            const float near = 0.5f * (1.0f + cfg::kResoSendWidth), far = 0.5f * (1.0f - cfg::kResoSendWidth);
            const float norm = 1.0f / sqrtf(near * near + far * far);
            send_near_       = near * norm;
            send_far_        = far * norm;
        }
        chorus_.Init(chorus_buffer_);
        ensemble_.Init(ensemble_buffer_);

        time_coeff_ = OnePoleCoeff(cfg::kTimeSmoothMs, sr);
        gain_coeff_ = OnePoleCoeff(5.0f, sr);
        note_coeff_ = OnePoleCoeff(cfg::kResoSmoothMs, sr / static_cast<float>(cfg::kBlockSize));
        cur_time_   = 24000.0f;
        cur_note_   = 60.0f;
        cur_fb_     = 0.0f;
        cur_mix_    = 0.5f;
        cur_input_  = 1.0f;
    }

    void Process(const float* in_l, const float* in_r, float* out_l, float* out_r,
                 size_t n, const Params& p)
    {
        bool tick = p.clock_tick, tap = p.tap; // events belong to the first sample
        while(n > 0)
        {
            const size_t chunk = n < cfg::kBlockSize ? n : cfg::kBlockSize;
            ProcessBlock(in_l, in_r, out_l, out_r, chunk, p, tick, tap);
            tick = tap = false;
            in_l += chunk;
            in_r += chunk;
            out_l += chunk;
            out_r += chunk;
            n -= chunk;
        }
    }

    /** Delay time now in effect, in samples (for the LEDs). */
    float CurrentTime() const { return cur_time_; }
    float CurrentFeedback() const { return cur_fb_; }

  private:
    enum { kNumTaps = 4 }; // 2 beat intervals (old / new) x 2 neighbouring ratios

    void ProcessBlock(const float* in_l, const float* in_r, float* out_l, float* out_r,
                      size_t n, const Params& p, bool tick, bool tap)
    {
        // ---- per-block parameter updates --------------------------------
        body_.SetModel(p.model);
        color_[0].SetColor(p.color);
        color_[1].SetColor(p.color);
        halo_.Set(p.halo, p.color);

        cur_note_ += note_coeff_ * (p.reso_note - cur_note_);
        body_.SetNote(cfg::kResoQuantize ? roundf(cur_note_) : cur_note_);
        body_.SetStructure(p.structure);
        body_.SetBrightness(Clamp(p.color, 0.05f, 0.95f));
        // The more repeats, the longer each one rings.
        {
            const float amount = Clamp(p.repeats / cfg::kMaxRepeats + p.ring_bias, 0.0f, 1.0f);
            body_.SetDamping(p.model == BodyModel::MODAL
                                 ? Lerp(cfg::kModalDampingMin, cfg::kModalDampingMax, amount)
                                 : Lerp(cfg::kBodyDampingMin, cfg::kBodyDampingMax, amount));
        }
        body_.SetPosition(p.position);

        // Ring level: the balance between plain echo and resonator in the wet signal.
        float target_dry, send_gain;
        {
            const float x = Clamp(p.ring_level, 0.0f, 1.0f);
            if(x < 0.5f)
            {
                target_dry = Lerp(1.0f, cfg::kResoDry, x * 2.0f);
                send_gain  = cfg::kResoSend * x * 2.0f;
            }
            else
            {
                target_dry = cfg::kResoDry * (1.0f - (x - 0.5f) * 2.0f);
                send_gain  = cfg::kResoSend * Lerp(1.0f, cfg::kResoSendMax, (x - 0.5f) * 2.0f);
            }
        }
        const float target_fb    = p.hold ? cfg::kHoldFeedback : p.repeats;
        const float target_input = p.hold ? 0.0f : 1.0f;
        const bool  body_on      = p.model != BodyModel::OFF;
        // What the body reported for the previous block: close enough, its
        // parameters move slowly.
        const float align_f      = body_on ? body_.align_freq() : 0.0f;
        align_phase_             = body_on ? body_.align_phase() : 0.0f;
        float       target_t     = Clamp(p.time, cfg::kMinDelaySamples, max_delay_);
        if(!p.sync)
            target_t = Align(target_t, align_f, true);

        // Clock ratio for synced operation, as in Beads' DelayController: the
        // knob position picks two neighbouring ratios and a crossfade that is
        // squeezed into a narrow band between them.
        float tap_ratio[2] = {1.0f, 1.0f};
        float tap_gain[2]  = {1.0f, 0.0f};
        if(p.sync)
        {
            float ratio = Clamp(p.ratio_pos, 0.0f, 1.0f) * static_cast<float>(cfg::kNumTempoRatios - 1);
            MAKE_INTEGRAL_FRACTIONAL(ratio);
            ratio_fractional = (ratio_fractional - 0.5f) * cfg::kRatioSharpness + 0.5f;
            CONSTRAIN(ratio_fractional, 0.0f, 1.0f);
            const int flip      = ratio_integral & 1;
            tap_ratio[flip]     = cfg::kTempoRatios[ratio_integral];
            tap_ratio[1 - flip] = cfg::kTempoRatios[ratio_integral + 1];
            tap_gain[flip]      = 1.0f - ratio_fractional;
            tap_gain[1 - flip]  = ratio_fractional;
        }

        // Wow and flutter adds its own short delay; take its average out of the
        // taps so the echo (and a comb's pitch) stays where the knob puts it.
        const bool  wow_on   = p.wow > 0.002f;
        const float wow_comp = wow_on ? 1.0f + 61.0f * p.wow : 0.0f;

        // ---- pass 1: read the loop ------------------------------------------
        for(size_t i = 0; i < n; i++)
        {
            clock_.Process(tick && i == 0, tap && i == 0);
            if(!p.sync)
            {
                // Tape-style glide (slew-limited one-pole), single tap.
                float step = (target_t - cur_time_) * time_coeff_;
                step       = Clamp(step, -cfg::kTimeSlewPerSample, cfg::kTimeSlewPerSample);
                cur_time_ += step;
                clock_.Update(cur_time_, 1.0f);
            }

            beads::FloatFrame mix;
            mix.l = mix.r = 0.0f;
            // Nothing is written until pass 2, so sample i of this block sits
            // i samples closer to the write head than sample 0.
            const float offset = static_cast<float>(i) + wow_comp;
            for(int interval = 0; interval < 2; interval++)
            {
                const float interval_gain = clock_.gain(interval);
                if(interval_gain < 0.0001f)
                    continue;
                for(int r = 0; r < 2; r++)
                {
                    const float gain = interval_gain * tap_gain[r];
                    if(gain < 0.0001f)
                        continue;
                    float d = Clamp(clock_.interval(interval) * tap_ratio[r], cfg::kMinDelaySamples, max_delay_);
                    if(p.sync)
                        d = Align(d, align_f, false);
                    d -= offset;
                    if(d < 2.0f)
                        d = 2.0f;
                    tap_[interval * 2 + r].Render(&line_, static_cast<int32_t>(d * 1024.0f), gain, 1.0f, &mix);
                }
            }
            frames_[i] = mix;
        }
        if(p.sync)
        {
            // Remember where the beat put us, for the LEDs and so that leaving
            // sync glides from here.
            const int   newest = clock_.new_interval_index();
            const float ratio  = tap_gain[0] >= tap_gain[1] ? tap_ratio[0] : tap_ratio[1];
            cur_time_ = Clamp(clock_.interval(newest) * ratio, cfg::kMinDelaySamples, max_delay_);
        }

        if(wow_on)
        {
            wow_.set_amount(p.wow);
            wow_.set_lp(1.0f - cfg::kWowLoopLp * p.wow);
            wow_.Process(frames_, n);
        }

        // ---- the body ------------------------------------------------------------
        // Excited by the L+R sum of the taps.  Its two outputs are a split of
        // one signal (odd/even partials, or string/comb tap), so everything
        // below is exact for the sum whatever the split.
        if(body_on)
        {
            // The body says how much high-pass it needs (see GuardSubsonic).
            float hp_hz = body_.wanted_highpass();
            hp_hz       = hp_hz < cfg::kBodyHpHz ? cfg::kBodyHpHz : hp_hz;
            body_hp_[0].SetFreq(hp_hz);
            body_hp_[1].SetFreq(hp_hz);
            body_.SetInputHighpass(hp_hz);
            for(size_t i = 0; i < n; i++)
                exc_[i] = body_hp_[1].Process(body_hp_[0].Process(frames_[i].l + frames_[i].r));
            body_.Process(exc_, res_[0], res_[1], n);

            const float peak_target = body_.peak_scale(), send_target = body_.send_scale();
            if(peak_scale_ <= 0.0f)
            {
                peak_scale_ = peak_target;
                send_scale_ = send_target;
            }
            const float inv_n     = 1.0f / static_cast<float>(n);
            const float peak_step = (peak_target - peak_scale_) * inv_n;
            const float send_step = (send_target - send_scale_) * inv_n;
            for(size_t i = 0; i < n; i++)
            {
                peak_scale_ += peak_step;
                send_scale_ += send_step;
                // Rings' two outputs, partly crossed over so neither side of
                // the send goes quiet (see kResoSendWidth), at constant power.
                send_[0][i] = (res_[0][i] * send_near_ + res_[1][i] * send_far_) * send_scale_;
                send_[1][i] = (res_[1][i] * send_near_ + res_[0][i] * send_far_) * send_scale_;
                // Peak-normalised, the body is a band-pass that is exactly 1 at
                // its strongest resonance.  Take that band out of the plain
                // path ...  It is handled in mono: the body's left and right
                // outputs are large, differently phased halves of one signal,
                // and returned separately they would leak through the
                // left/right differences of the diffusers and add gain.
                const float band = 0.5f * (res_[0][i] + res_[1][i]) * peak_scale_;
                band_[i]         = band;
                frames_[i].l -= band;
                frames_[i].r -= band;
            }
            peak_scale_ = peak_target;
            send_scale_ = send_target;
            send_limiter_.Process(send_[0], send_[1], n, send_gain);
        }
        else
        {
            peak_scale_ = send_scale_ = 0.0f; // re-seed when it comes back on
        }

        // ---- the plain path: COLOR, then HALO ------------------------------------
        for(size_t i = 0; i < n; i++)
        {
            pre_[0][i] = color_[0].Process(frames_[i].l);
            pre_[1][i] = color_[1].Process(frames_[i].r);
        }
        halo_.Process(pre_[0], pre_[1], n);

        // ---- pass 2: put the resonant band back, limit, write, make the wet signal
        for(size_t i = 0; i < n; i++)
        {
            cur_fb_ += gain_coeff_ * (target_fb - cur_fb_);
            cur_input_ += gain_coeff_ * (target_input - cur_input_);
            float loop[2];
            for(int c = 0; c < 2; c++)
            {
                float x = pre_[c][i];
                if(body_on)
                    x += cfg::kResoLoopGain * band_[i]; // ... and return it, boosted
                loop[c] = SoftLimit(x, cfg::kLimiterKnee);
            }
            line_.Write(in_l[i] * cur_input_ + loop[0] * cur_fb_, in_r[i] * cur_input_ + loop[1] * cur_fb_);
            if(body_on)
            {
                cur_dry_ += gain_coeff_ * (target_dry - cur_dry_);
                pre_[0][i] = SoftLimit(cur_dry_ * loop[0] + send_[0][i], cfg::kLimiterKnee);
                pre_[1][i] = SoftLimit(cur_dry_ * loop[1] + send_[1][i], cfg::kLimiterKnee);
            }
            else
            {
                pre_[0][i] = loop[0];
                pre_[1][i] = loop[1];
            }
        }

        // ---- after the loop: chorus / ensemble on the wet signal -------------
        if(p.chorus > 0.002f)
        {
            chorus_.set_amount(p.chorus);
            chorus_.set_depth(0.1f + 0.6f * p.mod_depth);
            chorus_.Process(pre_[0], pre_[1], n);
        }
        else if(p.ensemble > 0.002f)
        {
            ensemble_.set_amount(p.ensemble * (2.0f - p.ensemble));
            ensemble_.set_depth(0.2f + 0.8f * p.mod_depth * p.mod_depth);
            ensemble_.Process(pre_[0], pre_[1], n);
        }

        for(size_t i = 0; i < n; i++)
        {
            cur_mix_ += gain_coeff_ * (p.mix - cur_mix_);
            out_l[i] = in_l[i] * (1.0f - cur_mix_) + pre_[0][i] * cur_mix_;
            out_r[i] = in_r[i] * (1.0f - cur_mix_) + pre_[1][i] * cur_mix_;
        }
    }

    /** Round a delay (samples) to a whole number of periods of the resonator,
     *  so what the body rings at comes back in phase.  `f` is in cycles per
     *  sample; 0 = no resonator.  The filters in front of the body (the
     *  high-pass here, the excitation low-pass in the wrapper) shift the phase
     *  by a known angle, which is taken out too.  With `sticky`, the choice holds until the request has
     *  clearly moved on (used when free-running, where the knob can sit on a
     *  boundary). */
    float Align(float d, float f, bool sticky)
    {
        if(f <= 0.0f)
            return d;
        const float w    = kTwoPi * f;
        const float lead = (2.0f * body_hp_[0].Phase(w) + align_phase_) * (1.0f / kTwoPi); // cycles
        const float x    = d * f - lead;
        float       k    = roundf(x);
        if(sticky)
        {
            if(fabsf(x - align_k_) < cfg::kAlignHysteresis)
                k = align_k_;
            align_k_ = k;
        }
        if(k < 1.0f)
            k = 1.0f;
        float aligned = (k + lead) / f;
        while(aligned < cfg::kMinDelaySamples)
            aligned += 1.0f / f;
        while(aligned > max_delay_ && aligned > 2.0f / f)
            aligned -= 1.0f / f;
        return aligned;
    }

    float sr_        = 48000.0f;
    float max_delay_ = 0.0f;

    StereoLine           line_;
    beads::DelayClock    clock_;
    beads::Tap<1>        tap_[kNumTaps];
    beads::WowAndFlutter wow_;
    ColorFilter          color_[2];
    Halo                 halo_;
    RingsBody            body_;
    OnePoleHP            body_hp_[2];
    rings::Limiter       send_limiter_;
    rings::Chorus        chorus_;
    rings::Ensemble      ensemble_;
    uint16_t             chorus_buffer_[2048];
    uint16_t             ensemble_buffer_[4096];

    beads::FloatFrame frames_[cfg::kBlockSize];
    float             pre_[2][cfg::kBlockSize];
    float             res_[2][cfg::kBlockSize];
    float             send_[2][cfg::kBlockSize];
    float             band_[cfg::kBlockSize];
    float             exc_[cfg::kBlockSize];

    float time_coeff_, gain_coeff_, note_coeff_;
    float cur_time_, cur_note_;
    float cur_fb_, cur_mix_, cur_input_;
    float peak_scale_, send_scale_;
    float send_near_ = 1.0f, send_far_ = 0.0f;
    float cur_dry_   = cfg::kResoDry;
    float align_k_;
    float align_phase_ = 0.0f;
};
} // namespace rdsp
