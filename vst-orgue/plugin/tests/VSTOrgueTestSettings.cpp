/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include <cstdint>
#include <vector>

#include "VSTOrgueSettings.h"

#include "check.h"

using namespace GOBridgeProtocol;

static void test_defaults() {
  const VSTOrgueSettings settings;

  CHECK_EQ(settings.GetChannel(), VSTOrgueSettings::CHANNEL_FROM_HOST);
  CHECK_EQ(settings.GetMode(), InstanceMode::PLAY);
}

static void test_state_round_trip() {
  VSTOrgueSettings settings;
  VSTOrgueSettings parsed;
  std::vector<uint8_t> bytes;

  settings.SetChannel(12);
  settings.SetMode(InstanceMode::CONTROL);
  settings.AppendState(bytes);
  CHECK_EQ(bytes.size(), VSTOrgueSettings::STATE_SIZE);
  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetChannel(), 12);
  CHECK_EQ(parsed.GetMode(), InstanceMode::CONTROL);
}

static void test_state_of_later_format() {
  VSTOrgueSettings settings;
  VSTOrgueSettings parsed;
  std::vector<uint8_t> bytes;

  settings.SetChannel(3);
  settings.AppendState(bytes);
  bytes[4] = 3;          // a later format version...
  bytes.push_back(0x55); // ...with more fields
  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetChannel(), 3);
}

static void test_invalid_states() {
  VSTOrgueSettings settings;
  std::vector<uint8_t> valid;

  settings.SetChannel(7);
  settings.AppendState(valid);

  std::vector<std::vector<uint8_t>> invalids(5, valid);

  invalids[0][0] = 'X';  // wrong magic
  invalids[1][4] = 0;    // format 0
  invalids[2][5] = 17;   // channel 17
  invalids[3][6] = 2;    // unknown mode
  invalids[4].resize(7); // too short
  for (const std::vector<uint8_t> &bytes : invalids) {
    VSTOrgueSettings parsed;

    parsed.SetChannel(9);
    CHECK(!parsed.ParseState(bytes.data(), bytes.size()));
    CHECK_EQ(parsed.GetChannel(), 9); // unchanged
  }
  CHECK(!settings.ParseState(nullptr, 8));
}

static void test_channel_clamp() {
  VSTOrgueSettings settings;

  settings.SetChannel(0);
  CHECK_EQ(settings.GetChannel(), VSTOrgueSettings::CHANNEL_FROM_HOST);
  settings.SetChannel(200);
  CHECK_EQ(settings.GetChannel(), 16);
}

static void test_channel_from_host_state() {
  VSTOrgueSettings settings;
  VSTOrgueSettings parsed;
  std::vector<uint8_t> bytes;

  parsed.SetChannel(4);
  settings.AppendState(bytes);
  CHECK_EQ(bytes[5], 0);
  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetChannel(), VSTOrgueSettings::CHANNEL_FROM_HOST);
}

static void test_saved_channel_kept() {
  // a project saved before "From host" existed keeps its channel, also 1
  const std::vector<uint8_t> bytes
    = {'V', 'S', 'T', 'O', 2, 1, 0, 0, 24, 2, 102, 0, 0};
  VSTOrgueSettings parsed;

  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetChannel(), 1);
}

static void test_format_1_state() {
  // the state of plugin 0.1.0: channel and mode only
  const std::vector<uint8_t> bytes = {'V', 'S', 'T', 'O', 1, 5, 1, 0};
  VSTOrgueSettings parsed;

  parsed.SetDelayMs(100);
  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetChannel(), 5);
  CHECK_EQ(parsed.GetMode(), InstanceMode::CONTROL);
  CHECK_EQ(parsed.GetSwellLowKey(), 24);
  CHECK_EQ(parsed.GetNSwells(), 2);
  CHECK_EQ(parsed.GetFirstSwellCc(), 102);
  CHECK_EQ(parsed.GetDelayMs(), 0);
}

static void test_swell_and_delay_state() {
  VSTOrgueSettings settings;
  VSTOrgueSettings parsed;
  std::vector<uint8_t> bytes;

  settings.SetSwellLowKey(36);
  settings.SetNSwells(3);
  settings.SetFirstSwellCc(110);
  settings.SetDelayMs(450);
  settings.AppendState(bytes);
  CHECK(parsed.ParseState(bytes.data(), bytes.size()));
  CHECK_EQ(parsed.GetSwellLowKey(), 36);
  CHECK_EQ(parsed.GetNSwells(), 3);
  CHECK_EQ(parsed.GetFirstSwellCc(), 110);
  CHECK_EQ(parsed.GetDelayMs(), 450);

  std::vector<std::vector<uint8_t>> invalids(5, bytes);

  invalids[0][8] = 128;   // swell key
  invalids[1][9] = 7;     // swell count
  invalids[2][10] = 120;  // swell CC
  invalids[3][11] = 0xF5; // delay 501
  invalids[3][12] = 0x01;
  invalids[4].resize(12); // format 2 too short
  for (const std::vector<uint8_t> &invalid : invalids) {
    VSTOrgueSettings other;

    CHECK(!other.ParseState(invalid.data(), invalid.size()));
    CHECK_EQ(other.GetDelayMs(), 0); // unchanged
  }
}

static void test_setters_clamp() {
  VSTOrgueSettings settings;

  settings.SetSwellLowKey(300);
  settings.SetNSwells(9);
  settings.SetFirstSwellCc(127);
  settings.SetDelayMs(9999);
  CHECK_EQ(settings.GetSwellLowKey(), 127);
  CHECK_EQ(settings.GetNSwells(), 6);
  CHECK_EQ(settings.GetFirstSwellCc(), 119);
  CHECK_EQ(settings.GetDelayMs(), 500);
}

static void test_normalized_values() {
  using R = VSTOrgueSettings;

  // every value survives the round trip through the normalised value
  for (const R::Range &range :
       {R::CHANNEL,
        R::MODE,
        R::SWELL_LOW_KEY,
        R::N_SWELLS,
        R::FIRST_SWELL_CC,
        R::DELAY_MS})
    for (unsigned value = range.m_min; value <= range.m_max; ++value)
      CHECK_EQ(R::fromNormalized(range, R::toNormalized(range, value)), value);

  // the SDK's rule: value = floor(normalised * (steps + 1)), at most steps
  CHECK_EQ(R::fromNormalized(R::CHANNEL, 0.0), 0u);
  CHECK_EQ(R::fromNormalized(R::CHANNEL, 1.0), 16u);
  CHECK_EQ(R::fromNormalized(R::CHANNEL, 1.0 / 17 - 1e-9), 0u);
  CHECK_EQ(R::fromNormalized(R::CHANNEL, 1.0 / 17 + 1e-9), 1u);
  CHECK_EQ(R::fromNormalized(R::CHANNEL, -3.0), 0u);
  CHECK_EQ(R::fromNormalized(R::MODE, 0.49), 0u);
  CHECK_EQ(R::fromNormalized(R::MODE, 0.5), 1u);
  CHECK_EQ(R::toNormalized(R::DELAY_MS, 250), 0.5);
}

int main() {
  test_defaults();
  test_state_round_trip();
  test_state_of_later_format();
  test_invalid_states();
  test_channel_clamp();
  test_channel_from_host_state();
  test_saved_channel_kept();
  test_format_1_state();
  test_swell_and_delay_state();
  test_setters_clamp();
  test_normalized_values();
  return check_result();
}
