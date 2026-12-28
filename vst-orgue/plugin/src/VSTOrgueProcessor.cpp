/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueProcessor.h"

#include <algorithm>
#include <cstring>

#include "gobridge/GOBridgeEndpoint.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

#include "VSTOrgueIDs.h"
#include "VSTOrgueStateStream.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

static constexpr int16 MAX_KEY = 127;
static constexpr int16 MAX_CHANNEL_BITS = 15;

/** The channel bits of a host event; channel 1 for a channel out of range */
static uint8_t to_channel_bits(int16 channel) {
  return channel >= 0 && channel <= MAX_CHANNEL_BITS ? uint8_t(channel) : 0;
}

VSTOrgueProcessor::VSTOrgueProcessor() {
  setControllerClass(VSTOrgueIDs::CONTROLLER_UID);
  m_mapper.SetSettings(m_settings);
}

VSTOrgueProcessor::~VSTOrgueProcessor() = default;

FUnknown *VSTOrgueProcessor::createInstance(void * /* pContext */) {
  return static_cast<IAudioProcessor *>(new VSTOrgueProcessor());
}

tresult PLUGIN_API VSTOrgueProcessor::initialize(FUnknown *pContext) {
  const tresult result = AudioEffect::initialize(pContext);

  if (result == kResultOk) {
    addEventInput(STR16("MIDI In"), 16);
    addAudioOutput(STR16("Silence"), SpeakerArr::kStereo);
  }
  return result;
}

tresult PLUGIN_API
VSTOrgueProcessor::canProcessSampleSize(int32 symbolicSampleSize) {
  return symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64
    ? kResultTrue
    : kResultFalse;
}

tresult PLUGIN_API VSTOrgueProcessor::setupProcessing(ProcessSetup &setup) {
  m_SampleRate = setup.sampleRate > 0 ? setup.sampleRate : m_SampleRate;
  m_IsOffline = setup.processMode == kOffline;
  return AudioEffect::setupProcessing(setup);
}

tresult PLUGIN_API VSTOrgueProcessor::setActive(TBool state) {
  if (state && !o_sender) {
    VSTOrgueSender::Options options;

    // GrandOrgue's default instance; --instance is not supported yet
    options.m_EndpointName = GOBridgeEndpoint::getDefaultName("");
    o_sender = std::make_unique<VSTOrgueSender>(options);
    ApplySettings();
    o_sender->Start();
  } else if (!state && o_sender) {
    o_sender->Stop(); // releases GrandOrgue's notes of this instance
    o_sender.reset();
  }
  m_WasPlaying = false;
  m_ReportedStatus = NO_STATUS;
  return AudioEffect::setActive(state);
}

tresult PLUGIN_API VSTOrgueProcessor::setProcessing(TBool state) {
  if (!state && o_sender)
    o_sender->RequestReset();
  return AudioEffect::setProcessing(state);
}

void VSTOrgueProcessor::ApplySettings() {
  const unsigned channel = m_settings.GetChannel();

  m_mapper.SetSettings(m_settings);
  if (o_sender) {
    // their Note Offs would come on the new channel
    if (channel != m_AppliedChannel)
      o_sender->RequestReset();
    o_sender->SetMode(m_settings.GetMode());
    o_sender->SetDelayMs(m_settings.GetDelayMs());
  }
  m_AppliedChannel = channel;
}

void VSTOrgueProcessor::SetParameter(ParamID id, ParamValue value) {
  using S = VSTOrgueSettings;

  switch (id) {
  case VSTOrgueIDs::PARAM_CHANNEL:
    m_settings.SetChannel(S::fromNormalized(S::CHANNEL, value));
    break;
  case VSTOrgueIDs::PARAM_MODE:
    m_settings.SetMode(
      GOBridgeProtocol::InstanceMode(S::fromNormalized(S::MODE, value)));
    break;
  case VSTOrgueIDs::PARAM_SWELL_LOW_KEY:
    m_settings.SetSwellLowKey(S::fromNormalized(S::SWELL_LOW_KEY, value));
    break;
  case VSTOrgueIDs::PARAM_N_SWELLS:
    m_settings.SetNSwells(S::fromNormalized(S::N_SWELLS, value));
    break;
  case VSTOrgueIDs::PARAM_FIRST_SWELL_CC:
    m_settings.SetFirstSwellCc(S::fromNormalized(S::FIRST_SWELL_CC, value));
    break;
  case VSTOrgueIDs::PARAM_DELAY_MS:
    m_settings.SetDelayMs(S::fromNormalized(S::DELAY_MS, value));
    break;
  default: // the status is written here, never read
    break;
  }
}

void VSTOrgueProcessor::ApplyParameterChanges(IParameterChanges *pChanges) {
  const int32 nQueues = pChanges ? pChanges->getParameterCount() : 0;

  for (int32 queueI = 0; queueI < nQueues; ++queueI) {
    IParamValueQueue *pQueue = pChanges->getParameterData(queueI);
    const int32 nPoints = pQueue ? pQueue->getPointCount() : 0;
    int32 sampleOffset = 0;
    ParamValue value = 0;

    if (
      nPoints > 0
      && pQueue->getPoint(nPoints - 1, sampleOffset, value) == kResultOk)
      SetParameter(pQueue->getParameterId(), value);
  }
  if (nQueues > 0)
    ApplySettings();
}

void VSTOrgueProcessor::ApplyPendingChannel() {
  const unsigned channel = m_PendingChannel.exchange(NO_PENDING_CHANNEL);

  if (channel != NO_PENDING_CHANNEL) {
    m_settings.SetChannel(channel);
    ApplySettings();
  }
}

