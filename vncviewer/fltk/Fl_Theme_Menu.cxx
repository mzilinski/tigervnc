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

#include <algorithm>

#include <FL/Fl.H>
#include <FL/fl_draw.H>

#ifdef WIN32
#include <windows.h>
#endif

#include <FL/x.H>

#include "Fl_Theme_Menu.h"
#include "theme.h"

#ifdef WIN32
extern HWND fl_capture;
#endif

static const int PAD = 5;           // Around all entries
static const int ITEM_H = 30;
static const int DIVIDER_H = 9;
static const int CHECK_X = 14;      // Check mark column
static const int LABEL_X = 38;
static const int RIGHT_PAD = 18;
static const int SHORTCUT_GAP = 40;
static const int MIN_W = 230;

static std::string strip_mnemonics(const char* label)
{
  std::string out;

  for (const char* p = label; *p; p++) {
    if (*p == '&') {
      if (p[1] == '&')
        p++;
      else
        continue;
    }
    out += *p;
  }

  return out;
}

Fl_Theme_Menu::Fl_Theme_Menu()
  : Fl_Double_Window(10, 10), hover(-1), pressed(false),
    done(false), result(-1)
{
  clear_border();
  set_menu_window();
  set_override();
  end();
}

void Fl_Theme_Menu::add(const char* label, int id, const char* shortcut)
{
  Item item;

  item.label = strip_mnemonics(label);
  item.shortcut = shortcut ? shortcut : "";
  item.id = id;
  item.divider = false;
  item.toggle = false;
  item.checked = false;
  item.active = true;
  item.danger = false;
  item.y = item.h = 0;

  items.push_back(item);
}

void Fl_Theme_Menu::add_toggle(const char* label, int id, bool checked,
                               const char* shortcut)
{
  add(label, id, shortcut);
  items.back().toggle = true;
  items.back().checked = checked;
}

void Fl_Theme_Menu::add_divider()
{
  Item item;

  item.id = -1;
  item.divider = true;
  item.toggle = item.checked = item.danger = false;
  item.active = false;
  item.y = item.h = 0;

  items.push_back(item);
}

void Fl_Theme_Menu::set_active(int id, bool active)
{
  for (Item& item : items) {
    if (!item.divider && (item.id == id))
      item.active = active;
  }
}

void Fl_Theme_Menu::set_danger(int id)
{
  for (Item& item : items) {
    if (!item.divider && (item.id == id))
      item.danger = true;
  }
}

void Fl_Theme_Menu::layout()
{
  int labelW, shortcutW, y;

  fl_font(FL_HELVETICA, FL_NORMAL_SIZE);

  labelW = shortcutW = 0;
  for (const Item& item : items) {
    if (item.divider)
      continue;
    labelW = std::max(labelW, (int)fl_width(item.label.c_str()));
    if (!item.shortcut.empty())
      shortcutW = std::max(shortcutW, (int)fl_width(item.shortcut.c_str()));
  }

  y = PAD;
  for (Item& item : items) {
    item.y = y;
    item.h = item.divider ? DIVIDER_H : ITEM_H;
    y += item.h;
  }

  size(std::max(MIN_W, LABEL_X + labelW +
                       (shortcutW ? SHORTCUT_GAP + shortcutW : 0) +
                       RIGHT_PAD) + PAD * 2,
       y + PAD);
}

int Fl_Theme_Menu::itemAt(int ex, int ey)
{
  if ((ex < PAD) || (ex >= w() - PAD))
    return -1;

  for (size_t n = 0; n < items.size(); n++) {
    const Item& item = items[n];

    if ((ey < item.y) || (ey >= item.y + item.h))
      continue;
    if (item.divider || !item.active)
      return -1;
    return n;
  }

  return -1;
}

void Fl_Theme_Menu::moveHover(int dir)
{
  int n, count;

  count = items.size();
  if (count == 0)
    return;

  n = hover;
  for (int tries = 0; tries < count; tries++) {
    if (n < 0)
      n = (dir > 0) ? 0 : count - 1;
    else
      n = (n + dir + count) % count;

    if (!items[n].divider && items[n].active) {
      hover = n;
      redraw();
      return;
    }
  }
}

void Fl_Theme_Menu::select(int index)
{
  if ((index < 0) || (index >= (int)items.size()))
    return;
  if (items[index].divider || !items[index].active)
    return;

  result = items[index].id;
  done = true;
}

