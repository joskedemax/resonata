#pragma once
// The physical-modelling resonator: Mutable Instruments Rings' actual models.
//
//   MODAL        Rings' green mode: up to 64 band-pass modes, STRUCTURE sets the
//                stiffness (harmonic -> bell/bar), odd partials go left, even right.
//   SYMPATHETIC  Rings' orange mode: a set of Karplus-Strong strings tuned to
//                intervals of the played note, chosen by STRUCTURE.
//   STRING       Rings' red mode: one string with dispersion / curved-bridge
//                non-linearity from STRUCTURE.
//
// Process() returns the models' raw output.  A resonator this sharp has no
// single "right" level: its gain at a resonance is hundreds of times its gain
// for a drum hit.  So after each block the wrapper reports three figures and
// the delay engine uses the output twice, scaled differently:
//
//   peak_scale()  1 / (largest steady-state gain of L+R).  Scaled by this the
//                 body is a band-pass that passes its strongest resonance at
//                 exactly unity: that is what goes back into the feedback loop.
//   send_scale()  brings the output to the level of the echo that excited it,
//                 for broadband material: that is what you hear.
//   align_freq()  the frequency (cycles per sample) the delay time should be a
//                 whole number of periods of, so the loop reinforces the body.
//   align_phase() the phase (radians) the input filter adds at that frequency.
//
// The input is filtered the way Rings filters its own external input: a
// low-pass that follows BRIGHTNESS, within limits explained in config.h.
#include <cmath>
#include <cstddef>
#include "rings/dsp/resonator.h"
#include "rings/dsp/string.h"
#include "rings/resources.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/units.h"
#include "config.h"
#include "dsp/util.h"

namespace rdsp
{
enum class BodyModel : int
{
    OFF = 0,
    MODAL,
    SYMPATHETIC,
    STRING
};

class RingsBody
{
  public:
    static constexpr int kNumStrings = cfg::kRingsStrings;

    void Init(float sr)
    {
        sr_ = sr;
        SetInputHighpass(0.0f);
        Reset();
        note_ = 57.0f;
        structure_ = brightness_ = damping_ = 0.5f;
        position_ = cfg::kBodyPosition;
    }

    void Reset()
    {
        resonator_.Init();
        resonator_.set_resolution(cfg::kRingsModes);
        for(int i = 0; i < kNumStrings; i++)
            string_[i].Init(false);
        disp_string_.Init(true);
        excitation_.Init();
        peak_  = 1.0f;
        power_ = 1.0f;
        align_ = 0.0f;
        align_phase_ = 0.0f;
        band_top_    = 0.0f;
    }

    void SetModel(BodyModel m)
    {
        if(m != model_)
        {
            model_ = m;
            Reset();
        }
    }
    BodyModel Model() const { return model_; }

    void SetNote(float midi) { note_ = midi; }
    void SetStructure(float s) { structure_ = Clamp(s, 0.0f, 1.0f); }
    void SetBrightness(float b) { brightness_ = Clamp(b, 0.0f, 1.0f); }
    void SetDamping(float d) { damping_ = Clamp(d, 0.0f, 0.94f); } // < Rings' "infinite" zone
    void SetPosition(float p) { position_ = Clamp(p, 0.0f, 1.0f); }

    /** The engine high-passes the body's input (two one-poles at this
     *  frequency); the peak figure accounts for it.  wanted_highpass() is what
     *  the body would like it set to, in Hz. */
    void  SetInputHighpass(float hz) { input_hp_ = hz / sr_; }
    float wanted_highpass() const { return wanted_hp_ * sr_; }

    /** See the top of the file.  Valid for the block just rendered. */
    float peak_scale() const { return 1.0f / (peak_ < 1e-3f ? 1e-3f : peak_); }
    float send_scale() const { return sqrtf(0.5f / (power_ < 1e-6f ? 1e-6f : power_)); }
    float align_freq() const { return align_; }
    float align_phase() const { return align_phase_; }

