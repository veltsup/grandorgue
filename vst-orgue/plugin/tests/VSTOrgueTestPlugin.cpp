/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#include "VSTOrgueTestPlugin.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

tresult PLUGIN_API VSTOrgueTestHandler::beginEdit(ParamID id) {
  m_edits.push_back({'b', id, 0.0});
  return kResultOk;
}

tresult PLUGIN_API
VSTOrgueTestHandler::performEdit(ParamID id, ParamValue value) {
  m_edits.push_back({'p', id, value});
  return kResultOk;
}

tresult PLUGIN_API VSTOrgueTestHandler::endEdit(ParamID id) {
  m_edits.push_back({'e', id, 0.0});
  return kResultOk;
}

VSTOrgueTestPlugin::VSTOrgueTestPlugin()
  : o_host(owned(new HostApplication())),
    o_processor(owned(new VSTOrgueProcessor())),
    o_controller(owned(new VSTOrgueController())),
    o_handler(owned(new VSTOrgueTestHandler())) {
  o_processor->initialize(o_host);
  o_controller->initialize(o_host);
  o_processor->connect(o_controller);
  o_controller->connect(o_processor);
  o_controller->setComponentHandler(o_handler);
}

VSTOrgueTestPlugin::~VSTOrgueTestPlugin() {
  o_processor->setActive(false);
  o_controller->setComponentHandler(nullptr);
  o_processor->disconnect(o_controller);
  o_controller->disconnect(o_processor);
  o_controller->terminate();
  o_processor->terminate();
}
