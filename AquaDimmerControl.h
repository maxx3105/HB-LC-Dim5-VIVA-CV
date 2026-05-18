// AquaDimmerControl.h - Custom DimmerControl-Subclass fuer HB-LC-Dim5-VIVA-CV
//
// Hookt die LEVEL_REAL-Reportage so um, dass die CCU statt eines stumpfen
// Slider-Echos die TATSAECHLICHE Helligkeit pro Profil-Channel angezeigt
// bekommt - moduliert mit der Tagesphase.
//
// Mechanik in AskSinPP:
//   - DimmerStateMachine.status()  liefert das aktuelle LEVEL (Slider/Setpoint).
//   - DimmerControl::physical[i]   wird vom 10ms-Tick aus combineChannels()
//     (= channel.status()) befuellt und ueber den `phys`-Pointer in jedem
//     DimmerChannel als LEVEL_REAL in INFO_LEVEL-Frames eingepatcht.
//
// Unser Override: physical[i] kommt NICHT mehr aus channel.status(), sondern
// aus einem extern eingefuetterten `aqua_eff[]`-Array. AquaOutput::process()
// schreibt dort die Tagesphasen-modulierte Effektiv-Helligkeit pro Channel
// rein.

#ifndef _AQUA_DIMMER_CONTROL_H_
#define _AQUA_DIMMER_CONTROL_H_

#include <Dimmer.h>

namespace aqua {

template<class HalType, class DimmerType, class PWM>
class AquaDimmerControl : public as::DimmerControl<HalType, DimmerType, PWM> {
public:
  typedef as::DimmerControl<HalType, DimmerType, PWM> Base;

  AquaDimmerControl(DimmerType& d) : Base(d) {
    for (uint8_t i = 0; i < kMaxChannels; i++) {
      aqua_eff[i] = 0;
    }
  }

  // Setze die effektive Helligkeit (0..200) fuer Channel 1..N.
  // Wird beim naechsten updatePhysical()-Tick (10 ms) ins physical[] gespiegelt
  // und damit von der naechsten INFO_LEVEL-Antwort als LEVEL_REAL gemeldet.
  void setEffectiveLevel(uint8_t channel, uint8_t level) {
    if (channel >= 1 && channel <= kMaxChannels) {
      aqua_eff[channel - 1] = level;
    }
  }

  uint8_t getEffectiveLevel(uint8_t channel) const {
    if (channel >= 1 && channel <= kMaxChannels) {
      return aqua_eff[channel - 1];
    }
    return 0;
  }

  // Override: physical[i] aus aqua_eff[] statt combineChannels() + factor
  virtual void updatePhysical() {
    this->checkParam();
    for (uint8_t i = 0; i < this->physicalCount(); ++i) {
      uint8_t value = (i < kMaxChannels) ? aqua_eff[i] : 0;
      if (this->physical[i] != value) {
        this->physical[i] = value;
        this->pwms[i].set(this->physical[i]);  // PA11 dummy - irrelevant
      }
    }
  }

private:
  static const uint8_t kMaxChannels = 7;
  uint8_t aqua_eff[kMaxChannels];
};

} // namespace aqua

#endif