    /** Excite with `in`, get the raw stereo ring in out_l/out_r (overwritten).
     *  n must be <= cfg::kBlockSize. */
    void Process(const float* in, float* out_l, float* out_r, size_t n)
    {
        if(model_ == BodyModel::OFF || n == 0)
        {
            for(size_t i = 0; i < n; i++)
                out_l[i] = out_r[i] = 0.0f;
            return;
        }
        const float f = MidiToHz(note_) / sr_;

        // Rings' excitation low-pass for external input, held between a floor
        // tied to the resonance the loop is tuned to and a fixed ceiling.
        {
            const float c       = brightness_ * (2.0f - brightness_);
            float       cutoff  = 0.4f * stmlib::SemitonesToRatio((c - 1.0f) * 108.0f);
            const float ceiling = cfg::kBodyExciteMaxHz / sr_;
            const float floor   = cfg::kBodyExciteFloor * (band_top_ > 0.0f ? band_top_ : f);
            cutoff              = cutoff > ceiling ? ceiling : cutoff;
            cutoff              = cutoff < floor ? floor : cutoff;
            cutoff              = cutoff > 0.45f ? 0.45f : cutoff;
            excitation_.set_f_q<stmlib::FREQUENCY_DIRTY>(cutoff, 0.8f);
            exc_g_ = excitation_.g();
            exc_r_ = excitation_.r();
            for(size_t i = 0; i < n; i++)
                exc_[i] = excitation_.Process<stmlib::FILTER_MODE_LOW_PASS>(in[i]);
        }
        in = exc_;

        if(model_ == BodyModel::MODAL)
        {
            resonator_.set_frequency(f);
            resonator_.set_structure(structure_);
            resonator_.set_brightness(brightness_ * brightness_); // as Rings' Part does
            resonator_.set_damping(damping_);
            resonator_.set_position(position_);
            const float tune_limit = cfg::kBodyTuneMaxHz / sr_;
            resonator_.set_input_filter(input_hp_, exc_g_, exc_r_, tune_limit > 1.5f * f ? tune_limit : 1.5f * f);
            resonator_.Process(in, out_l, out_r, n);
            peak_      = resonator_.peak_gain();
            wanted_hp_ = cfg::kBodyHpHz / sr_; // band-passes: nothing at 0 Hz
            power_ = (resonator_.noise_power_out() + resonator_.noise_power_aux()) * kModalPowerTrim;
            // Harmonic partials: tune the delay to the fundamental and every
            // partial lines up.  Otherwise tune it to the strongest partial.
            align_    = resonator_.harmonic() ? resonator_.frequency() : resonator_.peak_frequency();
            band_top_ = resonator_.peak_frequency() > align_ ? resonator_.peak_frequency() : align_;
        }
        else if(model_ == BodyModel::SYMPATHETIC)
        {
            float notes[kNumStrings];
            ComputeSympatheticStringsNotes(note_, structure_, notes, kNumStrings);
            // Rings feeds every string the same excitation.
            const float in_gain = 1.0f / sqrtf(2.0f * kNumStrings);
            for(size_t i = 0; i < n; i++)
            {
                exc_[i] *= in_gain;
                buf_out_[i] = buf_aux_[i] = 0.0f;
            }
            float string_peak[kNumStrings], string_amp[kNumStrings], string_f[kNumStrings];
            float f_sum = 0.0f;
            for(int s = 0; s < kNumStrings; s++)
            {
                const float idx     = static_cast<float>(s) / kNumStrings;
                float ceiling = damping_ + cfg::kSympatheticDampingSpread;
                ceiling       = ceiling > cfg::kSympatheticDampingCeiling ? cfg::kSympatheticDampingCeiling : ceiling;
                ceiling       = ceiling < damping_ ? damping_ : ceiling;
                const float damping = damping_ + idx * (ceiling - damping_);
                const float fs      = MidiToHz(notes[s]) / sr_;
                string_[s].set_dispersion(0.0f);
                string_[s].set_frequency(fs);
                string_[s].set_brightness(brightness_);
                string_[s].set_position(position_);
                string_[s].set_damping(damping);
                string_[s].Process(exc_, buf_out_, buf_aux_, n);
                float string_power;
                StringFigures(fs, damping, brightness_, &string_peak[s], &string_power, &string_f[s]);
                string_peak[s] *= in_gain * InputWeight(string_f[s]);
                string_amp[s] = in_gain * sqrtf(string_power);
                f_sum += in_gain * string_f[s];
            }
            // Strings that share a pitch (detuned copies, and at low STRUCTURE
            // all of them) add coherently, in level and in power.  The loudest
            // group sets the peak, and its loudest string the tuning.
            float best = 0.0f, power = 0.0f;
            for(int s = 0; s < kNumStrings; s++)
            {
                float g = 0.0f, amp = 0.0f, loudest = 0.0f, loudest_f = string_f[s];
                bool  first = true;
                for(int t = 0; t < kNumStrings; t++)
                {
                    if(fabsf(notes[t] - notes[s]) >= 0.1f) // not within 10 cents
                        continue;
                    if(t < s)
                        first = false; // this group was counted at its first member
                    g += string_peak[t];
                    amp += string_amp[t];
                    if(string_peak[t] > loudest)
                    {
                        loudest   = string_peak[t];
                        loudest_f = string_f[t];
                    }
                }
                if(first)
                    power += amp * amp;
                if(g > best)
                {
                    best   = g;
                    align_ = loudest_f;
                }
            }
            peak_     = GuardSubsonic(best, f_sum, align_);
            power_    = power * kStringPowerTrim;
            band_top_ = align_;
            SplitStringOutputs(out_l, out_r, n);
        }
        else // STRING
        {
            for(size_t i = 0; i < n; i++)
                buf_out_[i] = buf_aux_[i] = 0.0f;
            // Rings' Part maps STRUCTURE to dispersion like this.
            const float st = structure_;
            const float dispersion
                = st < 0.24f ? (st - 0.24f) * 4.166f : (st > 0.26f ? (st - 0.26f) * 1.35135f : 0.0f);
            disp_string_.set_dispersion(dispersion);
            disp_string_.set_frequency(f);
            disp_string_.set_brightness(brightness_);
            disp_string_.set_position(position_);
            disp_string_.set_damping(damping_);
            disp_string_.Process(in, buf_out_, buf_aux_, n);
            float power, resonance;
            StringFigures(f, damping_, brightness_, &peak_, &power, &resonance);
            // With dispersion the string's allpass moves the pitch in a way that
            // is not modelled here; the delay is then tuned to the nominal note.
            align_ = dispersion == 0.0f ? resonance : f;
            peak_  = GuardSubsonic(peak_ * InputWeight(align_), resonance, align_);
            power_    = power * kStringPowerTrim;
            band_top_ = align_;
            SplitStringOutputs(out_l, out_r, n);
        }
        // Phase of the excitation low-pass at the frequency the loop is tuned to.
        {
            const float x = tanf(kPi * align_) / exc_g_;
            align_phase_  = -atan2f(exc_r_ * x, 1.0f - x * x);
        }
    }

