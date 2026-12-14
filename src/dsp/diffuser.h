#pragma once
// HALO: a chain of Schroeder allpass filters inside the feedback loop.  At low
// settings it softens the attack of each repeat; at high settings, together with
// REPEATS, the loop accumulates into a reverb-like wash around the echoes.
#include <cstddef>
#include "config.h"
#include "dsp/util.h"

namespace rdsp
{
template <size_t N>
class Allpass
{
  public:
    void Init()
    {
        for(size_t i = 0; i < N; i++)
            buf_[i] = 0.0f;
        idx_ = 0;
    }
    void SetGain(float g) { g_ = g; }

    // y[n] = -g x[n] + x[n-N] + g y[n-N]
    float Process(float x)
    {
        const float d = buf_[idx_];
        const float y = d - g_ * x;
        buf_[idx_]    = x + g_ * y;
        if(++idx_ >= N)
            idx_ = 0;
        return y;
    }

  private:
    float  buf_[N];
    size_t idx_ = 0;
    float  g_   = 0.5f;
};

/** Four allpasses with mutually prime lengths.  Template so L and R can get
 *  different lengths for width without any runtime cost. */
template <size_t N1, size_t N2, size_t N3, size_t N4>
class Diffuser
{
  public:
    void Init()
    {
        a1_.Init();
        a2_.Init();
        a3_.Init();
        a4_.Init();
        SetAmount(0.0f);
    }

    /** amount 0..1.  Call once per block. */
    void SetAmount(float amount)
    {
        amount_       = Clamp(amount, 0.0f, 1.0f);
        const float g = Lerp(cfg::kHaloMinG, cfg::kHaloMaxG, amount_);
        a1_.SetGain(g);
        a2_.SetGain(g);
        a3_.SetGain(g);
        a4_.SetGain(g);
    }

    float Process(float x)
    {
        if(amount_ <= 0.001f)
            return x;
        float y = a1_.Process(x);
        y       = a2_.Process(y);
        y       = a3_.Process(y);
        y       = a4_.Process(y);
        // Equal-power-ish blend so the loop gain stays <= 1.
        return x * (1.0f - amount_) + y * amount_;
    }

  private:
    Allpass<N1> a1_;
    Allpass<N2> a2_;
    Allpass<N3> a3_;
    Allpass<N4> a4_;
    float       amount_ = 0.0f;
};

// ~3 ms .. ~36 ms at 48 kHz; L and R deliberately differ.
using DiffuserL = Diffuser<142, 379, 937, 1607>;
using DiffuserR = Diffuser<151, 401, 971, 1733>;
} // namespace rdsp
