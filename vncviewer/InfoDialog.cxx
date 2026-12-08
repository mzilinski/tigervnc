/* Modern information dialog (about box, connection info)
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <algorithm>

#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/fl_draw.H>

#include "fltk/layout.h"
#include "fltk/theme.h"
#include "i18n.h"
#include "InfoDialog.h"

static const int MARGIN = 24;
static const int ROW_GAP = 8;
static const int KEY_VALUE_GAP = 20;
static const int MIN_WIDTH = 420;
static const int MAX_VALUE_WIDTH = 420;
static const int FOOTER_H = 64;

static Fl_Color dimmed()
{
  return fl_color_average(FL_FOREGROUND_COLOR, FL_BACKGROUND_COLOR, 0.6);
}

static void close_cb(Fl_Widget* w, void*)
{
  w->window()->hide();
}

static void win_close_cb(Fl_Widget* w, void*)
{
  w->hide();
}

static void copy_cb(Fl_Widget* w, void* data)
{
  const std::string* text = (const std::string*)data;

  Fl::copy(text->c_str(), text->size(), 1);

  w->copy_label(_("Copied"));
  w->redraw();
}

void show_info_dialog(const char* title, const char* heading,
                      const char* subheading, const InfoRows& rows,
                      const char* footnote, bool allowCopy)
{
  int keyw, valw, width, y;
  std::string plain;

  // Measure the table so the dialog fits its contents

  keyw = valw = 0;
  for (const auto& row : rows) {
    int w, h;

    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    w = h = 0;
    fl_measure(row.first.c_str(), w, h, 0);
    keyw = std::max(keyw, w);

    w = MAX_VALUE_WIDTH;
    h = 0;
    fl_measure(row.second.c_str(), w, h, 0);
    valw = std::max(valw, std::min(w, MAX_VALUE_WIDTH));

    plain += row.first + ": " + row.second + "\n";
  }

  // A little slack so measured and drawn wrapping always agree
  width = std::max(MIN_WIDTH, MARGIN*2 + keyw + KEY_VALUE_GAP + valw + 12);

  Fl_Window win(width, 100, title);
  win.set_modal();

  y = MARGIN;

  // Heading

  Fl_Box* box = new Fl_Box(MARGIN, y, width - MARGIN*2, 28);
  box->copy_label(heading);
  box->labelsize(20);
  box->labelfont(FL_HELVETICA_BOLD);
  box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
  y += 28 + 2;

  if (subheading && *subheading) {
    box = new Fl_Box(MARGIN, y, width - MARGIN*2, 20);
    box->copy_label(subheading);
    box->labelsize(13);
    box->labelcolor(dimmed());
    box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    y += 20;
  }

  y += 18;

  // Key/value table

  for (const auto& row : rows) {
    int w, h;

    w = width - MARGIN*2 - keyw - KEY_VALUE_GAP - 6;
    h = 0;
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    fl_measure(row.second.c_str(), w, h, 0);
    h = std::max(h, 18);

    box = new Fl_Box(MARGIN, y, keyw, h);
    box->copy_label(row.first.c_str());
    box->labelcolor(dimmed());
    box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_TOP);

    box = new Fl_Box(MARGIN + keyw + KEY_VALUE_GAP, y,
                     width - MARGIN*2 - keyw - KEY_VALUE_GAP, h);
    box->copy_label(row.second.c_str());
    box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_TOP |
               FL_ALIGN_WRAP);

    y += h + ROW_GAP;
  }

  if (footnote && *footnote) {
    int w, h;

    y += 10;
    w = width - MARGIN*2;
    h = 0;
    fl_font(FL_HELVETICA, 12);
    fl_measure(footnote, w, h, 0);

    box = new Fl_Box(MARGIN, y, width - MARGIN*2, h);
    box->copy_label(footnote);
    box->labelsize(12);
    box->labelcolor(dimmed());
    box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_TOP |
               FL_ALIGN_WRAP);
    y += h;
  }

  y += MARGIN;

  // Footer

  Fl_Group* footer = new Fl_Group(0, y, width, FOOTER_H);
  footer->box(FL_FLAT_BOX);
  footer->color(theme_is_dark() ?
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.25) :
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.04));
  {
    int by = y + (FOOTER_H - BUTTON_HEIGHT) / 2;
    Fl_Button* button;

    if (allowCopy) {
      int lw = 0, lh = 0;
      fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
      fl_measure(_("Copy to clipboard"), lw, lh, 0);
      button = new Fl_Flat_Button(MARGIN - 8, by, lw + 24, BUTTON_HEIGHT,
                                  _("Copy to clipboard"));
      button->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
      button->callback(copy_cb, &plain);
    }

    button = new Fl_Accent_Button(width - MARGIN - 100, by, 100,
                                  BUTTON_HEIGHT, _("Close"));
    button->clear_visible_focus();
    button->callback(close_cb);
  }
  footer->end();

  win.end();
  win.size(width, y + FOOTER_H);
  win.callback(win_close_cb);

  win.show();
  while (win.shown())
    Fl::wait();
}
