#pragma once
// COLOR: a tilt-style tone control that lives inside the feedback loop, so every
// repeat gets a little darker (CCW) or thinner (CW) than the last — the classic
// tape / BBD behaviour.  Centre is flat apart from the safety HP/LP guards.
#include "config.h"
#include "dsp/util.h"

namespace rdsp
{
class ColorFilter
{
  public:
    void Init(float sr)
    {
        sr_ = sr;
        lp_.Init(sr);
        hp_.Init(sr);
        guard_hp_.Init(sr);
        guard_lp_.Init(sr);
        guard_hp_.SetFreq(cfg::kLoopHpHz);
        guard_lp_.SetFreq(cfg::kLoopLpHz);
        SetColor(0.5f);
    }

    /** color: 0 = dark, 0.5 = flat, 1 = bright/thin.  Call once per block. */
    void SetColor(float color)
    {
        color = Clamp(color, 0.0f, 1.0f);
        if(color < 0.5f)
        {
            const float t = (0.5f - color) * 2.0f; // 0..1 towards dark
            lp_.SetFreq(ExpMap(t, cfg::kLoopLpHz, cfg::kColorLpMinHz));
            hp_.SetFreq(cfg::kLoopHpHz);
        }
        else
        {
            const float t = (color - 0.5f) * 2.0f; // 0..1 towards bright
            lp_.SetFreq(cfg::kLoopLpHz);
            hp_.SetFreq(ExpMap(t, cfg::kLoopHpHz, cfg::kColorHpMaxHz));
        }
    }

    float Process(float x)
    {
        x = guard_hp_.Process(x);
        x = guard_lp_.Process(x);
        x = lp_.Process(x);
        return hp_.Process(x);
    }

  private:
    float     sr_ = 48000.0f;
    OnePoleLP lp_, guard_lp_;
    OnePoleHP hp_, guard_hp_;
};
} // namespace rdsp
