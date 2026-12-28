/*
 * Copyright 2026 VST Orgue contributors
 * License MIT (https://opensource.org/license/mit)
 */

#include "gobridge/GOBridgeProtocol.h"

namespace GOBridgeProtocol {

bool isKnownFrameType(uint8_t type) {
  return type >= static_cast<uint8_t>(FrameType::HELLO)
    && type <= static_cast<uint8_t>(FrameType::STATUS);
}

bool isAllowedMidiMessage(const uint8_t *pBytes, unsigned nBytes) {
  return pBytes && nBytes == MIDI_MESSAGE_SIZE && pBytes[0] >= 0x80
    && pBytes[0] <= 0xBF && pBytes[1] < 0x80 && pBytes[2] < 0x80;
}

} // namespace GOBridgeProtocol
