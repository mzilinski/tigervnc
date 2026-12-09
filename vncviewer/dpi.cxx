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

double dpi_window_scale(Fl_Window* win)
{
  if (!win->shown())
    return dpi_system_scale();

  return Fl::screen_scale(win->screen_num());
}

double dpi_system_scale()
{
  int mx, my;

  Fl::get_mouse(mx, my);
  return Fl::screen_scale(Fl::screen_num(mx, my));
}
