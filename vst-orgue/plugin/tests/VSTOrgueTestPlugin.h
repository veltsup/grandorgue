/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUETESTPLUGIN_H
#define VSTORGUETESTPLUGIN_H

#include <vector>

#include "base/source/fobject.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"

#include "VSTOrgueController.h"
#include "VSTOrgueProcessor.h"

/** A host's component handler that records the edits it is told about. */
class VSTOrgueTestHandler : public Steinberg::FObject,
                            public Steinberg::Vst::IComponentHandler {
public:
  /** One beginEdit, performEdit or endEdit */
  struct Edit {
    char m_kind; // 'b', 'p' or 'e'
    Steinberg::Vst::ParamID m_id;
    Steinberg::Vst::ParamValue m_value;
  };

  std::vector<Edit> m_edits;

  Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID id) override;
  Steinberg::tresult PLUGIN_API performEdit(
    Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue value) override;
  Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID id) override;
  Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32) override {
    return Steinberg::kResultOk;
  }

  OBJ_METHODS(VSTOrgueTestHandler, FObject)
  DEFINE_INTERFACES
  DEF_INTERFACE(IComponentHandler)
  END_DEFINE_INTERFACES(FObject)
  REFCOUNT_METHODS(FObject)
};

/**
 * A plugin instance as a host sets it up: the processor and the controller
 * initialised with a host context, connected to each other, and the
 * controller given a component handler.
 */
class VSTOrgueTestPlugin {
public:
  Steinberg::IPtr<Steinberg::Vst::HostApplication> o_host;
  Steinberg::IPtr<VSTOrgueProcessor> o_processor;
  Steinberg::IPtr<VSTOrgueController> o_controller;
  Steinberg::IPtr<VSTOrgueTestHandler> o_handler;

  VSTOrgueTestPlugin();
  ~VSTOrgueTestPlugin();
};

#endif /* VSTORGUETESTPLUGIN_H */
