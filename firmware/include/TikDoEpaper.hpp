#pragma once
#include "TikDoDisplayView.hpp"
namespace tikdo {
void epaperBegin();
// Power off before starting the worker, including a reserve wake.
void epaperPowerOffBeforeWorker();
// Product worker seeded from a verified retained snapshot.
bool epaperProductResume(const DisplayView& view,unsigned partials);
bool epaperProductSnapshot(DisplayView& view,unsigned& partials);
void epaperRecoverLostPanel();
bool epaperFastHold();
void epaperFastRelease(bool retain);
void epaperFastResumeAfterHold();
// Only redraw after a visible change, or after an explicit diagnostic retry.
void epaperUpdate(const DisplayView& view, bool forceRefresh=false);
void epaperForceRefresh();
// True only after a successful refresh, no pending work or cleanup.
bool epaperSleepReady();
bool epaperChargeFinished(bool& success);
}
