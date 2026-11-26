// Linux only: makes the host window that contains the editor fixed in size.
// Some hosts (for example Carla 2.5, which hosts VST3 through JUCE) open the
// editor in a window that the window manager can resize and maximise, even
// though the plugin reports that it cannot be resized. Here the top-level
// window gets min size = max size and the motif hints "move, minimise,
// close", so KDE / GNOME remove resizing and the maximise button.
// Applied only when that window holds just the editor (same width, at most a
// small toolbar above), so the windows of hosts with extra controls (an FX
// chain, a mixer) are never touched.

#include "LinuxWindowFix.h"
#include <cstdint>
#include <cstdlib>

#if defined(__linux__)
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>

namespace mfx
{
static bool hasWmState (Display* d, Window w, Atom wmState)
{
    Atom type = 0;
    int format = 0;
    unsigned long items = 0, after = 0;
    unsigned char* data = nullptr;
    const int r = XGetWindowProperty (d, w, wmState, 0, 2, False, AnyPropertyType, &type, &format, &items, &after, &data);
    if (data != nullptr) XFree (data);
    return r == Success && type != 0;
}

bool fixHostWindowSize (void* nativeHandle, int width, int height)
{
    if (nativeHandle == nullptr || width <= 0 || height <= 0) return false;
    Display* d = XOpenDisplay (nullptr);
    if (d == nullptr) return false;

    const Atom wmState = XInternAtom (d, "WM_STATE", False);
    Window w = (Window) (uintptr_t) nativeHandle;
    Window top = 0, lastBelowRoot = w;

    // walk up to the client top-level window (the one with WM_STATE)
    for (int depth = 0; depth < 32; ++depth)
    {
        if (hasWmState (d, w, wmState)) { top = w; break; }
        Window root = 0, parent = 0, *children = nullptr;
        unsigned int n = 0;
        if (! XQueryTree (d, w, &root, &parent, &children, &n)) break;
        if (children != nullptr) XFree (children);
        if (parent == 0 || parent == root) { lastBelowRoot = w; break; }
        lastBelowRoot = parent;
        w = parent;
    }
    if (top == 0) top = lastBelowRoot;

    XWindowAttributes a {};
    bool done = false;
    if (XGetWindowAttributes (d, top, &a))
    {
        const bool onlyEditor = std::abs (a.width - width) <= 2 && a.height >= height - 2 && a.height - height <= 80;
        if (onlyEditor)
        {
            XSizeHints* h = XAllocSizeHints();
            if (h != nullptr)
            {
                long supplied = 0;
                XGetWMNormalHints (d, top, h, &supplied);
                h->flags |= PMinSize | PMaxSize;
                h->min_width = h->max_width = a.width;
                h->min_height = h->max_height = a.height;
                XSetWMNormalHints (d, top, h);
                XFree (h);
            }
            // motif hints: functions = move | minimise | close (no resize, no maximise)
            const Atom motif = XInternAtom (d, "_MOTIF_WM_HINTS", False);
            long hints[5] = { 1 /* MWM_HINTS_FUNCTIONS */, 4 | 8 | 32, 0, 0, 0 };
            XChangeProperty (d, top, motif, motif, 32, PropModeReplace, (unsigned char*) hints, 5);
            done = true;
        }
    }
    XFlush (d);
    XCloseDisplay (d);
    return done;
}
}
#else
namespace mfx
{
bool fixHostWindowSize (void*, int, int) { return false; }
}
#endif