void VSTOrgueProcessor::ForwardEvents(IEventList *pEvents) {
  const int32 nEvents = pEvents ? pEvents->getEventCount() : 0;
  const int64_t blockStartUs = VSTOrgueSender::nowUs();

  for (int32 eventI = 0; eventI < nEvents; ++eventI) {
    Event event;
    VSTOrgueEvent queued;
    bool isMapped = false;

    if (pEvents->getEvent(eventI, event) == kResultOk) {
      if (
        event.type == Event::kNoteOnEvent && event.noteOn.pitch >= 0
        && event.noteOn.pitch <= MAX_KEY) {
        const uint8_t hostChannelBits = to_channel_bits(event.noteOn.channel);

        m_HostChannel = hostChannelBits + 1u;
        isMapped = m_mapper.MapNoteOn(
          uint8_t(event.noteOn.pitch),
          event.noteOn.velocity,
          hostChannelBits,
          queued.m_message);
      } else if (
        event.type == Event::kNoteOffEvent && event.noteOff.pitch >= 0
        && event.noteOff.pitch <= MAX_KEY)
        isMapped = m_mapper.MapNoteOff(
          uint8_t(event.noteOff.pitch),
          to_channel_bits(event.noteOff.channel),
          queued.m_message);
    }
    if (isMapped) {
      queued.m_TimeUs
        = blockStartUs + int64_t(event.sampleOffset * 1000000.0 / m_SampleRate);
      o_sender->Push(queued); // a full ring drops the event
    }
  }
}

void VSTOrgueProcessor::CheckTransport(const ProcessContext *pContext) {
  if (pContext) {
    const bool isPlaying = (pContext->state & ProcessContext::kPlaying) != 0;

    if (m_WasPlaying && !isPlaying)
      o_sender->RequestReset();
    m_WasPlaying = isPlaying;
  }
}

void VSTOrgueProcessor::ReportStatus(IParameterChanges *pOutChanges) {
  const int status = int(GetStatus());
  int32 queueIndex = 0;
  int32 pointIndex = 0;
  IParamValueQueue *pQueue = status != m_ReportedStatus && pOutChanges
    ? pOutChanges->addParameterData(VSTOrgueIDs::PARAM_STATUS, queueIndex)
    : nullptr;

  if (
    pQueue
    && pQueue->addPoint(
         0,
         VSTOrgueSender::statusToNormalized(VSTOrgueSender::Status(status)),
         pointIndex)
      == kResultOk)
    m_ReportedStatus = status;
}

void VSTOrgueProcessor::outputSilence(ProcessData &data) {
  for (int32 busI = 0; busI < data.numOutputs; ++busI) {
    AudioBusBuffers &bus = data.outputs[busI];
    const bool is32 = data.symbolicSampleSize == kSample32;
    const size_t nBytes
      = size_t(data.numSamples) * (is32 ? sizeof(Sample32) : sizeof(Sample64));

    for (int32 channelI = 0; channelI < bus.numChannels; ++channelI) {
      void *pChannel = is32
        ? static_cast<void *>(bus.channelBuffers32[channelI])
        : static_cast<void *>(bus.channelBuffers64[channelI]);

      if (pChannel)
        std::memset(pChannel, 0, nBytes);
    }
    bus.silenceFlags
      = bus.numChannels < 64 ? (uint64(1) << bus.numChannels) - 1 : ~uint64(0);
  }
}

tresult PLUGIN_API VSTOrgueProcessor::process(ProcessData &data) {
  ApplyParameterChanges(data.inputParameterChanges);
  ApplyPendingChannel();
  if (o_sender && !m_IsOffline) {
    ForwardEvents(data.inputEvents);
    CheckTransport(data.processContext);
  }
  ReportStatus(data.outputParameterChanges);
  if (data.numSamples > 0)
    outputSilence(data);
  return kResultOk;
}

tresult PLUGIN_API VSTOrgueProcessor::notify(IMessage *pMessage) {
  IAttributeList *pAttributes = pMessage ? pMessage->getAttributes() : nullptr;
  int64 channel = 0;
  tresult result = kResultFalse;

  if (
    pAttributes
    && FIDStringsEqual(pMessage->getMessageID(), VSTOrgueIDs::MSG_SET_CHANNEL)
    && pAttributes->getInt(VSTOrgueIDs::CHANNEL_ATTRIBUTE, channel)
      == kResultOk) {
    // the audio thread owns the settings: process() applies it
    m_PendingChannel = unsigned(std::clamp<int64>(
      channel,
      VSTOrgueSettings::CHANNEL.m_min,
      VSTOrgueSettings::CHANNEL.m_max));
    result = kResultOk;
  } else if (
    pMessage
    && FIDStringsEqual(
      pMessage->getMessageID(), VSTOrgueIDs::MSG_STATUS_REQUEST)) {
    IPtr<IMessage> oAnswer = owned(allocateMessage());

    if (oAnswer) {
      oAnswer->setMessageID(VSTOrgueIDs::MSG_STATUS);
      oAnswer->getAttributes()->setInt(
        VSTOrgueIDs::STATUS_ATTRIBUTE, int64(GetStatus()));
      oAnswer->getAttributes()->setInt(
        VSTOrgueIDs::HOST_CHANNEL_ATTRIBUTE, int64(m_HostChannel.load()));
      sendMessage(oAnswer);
    }
    result = kResultOk;
  } else
    result = AudioEffect::notify(pMessage);
  return result;
}

tresult PLUGIN_API VSTOrgueProcessor::setState(IBStream *pState) {
  const tresult result = VSTOrgueStateStream::read(pState, m_settings);

  ApplySettings();
  return result;
}

tresult PLUGIN_API VSTOrgueProcessor::getState(IBStream *pState) {
  return VSTOrgueStateStream::write(m_settings, pState);
}
