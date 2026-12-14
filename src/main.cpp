// Resonata — a Mimeophon-flavoured stereo delay built from Mutable Instruments
// parts (Beads' delay clock and taps, the Rings/Clouds reverb, Rings' resonator
// models in the feedback path), for the Noise Engineering Versio.
//
// Build:  make            Flash:  make program-dfu
// Hardware test build (identify controls): make HWTEST=1
#include "daisy_versio.h"
#include "daisysp.h"
#include "config.h"
#include "controls.h"
#include "dsp/delay_engine.h"
#include "rings/resources.h"
#include "beads/resources.h"

using namespace daisy;

static DaisyVersio hw;

#ifdef HWTEST
// --------------------------------------------------------------------------
// Hardware test: libDaisy's own Versio demo.  Each control changes an LED.
// Use it to confirm which physical knob is KNOB_0..6 and which switch is SW_0.
// --------------------------------------------------------------------------
int main(void)
{
    hw.Init();
    hw.StartAdc();
    for(;;)
    {
        hw.ProcessAllControls();
        hw.UpdateExample();
        hw.UpdateLeds();
        hw.DelayMs(1);
    }
}
#else

// Delay memory lives in the 64 MB SDRAM.
static float DSY_SDRAM_BSS delay_mem_l[cfg::kMaxDelaySamples];
static float DSY_SDRAM_BSS delay_mem_r[cfg::kMaxDelaySamples];

static rdsp::DelayEngine engine;
static Controls          controls;
static rdsp::Params      params;

// ---- LED state shared between the audio callback and the main loop --------
struct LedState
{
    volatile float blink     = 0.0f; // echo pulse
    volatile float feedback  = 0.0f;
    volatile int   zone      = 1;
    volatile int   reso_mode = 0;
    volatile float halo      = 0.0f;
    volatile bool  hold      = false;
    volatile bool  sync      = false;
    // shift layer, shown while FSU is down
    volatile bool  shift    = false;
    volatile float wow      = 0.0f;
    volatile float chorus   = 0.0f;
    volatile float ensemble = 0.0f;
    volatile float position = 0.0f;
} led;

static float blink_phase = 0.0f;
static float blink_env   = 0.0f;
static float blink_decay = 0.9f;

static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
    controls.Update(params);
    engine.Process(in[0], in[1], out[0], out[1], size, params);

    // Echo-rate blink: advance a phasor by block/time, pulse on wrap.
    const float t = engine.CurrentTime();
    blink_phase += static_cast<float>(size) / (t < 1.0f ? 1.0f : t);
    if(blink_phase >= 1.0f)
    {
        blink_phase -= floorf(blink_phase);
        blink_env = 1.0f;
    }
    blink_env *= blink_decay;

    const PanelLogic& panel = controls.logic();
    led.blink     = blink_env;
    led.feedback  = engine.CurrentFeedback();
    led.zone      = panel.Zone();
    led.reso_mode = static_cast<int>(params.model);
    led.halo      = params.halo;
    led.hold      = panel.Hold();
    led.sync      = panel.Sync();
    led.shift     = panel.ShiftDown();
    led.wow       = params.wow;
    led.chorus    = params.chorus;
    led.ensemble  = params.ensemble;
    led.position  = params.position;
}

static void UpdateLeds()
{
    // Zone colour: short = cyan, mid = green, long = amber.
    static const float zone_rgb[3][3] = {{0.0f, 0.7f, 1.0f}, {0.1f, 1.0f, 0.2f}, {1.0f, 0.5f, 0.0f}};
    const float*       z              = zone_rgb[led.zone];

    if(led.shift)
    {
        // FSU is down: the first two LEDs show the shift layer.
        // LED 0: wow and flutter (amber).  LED 1: chorus (blue) or ensemble (magenta).
        const float w = led.wow;
        hw.SetLed(0, w, 0.45f * w, 0.0f);
        if(led.chorus > 0.0f)
            hw.SetLed(1, 0.0f, 0.2f * led.chorus, led.chorus);
        else
            hw.SetLed(1, led.ensemble, 0.0f, led.ensemble);
    }
    else
    {
        // LED 0 / 1: echo pulse.  White-ish flash when synced to tap or clock.
        const float e = led.blink;
        for(int c = 0; c < 2; c++)
        {
            if(led.sync)
                hw.SetLed(c, e, e, e * 0.8f);
            else
                hw.SetLed(c, z[0] * e, z[1] * e, z[2] * e);
        }
    }

    // LED 2: repeats (red grows with feedback); solid white while HOLD.
    if(led.hold)
        hw.SetLed(2, 1.0f, 1.0f, 1.0f);
    else
    {
        const float f = rdsp::Clamp(led.feedback / cfg::kMaxRepeats, 0.0f, 1.0f);
        hw.SetLed(2, f, 0.08f * (1.0f - f), 0.0f);
    }

    // LED 3: resonator model, using Rings' own colour code.
    // Off = dim blue scaled by halo, modal = green, sympathetic = orange, string = red.
    // While FSU is down its brightness shows Rings POSITION.
    const float b = led.shift ? 0.1f + 0.9f * led.position : 1.0f;
    switch(led.reso_mode)
    {
        case 1: hw.SetLed(3, 0.0f, b, 0.1f * b); break;
        case 2: hw.SetLed(3, b, 0.35f * b, 0.0f); break;
        case 3: hw.SetLed(3, b, 0.0f, 0.05f * b); break;
        default: hw.SetLed(3, 0.0f, 0.05f, 0.15f + 0.6f * led.halo); break;
    }
    hw.UpdateLeds();
}

int main(void)
{
    hw.Init(true); // boost: 480 MHz
    hw.SetAudioBlockSize(cfg::kBlockSize);
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    const float sr = hw.AudioSampleRate();
    blink_decay    = 1.0f - rdsp::OnePoleCoeff(cfg::kLedBlinkDecayMs, hw.AudioCallbackRate());

    rings::InitResources(); // sine tables are generated into RAM
    beads::InitResources();
    engine.Init(sr, delay_mem_l, delay_mem_r, cfg::kMaxDelaySamples);
    controls.Init(&hw, sr, hw.AudioBlockSize());

    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    for(;;)
    {
        UpdateLeds();
        hw.DelayMs(1);
    }
}
#endif