void Fl_Theme_Menu::draw()
{
  bool dark;
  Fl_Color bg, fg, dim, line, hl, danger, dangerHl;

  dark = theme_is_dark();

  if (dark) {
    bg = fl_rgb_color(44, 44, 44);
    fg = fl_rgb_color(240, 240, 240);
    dim = fl_rgb_color(150, 150, 150);
    line = fl_rgb_color(66, 66, 66);
    hl = fl_rgb_color(61, 61, 61);
    danger = fl_rgb_color(255, 120, 110);
  } else {
    bg = fl_rgb_color(249, 249, 249);
    fg = fl_rgb_color(26, 26, 26);
    dim = fl_rgb_color(110, 110, 110);
    line = fl_rgb_color(224, 224, 224);
    hl = fl_rgb_color(234, 234, 234);
    danger = fl_rgb_color(196, 43, 28);
  }
  dangerHl = fl_rgb_color(196, 43, 28);

  fl_rectf(0, 0, w(), h(), bg);

#ifndef WIN32
  // Windows 11 draws a rounded border for us
  fl_color(line);
  fl_rect(0, 0, w(), h());
#endif

  fl_font(FL_HELVETICA, FL_NORMAL_SIZE);

  for (size_t n = 0; n < items.size(); n++) {
    const Item& item = items[n];
    bool hot;
    Fl_Color text;

    if (item.divider) {
      fl_color(line);
      fl_xyline(PAD + 10, item.y + item.h / 2, w() - PAD - 11);
      continue;
    }

    hot = ((int)n == hover) && item.active;

    if (hot)
      theme_filled_round_rect(PAD, item.y, w() - PAD * 2, item.h, 4,
                              item.danger ? dangerHl : hl);

    if (!item.active)
      text = fl_inactive(fg);
    else if (item.danger)
      text = hot ? FL_WHITE : danger;
    else
      text = fg;

    // Check mark
    if (item.toggle && item.checked) {
      int cx, cy;

      cx = PAD + CHECK_X;
      cy = item.y + item.h / 2;

      fl_color(item.active ? FL_SELECTION_COLOR :
                             fl_inactive(FL_SELECTION_COLOR));
      fl_line_style(FL_SOLID | FL_CAP_ROUND | FL_JOIN_ROUND, 2);
      fl_line(cx, cy, cx + 4, cy + 4, cx + 12, cy - 5);
      fl_line_style(0);
    }

    fl_color(text);
    fl_draw(item.label.c_str(), PAD + LABEL_X, item.y, w(), item.h,
            FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP, nullptr, 0);

    if (!item.shortcut.empty()) {
      fl_color(hot && item.danger ? FL_WHITE :
               (item.active ? dim : fl_inactive(dim)));
      fl_draw(item.shortcut.c_str(), 0, item.y, w() - PAD - RIGHT_PAD,
              item.h, FL_ALIGN_RIGHT | FL_ALIGN_INSIDE, nullptr, 0);
    }
  }
}

int Fl_Theme_Menu::handle(int event)
{
  int ex, ey, n;

  ex = Fl::event_x();
  ey = Fl::event_y();

  switch (event) {
  case FL_ENTER:
    return 1;

  case FL_LEAVE:
    if (!pressed && (hover != -1)) {
      hover = -1;
      redraw();
    }
    return 1;

  case FL_MOVE:
  case FL_DRAG:
    n = itemAt(ex, ey);
    if (n != hover) {
      hover = n;
      redraw();
    }
    return 1;

  case FL_PUSH:
    if ((ex < 0) || (ey < 0) || (ex >= w()) || (ey >= h())) {
      // Clicking anywhere else closes the menu
      done = true;
      return 1;
    }
    if (Fl::event_button() != FL_LEFT_MOUSE)
      return 1;
    pressed = true;
    hover = itemAt(ex, ey);
    redraw();
    return 1;

  case FL_RELEASE:
    if (pressed && (Fl::event_button() == FL_LEFT_MOUSE)) {
      pressed = false;
      select(itemAt(ex, ey));
    }
    return 1;

  case FL_KEYBOARD:
  case FL_SHORTCUT:
    switch (Fl::event_key()) {
    case FL_Up:
      moveHover(-1);
      return 1;
    case FL_Down:
      moveHover(1);
      return 1;
    case FL_Enter:
    case FL_KP_Enter:
    case ' ':
      select(hover);
      return 1;
    case FL_Escape:
      done = true;
      return 1;
    }
    return 1;
  }

  return Fl_Double_Window::handle(event);
}

int Fl_Theme_Menu::popup(int X, int Y, bool (*abort)())
{
  int sx, sy, sw, sh;

  layout();

  // Stay on the screen
  Fl::screen_work_area(sx, sy, sw, sh, X, Y);
  if (X + w() > sx + sw)
    X = std::max(sx, X - w());
  if (Y + h() > sy + sh)
    Y = std::max(sy, sy + sh - h());
  X = std::max(sx, X);
  Y = std::max(sy, Y);
  position(X, Y);

  hover = -1;
  pressed = false;
  done = false;
  result = -1;

  // Like FLTK's own menus: shown without taking the focus from the
  // window it was opened from, and grabbing all input while open
  Fl::grab(this);
  show();
  theme_round_corners(this);

#ifdef WIN32
  // FLTK captures the mouse with the window the menu was opened from,
  // which might use different (DPI) coordinates. Capture it ourselves
  // so all mouse events arrive in our coordinate system.
  fl_capture = fl_xid(this);
  SetCapture(fl_capture);
#endif

#ifdef WIN32
  HWND initialForeground = GetForegroundWindow();
#endif

  while (!done && shown()) {
    Fl::wait();

    if (abort && abort()) {
      result = -1;
      break;
    }

#ifdef WIN32
    // Another application was activated while we were open
    HWND fg = GetForegroundWindow();
    if (fg && (fg != initialForeground)) {
      DWORD pid = 0;
      GetWindowThreadProcessId(fg, &pid);
      if (pid != GetCurrentProcessId())
        done = true;
    }
#endif
  }

  Fl::grab(nullptr);
  hide();

  return result;
}