  private:
    // Measured-over-predicted output power for white noise, averaged over
    // pitch, damping and brightness (tests/host checks the result stays within
    // a few dB of the target).  Modal: neighbouring modes overlap.  Strings:
    // the two outputs are the string and a comb-filtered copy of it.
    static constexpr float kModalPowerTrim  = 0.8f;
    static constexpr float kStringPowerTrim = 4.7f;

    // Rings' stereo for string models: OUT = string - comb tap, AUX = comb tap.
    void SplitStringOutputs(float* out_l, float* out_r, size_t n)
    {
        for(size_t i = 0; i < n; i++)
        {
            out_l[i] = buf_out_[i] - buf_aux_[i];
            out_r[i] = buf_aux_[i];
        }
    }

    /** A string is a comb, and a comb resonates at 0 Hz too.  Above that
     *  resonance its gain falls as f0 / (2 pi f); behind the engine's two-pole
     *  high-pass at fh the worst that gets through is f0 / (4 pi fh), at fh.
     *  `f_sum` is that f0, summed over the strings with their input gains.
     *
     *  Asks for a high-pass that keeps this at half the wanted resonance or
     *  less (within limits), and returns the peak to normalise by: the
     *  resonance, or the subsonic leftover if that is still larger. */
    float GuardSubsonic(float resonant_peak, float f_sum, float f_tuned)
    {
        const float lowest  = cfg::kBodyHpHz / sr_;
        const float highest = f_tuned / cfg::kBodyHpMaxRatio;
        float       wanted  = f_sum / (4.0f * kPi * 0.5f * (resonant_peak < 1e-3f ? 1e-3f : resonant_peak));
        wanted              = wanted < lowest ? lowest : wanted;
        wanted              = wanted > highest ? highest : wanted;
        wanted_hp_          = wanted;
        const float subsonic = f_sum / (4.0f * kPi * (input_hp_ > 1e-7f ? input_hp_ : 1e-7f));
        return subsonic > resonant_peak ? subsonic : resonant_peak;
    }

