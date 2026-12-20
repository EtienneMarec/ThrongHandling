#pragma once

#include "bench/options.h"

namespace throng {

// Opens a window and plays the simulation at 60 ticks/s, decoupled from the frame rate.
// The window only reads snapshots: drawing is never counted in the simulation time it displays.
int runViewer(const Options& options);

} // namespace throng
