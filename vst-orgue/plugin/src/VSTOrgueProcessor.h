/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUEPROCESSOR_H
#define VSTORGUEPROCESSOR_H

#include <atomic>
#include <memory>

#include "public.sdk/source/vst/vstaudioeffect.h"

#include "VSTOrgueNoteMapper.h"
#include "VSTOrgueSender.h"
#include "VSTOrgueSettings.h"

/**
 * The audio part of the plugin. It converts the host's note events into
 * MIDI messages and hands them to a VSTOrgueSender, which sends them to
 * GrandOrgue; it outputs silence, since the sound comes from GrandOrgue.
 *
 * The sender is started when the host activates the plugin, not when it
 * creates it: hosts also create plugins only to scan them. During an
 * offline export nothing is sent, because GrandOrgue plays in real time.
 *
 * process() does not allocate, lock or wait.
 */
class VSTOrgueProcessor : public Steinberg::Vst::AudioEffect {
private:
  /** No status reported yet: the first process() reports it */
  static constexpr int NO_STATUS = -1;
  /** No channel sent by the window; see m_PendingChannel */
  static constexpr unsigned NO_PENDING_CHANNEL = ~0u;

  VSTOrgueSettings m_settings;
  VSTOrgueNoteMapper m_mapper;
  std::unique_ptr<VSTOrgueSender> o_sender;
  double m_SampleRate = 48000.0;
  bool m_IsOffline = false;
  bool m_WasPlaying = false;
  int m_ReportedStatus = NO_STATUS;
  /** The channel the sent notes were mapped to, to notice its change */
  unsigned m_AppliedChannel = VSTOrgueSettings::CHANNEL.m_default;
  /**
   * A channel the window sent by a message, NO_PENDING_CHANNEL if none; see
   * notify()
   */
  std::atomic<unsigned> m_PendingChannel = NO_PENDING_CHANNEL;
  /**
   * The channel (1..16) of the last note event the host sent, 0 before the
   * first; written by the audio thread, read by notify()
   */
  std::atomic<unsigned> m_HostChannel = 0;

  /**
   * Passes the settings to the mapper and the sender. A change of channel
   * releases the notes held on the old one.
   */
  void ApplySettings();

  /** Sets a setting from a normalised parameter value. */
  void SetParameter(
    Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value);

  /** Applies the channel the window sent, if any. */
  void ApplyPendingChannel();

  /** Applies the last value of each parameter change in this block. */
  void ApplyParameterChanges(Steinberg::Vst::IParameterChanges *pChanges);

  /** Converts the block's note events and queues them with their times. */
  void ForwardEvents(Steinberg::Vst::IEventList *pEvents);

  /** Releases GrandOrgue's notes when the host's playback stops. */
  void CheckTransport(const Steinberg::Vst::ProcessContext *pContext);

  /** The status of the connection; NOT_CONNECTED while inactive */
  VSTOrgueSender::Status GetStatus() const {
    return o_sender ? o_sender->GetStatus()
                    : VSTOrgueSender::Status::NOT_CONNECTED;
  }

  /** Writes the connection status parameter when it has changed. */
  void ReportStatus(Steinberg::Vst::IParameterChanges *pOutChanges);

  /** Fills every output channel with silence and flags it as silent. */
  static void outputSilence(Steinberg::Vst::ProcessData &data);

public:
  VSTOrgueProcessor();
  ~VSTOrgueProcessor() override;

  static Steinberg::FUnknown *createInstance(void *pContext);

  Steinberg::tresult PLUGIN_API
  initialize(Steinberg::FUnknown *pContext) override;
  Steinberg::tresult PLUGIN_API
  canProcessSampleSize(Steinberg::int32 symbolicSampleSize) override;
  Steinberg::tresult PLUGIN_API
  setupProcessing(Steinberg::Vst::ProcessSetup &setup) override;
  Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
  Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool state) override;
  Steinberg::tresult PLUGIN_API
  process(Steinberg::Vst::ProcessData &data) override;
  /**
   * Answers the controller's status request, and takes the channel chosen
   * in the window, which process() applies. Called on the UI thread.
   */
  Steinberg::tresult PLUGIN_API
  notify(Steinberg::Vst::IMessage *pMessage) override;
  Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream *pState) override;
  Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream *pState) override;
};

#endif /* VSTORGUEPROCESSOR_H */
