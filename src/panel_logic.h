#pragma once
// Turns the state of the panel (seven knob values, two switches, the FSU button
// and the FSU gate) into DelayEngine Params.  No hardware access in here, so
// the host tests can drive it directly; src/controls.h feeds it from libDaisy.
//
// The layout follows the Desmodus Versio panel print:
//
//   print    index  Resonata   | with FSU held (shift layer)
//   Blend    0      MIX        | ring level: plain echo ... resonator only
//   Speed    1      RESONATE   | chorus / ensemble depth
//   Tone     2      COLOR      | Rings POSITION
//   Index    3      STRUCTURE  | chorus (left of noon) / ensemble (right), off at noon
//   Regen    4      REPEATS    | ring time offset: shorter ... longer, none at noon
//   Size     5      TIME       | wow and flutter
//   Dense    6      HALO       |
//   LIM/DST/SHM  top switch     resonator off / modal / strings
//   BND/LRP/JMP  bottom switch  zone short / mid / long
//   FSU button   two short presses: tap tempo.  Held: HOLD (freeze) + shift layer.
//   FSU jack     clock in
//
// Shift layer: while FSU is down the six knobs above stop driving their main
// function.  Turning one by more than kShiftEngage starts editing its shift
// value instead.  After release its main function stays where it was until the
// knob is brought back to that position (pick-up), so nothing jumps.  CV at
// those six jacks counts as knob movement while FSU is held.
#include <cmath>
#include <cstddef>
#include "config.h"
#include "dsp/util.h"
#include "dsp/delay_engine.h"

struct PanelInput
{
    float knob[7]      = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f}; // 0..1, in printed order above
    int   sw_resonator = 0;     // 0, 1, 2 = first, second, third printed label
    int   sw_zone      = 1;     // 0, 1, 2 = first, second, third printed label
    bool  button       = false; // FSU button, debounced
    bool  gate         = false; // FSU jack
};

class PanelLogic
{
  public:
    enum Knob
    {
        MIX = 0,   // Blend
        RESONATE,  // Speed
        COLOR,     // Tone
        STRUCTURE, // Index
        REPEATS,   // Regen
        TIME,      // Size
        HALO,      // Dense
        NUM_KNOBS
    };

    void Init(float sr, size_t block_size)
    {
        sr_       = sr;
        block_ms_ = 1000.0f * static_cast<float>(block_size) / sr;
        now_ms_   = 0.0f;
        for(int k = 0; k < NUM_KNOBS; k++)
        {
            latched_[k] = secondary_[k] = ref_[k] = 0.5f;
            engaged_[k] = locked_[k] = false;
        }
        secondary_[TIME]      = 0.0f; // wow and flutter off
        secondary_[STRUCTURE] = 0.5f; // chorus / ensemble off
        secondary_[RESONATE]  = 0.5f; // medium depth
        secondary_[COLOR]     = cfg::kBodyPosition;
        secondary_[MIX]       = 0.5f; // default ring / echo balance
        secondary_[REPEATS]   = 0.5f; // ring time follows REPEATS
        first_                = true;
    }

