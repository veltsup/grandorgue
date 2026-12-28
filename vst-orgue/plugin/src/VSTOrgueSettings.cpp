/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueSettings.h"

#include <algorithm>

using namespace GOBridgeProtocol;

// "VSTO": tells a state of this plugin from foreign bytes
static constexpr uint8_t STATE_MAGIC[4] = {'V', 'S', 'T', 'O'};
/**
 * Format 1: channel and mode; format 2 adds swell pedals and delay. A channel
 * of 0 (from the host) is valid in every format; earlier plugin versions do
 * not write it.
 */
static constexpr uint8_t STATE_FORMAT = 2;
static constexpr unsigned STATE_SIZE_FORMAT_1 = 8;

static unsigned clamp_to(const VSTOrgueSettings::Range &range, unsigned value) {
  return std::clamp(value, range.m_min, range.m_max);
}

static bool is_in(const VSTOrgueSettings::Range &range, unsigned value) {
  return value >= range.m_min && value <= range.m_max;
}

void VSTOrgueSettings::SetChannel(unsigned channel) {
  m_channel = uint8_t(clamp_to(CHANNEL, channel));
}

void VSTOrgueSettings::SetSwellLowKey(unsigned key) {
  m_SwellLowKey = uint8_t(clamp_to(SWELL_LOW_KEY, key));
}

void VSTOrgueSettings::SetNSwells(unsigned nSwells) {
  m_NSwells = uint8_t(clamp_to(N_SWELLS, nSwells));
}

void VSTOrgueSettings::SetFirstSwellCc(unsigned cc) {
  m_FirstSwellCc = uint8_t(clamp_to(FIRST_SWELL_CC, cc));
}

void VSTOrgueSettings::SetDelayMs(unsigned delayMs) {
  m_DelayMs = uint16_t(clamp_to(DELAY_MS, delayMs));
}

void VSTOrgueSettings::AppendState(std::vector<uint8_t> &ioBytes) const {
  ioBytes.insert(ioBytes.end(), std::begin(STATE_MAGIC), std::end(STATE_MAGIC));
  ioBytes.push_back(STATE_FORMAT);
  ioBytes.push_back(m_channel);
  ioBytes.push_back(uint8_t(m_mode));
  ioBytes.push_back(0); // reserved
  ioBytes.push_back(m_SwellLowKey);
  ioBytes.push_back(m_NSwells);
  ioBytes.push_back(m_FirstSwellCc);
  ioBytes.push_back(uint8_t(m_DelayMs & 0xFF));
  ioBytes.push_back(uint8_t(m_DelayMs >> 8));
}

bool VSTOrgueSettings::ParseState(const uint8_t *pBytes, unsigned nBytes) {
  const bool hasHeader = pBytes && nBytes >= STATE_SIZE_FORMAT_1
    && std::equal(std::begin(STATE_MAGIC), std::end(STATE_MAGIC), pBytes)
    && pBytes[4] >= 1;
  const bool hasSwells = hasHeader && pBytes[4] >= 2;
  VSTOrgueSettings parsed;
  bool isValid = hasHeader && (!hasSwells || nBytes >= STATE_SIZE)
    && is_in(CHANNEL, pBytes[5]) && is_in(MODE, pBytes[6]);

  if (isValid) {
    parsed.m_channel = pBytes[5];
    parsed.m_mode = InstanceMode(pBytes[6]);
  }
  if (isValid && hasSwells) {
    const unsigned delayMs = pBytes[11] | (unsigned(pBytes[12]) << 8);

    isValid = is_in(SWELL_LOW_KEY, pBytes[8]) && is_in(N_SWELLS, pBytes[9])
      && is_in(FIRST_SWELL_CC, pBytes[10]) && is_in(DELAY_MS, delayMs);
    parsed.m_SwellLowKey = pBytes[8];
    parsed.m_NSwells = pBytes[9];
    parsed.m_FirstSwellCc = pBytes[10];
    parsed.m_DelayMs = uint16_t(delayMs);
  }
  if (isValid)
    *this = parsed;
  return isValid;
}

double VSTOrgueSettings::toNormalized(const Range &range, unsigned value) {
  return double(clamp_to(range, value) - range.m_min) / getNSteps(range);
}

unsigned VSTOrgueSettings::fromNormalized(
  const Range &range, double normalized) {
  const unsigned nSteps = getNSteps(range);
  // the SDK's FromNormalized(): each value owns an equal share of 0..1
  const unsigned step
    = unsigned(std::clamp(normalized, 0.0, 1.0) * (nSteps + 1));

  return range.m_min + std::min(step, nSteps);
}
