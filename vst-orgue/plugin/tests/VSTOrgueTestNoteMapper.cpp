/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include <vector>

#include "VSTOrgueNoteMapper.h"

#include "check.h"

using namespace GOBridgeProtocol;

using Bytes = std::vector<uint8_t>;

/** A host channel that a fixed channel setting must ignore */
static constexpr uint8_t OTHER_HOST_CHANNEL_BITS = 5;

static Bytes note_on(
  const VSTOrgueNoteMapper &mapper,
  uint8_t key,
  float velocity,
  uint8_t hostChannelBits = OTHER_HOST_CHANNEL_BITS) {
  VSTOrgueNoteMapper::Message message;

  return mapper.MapNoteOn(key, velocity, hostChannelBits, message)
    ? Bytes(message, message + MIDI_MESSAGE_SIZE)
    : Bytes();
}

static Bytes note_off(
  const VSTOrgueNoteMapper &mapper,
  uint8_t key,
  uint8_t hostChannelBits = OTHER_HOST_CHANNEL_BITS) {
  VSTOrgueNoteMapper::Message message;

  return mapper.MapNoteOff(key, hostChannelBits, message)
    ? Bytes(message, message + MIDI_MESSAGE_SIZE)
    : Bytes();
}

static void test_play_mode() {
  VSTOrgueNoteMapper mapper;
  VSTOrgueSettings settings;

  settings.SetChannel(3);
  mapper.SetSettings(settings);
  CHECK(note_on(mapper, 60, 1.0f) == Bytes({0x92, 60, 127}));
  CHECK(note_on(mapper, 60, 0.5f) == Bytes({0x92, 60, 64}));
  CHECK(note_off(mapper, 60) == Bytes({0x82, 60, 0}));
  // the swell pedal range is an ordinary range in play mode
  CHECK(note_on(mapper, 24, 0.5f) == Bytes({0x92, 24, 64}));
  CHECK(note_off(mapper, 25) == Bytes({0x82, 25, 0}));
  CHECK(note_on(mapper, 128, 0.5f).empty());
}

static void test_channel_from_host() {
  VSTOrgueNoteMapper mapper;
  VSTOrgueSettings settings;

  // the default: each message on the host event's channel
  mapper.SetSettings(settings);
  CHECK(note_on(mapper, 60, 1.0f, 0) == Bytes({0x90, 60, 127}));
  CHECK(note_on(mapper, 36, 1.0f, 2) == Bytes({0x92, 36, 127}));
  CHECK(note_off(mapper, 36, 2) == Bytes({0x82, 36, 0}));
  CHECK(note_off(mapper, 60, 15) == Bytes({0x8F, 60, 0}));
  CHECK_EQ(mapper.GetChannelBits(7), 7);

  // a swell pedal of a control instance too
  settings.SetMode(InstanceMode::CONTROL);
  mapper.SetSettings(settings);
  CHECK(note_on(mapper, 24, 1.0f, 4) == Bytes({0xB4, 102, 127}));

  // a fixed channel overrides the host's
  settings.SetChannel(9);
  mapper.SetSettings(settings);
  CHECK_EQ(mapper.GetChannelBits(7), 8);
}

static void test_velocity() {
  CHECK_EQ(VSTOrgueNoteMapper::toMidiVelocity(0.0f), 1); // never a Note Off
  CHECK_EQ(VSTOrgueNoteMapper::toMidiVelocity(0.001f), 1);
  CHECK_EQ(VSTOrgueNoteMapper::toMidiVelocity(1.0f), 127);
  CHECK_EQ(VSTOrgueNoteMapper::toMidiVelocity(2.0f), 127);
  CHECK_EQ(VSTOrgueNoteMapper::toMidiVelocity(-1.0f), 1);
}

static void test_control_mode() {
  VSTOrgueNoteMapper mapper;
  VSTOrgueSettings settings;

  settings.SetChannel(16);
  settings.SetMode(InstanceMode::CONTROL);
  settings.SetSwellLowKey(24);
  settings.SetNSwells(2);
  settings.SetFirstSwellCc(102);
  mapper.SetSettings(settings);
  // swell pedal 1 and 2: Control Change with the velocity as the position
  CHECK(note_on(mapper, 24, 1.0f) == Bytes({0xBF, 102, 127}));
  CHECK(note_on(mapper, 25, 0.0f) == Bytes({0xBF, 103, 0}));
  // releasing a swell note leaves the pedal where it is
  CHECK(note_off(mapper, 24).empty());
  CHECK(note_off(mapper, 25).empty());
  // outside the range: notes as in play mode, for pistons and the sequencer
  CHECK(note_on(mapper, 23, 0.5f) == Bytes({0x9F, 23, 64}));
  CHECK(note_on(mapper, 26, 0.5f) == Bytes({0x9F, 26, 64}));
  CHECK(note_off(mapper, 26) == Bytes({0x8F, 26, 0}));
}

static void test_control_mode_limits() {
  VSTOrgueNoteMapper mapper;
  VSTOrgueSettings settings;

  settings.SetChannel(1);
  settings.SetMode(InstanceMode::CONTROL);
  settings.SetSwellLowKey(60);
  settings.SetNSwells(0);
  mapper.SetSettings(settings);
  CHECK(note_on(mapper, 60, 0.5f) == Bytes({0x90, 60, 64})); // no pedals

  settings.SetNSwells(6);
  settings.SetFirstSwellCc(119); // pedals 2..6 would be past CC 119
  mapper.SetSettings(settings);
  CHECK(note_on(mapper, 60, 0.5f) == Bytes({0xB0, 119, 64}));
  // CC 120..127 are channel mode messages: those keys stay ordinary notes
  CHECK(note_on(mapper, 61, 0.5f) == Bytes({0x90, 61, 64}));
  CHECK(note_on(mapper, 65, 0.5f) == Bytes({0x90, 65, 64}));
  CHECK(note_off(mapper, 61) == Bytes({0x80, 61, 0}));
}

int main() {
  test_play_mode();
  test_channel_from_host();
  test_velocity();
  test_control_mode();
  test_control_mode_limits();
  return check_result();
}
