/* Copyright 2026 TigerVNC custom build
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307,
 * USA.
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <FL/Fl.H>
#include <FL/Fl_Window.H>

#include "dpi.h"

#ifdef WIN32

#include <windows.h>
#include <FL/x.H>

typedef void* DpiContext;

static DpiContext const ctxUnaware = (DpiContext)(intptr_t)-1;
static DpiContext const ctxPerMonitorV2 = (DpiContext)(intptr_t)-4;

typedef DpiContext (WINAPI *SetThreadDpiAwarenessContextFn)(DpiContext);
typedef DpiContext (WINAPI *GetThreadDpiAwarenessContextFn)();
typedef DpiContext (WINAPI *GetWindowDpiAwarenessContextFn)(HWND);
typedef int (WINAPI *GetAwarenessFromDpiAwarenessContextFn)(DpiContext);
typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
typedef UINT (WINAPI *GetDpiForSystemFn)();

static bool initialised = false;
static bool available = false;
static SetThreadDpiAwarenessContextFn pSetThreadCtx;
static GetThreadDpiAwarenessContextFn pGetThreadCtx;
static GetWindowDpiAwarenessContextFn pGetWindowCtx;
static GetAwarenessFromDpiAwarenessContextFn pGetAwareness;
static GetDpiForWindowFn pGetDpiForWindow;
static GetDpiForSystemFn pGetDpiForSystem;

static void init()
{
  HMODULE user32;

  if (initialised)
    return;
  initialised = true;

  user32 = GetModuleHandleA("user32.dll");
  if (!user32)
    return;

  pSetThreadCtx = (SetThreadDpiAwarenessContextFn)(void*)
    GetProcAddress(user32, "SetThreadDpiAwarenessContext");
  pGetThreadCtx = (GetThreadDpiAwarenessContextFn)(void*)
    GetProcAddress(user32, "GetThreadDpiAwarenessContext");
  pGetWindowCtx = (GetWindowDpiAwarenessContextFn)(void*)
    GetProcAddress(user32, "GetWindowDpiAwarenessContext");
  pGetAwareness = (GetAwarenessFromDpiAwarenessContextFn)(void*)
    GetProcAddress(user32, "GetAwarenessFromDpiAwarenessContext");
  pGetDpiForWindow = (GetDpiForWindowFn)(void*)
    GetProcAddress(user32, "GetDpiForWindow");
  pGetDpiForSystem = (GetDpiForSystemFn)(void*)
    GetProcAddress(user32, "GetDpiForSystem");

  if (!pSetThreadCtx || !pGetThreadCtx || !pGetWindowCtx ||
      !pGetAwareness || !pGetDpiForWindow || !pGetDpiForSystem)
    return;

  // Only mix modes if the process itself is left to the system to
  // scale (i.e. no manifest or setting has made it DPI aware)
  if (pGetAwareness(pGetThreadCtx()) != 0)
    return;

  // Per-monitor v2 is Windows 10 1703 or newer
  DpiContext test = pSetThreadCtx(ctxPerMonitorV2);
  if (!test)
    return;
  pSetThreadCtx(test);

  available = true;
}

// Which coordinates FLTK's cached screen layout is in (0 = system
// scaled, 1 = physical), so it is only re-read when that changes
static int screenCache = 0;
// What the screen layout should be in for the innermost scope
static int wantedCache = 0;

static void load_screens(int cache)
{
  DpiContext prev;

  if (screenCache == cache)
    return;

  // FLTK reads the layout in the coordinates of the calling thread,
  // which is not necessarily the mode we want (e.g. inside the
  // session window's window procedure)
  prev = pSetThreadCtx(cache ? ctxPerMonitorV2 : ctxUnaware);
  Fl::call_screen_init();
  if (prev)
    pSetThreadCtx(prev);

  screenCache = cache;
}

DpiScope::DpiScope(Mode mode)
  : previous(nullptr), changed(false), previousCache(0)
{
  init();
  if (!available)
    return;

  previous = pSetThreadCtx(mode == Session ? ctxPerMonitorV2 : ctxUnaware);
  if (!previous)
    return;

  changed = true;
  previousCache = wantedCache;
  wantedCache = (mode == Session) ? 1 : 0;

  // FLTK caches the screen layout, in whatever coordinates were in
  // effect when it was last queried
  load_screens(wantedCache);
}

DpiScope::~DpiScope()
{
  if (!changed)
    return;

  pSetThreadCtx(previous);

  // Restore the layout of the surrounding scope, regardless of the
  // awareness Windows gave the thread (window procedures of the
  // session window run per-monitor aware)
  wantedCache = previousCache;
  load_screens(wantedCache);
}

void dpi_refresh_screens()
{
  init();
  if (!available)
    return;

  screenCache = -1;
  load_screens(wantedCache);
}

bool dpi_session_aware()
{
  init();
  return available;
}

double dpi_window_scale(Fl_Window* win)
{
  HWND hwnd;

  init();
  if (!available || !win || !win->shown())
    return 1.0;

  hwnd = fl_xid(win);
  if (!hwnd)
    return 1.0;

  // Unaware windows are scaled by the system
  if (pGetAwareness(pGetWindowCtx(hwnd)) == 0)
    return 1.0;

  return pGetDpiForWindow(hwnd) / 96.0;
}

double dpi_system_scale()
{
  init();
  if (!available)
    return 1.0;

  return pGetDpiForSystem() / 96.0;
}

#else

DpiScope::DpiScope(Mode /*mode*/)
  : previous(nullptr), changed(false), previousCache(0) {}
DpiScope::~DpiScope() {}

void dpi_refresh_screens() {}

bool dpi_session_aware() { return false; }

double dpi_window_scale(Fl_Window* /*win*/) { return 1.0; }

double dpi_system_scale() { return 1.0; }

#endif
