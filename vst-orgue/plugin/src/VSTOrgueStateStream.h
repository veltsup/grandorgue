/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUESTATESTREAM_H
#define VSTORGUESTATESTREAM_H

#include "pluginterfaces/base/ftypes.h"

class VSTOrgueSettings;

namespace Steinberg {
class IBStream;
}

/** Reads and writes VSTOrgueSettings through the host's state streams. */
class VSTOrgueStateStream {
public:
  /** @return kResultOk, or kResultFalse if the state is not valid */
  static Steinberg::tresult read(
    Steinberg::IBStream *pStream, VSTOrgueSettings &outSettings);
  static Steinberg::tresult write(
    const VSTOrgueSettings &settings, Steinberg::IBStream *pStream);
};

#endif /* VSTORGUESTATESTREAM_H */
