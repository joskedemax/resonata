#pragma once
// ---------------------------------------------------------------------------
// Resonata tuning constants.  Everything a musician might want to tweak that
// does not deserve a panel control lives here.  Rebuild after editing.
// ---------------------------------------------------------------------------
#include <cstddef>

namespace cfg
{
// ---- Audio -----------------------------------------------------------------
constexpr size_t kBlockSize = 48; // samples per channel per callback (1 ms @ 48 kHz)

// ---- Delay memory ----------------------------------------------------------
constexpr float  kMaxDelaySeconds = 10.0f;
constexpr size_t kMaxDelaySamples = static_cast<size_t>(48000 * kMaxDelaySeconds) + 8192;
// The engine reads a whole block before it writes it back, so the delay can
// never be shorter than one block.
constexpr float  kMinDelaySamples = static_cast<float>(kBlockSize) + 8.0f;

// ---- Zones (bottom toggle, printed BND / LRP / JMP) --------------------------
// TIME sweeps exponentially from min to max inside the selected zone.
// Index: 0 = SHORT (comb / flange / micro), 1 = MID (echo), 2 = LONG (loops).
constexpr float kZoneMinMs[3] = {1.5f, 60.0f, 1000.0f};
constexpr float kZoneMaxMs[3] = {60.0f, 1000.0f, 1000.0f * kMaxDelaySeconds};

// ---- Time behaviour ------------------------------------------------------------
// Delay-time changes glide like tape: the read head slews at most
// kTimeSlewPerSample samples per sample (1.0 => pitch bends between stop and 2x),
// and settles with a one-pole of kTimeSmoothMs.
constexpr float kTimeSlewPerSample = 1.0f;
constexpr float kTimeSmoothMs      = 30.0f;

// ---- Repeats -------------------------------------------------------------------
constexpr float kMaxRepeats     = 1.15f; // > 1 = runaway, tamed by the soft limiter
constexpr float kLimiterKnee    = 0.80f; // linear below this, saturates above
constexpr float kHoldFeedback   = 1.0f;  // feedback while HOLD is active

// ---- Color (feedback tilt) -----------------------------------------------------
constexpr float kColorLpMinHz  = 250.0f;   // fully CCW
constexpr float kColorHpMaxHz  = 2500.0f;  // fully CW
constexpr float kLoopHpHz      = 18.0f;    // always-on DC / rumble guard in the loop
constexpr float kLoopLpHz      = 17000.0f; // always-on hiss guard in the loop

// ---- Halo (diffusion, then reverb) ------------------------------------------
// The left half of the knob fades in a chain of allpass filters; from
// kHaloReverbStart upwards the Mutable Instruments reverb (the one shared by
// Rings, Clouds and Elements) is blended in on top, inside the loop.
constexpr float kHaloMinG        = 0.40f; // allpass coefficient at low halo
constexpr float kHaloMaxG        = 0.72f; // allpass coefficient at full halo
constexpr float kHaloDiffuseFull = 0.5f;  // knob position where the allpasses are fully in
constexpr float kHaloReverbStart = 0.4f;  // knob position where the reverb starts
constexpr float kHaloReverbBlend = 0.6f;  // reverb share of the loop signal at full halo
constexpr float kReverbTimeMin   = 0.35f; // reverb decay parameter where it starts ...
constexpr float kReverbTimeMax   = 0.65f; // ... and at full halo
constexpr float kReverbDiffusion = 0.625f;
constexpr float kReverbSendHpHz  = 120.0f; // keeps the tank's low-frequency build-up out
// Largest gain of the reverb alone at any frequency (its send is scaled to hit
// this for every decay setting).  Chosen by measurement so that a full-HALO wash
// starts to sustain at REPEATS ~0.78, the same place the resonator starts to
// sing; `make test` checks both sides of that point.  Lower = the wash needs
// more REPEATS, higher = it takes off earlier.
constexpr float kReverbPeakGain  = 2.8f;

// ---- Resonator (Mutable Instruments Rings models) --------------------------
// RESONATE knob (+ its CV) spans kResoNoteMin .. kResoNoteMin + kResoNoteRange
// in MIDI note numbers.  36 = C2 (65 Hz).  60 semitones = 5 octaves.
constexpr float kResoNoteMin   = 36.0f;
constexpr float kResoNoteRange = 60.0f;
constexpr bool  kResoQuantize  = true;  // snap to semitones
constexpr float kResoSmoothMs  = 8.0f;  // pitch glide between notes

// In the loop.  The resonator takes the band around its resonances out of the
// plain feedback path and returns it with this gain, and the delay time is
// rounded to a whole number of periods of the resonator so that band comes back
// in phase.  Resonant content therefore sees a loop gain of REPEATS * this and
// the drone starts at REPEATS = 1 / this (0.77); everything else behaves like
// the plain delay.
constexpr float kResoLoopGain  = 1.3f;
// To the output.  The same resonator output, scaled to the level of the echo
// that excites it (for broadband material) and then held under Rings' own
// output limiter, is added to the wet signal.
// These two are the balance at power-up and with FSU + Blend at noon.  Turned
// fully left the ring is silent and the plain echo is at full level; fully
// right the plain echo is silent and the ring is kResoSendMax times louder.
constexpr float kResoSend      = 1.0f;  // ring level relative to the exciting echo
constexpr float kResoDry       = 0.7f;  // how much of the plain echo stays in the wet signal
constexpr float kResoSendMax   = 1.6f;
// High-pass on the resonator's input.  A string is a comb with a resonance at
// 0 Hz as well; this keeps that one out of the loop.  Two one-poles.  This is
// the lowest setting: for high strings, whose 0 Hz resonance is far stronger,
// the wrapper asks for a higher one, up to 1 / kBodyHpMaxRatio of the pitch.
constexpr float kBodyHpHz       = 4.0f;
constexpr float kBodyHpMaxRatio = 10.0f;
// Low-pass on the resonator's input.  Rings darkens its input according to
// BRIGHTNESS (that is much of why it sounds pitched rather than noisy); the
// same curve is used here, within two limits.  It never drops below
// kBodyExciteFloor times the resonance the loop is tuned to, so that the band
// the resonator returns stays in phase with the echo it came from.  And it
// never rises above kBodyExciteMaxHz, because stiff modal settings have their
// sharpest modes near 20 kHz and the loop would lock onto those.
constexpr float kBodyExciteFloor = 12.0f;
constexpr float kBodyExciteMaxHz = 5000.0f;
// The loop is tuned to the strongest resonance at or below this frequency (or
// to the fundamental, if that is higher).
constexpr float kBodyTuneMaxHz   = 4000.0f;
// Keeps the delay from hopping between two neighbouring multiples of the
// resonator's period when TIME sits on the boundary (0.5 = no hysteresis).
constexpr float kAlignHysteresis = 0.7f;

// Top toggle (printed LIM / DST / SHM): LIM = OFF, DST = MODAL, SHM = this model.
//   2 = sympathetic strings (Rings' orange mode), 3 = inharmonic string (red).
constexpr int   kToggleRightModel = 2;

constexpr int   kRingsModes   = 60;  // modal partials (even, <= 64). Rings mono uses 60.
constexpr int   kRingsStrings = 8;   // sympathetic strings (even). Rings mono uses 8.
// Rings POSITION at power-up.  FSU + Tone changes it (shift layer).
constexpr float kBodyPosition = 0.3f;
// Rings sends odd partials to one output and even partials to the other (or
// the string to one and its comb tap to the other).  At some POSITION settings
// one of those is nearly silent, so the send is not split all the way:
// 1 = Rings' full split, 0 = mono.
constexpr float kResoSendWidth = 0.6f;
// REPEATS doubles as Rings DAMPING (ring-out time) in this range: the more
// repeats, the longer each one rings.  The top of the range is kept moderate:
// a longer ring means a narrower resonance, and the loop has to hit it to
// within a third of its width.
constexpr float kBodyDampingMin = 0.15f;
constexpr float kBodyDampingMax = 0.45f;
// The modal model's DAMPING runs on a different scale from the strings': the
// same value rings for a tenth of the time.  It gets its own, higher range so
// that it rings long enough to be heard as a note.
constexpr float kModalDampingMin = 0.30f;
constexpr float kModalDampingMax = 0.62f;
// Rings lets the later sympathetic strings ring longer, up to DAMPING 0.95.
// Same idea here: the last string rings kSympatheticDampingSpread longer than
// the first, up to a lower ceiling for the same reason as above.  The spread
// moves with the ring time, so that control is heard on all the strings.
constexpr float kSympatheticDampingSpread  = 0.2f;
constexpr float kSympatheticDampingCeiling = 0.55f;

// ---- Button / gate -------------------------------------------------------------
constexpr float kHoldMs       = 350.0f;  // FSU held longer than this = HOLD (freeze)
constexpr float kTapMinMs     = 40.0f;
constexpr float kTapMaxMs     = 4000.0f; // longest tapped or clocked beat (Beads' clock limit)
constexpr float kClockTimeout = 4.0f;    // x clock period without a pulse = clock gone

// ---- Sync ----------------------------------------------------------------------
// TIME (Size) knob positions while synced to tap or clock: the beat is
// multiplied by one of these.  Neighbouring ratios crossfade over a narrow
// band, the way Beads' delay does (kRatioSharpness sets how narrow).
constexpr float kTempoRatios[] = {0.125f, 0.1667f, 0.25f, 0.3333f, 0.5f, 0.6667f, 0.75f,
                                  1.0f,   1.5f,    2.0f,  3.0f,    4.0f,
                                  4.0f}; // last entry repeated as padding
constexpr int   kNumTempoRatios = sizeof(kTempoRatios) / sizeof(kTempoRatios[0]) - 1;
constexpr float kRatioSharpness = 8.0f;

// ---- Shift layer (hold FSU and turn a knob) ---------------------------------
//   Size  -> wow and flutter amount
//   Index -> chorus (left of noon) / ensemble (right of noon), off at noon
//   Speed -> chorus / ensemble depth
//   Tone  -> Rings POSITION
//   Blend -> ring level: plain echo (left) to resonator only (right)
//   Regen -> ring time, as an offset to what REPEATS gives: shorter (left) or
//            longer (right), no offset at noon
constexpr float kShiftEngage    = 0.04f; // knob travel that starts editing the shift value
constexpr float kShiftPickup    = 0.03f; // how close the knob must return to pick up again
constexpr float kModDeadZone    = 0.06f; // half-width of the "off" zone around noon
constexpr float kWowLoopLp      = 0.35f; // loop darkening at full wow and flutter

// ---- LEDs ----------------------------------------------------------------------
constexpr float kLedBlinkDecayMs = 120.0f;
} // namespace cfg
