// Copyright 2015 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Resonator.

#include "rings/dsp/resonator.h"

#include <cmath>

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/cosine_oscillator.h"
#include "stmlib/dsp/parameter_interpolator.h"

#include "rings/resources.h"

namespace rings {

using namespace std;
using namespace stmlib;

void Resonator::Init() {
  for (int32_t i = 0; i < kMaxModes; ++i) {
    f_[i].Init();
  }

  set_frequency(220.0f / kSampleRate);
  set_structure(0.25f);
  set_brightness(0.5f);
  set_damping(0.3f);
  set_position(0.999f);
  previous_position_ = 0.0f;
  peak_gain_ = 1.0f;  // Resonata
  peak_frequency_ = frequency_;
  noise_power_[0] = noise_power_[1] = 1.0f;
  harmonic_ = true;
  input_hp_ = 0.0f;
  input_lp_g_ = 1000.0f;
  input_lp_r_ = 1.0f;
  tune_limit_ = 0.5f;
  figures_age_ = 0;
  set_resolution(kMaxModes);
}

int32_t Resonator::ComputeFilters() {
  float stiffness = Interpolate(lut_stiffness, structure_, 256.0f);
  float harmonic = frequency_;
  float stretch_factor = 1.0f; 
  float q = 500.0f * Interpolate(
      lut_4_decades,
      damping_,
      256.0f);
  float brightness_attenuation = 1.0f - structure_;
  // Reduces the range of brightness when structure is very low, to prevent
  // clipping.
  brightness_attenuation *= brightness_attenuation;
  brightness_attenuation *= brightness_attenuation;
  brightness_attenuation *= brightness_attenuation;
  float brightness = brightness_ * (1.0f - 0.2f * brightness_attenuation);
  float q_loss = brightness * (2.0f - brightness) * 0.85f + 0.15f;
  float q_loss_damping_rate = structure_ * (2.0f - structure_) * 0.1f;
  int32_t num_modes = 0;
  // Resonata: note what Process() is about to do, mode by mode, with the
  // same amplitude sequence it uses.  Summed up after the loop.
  CosineOscillator mode_amplitudes;
  mode_amplitudes.Init<COSINE_OSCILLATOR_APPROXIMATE>(position_);
  float mode_f[kMaxModes];
  float mode_q[kMaxModes];
  float mode_a[kMaxModes];
  harmonic_ = stiffness == 0.0f;
  for (int32_t i = 0; i < min(kMaxModes, resolution_); ++i) {
    float partial_frequency = harmonic * stretch_factor;
    if (partial_frequency >= 0.49f) {
      partial_frequency = 0.49f;
    } else {
      num_modes = i + 1;
    }
    // Resonata
    mode_f[i] = partial_frequency;
    mode_q[i] = 1.0f + partial_frequency * q;
    {
      const float amplitude = mode_amplitudes.Next();
      mode_a[i] = partial_frequency < 0.49f ? amplitude : 0.0f;
    }
    f_[i].set_f_q<FREQUENCY_FAST>(
        partial_frequency,
        1.0f + partial_frequency * q);
    stretch_factor += stiffness;
    if (stiffness < 0.0f) {
      // Make sure that the partials do not fold back into negative frequencies.
      stiffness *= 0.93f;
    } else {
      // This helps adding a few extra partials in the highest frequencies.
      stiffness *= 0.98f;
    }
    // This prevents the highest partials from decaying too fast.
    q_loss += q_loss_damping_rate * (1.0f - q_loss);
    harmonic += frequency_;
    q *= q_loss;
  }
  // Resonata: the figures a caller needs to scale the output.
  //
  // Peak: the gain of out + aux at each mode's frequency, counting every
  // other mode's contribution there, since broad or closely spaced modes add
  // up (at a low note the upper partials overlap by the dozen).  Near its
  // resonance a mode is a * Q / (1 + j Q (f / f0 - f0 / f)).  Weighted by the
  // caller's input filters.  This is a count x count sum, so it is refreshed
  // every few blocks rather than every block; the parameters move slowly.
  //
  // Noise power: a mode's noise bandwidth is (pi / 2) f / Q, so on its own it
  // contributes a^2 Q f, times what the input low-pass leaves at f.
  // Overlapping modes add partly in phase; the square root of
  // (bandwidth / spacing) matches measurements to within a few dB.
  if (figures_age_ > 0) {
    --figures_age_;
    return num_modes;
  }
  figures_age_ = 3;
  const int32_t count = min(kMaxModes, resolution_);
  float peak = 0.0f;
  float tune_peak = 0.0f;
  float peak_f = frequency_;
  float power[2] = { 0.0f, 0.0f };
  for (int32_t i = 0; i < count; ++i) {
    if (mode_a[i] <= 0.0f) {
      continue;
    }
    float re = 0.0f;
    float im = 0.0f;
    for (int32_t j = 0; j < count; ++j) {
      if (mode_a[j] <= 0.0f) {
        continue;
      }
      const float x = mode_q[j] * (mode_f[i] / mode_f[j] - mode_f[j] / mode_f[i]);
      const float g = mode_a[j] * mode_q[j] / (1.0f + x * x);
      re += g;
      im -= g * x;
    }
    const float hp = input_hp_ / mode_f[i];
    const float x = OnePole::tan<FREQUENCY_FAST>(mode_f[i]) / input_lp_g_;
    const float lp_squared = 1.0f / \
        ((1.0f - x * x) * (1.0f - x * x) + input_lp_r_ * input_lp_r_ * x * x);
    const float weight = sqrtf(lp_squared) / (1.0f + hp * hp);
    const float gain = sqrtf(re * re + im * im) * weight;
    if (gain > peak) {
      peak = gain;
    }
    if (gain > tune_peak && (mode_f[i] <= tune_limit_ || i == 0)) {
      tune_peak = gain;
      peak_f = mode_f[i];
    }
    const float spacing = i == 0 ? frequency_ : mode_f[i] - mode_f[i - 1];
    float overlap = spacing > 0.0f ? 1.5708f * mode_f[i] / (mode_q[i] * spacing) : 1.0f;
    CONSTRAIN(overlap, 1.0f, 64.0f);
    power[i & 1] += mode_a[i] * mode_a[i] * mode_q[i] * mode_f[i] * \
        sqrtf(overlap) * lp_squared;
  }
  // 0.125 is the input scaling in Process(); 0.0491 = 0.125^2 * pi.
  peak_gain_ = 0.125f * max(peak, 1e-3f);
  // The filters are tuned with a fast approximation of tan(pi f), so a mode
  // really sits at atan(that) / pi: a fraction of a hertz off at a few kHz,
  // which is as wide as the mode itself.
  peak_frequency_ = atanf(OnePole::tan<FREQUENCY_FAST>(peak_f)) * 0.3183099f;
  noise_power_[0] = 0.0490874f * power[0];
  noise_power_[1] = 0.0490874f * power[1];
  
  return num_modes;
}

void Resonator::Process(const float* in, float* out, float* aux, size_t size) {
  int32_t num_modes = ComputeFilters();
  
  ParameterInterpolator position(&previous_position_, position_, size);
  while (size--) {
    CosineOscillator amplitudes;
    amplitudes.Init<COSINE_OSCILLATOR_APPROXIMATE>(position.Next());
    
    float input = *in++ * 0.125f;
    float odd = 0.0f;
    float even = 0.0f;
    amplitudes.Start();
    for (int32_t i = 0; i < num_modes;) {
      odd += amplitudes.Next() * f_[i++].Process<FILTER_MODE_BAND_PASS>(input);
      even += amplitudes.Next() * f_[i++].Process<FILTER_MODE_BAND_PASS>(input);
    }
    *out++ = odd;
    *aux++ = even;
  }
}

}  // namespace rings
