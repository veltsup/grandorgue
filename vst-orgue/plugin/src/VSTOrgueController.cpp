/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueController.h"

#include "pluginterfaces/base/ustring.h"

#include "VSTOrgueIDs.h"
#include "VSTOrgueSender.h"
#include "VSTOrgueStateStream.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

using S = VSTOrgueSettings;

static const char *const KEY_NAMES[12]
  = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

FUnknown *VSTOrgueController::createInstance(void * /* pContext */) {
  return static_cast<IEditController *>(new VSTOrgueController());
}

std::string VSTOrgueController::getKeyName(unsigned key) {
  // most hosts call key 60 C4
  return KEY_NAMES[key % 12] + std::to_string(int(key / 12) - 1) + " ("
    + std::to_string(key) + ")";
}

std::string VSTOrgueController::getChannelName(unsigned channel) {
  return channel == S::CHANNEL_FROM_HOST ? "From host"
                                         : std::to_string(channel);
}

void VSTOrgueController::AddListParameter(
  const TChar *title,
  ParamID id,
  const std::vector<std::string> &names,
  double defaultNormalized,
  int32 flags) {
  auto *pParameter = new StringListParameter(title, id, nullptr, flags);

  for (const std::string &name : names) {
    UString128 text;

    text.fromAscii(name.c_str());
    pParameter->appendString(text);
  }
  pParameter->getInfo().defaultNormalizedValue = defaultNormalized;
  pParameter->setNormalized(defaultNormalized);
  parameters.addParameter(pParameter);
}

void VSTOrgueController::AddRangeParameter(
  const TChar *title,
  ParamID id,
  const TChar *units,
  const VSTOrgueSettings::Range &range) {
  auto *pParameter = new RangeParameter(
    title,
    id,
    units,
    range.m_min,
    range.m_max,
    range.m_default,
    int32(S::getNSteps(range)),
    ParameterInfo::kNoFlags);

  pParameter->setPrecision(0);
  parameters.addParameter(pParameter);
}

tresult PLUGIN_API VSTOrgueController::initialize(FUnknown *pContext) {
  const tresult result = EditController::initialize(pContext);

  if (result == kResultOk) {
    std::vector<std::string> channels;
    std::vector<std::string> keys;
    std::vector<std::string> nSwells;

    for (unsigned channel = S::CHANNEL.m_min; channel <= S::CHANNEL.m_max;
         ++channel)
      channels.push_back(getChannelName(channel));
    for (unsigned key = S::SWELL_LOW_KEY.m_min; key <= S::SWELL_LOW_KEY.m_max;
         ++key)
      keys.push_back(getKeyName(key));
    for (unsigned n = S::N_SWELLS.m_min; n <= S::N_SWELLS.m_max; ++n)
      nSwells.push_back(std::to_string(n));
    AddListParameter(
      STR16("MIDI channel"),
      VSTOrgueIDs::PARAM_CHANNEL,
      channels,
      S::toNormalized(S::CHANNEL, S::CHANNEL.m_default));
    AddListParameter(
      STR16("Mode"), VSTOrgueIDs::PARAM_MODE, {"Play", "Control"}, 0.0);
    AddListParameter(
      STR16("Swell pedal lowest note"),
      VSTOrgueIDs::PARAM_SWELL_LOW_KEY,
      keys,
      S::toNormalized(S::SWELL_LOW_KEY, S::SWELL_LOW_KEY.m_default));
    AddListParameter(
      STR16("Swell pedals"),
      VSTOrgueIDs::PARAM_N_SWELLS,
      nSwells,
      S::toNormalized(S::N_SWELLS, S::N_SWELLS.m_default));
    AddRangeParameter(
      STR16("First swell pedal CC"),
      VSTOrgueIDs::PARAM_FIRST_SWELL_CC,
      nullptr,
      S::FIRST_SWELL_CC);
    AddRangeParameter(
      STR16("Delay"), VSTOrgueIDs::PARAM_DELAY_MS, STR16("ms"), S::DELAY_MS);
    std::vector<std::string> statuses;

    for (unsigned statusI = 0; statusI <= VSTOrgueSender::N_STATUS_STEPS;
         ++statusI)
      statuses.push_back(
        VSTOrgueSender::getStatusName(VSTOrgueSender::Status(statusI)));
    AddListParameter(
      STR16("GrandOrgue connection"),
      VSTOrgueIDs::PARAM_STATUS,
      statuses,
      0.0,
      ParameterInfo::kIsList | ParameterInfo::kIsReadOnly);
  }
  return result;
}

tresult PLUGIN_API VSTOrgueController::setComponentState(IBStream *pState) {
  VSTOrgueSettings settings;
  const tresult result = VSTOrgueStateStream::read(pState, settings);

  if (result == kResultOk) {
    setParamNormalized(
      VSTOrgueIDs::PARAM_CHANNEL,
      S::toNormalized(S::CHANNEL, settings.GetChannel()));
    setParamNormalized(
      VSTOrgueIDs::PARAM_MODE,
      S::toNormalized(S::MODE, unsigned(settings.GetMode())));
    setParamNormalized(
      VSTOrgueIDs::PARAM_SWELL_LOW_KEY,
      S::toNormalized(S::SWELL_LOW_KEY, settings.GetSwellLowKey()));
    setParamNormalized(
      VSTOrgueIDs::PARAM_N_SWELLS,
      S::toNormalized(S::N_SWELLS, settings.GetNSwells()));
    setParamNormalized(
      VSTOrgueIDs::PARAM_FIRST_SWELL_CC,
      S::toNormalized(S::FIRST_SWELL_CC, settings.GetFirstSwellCc()));
    setParamNormalized(
      VSTOrgueIDs::PARAM_DELAY_MS,
      S::toNormalized(S::DELAY_MS, settings.GetDelayMs()));
  }
  return result;
}
