/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// The plugin factory: tells the host which classes the module contains.

#include "public.sdk/source/main/pluginfactory.h"

#include "VSTOrgueController.h"
#include "VSTOrgueIDs.h"
#include "VSTOrgueProcessor.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

BEGIN_FACTORY_DEF("VST Orgue", "https://github.com/veltsup/grandorgue", "")

DEF_CLASS2(
  INLINE_UID_FROM_FUID(VSTOrgueIDs::PROCESSOR_UID),
  PClassInfo::kManyInstances,
  kVstAudioEffectClass,
  "VST Orgue",
  Vst::kDistributable,
  PlugType::kInstrument,
  VSTORGUE_VERSION,
  kVstVersionString,
  VSTOrgueProcessor::createInstance)

DEF_CLASS2(
  INLINE_UID_FROM_FUID(VSTOrgueIDs::CONTROLLER_UID),
  PClassInfo::kManyInstances,
  kVstComponentControllerClass,
  "VST Orgue Controller",
  0,
  "",
  VSTORGUE_VERSION,
  kVstVersionString,
  VSTOrgueController::createInstance)

END_FACTORY
