/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUEIDS_H
#define VSTORGUEIDS_H

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

/**
 * Identifiers the host stores in projects. Never change them: a changed
 * class ID makes hosts lose the plugin in saved projects, a changed
 * parameter ID loses its automation.
 */
namespace VSTOrgueIDs {

static const Steinberg::FUID PROCESSOR_UID(
  0xCA924B57, 0x625E4626, 0x9A36BC85, 0x36046089);
static const Steinberg::FUID CONTROLLER_UID(
  0xA911DCDD, 0x92F64F78, 0xB75FF5FC, 0xC4F2C3B2);

enum ParamId : Steinberg::Vst::ParamID {
  PARAM_CHANNEL = 0,
  PARAM_MODE = 1,
  PARAM_SWELL_LOW_KEY = 2,
  PARAM_N_SWELLS = 3,
  PARAM_FIRST_SWELL_CC = 4,
  PARAM_DELAY_MS = 5,
  /** Read-only: the connection status, written by the processor */
  PARAM_STATUS = 6,
};

/** The id of the message by which the controller asks for the status */
constexpr const char *MSG_STATUS_REQUEST = "VSTOrgueStatusRequest";
/**
 * The id of the processor's answer, with the status as STATUS_ATTRIBUTE and
 * the channel of the last note the host sent as HOST_CHANNEL_ATTRIBUTE
 * (1..16, or 0 before the first note)
 */
constexpr const char *MSG_STATUS = "VSTOrgueStatus";
constexpr const char *STATUS_ATTRIBUTE = "status";
constexpr const char *HOST_CHANNEL_ATTRIBUTE = "hostChannel";
/**
 * The id of the message by which the controller passes the channel chosen
 * in the window to the processor, as CHANNEL_ATTRIBUTE (0 for the host's
 * channel). Hosts need not pass the window's parameter edits on, and some do
 * not.
 */
constexpr const char *MSG_SET_CHANNEL = "VSTOrgueSetChannel";
constexpr const char *CHANNEL_ATTRIBUTE = "channel";

} // namespace VSTOrgueIDs

#endif /* VSTORGUEIDS_H */
