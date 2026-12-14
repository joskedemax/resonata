#pragma once
// The delay memory: two float buffers (in SDRAM on the module) with the read
// interface Beads' Tap expects, so beads/dsp/tap.h can read from it unmodified.
#include <cstddef>
#include <cstdint>
#include "beads/dsp/frame.h"
#include "beads/dsp/interpolation.h"

namespace rdsp
{
class StereoLine
{
  public:
    void Init(float* left, float* right, size_t size)
    {
        l_    = left;
        r_    = right;
        size_ = size;
        Reset();
    }

    void Reset()
    {
        for(size_t i = 0; i < size_; i++)
            l_[i] = r_[i] = 0.0f;
        w_ = 0;
    }

    size_t size() const { return size_; }

    inline void Write(float left, float right)
    {
        l_[w_] = left;
        r_[w_] = right;
        if(++w_ >= size_)
            w_ = 0;
    }

    /** `delay` is in samples with 10 fractional bits, as in Beads.  A delay of
     *  d reads the frame written d writes ago (1 = the newest).  Valid for
     *  2 <= d <= size - 4. */
    template <beads::Interpolation interpolation>
    inline beads::FloatFrame Read(int32_t delay) const
    {
        const size_t di = static_cast<size_t>(delay >> 10);
        const float  f  = static_cast<float>(delay & 1023) * (1.0f / 1024.0f);
        size_t       i0 = w_ + size_ - di; // frame of age di
        if(i0 >= size_)
            i0 -= size_;
        beads::FloatFrame out;
        if(interpolation != beads::INTERPOLATION_HERMITE)
        {
            out.l = l_[i0];
            out.r = r_[i0];
            return out;
        }
        const size_t im1 = i0 + 1 >= size_ ? i0 + 1 - size_ : i0 + 1; // one newer
        const size_t i1  = i0 >= 1 ? i0 - 1 : i0 + size_ - 1;         // one older
        const size_t i2  = i1 >= 1 ? i1 - 1 : i1 + size_ - 1;         // two older
        out.l            = Hermite(l_[im1], l_[i0], l_[i1], l_[i2], f);
        out.r            = Hermite(r_[im1], r_[i0], r_[i1], r_[i2], f);
        return out;
    }

  private:
    static inline float Hermite(float xm1, float x0, float x1, float x2, float f)
    {
        const float c     = (x1 - xm1) * 0.5f;
        const float v     = x0 - x1;
        const float w     = c + v;
        const float a     = w + v + (x2 - x0) * 0.5f;
        const float b_neg = w + a;
        return (((a * f) - b_neg) * f + c) * f + x0;
    }

    float* l_    = nullptr;
    float* r_    = nullptr;
    size_t size_ = 0;
    size_t w_    = 0;
};
} // namespace rdsp
