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

// FLTK 1.4 scales its user interface on its own and works in logical
// units. The remote desktop, however, is drawn in physical pixels so
// that it stays sharp, so the session window needs to convert between
// the two at its boundaries (drawing, pointer events, window size).

// Physical pixels per FLTK unit for the given window
double dpi_window_scale(Fl_Window* win);

// Physical pixels per FLTK unit on the screen with the mouse pointer
// (for windows that are not shown yet)
double dpi_system_scale();

#endif
