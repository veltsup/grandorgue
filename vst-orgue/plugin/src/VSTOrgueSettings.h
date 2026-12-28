/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUESETTINGS_H
#define VSTORGUESETTINGS_H

#include <cstdint>
#include <vector>

#include "gobridge/GOBridgeProtocol.h"

/**
 * The settings of one plugin instance, as the host saves them with the
 * project, and their conversion to and from the host's normalised parameter
 * values (0..1).
 *
 * Every setting is an integer in a range. Its normalised value follows the
 * VST3 SDK's rule for stepped parameters, so the host's generic editor and
 * the plugin always agree on the value.
 *
 * The saved state is a small versioned byte format, so that a later plugin
 * version can read the projects of an earlier one and the other way round.
 */
class VSTOrgueSettings {
public:
  /** A setting: its parameter range and default */
  struct Range {
    unsigned m_min;
    unsigned m_max;
    unsigned m_default;
  };

  /**
   * The MIDI channel of the messages sent: 1..16, or CHANNEL_FROM_HOST for
   * the channel of each host event
   */
  static constexpr Range CHANNEL = {0, 16, 0};
  static constexpr unsigned CHANNEL_FROM_HOST = 0;
  static constexpr Range MODE = {0, 1, 0};
  /** The lowest note of the swell pedal range; 24 is C1 */
  static constexpr Range SWELL_LOW_KEY = {0, 127, 24};
  static constexpr Range N_SWELLS = {0, 6, 2};
  /** 102..119 are undefined in MIDI, so free for swell pedals */
  static constexpr Range FIRST_SWELL_CC = {0, 119, 102};
  static constexpr Range DELAY_MS = {0, 500, 0};

  /** The size of the state written by this version */
  static constexpr unsigned STATE_SIZE = 13;

private:
  uint8_t m_channel = CHANNEL.m_default;
  GOBridgeProtocol::InstanceMode m_mode = GOBridgeProtocol::InstanceMode::PLAY;
  uint8_t m_SwellLowKey = SWELL_LOW_KEY.m_default;
  uint8_t m_NSwells = N_SWELLS.m_default;
  uint8_t m_FirstSwellCc = FIRST_SWELL_CC.m_default;
  uint16_t m_DelayMs = DELAY_MS.m_default;

public:
  uint8_t GetChannel() const { return m_channel; }
  GOBridgeProtocol::InstanceMode GetMode() const { return m_mode; }
  uint8_t GetSwellLowKey() const { return m_SwellLowKey; }
  uint8_t GetNSwells() const { return m_NSwells; }
  uint8_t GetFirstSwellCc() const { return m_FirstSwellCc; }
  uint16_t GetDelayMs() const { return m_DelayMs; }

  /** The setters clamp a value outside the range of the setting. */
  void SetChannel(unsigned channel);
  void SetMode(GOBridgeProtocol::InstanceMode mode) { m_mode = mode; }
  void SetSwellLowKey(unsigned key);
  void SetNSwells(unsigned nSwells);
  void SetFirstSwellCc(unsigned cc);
  void SetDelayMs(unsigned delayMs);

  /** Appends the saved state. */
  void AppendState(std::vector<uint8_t> &ioBytes) const;

  /**
   * Reads a saved state. A state of format 1 has no swell pedal and delay
   * settings: they get their defaults. A state of a later format is read as
   * far as this version understands it.
   * @return false, with the settings unchanged, if the state is not valid
   */
  bool ParseState(const uint8_t *pBytes, unsigned nBytes);

  /** The number of steps of a setting's parameter, as VST3 counts them */
  static unsigned getNSteps(const Range &range) {
    return range.m_max - range.m_min;
  }

  /** Converts a value of a setting to its normalised parameter value. */
  static double toNormalized(const Range &range, unsigned value);

  /** Converts a normalised parameter value to a value of a setting. */
  static unsigned fromNormalized(const Range &range, double normalized);
};

#endif /* VSTORGUESETTINGS_H */
