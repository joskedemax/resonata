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

#ifndef RINGS_DSP_RESONATOR_H_
#define RINGS_DSP_RESONATOR_H_

#include "stmlib/stmlib.h"

#include <algorithm>

#include "rings/dsp/dsp.h"
#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/delay_line.h"

namespace rings {

const int32_t kMaxModes = 64;

class Resonator {
 public:
  Resonator() { }
  ~Resonator() { }
  
  void Init();
  void Process(
      const float* in,
      float* out,
      float* aux,
      size_t size);
  
  inline void set_frequency(float frequency) {
    frequency_ = frequency;
  }
  
  inline void set_structure(float structure) {
    structure_ = structure;
  }
  
  inline void set_brightness(float brightness) {
    brightness_ = brightness;
  }
  
  inline void set_damping(float damping) {
    damping_ = damping;
  }
  
  inline void set_position(float position) {
    position_ = position;
  }
  
  // Resonata: figures for the block most recently rendered by Process(), so a
  // caller can scale the output.  All include the 0.125 input scaling.
  // Largest steady-state gain of any mode (amplitude x Q), and where it is.
  // Each mode is weighted by the filters the caller puts in front of the
  // resonator, described with set_input_filter(): two one-pole high-passes at
  // `hp` (cycles per sample) and a state-variable low-pass with coefficient
  // `lp_g` (as stmlib::Svf's g) and damping `lp_r` (1 / Q).
  // peak_gain() is the largest over all modes; peak_frequency() is the
  // strongest mode at or below `tune_limit` (cycles per sample), which is the
  // one a caller would tune to.
  inline void set_input_filter(
      float hp, float lp_g, float lp_r, float tune_limit) {
    input_hp_ = hp;
    input_lp_g_ = lp_g;
    input_lp_r_ = lp_r;
    tune_limit_ = tune_limit;
  }
  inline float peak_gain() const { return peak_gain_; }
  inline float peak_frequency() const { return peak_frequency_; }
  // Output power per unit of white-noise input power: odd partials (out) and
  // even partials (aux).
  inline float noise_power_out() const { return noise_power_[0]; }
  inline float noise_power_aux() const { return noise_power_[1]; }
  // True when the partials are exact multiples of the fundamental.
  inline bool harmonic() const { return harmonic_; }
  inline float frequency() const { return frequency_; }

  inline void set_resolution(int32_t resolution) {
    resolution -= resolution & 1; // Must be even!
    resolution_ = std::min(resolution, kMaxModes);
  }
  
 private:
  int32_t ComputeFilters();
  float frequency_;
  float structure_;
  float brightness_;
  float position_;
  float previous_position_;
  float damping_;
  
  int32_t resolution_;
  float peak_gain_;       // Resonata
  float peak_frequency_;  // Resonata
  float noise_power_[2];  // Resonata
  bool harmonic_;         // Resonata
  float input_hp_;        // Resonata
  float input_lp_g_;      // Resonata
  float input_lp_r_;      // Resonata
  float tune_limit_;      // Resonata
  int32_t figures_age_;   // Resonata
  
  stmlib::Svf f_[kMaxModes];
  
  DISALLOW_COPY_AND_ASSIGN(Resonator);
};

}  // namespace rings

#endif  // RINGS_DSP_RESONATOR_H_
