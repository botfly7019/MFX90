#pragma once

namespace mfx
{
// Linux: makes the host window holding the editor non-resizable (see .cpp).
// Returns true if the window was changed. No-op on other systems.
bool fixHostWindowSize (void* nativeHandle, int width, int height);
}
