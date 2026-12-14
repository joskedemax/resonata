#pragma once
// Reads the Versio hardware through libDaisy and hands it to PanelLogic, which
// holds all the behaviour (see src/panel_logic.h for the layout).
//
// libDaisy's KNOB_0..6 are, in order, the knobs printed Blend, Speed, Tone,
// Index, Regen, Size, Dense on a Desmodus Versio; SW_0 is the top switch.  This
// agrees with other open-source Versio firmwares.  The toggles are read as
// left / centre / right = first / second / third printed label.  Every knob has
// a CV jack summed with it in hardware, so GetKnobValue() already includes CV.
#include "daisy_versio.h"
#include "panel_logic.h"

class Controls
{
  public:
    void Init(daisy::DaisyVersio* hw, float sr, size_t block_size)
    {
        hw_ = hw;
        logic_.Init(sr, block_size);
    }

    /** Call once per audio block. */
    void Update(rdsp::Params& p)
    {
        hw_->ProcessAllControls();
        hw_->tap.Debounce();

        PanelInput in;
        for(int k = 0; k < PanelLogic::NUM_KNOBS; k++)
            in.knob[k] = hw_->GetKnobValue(daisy::DaisyVersio::KNOB_0 + k);
        in.sw_resonator = PrintedPosition(hw_->sw[daisy::DaisyVersio::SW_0].Read()); // top
        in.sw_zone      = PrintedPosition(hw_->sw[daisy::DaisyVersio::SW_1].Read()); // bottom
        in.button       = hw_->tap.Pressed();
        in.gate         = hw_->Gate();
        logic_.Update(in, p);
    }

    const PanelLogic& logic() const { return logic_; }

  private:
    // Switch3::Read(): POS_LEFT = 1, POS_CENTER = 0, POS_RIGHT = 2.
    static int PrintedPosition(int pos)
    {
        switch(pos)
        {
            case daisy::Switch3::POS_LEFT: return 0;
            case daisy::Switch3::POS_RIGHT: return 2;
            default: return 1;
        }
    }

    daisy::DaisyVersio* hw_ = nullptr;
    PanelLogic          logic_;
};
