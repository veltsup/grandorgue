/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUENOTEMAPPER_H
#define VSTORGUENOTEMAPPER_H

#include <cstdint>

#include "gobridge/GOBridgeProtocol.h"

#include "VSTOrgueSettings.h"

/**
 * Converts the host's note events into MIDI messages for GrandOrgue.
 *
 * In play mode every note becomes a Note On or Note Off on the instance's
 * channel, or on the host event's own channel if the channel setting is
 * CHANNEL_FROM_HOST. In control mode the notes of the swell pedal range set the
 * swell pedals instead: a note's velocity becomes the value of the pedal's
 * Control Change, and releasing the note leaves the pedal where it is. Other
 * notes of a control instance pass as in play mode, for pistons and the
 * sequencer.
 */
class VSTOrgueNoteMapper {
public:
  using Message = uint8_t[GOBridgeProtocol::MIDI_MESSAGE_SIZE];

private:
  VSTOrgueSettings m_settings;

  /** @return the swell pedal index (0-based) of a key, or -1 */
  int GetSwellIndex(uint8_t key) const;

public:
  void SetSettings(const VSTOrgueSettings &settings) { m_settings = settings; }

  /**
   * The channel bits (0..15) of the messages sent for a host event: the
   * setting's channel, or the event's own
   * @param hostChannelBits the host event's channel 0..15
   */
  uint8_t GetChannelBits(uint8_t hostChannelBits) const;

  /**
   * @param key the MIDI note number 0..127
   * @param velocity the VST3 velocity 0..1
   * @param hostChannelBits the host event's channel 0..15
   * @param outMessage the message to send
   * @return false if nothing is sent
   */
  bool MapNoteOn(
    uint8_t key,
    float velocity,
    uint8_t hostChannelBits,
    Message &outMessage) const;

  /**
   * @param key the MIDI note number 0..127
   * @param hostChannelBits the host event's channel 0..15
   * @param outMessage the message to send
   * @return false if nothing is sent
   */
  bool MapNoteOff(
    uint8_t key, uint8_t hostChannelBits, Message &outMessage) const;

  /** Converts a VST3 velocity to MIDI 1..127: a Note On never turns off. */
  static uint8_t toMidiVelocity(float velocity);
};

#endif /* VSTORGUENOTEMAPPER_H */
