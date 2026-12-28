/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUECONTROLLER_H
#define VSTORGUECONTROLLER_H

#include <string>
#include <vector>

#include "public.sdk/source/vst/vsteditcontroller.h"

#include "VSTOrgueSender.h"
#include "VSTOrgueSettings.h"

class VSTOrgueEditor;

/**
 * The parameters of the plugin as the host shows them: the MIDI channel the
 * instance plays on in GrandOrgue (or the host's own channel), whether it plays
 * notes or controls the organ, the swell pedal range of a control instance, the
 * delay, and the connection status. On Windows the plugin has a window of its
 * own with the status and the channel (VSTOrgueEditor); elsewhere hosts show a
 * generic one with all the parameters.
 *
 * The processor reports the status as an output parameter. Because hosts
 * need not pass that on, the window also asks the processor for it by a
 * message, on the UI thread.
 *
 * None of the parameters can be automated: changing the mode reconnects to
 * GrandOrgue, and changing the channel releases the held notes.
 */
class VSTOrgueController : public Steinberg::Vst::EditController {
private:
  /** The open window, if any */
  VSTOrgueEditor *p_editor = nullptr;
  /** The channel of the host's last note, 1..16, or 0 before the first */
  unsigned m_HostChannel = 0;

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
  Steinberg::IPlugView *PLUGIN_API
  createView(Steinberg::FIDString name) override;
  Steinberg::tresult PLUGIN_API setParamNormalized(
    Steinberg::Vst::ParamID tag, Steinberg::Vst::ParamValue value) override;
  Steinberg::tresult PLUGIN_API
  notify(Steinberg::Vst::IMessage *pMessage) override;
  void editorAttached(Steinberg::Vst::EditorView *pEditor) override;
  void editorRemoved(Steinberg::Vst::EditorView *pEditor) override;

  /**
   * The MIDI channel, 1-16, or VSTOrgueSettings::CHANNEL_FROM_HOST, as the
   * parameter holds it
   */
  unsigned GetChannel();

  /**
   * The channel of the last note the host sent, as last reported by the
   * processor: 1..16, or 0 before the first note
   */
  unsigned GetHostChannel() const { return m_HostChannel; }

  /** The name of a channel setting: "From host" or the number */
  static std::string getChannelName(unsigned channel);

  /**
   * Sets the channel the user chose in the window. Tells the host, and the
   * processor directly, as hosts need not pass the edit on.
   */
  void SetChannelFromEditor(unsigned channel);

  /** The connection status as last reported by the processor */
  VSTOrgueSender::Status GetStatus();

  /**
   * Asks the processor for the connection status. The answer arrives by
   * notify() and updates the status parameter.
   */
  void RequestStatus();
};

#endif /* VSTORGUECONTROLLER_H */