    /** Magnitude of the filters in front of the body at f (cycles/sample):
     *  the engine's high-pass and the excitation low-pass. */
    float InputWeight(float f) const
    {
        const float hp = input_hp_ / f;
        return ExciteWeight(tanf(kPi * f)) / (1.0f + hp * hp);
    }

    /** Magnitude of the excitation low-pass, given tan(pi f). */
    float ExciteWeight(float tan_half) const
    {
        const float x = tan_half / exc_g_;
        return 1.0f / sqrtf((1.0f - x * x) * (1.0f - x * x) + exc_r_ * exc_r_ * x * x);
    }

    /** stmlib's FREQUENCY_ACCURATE tangent approximation, as the string's
     *  damping filter uses it. */
    static float TanAccurate(float f)
    {
        const float pi = kPi, p2 = pi * pi, p3 = p2 * pi, p5 = p3 * p2, p7 = p5 * p2, p9 = p7 * p2, p11 = p9 * p2;
        const float a = 3.333314036e-01f * p3, b = 1.333923995e-01f * p5, c = 5.33740603e-02f * p7,
                    d = 2.900525e-03f * p9, e = 9.5168091e-03f * p11;
        const float f2 = f * f;
        return f * (pi + f2 * (a + f2 * (b + f2 * (c + f2 * (d + f2 * e)))));
    }

    /** For one rings::String set to frequency f (cycles/sample): its
     *  steady-state gain at the fundamental, its output power per unit of
     *  white-noise input power (after the excitation low-pass), and where the
     *  fundamental really is.
     *
     *  The string is a comb whose input also goes through the damping filters:
     *  y = g(F) * (x + y[n - N]).  Its gain at a harmonic is g / (1 - g) and its
     *  noise gain is the average of g^2 / (1 - g^2) over frequency.  g(F) is
     *  rebuilt from the formulas String::ProcessInternal uses.
     *
     *  Rings shortens the delay line by the delay it expects from its damping
     *  low-pass, taken from a table for the ideal filter.  The real filter's
     *  cutoff is capped just under Nyquist, where it delays far less than the
     *  table says, so bright or long-ringing strings come out several cents
     *  sharp.  The true period is the one where line + FIR (1 sample) + the
     *  real filter's phase delay add up to a whole turn. */
    void StringFigures(float f, float damping, float brightness, float* peak, float* power,
                       float* resonance) const
    {
        float delay = 1.0f / f;
        delay       = Clamp(delay, 4.0f, rings::kDelayLineSize - 4.0f);
        const float lf_damping = damping * (2.0f - damping);
        const float rt60       = 0.07f * stmlib::SemitonesToRatio(lf_damping * 96.0f) * 48000.0f;
        float       rt60_base  = -120.0f * delay / rt60;
        rt60_base              = rt60_base < -127.0f ? -127.0f : rt60_base;
        const float dc         = stmlib::SemitonesToRatio(rt60_base);
        const float b2         = brightness * brightness;
        const float h0 = (1.0f + b2) * 0.5f, h1 = (1.0f - b2) * 0.25f;
        float damping_cutoff = 24.0f + damping * damping * 48.0f + brightness * brightness * 24.0f;
        damping_cutoff       = damping_cutoff > 84.0f ? 84.0f : damping_cutoff;
        float damping_f      = f * stmlib::SemitonesToRatio(damping_cutoff);
        damping_f            = damping_f > 0.499f ? 0.499f : damping_f;
        const float svf_g    = TanAccurate(damping_f);

        // true period: line (as Rings sets it) + FIR + the filter's real delay
        const float table_shift = stmlib::Interpolate(rings::lut_svf_shift, damping_cutoff, 1.0f);
        const float line_plus_fir = delay * (1.0f - table_shift);
        float       period        = delay;
        for(int it = 0; it < 3; it++)
            period = line_plus_fir + atanf(tanf(kPi / period) / svf_g) * period * (1.0f / kPi);
        const float f_true = 1.0f / period;
        *resonance         = f_true;

        // loop gain at frequency F, given cos(2 pi F) and tan(pi F)
        auto loop_gain = [&](float cos_w, float tan_half) {
            const float fir = h0 + 2.0f * h1 * cos_w;
            const float x   = tan_half / svf_g;
            const float lp  = 1.0f / (1.0f + x * x); // two-pole low-pass, Q = 0.5
            return Clamp(dc * fir * lp, 0.0f, 0.9995f);
        };

        const float g0 = loop_gain(cosf(kTwoPi * f_true), tanf(kPi * f_true));
        *peak          = g0 / (1.0f - g0);

        // cos(2 pi F) and tan(pi F) on a fixed grid F = (m + 0.5) / 32, m = 0..15
        static const float kGridCos[16] = {0.99518f,  0.95694f,  0.88192f,  0.77301f,  0.63439f,  0.47140f,
                                           0.29028f,  0.09802f,  -0.09802f, -0.29028f, -0.47140f, -0.63439f,
                                           -0.77301f, -0.88192f, -0.95694f, -0.99518f};
        static const float kGridTan[16] = {0.04913f, 0.14834f, 0.25049f, 0.35781f, 0.47296f, 0.59938f,
                                           0.74165f, 0.90635f, 1.10333f, 1.34834f, 1.66840f, 2.11432f,
                                           2.79481f, 3.99222f, 6.74145f, 20.35547f};
        float sum = 0.0f;
        for(int m = 0; m < 16; m++)
        {
            const float g = loop_gain(kGridCos[m], kGridTan[m]);
            const float e = ExciteWeight(kGridTan[m]); // what reaches the string at this frequency
            sum += e * e * g * g / (1.0f - g * g);
        }
        *power = sum / 16.0f;
    }

