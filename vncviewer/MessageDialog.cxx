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

#include <stdarg.h>

#include <algorithm>
#include <string>

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Window.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <core/string.h>

#include "MessageDialog.h"
#include "fltk/layout.h"
#include "fltk/theme.h"
#include "i18n.h"

static int result;
static std::string nextTitle;

static void button_cb(Fl_Widget* widget, long val)
{
  Fl_Window* win;

  result = val;

  win = widget->as_window();
  if (win == nullptr)
    win = widget->window();
  win->hide();
}

// Labels interpret '@' as the start of a symbol
static std::string escape(const std::string& s)
{
  std::string out;

  for (char c : s) {
    out += c;
    if (c == '@')
      out += '@';
  }

  return out;
}

static std::string trim(const std::string& s)
{
  size_t start, end;

  start = s.find_first_not_of("\n ");
  if (start == std::string::npos)
    return "";
  end = s.find_last_not_of("\n ");

  return s.substr(start, end - start + 1);
}

// Natural width of a text when not wrapped
static int text_width(const std::string& s, Fl_Font font, int size)
{
  int w, h;

  if (s.empty())
    return 0;

  fl_font(font, size);
  w = 0;
  fl_measure(s.c_str(), w, h);

  return w;
}

// Height of a text wrapped at the given width
static int text_height(const std::string& s, Fl_Font font, int size, int w)
{
  int h;

  if (s.empty())
    return 0;

  fl_font(font, size);
  h = 0;
  fl_measure(s.c_str(), w, h);

  return h;
}

static Fl_Button* add_button(int& x, int y, const char* label, long val,
                             bool accent)
{
  Fl_Button* button;
  int w;

  w = std::max(110, text_width(label, FL_HELVETICA, FL_NORMAL_SIZE) + 32);
  x -= w;

  if (accent)
    button = new Fl_Accent_Button(x, y, w, BUTTON_HEIGHT, label);
  else
    button = new Fl_Button(x, y, w, BUTTON_HEIGHT, label);
  button->clear_visible_focus();
  button->callback(button_cb, val);

  x -= 8;

  return button;
}

int message_dialog(MessageKind kind, const char* text,
                   const char* b0, const char* b1, const char* b2)
{
  const int margin = 24;
  const int iconSize = 44;
  const int gap = 16;
  const int footerH = 64;
  const int headingSize = 16;
  const int bodySize = 14;

  std::string heading, body;
  size_t split;
  int textW, winW;
  int x, y, by;

  Fl_Window* win;
  Fl_Box* box;
  Fl_Group* footer;
  Fl_Button* button;

  if (kind == MESSAGE_WARNING)
    fl_beep(FL_BEEP_ERROR);

  // A blank line separates the heading from the details
  heading = text ? trim(text) : "";
  split = heading.find("\n\n");
  if (split != std::string::npos) {
    body = trim(heading.substr(split + 2));
    heading = trim(heading.substr(0, split));
  }
  heading = escape(heading);
  body = escape(body);

  // Wide enough for the text, but wrap long lines
  textW = std::max(text_width(heading, FL_HELVETICA_BOLD, headingSize),
                   text_width(body, FL_HELVETICA, bodySize));
  textW = std::min(std::max(textW, 300), 520);
  winW = margin + iconSize + gap + textW + margin;

  win = new Fl_Window(winW, 0);
  win->copy_label(nextTitle.empty() ? "TigerVNC" : nextTitle.c_str());
  nextTitle.clear();
  // Closing (or Escape) counts as the first button, like fl_choice()
  win->callback(button_cb, 0);

  // Header: symbol and text

  box = new Fl_Box(margin, margin, iconSize, iconSize);
  switch (kind) {
  case MESSAGE_WARNING:
    theme_make_symbol(box, "!");
    break;
  case MESSAGE_QUESTION:
    theme_make_symbol(box, "?");
    break;
  default:
    theme_make_symbol(box, "i");
  }

  x = margin + iconSize + gap;
  y = margin;

  // Vertically centre a single short line on the symbol
  if (body.empty()) {
    int h = text_height(heading, FL_HELVETICA_BOLD, headingSize, textW);
    if (h < iconSize)
      y += (iconSize - h) / 2;
  }

  // FLTK keeps 3 units of padding on each side of labels inside boxes
  box = new Fl_Box(x - 3, y, textW + 6,
                   text_height(heading, FL_HELVETICA_BOLD, headingSize,
                               textW));
  box->copy_label(heading.c_str());
  box->labelfont(FL_HELVETICA_BOLD);
  box->labelsize(headingSize);
  box->align(FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
  y += box->h();

  if (!body.empty()) {
    y += 10;
    box = new Fl_Box(x - 3, y, textW + 6,
                     text_height(body, FL_HELVETICA, bodySize, textW));
    box->copy_label(body.c_str());
    box->labelsize(bodySize);
    box->labelcolor(fl_color_average(FL_FOREGROUND_COLOR,
                                     FL_BACKGROUND_COLOR, 0.8));
    box->align(FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE |
               FL_ALIGN_WRAP);
    y += box->h();
  }

  y = std::max(y, margin + iconSize) + margin;

  // Footer with the buttons, the default one rightmost

  footer = new Fl_Group(0, y, winW, footerH);
  footer->box(FL_FLAT_BOX);
  footer->color(theme_is_dark() ?
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.25) :
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.04));

  if ((b0 == nullptr) && (b1 == nullptr) && (b2 == nullptr))
    b1 = fl_close;

  x = winW - margin;
  by = y + (footerH - BUTTON_HEIGHT) / 2;
  if (b1)
    add_button(x, by, b1, 1, true);
  if (b0) {
    button = add_button(x, by, b0, 0, false);
    button->shortcut(FL_Escape);
  }
  if (b2)
    add_button(x, by, b2, 2, false);

  footer->end();

  win->end();
  win->size(winW, y + footerH);

  // Centre on the screen with the pointer
  {
    int mx, my, sx, sy, sw, sh;
    Fl::get_mouse(mx, my);
    Fl::screen_work_area(sx, sy, sw, sh, mx, my);
    win->position(sx + (sw - win->w()) / 2, sy + (sh - win->h()) / 2);
  }

  win->set_modal();

  result = 0;

  win->show();
  while (win->shown())
    Fl::wait();

  delete win;

  return result;
}

void message_title(const char* title)
{
  nextTitle = title ? title : "";
}

void message_alert(const char* fmt, ...)
{
  va_list ap;
  char buffer[4096];

  va_start(ap, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, ap);
  va_end(ap);

  message_dialog(MESSAGE_WARNING, buffer, nullptr, fl_ok, nullptr);
}

void message_info(const char* fmt, ...)
{
  va_list ap;
  char buffer[4096];

  va_start(ap, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, ap);
  va_end(ap);

  message_dialog(MESSAGE_INFO, buffer, nullptr, fl_ok, nullptr);
}

int message_choice(const char* fmt,
                   const char* b0, const char* b1, const char* b2, ...)
{
  va_list ap;
  char buffer[4096];

  va_start(ap, b2);
  vsnprintf(buffer, sizeof(buffer), fmt, ap);
  va_end(ap);

  return message_dialog(MESSAGE_QUESTION, buffer, b0, b1, b2);
}
