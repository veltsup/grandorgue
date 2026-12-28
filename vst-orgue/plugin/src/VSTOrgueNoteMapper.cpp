/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueNoteMapper.h"

#include <algorithm>
#include <cmath>

using namespace GOBridgeProtocol;

static constexpr uint8_t STATUS_NOTE_OFF = 0x80;
static constexpr uint8_t STATUS_NOTE_ON = 0x90;
static constexpr uint8_t STATUS_CONTROL_CHANGE = 0xB0;
static constexpr uint8_t MAX_DATA = 0x7F;

uint8_t VSTOrgueNoteMapper::toMidiVelocity(float velocity) {
  const long value = std::lround(std::clamp(velocity, 0.0f, 1.0f) * MAX_DATA);

  return uint8_t(std::max(value, 1L));
}

int VSTOrgueNoteMapper::GetSwellIndex(uint8_t key) const {
  const int index = int(key) - int(m_settings.GetSwellLowKey());
  // a pedal past CC 119 would send a channel mode message (CC 120..127)
  const bool isSwell = m_settings.GetMode() == InstanceMode::CONTROL
    && index >= 0 && index < int(m_settings.GetNSwells())
    && m_settings.GetFirstSwellCc() + unsigned(index)
      <= VSTOrgueSettings::FIRST_SWELL_CC.m_max;

  return isSwell ? index : -1;
}

uint8_t VSTOrgueNoteMapper::GetChannelBits(uint8_t hostChannelBits) const {
  const unsigned channel = m_settings.GetChannel();

  return channel == VSTOrgueSettings::CHANNEL_FROM_HOST ? hostChannelBits & 0x0F
                                                        : uint8_t(channel - 1);
}

bool VSTOrgueNoteMapper::MapNoteOn(
  uint8_t key,
  float velocity,
  uint8_t hostChannelBits,
  Message &outMessage) const {
  const uint8_t channelBits = GetChannelBits(hostChannelBits);
  const int swellIndex = GetSwellIndex(key);
  const unsigned cc = m_settings.GetFirstSwellCc() + unsigned(swellIndex);
  const bool isSent = key <= MAX_DATA;

  if (isSent && swellIndex >= 0) {
    // a velocity of 0 is a closed swell box, so no minimum of 1 here
    outMessage[0] = STATUS_CONTROL_CHANGE | channelBits;
    outMessage[1] = uint8_t(cc);
    outMessage[2]
      = uint8_t(std::lround(std::clamp(velocity, 0.0f, 1.0f) * MAX_DATA));
  } else if (isSent) {
    outMessage[0] = STATUS_NOTE_ON | channelBits;
    outMessage[1] = key;
    outMessage[2] = toMidiVelocity(velocity);
  }
  return isSent;
}

bool VSTOrgueNoteMapper::MapNoteOff(
  uint8_t key, uint8_t hostChannelBits, Message &outMessage) const {
  // releasing a swell pedal note leaves the pedal where it is
  const bool isSent = key <= MAX_DATA && GetSwellIndex(key) < 0;

  if (isSent) {
    outMessage[0] = STATUS_NOTE_OFF | GetChannelBits(hostChannelBits);
    outMessage[1] = key;
    outMessage[2] = 0;
  }
  return isSent;
}
