/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUECONTROLLER_H
#define VSTORGUECONTROLLER_H

#include <string>
#include <vector>

#include "public.sdk/source/vst/vsteditcontroller.h"

#include "VSTOrgueSettings.h"

/**
 * The parameters of the plugin as the host shows them: the MIDI channel the
 * instance plays on in GrandOrgue (or the host's own channel), whether it plays
 * notes or controls the organ, the swell pedal range of a control instance, the
 * delay, and the connection status, which the processor reports as an output
 * parameter. The plugin has no window; hosts show a generic one.
 *
 * None of the parameters can be automated: changing the mode reconnects to
 * GrandOrgue, and changing the channel releases the held notes.
 */
class VSTOrgueController : public Steinberg::Vst::EditController {
private:
  /** Adds a parameter whose values are shown as the given names. */
  void AddListParameter(
    const Steinberg::Vst::TChar *title,
    Steinberg::Vst::ParamID id,
    const std::vector<std::string> &names,
    double defaultNormalized,
    Steinberg::int32 flags = Steinberg::Vst::ParameterInfo::kIsList);

  /** Adds a parameter for a setting, shown as an integer. */
  void AddRangeParameter(
    const Steinberg::Vst::TChar *title,
    Steinberg::Vst::ParamID id,
    const Steinberg::Vst::TChar *units,
    const VSTOrgueSettings::Range &range);

public:
  static Steinberg::FUnknown *createInstance(void *pContext);

  /** The name of a MIDI key as most hosts show it, e.g. "C4 (60)" */
  static std::string getKeyName(unsigned key);

  Steinberg::tresult PLUGIN_API
  initialize(Steinberg::FUnknown *pContext) override;
  Steinberg::tresult PLUGIN_API
  setComponentState(Steinberg::IBStream *pState) override;

  /** The name of a channel setting: "From host" or the number */
  static std::string getChannelName(unsigned channel);
};

#endif /* VSTORGUECONTROLLER_H */
