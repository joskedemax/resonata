#pragma once
// HALO.  Left half of the knob: a chain of allpass filters softens each repeat.
// Right half: the Mutable Instruments reverb (rings/dsp/fx/reverb.h, the design
// shared by Rings, Clouds and Elements) is blended in on top, so the repeats
// smear into a wash.  Both sit inside the feedback loop.
//
// The reverb's send is scaled every block so its largest gain at any frequency
// is cfg::kReverbPeakGain whatever the decay setting.  That constant is tuned so
// a full-HALO wash starts to sustain at the same REPEATS setting as the
// resonator (see config.h), which keeps one tipping point for the whole loop.
#include <cstddef>
#include <cstdint>
#include "rings/dsp/fx/reverb.h"
#include "config.h"
#include "dsp/util.h"
#include "dsp/diffuser.h"

namespace rdsp
{
class Halo
{
  public:
    void Init(float sr)
    {
        diff_l_.Init();
        diff_r_.Init();
        reverb_.Init(buffer_);
        reverb_.set_amount(1.0f); // we take the wet signal only and blend it ourselves
        reverb_.set_diffusion(cfg::kReverbDiffusion);
        for(int c = 0; c < 2; c++)
        {
            send_hp_[c].Init(sr);
            send_hp_[c].SetFreq(cfg::kReverbSendHpHz);
        }
        blend_coeff_ = OnePoleCoeff(20.0f, sr);
        blend_ = target_blend_ = 0.0f;
        active_ = false;
        Set(0.0f, 0.5f);
    }

    /** Largest |H_left + H_right| of the reverb for a unit send, measured with
     *  the send high-pass in place, over reverb time 0.35 .. 0.65. */
    static float ReverbPeak(float time) { return 5.8f + 11.3f * (time - 0.35f); }

    /** halo, color in 0..1.  Call once per block. */
    void Set(float halo, float color)
    {
        halo = Clamp(halo, 0.0f, 1.0f);
        const float d = Clamp(halo / cfg::kHaloDiffuseFull, 0.0f, 1.0f);
        diff_l_.SetAmount(d);
        diff_r_.SetAmount(d);

        const float r = Clamp((halo - cfg::kHaloReverbStart) / (1.0f - cfg::kHaloReverbStart), 0.0f, 1.0f);
        target_blend_ = r * cfg::kHaloReverbBlend;
        const float time = Lerp(cfg::kReverbTimeMin, cfg::kReverbTimeMax, r);
        reverb_.set_time(time);
        reverb_.set_lp(0.4f + 0.5f * Clamp(color, 0.0f, 1.0f));
        reverb_.set_input_gain(cfg::kReverbPeakGain / ReverbPeak(time));
    }

    /** The allpass half of HALO.  In place, n <= cfg::kBlockSize. */
    void Diffuse(float* left, float* right, size_t n)
    {
        for(size_t i = 0; i < n; i++)
        {
            left[i]  = diff_l_.Process(left[i]);
            right[i] = diff_r_.Process(right[i]);
        }
    }

    /** The reverb half of HALO.  In place, n <= cfg::kBlockSize. */
    void Reverberate(float* left, float* right, size_t n)
    {
        const bool wanted = target_blend_ > 0.0005f || blend_ > 0.0005f;
        if(!wanted)
        {
            if(active_)
            {
                reverb_.Clear(); // drop the old tail so it cannot reappear later
                active_ = false;
                blend_  = 0.0f;
            }
            return;
        }
        active_ = true;
        for(size_t i = 0; i < n; i++)
        {
            wet_l_[i] = send_hp_[0].Process(left[i]);
            wet_r_[i] = send_hp_[1].Process(right[i]);
        }
        reverb_.Process(wet_l_, wet_r_, n);
        for(size_t i = 0; i < n; i++)
        {
            blend_ += blend_coeff_ * (target_blend_ - blend_);
            left[i] += (wet_l_[i] - left[i]) * blend_;
            right[i] += (wet_r_[i] - right[i]) * blend_;
        }
    }

    /** Both halves.  In place, n <= cfg::kBlockSize. */
    void Process(float* left, float* right, size_t n)
    {
        Diffuse(left, right, n);
        Reverberate(left, right, n);
    }

  private:
    DiffuserL     diff_l_;
    DiffuserR     diff_r_;
    rings::Reverb reverb_;
    OnePoleHP     send_hp_[2];
    uint16_t      buffer_[32768];
    float         wet_l_[cfg::kBlockSize];
    float         wet_r_[cfg::kBlockSize];
    float         blend_, target_blend_, blend_coeff_;
    bool          active_;
};
} // namespace rdsp