    /** Call once per audio block. */
    void Update(const PanelInput& in, rdsp::Params& p)
    {
        now_ms_ += block_ms_;
        float knob[NUM_KNOBS];
        for(int k = 0; k < NUM_KNOBS; k++)
            knob[k] = rdsp::Clamp(in.knob[k], 0.0f, 1.0f);
        if(first_)
        {
            for(int k = 0; k < NUM_KNOBS; k++)
                latched_[k] = knob[k];
            zone_  = in.sw_zone;
            first_ = false;
        }

        // ---- FSU button: tap, hold, shift -----------------------------------
        bool tap_event = false;
        if(in.button && !down_)
        {
            down_       = true;
            press_ms_   = now_ms_;
            shift_used_ = false;
            for(int k = 0; k < NUM_KNOBS; k++)
                ref_[k] = knob[k];
        }
        if(down_ && in.button)
        {
            for(int k = 0; k < NUM_KNOBS; k++)
            {
                if(!HasShift(k))
                    continue;
                if(!engaged_[k] && fabsf(knob[k] - ref_[k]) > cfg::kShiftEngage)
                {
                    engaged_[k] = true;
                    shift_used_ = true;
                }
                if(engaged_[k])
                    secondary_[k] = knob[k];
            }
            if(!hold_ && now_ms_ - press_ms_ > cfg::kHoldMs)
                hold_ = true;
        }
        if(!in.button && down_)
        {
            down_ = false;
            if(!hold_ && !shift_used_)
                tap_event = true;
            for(int k = 0; k < NUM_KNOBS; k++)
            {
                if(engaged_[k])
                    locked_[k] = true;
                engaged_[k] = false;
            }
            hold_ = false;
        }

        // ---- main value of each knob --------------------------------------------
        float v[NUM_KNOBS];
        for(int k = 0; k < NUM_KNOBS; k++)
        {
            if(HasShift(k) && down_)
            {
                v[k] = latched_[k]; // parked while FSU is down
            }
            else if(locked_[k])
            {
                if(fabsf(knob[k] - latched_[k]) < cfg::kShiftPickup)
                    locked_[k] = false;
                v[k] = locked_[k] ? latched_[k] : knob[k];
            }
            else
            {
                v[k] = knob[k];
            }
            latched_[k] = v[k];
        }

        // ---- tap tempo and clock -------------------------------------------------
        const bool tick = in.gate && !last_gate_;
        last_gate_      = in.gate;
        if(tick)
        {
            if(last_clock_ms_ > 0.0f && now_ms_ - last_clock_ms_ <= cfg::kTapMaxMs)
            {
                clock_period_ms_ = now_ms_ - last_clock_ms_;
                clock_present_   = true;
            }
            last_clock_ms_ = now_ms_;
        }
        if(clock_present_)
        {
            float limit = clock_period_ms_ * cfg::kClockTimeout;
            if(limit < 100.0f)
                limit = 100.0f;
            if(now_ms_ - last_clock_ms_ > limit)
            {
                clock_present_ = false; // clock stopped: back to free time
                tap_tempo_     = false;
                last_clock_ms_ = 0.0f;
            }
        }
        else if(last_clock_ms_ > 0.0f && now_ms_ - last_clock_ms_ > cfg::kTapMaxMs)
        {
            last_clock_ms_ = 0.0f;
        }

        if(tap_event && !clock_present_)
        {
            const float since = now_ms_ - last_tap_ms_;
            if(last_tap_ms_ > 0.0f && since >= cfg::kTapMinMs && since <= cfg::kTapMaxMs)
                tap_tempo_ = true;
            last_tap_ms_ = now_ms_;
        }
        else
        {
            tap_event = false;
        }
        if(last_tap_ms_ > 0.0f && now_ms_ - last_tap_ms_ > cfg::kTapMaxMs)
            last_tap_ms_ = 0.0f;

        // Flipping the zone switch asks for free time again.
        if(in.sw_zone != zone_)
        {
            zone_      = in.sw_zone;
            tap_tempo_ = false;
        }
        const int zone = zone_ < 0 ? 0 : (zone_ > 2 ? 2 : zone_);

        // ---- parameters ----------------------------------------------------------
        p.sync       = clock_present_ || tap_tempo_;
        p.clock_tick = tick;
        p.tap        = tap_event;
        p.ratio_pos  = v[TIME];
        p.time = rdsp::ExpMap(v[TIME], cfg::kZoneMinMs[zone], cfg::kZoneMaxMs[zone]) * 0.001f * sr_;

        p.repeats   = v[REPEATS] * cfg::kMaxRepeats;
        p.color     = v[COLOR];
        p.halo      = v[HALO];
        p.structure = v[STRUCTURE];
        p.mix       = v[MIX];
        p.reso_note = cfg::kResoNoteMin + v[RESONATE] * cfg::kResoNoteRange;
        p.hold      = hold_;
        switch(in.sw_resonator)
        {
            case 0: p.model = rdsp::BodyModel::OFF; break;                                    // LIM
            case 2: p.model = static_cast<rdsp::BodyModel>(cfg::kToggleRightModel); break;    // SHM
            default: p.model = rdsp::BodyModel::MODAL; break;                                 // DST
        }

        // shift layer
        const float wow = secondary_[TIME];
        p.wow           = wow < 0.03f ? 0.0f : (wow - 0.03f) / 0.97f;
        const float m   = secondary_[STRUCTURE] - 0.5f; // -0.5 .. 0.5
        const float span = 0.5f - cfg::kModDeadZone;
        p.chorus    = m < -cfg::kModDeadZone ? (-m - cfg::kModDeadZone) / span : 0.0f;
        p.ensemble  = m > cfg::kModDeadZone ? (m - cfg::kModDeadZone) / span : 0.0f;
        p.mod_depth = secondary_[RESONATE];
        p.position  = secondary_[COLOR];
        p.ring_level = secondary_[MIX];
        const float t = secondary_[REPEATS] - 0.5f; // -0.5 .. 0.5
        p.ring_bias = t < -cfg::kModDeadZone ? (t + cfg::kModDeadZone) / span
                                              : (t > cfg::kModDeadZone ? (t - cfg::kModDeadZone) / span : 0.0f);
    }

    static bool HasShift(int k) { return k != HALO; } // every knob but Dense

    bool Sync() const { return clock_present_ || tap_tempo_; }
    bool ClockPresent() const { return clock_present_; }
    bool Hold() const { return hold_; }
    bool ShiftDown() const { return down_; }
    bool Locked(int k) const { return locked_[k]; }
    int  Zone() const { return zone_ < 0 ? 0 : (zone_ > 2 ? 2 : zone_); }

  private:
    float sr_ = 48000.0f, block_ms_ = 1.0f, now_ms_ = 0.0f;
    bool  first_ = true;
    int   zone_  = 1;

    // button
    bool  down_ = false, hold_ = false, shift_used_ = false;
    float press_ms_ = 0.0f;
    float ref_[NUM_KNOBS], latched_[NUM_KNOBS], secondary_[NUM_KNOBS];
    bool  engaged_[NUM_KNOBS], locked_[NUM_KNOBS];

    // tempo
    bool  tap_tempo_       = false;
    float last_tap_ms_     = 0.0f;
    bool  last_gate_       = false;
    bool  clock_present_   = false;
    float last_clock_ms_   = 0.0f;
    float clock_period_ms_ = 500.0f;
};