    /** rings::Part::Squash: snaps a fraction hard towards 0 or 1. */
    static float Squash(float x)
    {
        if(x < 0.5f)
        {
            x *= 2.0f;
            x *= x; x *= x; x *= x; x *= x;
            x *= 0.5f;
        }
        else
        {
            x = 2.0f - 2.0f * x;
            x *= x; x *= x; x *= x; x *= x;
            x = 1.0f - 0.5f * x;
        }
        return x;
    }

    /** Port of rings::Part::ComputeSympatheticStringsNotes (unquantised path,
     *  tonic == note). */
    static void ComputeSympatheticStringsNotes(float note, float parameter, float* dest, int num_strings)
    {
        const float notes[9] = {note,          note - 12.0f,  note - 7.01955f, note,
                                note + 7.01955f, note + 12.0f, note + 19.01955f, note + 24.0f, note + 24.0f};
        const float detunings[4] = {0.013f, 0.011f, 0.007f, 0.017f};
        const int   num_detuned  = (num_strings - 1) >> 1;
        const int   first_detuned = num_strings - num_detuned;
        for(int i = 0; i < first_detuned; i++)
        {
            float n = 3.0f;
            if(i != 0)
            {
                n = parameter * 7.0f;
                parameter += (1.0f - parameter) * 0.2f;
            }
            int   ni = static_cast<int>(n);
            float nf = Squash(n - static_cast<float>(ni));
            if(ni > 7)
                ni = 7;
            dest[i] = notes[ni] + (notes[ni + 1] - notes[ni]) * nf;
            if(i + first_detuned < num_strings)
                dest[i + first_detuned] = dest[i] + detunings[i & 3];
        }
    }

    float            sr_ = 48000.0f;
    BodyModel        model_ = BodyModel::OFF;
    float            note_ = 57.0f, structure_ = 0.5f, brightness_ = 0.5f, damping_ = 0.5f, position_ = 0.3f;
    float            peak_ = 1.0f, power_ = 1.0f, align_ = 0.0f, align_phase_ = 0.0f, band_top_ = 0.0f;
    float            input_hp_ = 0.0f, wanted_hp_ = 0.0f, exc_g_ = 1000.0f, exc_r_ = 1.25f;
    stmlib::Svf      excitation_;
    rings::Resonator resonator_;
    rings::String    string_[kNumStrings];
    rings::String    disp_string_;
    float            exc_[cfg::kBlockSize];
    float            buf_out_[cfg::kBlockSize];
    float            buf_aux_[cfg::kBlockSize];
};
} // namespace rdsp
