/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueStateStream.h"

#include <cstdint>
#include <vector>

#include "pluginterfaces/base/ibstream.h"

#include "VSTOrgueSettings.h"

using namespace Steinberg;

/** Later format versions may be longer; this much is read at most */
static constexpr int32 MAX_STATE_SIZE = 256;

tresult VSTOrgueStateStream::read(
  IBStream *pStream, VSTOrgueSettings &outSettings) {
  uint8_t buffer[MAX_STATE_SIZE];
  int32 nRead = 0;
  // the count comes from the host: a wrong one must not be trusted
  const bool isRead = pStream
    && pStream->read(buffer, MAX_STATE_SIZE, &nRead) == kResultOk && nRead >= 0
    && nRead <= MAX_STATE_SIZE;

  return isRead && outSettings.ParseState(buffer, unsigned(nRead))
    ? kResultOk
    : kResultFalse;
}

tresult VSTOrgueStateStream::write(
  const VSTOrgueSettings &settings, IBStream *pStream) {
  std::vector<uint8_t> bytes;
  int32 nWritten = 0;

  settings.AppendState(bytes);
  return pStream
      && pStream->write(bytes.data(), int32(bytes.size()), &nWritten)
        == kResultOk
      && nWritten == int32(bytes.size())
    ? kResultOk
    : kResultFalse;
}
