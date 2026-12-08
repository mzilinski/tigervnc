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

#ifndef __DPI_H__
#define __DPI_H__

class Fl_Window;

// Mixed-mode DPI handling on Windows.
//
// FLTK 1.3 cannot scale its user interface, so the process stays DPI
// unaware and Windows enlarges dialogs and menus for us. The session
// window, however, is created per-monitor DPI aware so the remote
// desktop is drawn in physical pixels instead of being stretched a
// second time by the system.
//
// Windows interprets coordinates according to the DPI awareness of
// the calling thread, so any code that positions or sizes the session
// window, or asks FLTK about screens on its behalf, must run inside a
// DpiScope(DpiScope::Session). Dialogs and menus that are opened from
// within the session window must run inside a DpiScope(DpiScope::Dialog).
//
// On other platforms (and older Windows) these are no-ops.

class DpiScope {
public:
  enum Mode { Session, Dialog };

  DpiScope(Mode mode);
  ~DpiScope();

private:
  void* previous;
  bool changed;
  int previousCache;
};

// Re-reads FLTK's screen layout in the coordinates of the innermost
// active DpiScope (system scaled coordinates outside of any scope).
// Needed after the screen configuration changed, as FLTK may have
// re-read it on behalf of the session window.
void dpi_refresh_screens();

// True if the session window will be created per-monitor DPI aware
bool dpi_session_aware();

// Scale factor for user interface elements drawn inside the given
// window (1.0 if the system already scales that window)
double dpi_window_scale(Fl_Window* win);

// Scale factor of the system DPI if the session window is DPI aware,
// otherwise 1.0
double dpi_system_scale();

#endif
