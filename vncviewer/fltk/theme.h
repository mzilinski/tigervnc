/* Copyright 2023 Pierre Ossman for Cendio AB
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 * 
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 * ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef __FLTK_THEME_H__
#define __FLTK_THEME_H__

#include <FL/Enumerations.H>

#define _THEME_BOX_BASE         (FL_FREE_BOXTYPE+20)

#define THEME_UP_FRAME          (Fl_Boxtype)(_THEME_BOX_BASE+0)
#define THEME_DOWN_FRAME        (Fl_Boxtype)(_THEME_BOX_BASE+1)
#define THEME_THIN_UP_FRAME     (Fl_Boxtype)(_THEME_BOX_BASE+2)
#define THEME_THIN_DOWN_FRAME   (Fl_Boxtype)(_THEME_BOX_BASE+3)

#define THEME_UP_BOX            (Fl_Boxtype)(_THEME_BOX_BASE+4)
#define THEME_DOWN_BOX          (Fl_Boxtype)(_THEME_BOX_BASE+5)
#define THEME_THIN_UP_BOX       (Fl_Boxtype)(_THEME_BOX_BASE+6)
#define THEME_THIN_DOWN_BOX     (Fl_Boxtype)(_THEME_BOX_BASE+7)
#define THEME_ROUND_UP_BOX      (Fl_Boxtype)(_THEME_BOX_BASE+8)
#define THEME_ROUND_DOWN_BOX    (Fl_Boxtype)(_THEME_BOX_BASE+9)

void init_theme();

#include <FL/Fl.H>
#include <FL/Fl_Return_Button.H>

// Default ("primary") dialog button: accent coloured and without the
// old fashioned return arrow, but still triggered by Enter
class Fl_Accent_Button : public Fl_Return_Button {
public:
  Fl_Accent_Button(int X, int Y, int W, int H, const char* L = nullptr)
    : Fl_Return_Button(X, Y, W, H, L)
  {
    color(FL_SELECTION_COLOR);
    selection_color(FL_SELECTION_COLOR);
    labelcolor(FL_WHITE);
  }

protected:
  void draw() override { Fl_Button::draw(); }
};

#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Round_Button.H>

bool theme_is_dark();

// Filled rectangle with rounded corners
void theme_filled_round_rect(int x, int y, int w, int h, int r, Fl_Color c);

class Fl_Window;
// Rounded corners (and a matching border) for borderless popups on
// Windows 11; no-op elsewhere
void theme_round_corners(Fl_Window* win);

class Fl_Group;
// No dotted focus rectangles on push buttons
void theme_clear_button_focus(Fl_Group* group);

class Fl_Widget;
// Round "?", "!", "i" symbols (and "lock") instead of the old boxes
void theme_init_symbols();
void theme_make_symbol(Fl_Widget* w, const char* symbol);

// Modern (Windows 11 style) check box / radio button indicators
void theme_draw_check_indicator(int x, int y, int size, bool on, bool active);
void theme_draw_radio_indicator(int x, int y, int size, bool on, bool active);
// Same geometry as Fl_Light_Button so existing layouts stay intact
#define THEME_TOGGLE_DRAW(radio)                                        \
  void draw() override {                                                \
    int W = labelsize() + 2;                                            \
    int dx = Fl::box_dx(box()) + 1;                                     \
    int dy = (h() - W) / 2;                                             \
    if (box()) draw_box(box(), color());                                \
    if (radio)                                                          \
      theme_draw_radio_indicator(x() + dx, y() + dy, W, value(),        \
                                 active_r());                           \
    else                                                                \
      theme_draw_check_indicator(x() + dx, y() + dy, W, value(),        \
                                 active_r());                           \
    draw_label(x() + W + 2 * dx + 2, y(), w() - W - 2 * dx - 2, h());   \
  }

class Fl_Theme_Check_Button : public Fl_Check_Button {
public:
  Fl_Theme_Check_Button(int X, int Y, int W, int H, const char* L = nullptr)
    : Fl_Check_Button(X, Y, W, H, L) { clear_visible_focus(); }
protected:
  THEME_TOGGLE_DRAW(false)
};

class Fl_Theme_Round_Button : public Fl_Round_Button {
public:
  Fl_Theme_Round_Button(int X, int Y, int W, int H, const char* L = nullptr)
    : Fl_Round_Button(X, Y, W, H, L) { clear_visible_focus(); }
protected:
  THEME_TOGGLE_DRAW(true)
};

// Sidebar entry: a rounded highlight with an accent bar when selected
class Fl_Nav_Button : public Fl_Button {
public:
  Fl_Nav_Button(int X, int Y, int W, int H, const char* L = nullptr);
protected:
  void draw() override;
  int handle(int event) override;
private:
  bool hover;
};

// Flat, borderless button that only shows a background on hover
class Fl_Flat_Button : public Fl_Button {
public:
  Fl_Flat_Button(int X, int Y, int W, int H, const char* L = nullptr);
protected:
  void draw() override;
  int handle(int event) override;
private:
  bool hover;
};

#endif
