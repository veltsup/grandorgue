/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

// The platforms without a window of the plugin: hosts show the parameters
// in a generic window instead.

#include "VSTOrgueEditor.h"

VSTOrgueEditor *VSTOrgueEditor::create(VSTOrgueController & /* controller */) {
  return nullptr;
}
