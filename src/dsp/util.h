#pragma once
#include <cmath>

namespace rdsp
{
constexpr float kPi    = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717958f;

inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }

/** Exponential map of t in 0..1 onto lo..hi (both > 0). */
inline float ExpMap(float t, float lo, float hi) { return lo * powf(hi / lo, t); }

/** One-pole coefficient for a time constant in milliseconds. */
inline float OnePoleCoeff(float ms, float sr)
{
    return 1.0f - expf(-1000.0f / (ms * sr));
}

inline float MidiToHz(float note) { return 440.0f * powf(2.0f, (note - 69.0f) / 12.0f); }

/** Transparent below the knee, saturating above.  Unity gain at knee. */
inline float SoftLimit(float x, float knee)
{
    const float ax = fabsf(x);
    if(ax <= knee)
        return x;
    const float over = (ax - knee) / (1.0f - knee);
    const float y    = knee + (1.0f - knee) * tanhf(over);
    return x < 0.0f ? -y : y;
}

/** Simple one-pole lowpass. */
class OnePoleLP
{
  public:
    void  Init(float sr) { sr_ = sr; z_ = 0.0f; SetFreq(1000.0f); }
    void  SetFreq(float hz) { a_ = 1.0f - expf(-kTwoPi * Clamp(hz, 1.0f, sr_ * 0.45f) / sr_); }
    float Process(float x) { z_ += a_ * (x - z_); return z_; }
    void  Reset() { z_ = 0.0f; }
    /** Phase of this filter in radians at w = 2 pi f / sr (negative = lag). */
    float Phase(float w) const
    {
        const float p = 1.0f - a_;
        return -atan2f(p * sinf(w), 1.0f - p * cosf(w));
    }
    float coefficient() const { return a_; }

  private:
    float sr_ = 48000.0f, a_ = 0.1f, z_ = 0.0f;
};

/** One-pole highpass built from the lowpass. */
class OnePoleHP
{
  public:
    void  Init(float sr) { lp_.Init(sr); }
    void  SetFreq(float hz) { lp_.SetFreq(hz); }
    float Process(float x) { return x - lp_.Process(x); }
    void  Reset() { lp_.Reset(); }
    /** Phase in radians at w = 2 pi f / sr (positive = lead).
     *  H = p (1 - z^-1) / (1 - p z^-1). */
    float Phase(float w) const
    {
        const float p = 1.0f - lp_.coefficient();
        return atan2f(sinf(w), 1.0f - cosf(w)) - atan2f(p * sinf(w), 1.0f - p * cosf(w));
    }

  private:
    OnePoleLP lp_;
};
} // namespace rdsp
