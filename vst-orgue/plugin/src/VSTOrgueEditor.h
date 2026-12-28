/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUEEDITOR_H
#define VSTORGUEEDITOR_H

#include "public.sdk/source/vst/vsteditcontroller.h"

class VSTOrgueController;

/**
 * The plugin's window: the connection status and the MIDI channel.
 *
 * Each platform has its own implementation, made by create(). The window
 * only shows and reports: it reads the values from the controller and
 * hands the user's choices back to it.
 */
class VSTOrgueEditor : public Steinberg::Vst::EditorView {
public:
  using EditorView::EditorView;

  /** Shows the controller's current values. Called on the UI thread. */
  virtual void Update() = 0;

  /** Makes the window of this platform; nullptr if it has none */
  static VSTOrgueEditor *create(VSTOrgueController &controller);
};

#endif /* VSTORGUEEDITOR_H */
