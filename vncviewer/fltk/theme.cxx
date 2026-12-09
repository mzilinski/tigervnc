/* Copyright 2011-2022 Pierre Ossman for Cendio AB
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

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <math.h>
#include <string.h>

#include <algorithm>

#ifdef WIN32
#include <windows.h>
#endif

#ifdef __APPLE__
#include <ApplicationServices/ApplicationServices.h>
#endif

#include <FL/Fl.H>
#include <FL/Fl_Widget.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/Fl_Window.H>
#ifdef WIN32
#include <FL/x.H>
#endif

#include "theme.h"

const int RADIUS = 4;

/*
 * fl_arc() and fl_pie() are broken on Windows, so we need to fudge the
 * numbers a bit
 */
#ifdef WIN32
static void fixed_arc(int x,int y,int w,int h,double a1,double a2) {
  if ((a1 != 0.0) || (a2 != 360.0)) {
    a1 -= 10.0;
    a2 += 10.0;
  }
  fl_arc(x, y, w, h, a1, a2);
}

static void fixed_pie(int x,int y,int w,int h,double a1,double a2) {
  if ((a1 != 0.0) || (a2 != 360.0)) {
    a1 -= 10.0;
    a2 += 10.0;
  }
  fl_pie(x, y, w, h, a1, a2);
}

#define fl_arc fixed_arc
#define fl_pie fixed_pie
#endif

// Follow the system dark mode (only detected on Windows for now)
static bool dark_mode = false;

static Fl_Color light_border(Fl_Color c)
{
  if (dark_mode)
    return fl_color_average(FL_WHITE, c, 0.10);
  return fl_color_average(FL_BLACK, c, 0.12);
}

static Fl_Color dark_border(Fl_Color c)
{
  if (dark_mode)
    return fl_color_average(FL_WHITE, c, 0.04);
  return fl_color_average(FL_BLACK, c, 0.33);
}

// Raised surfaces (buttons) are slightly lighter than the background
static Fl_Color raised_face(Fl_Color c)
{
  // Accent buttons keep their colour (white text on it)
  if (c == FL_SELECTION_COLOR)
    return c;
  if (dark_mode)
    return fl_color_average(FL_WHITE, c, 0.07);
  return fl_color_average(FL_WHITE, c, 0.75);
}

#ifdef WIN32
static bool system_uses_dark_mode()
{
  DWORD value, size;

  size = sizeof(value);
  if (RegGetValueA(HKEY_CURRENT_USER,
                   "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                   "AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr,
                   &value, &size) != ERROR_SUCCESS)
    return false;

  return value == 0;
}

static bool system_accent_color(unsigned char* r, unsigned char* g,
                                unsigned char* b)
{
  DWORD value, size;

  // Stored as 0xAABBGGRR
  size = sizeof(value);
  if (RegGetValueA(HKEY_CURRENT_USER,
                   "Software\\Microsoft\\Windows\\DWM",
                   "AccentColor", RRF_RT_REG_DWORD, nullptr,
                   &value, &size) != ERROR_SUCCESS)
    return false;

  *r = value & 0xff;
  *g = (value >> 8) & 0xff;
  *b = (value >> 16) & 0xff;

  return true;
}

// Give every top level window of ours a dark title bar. FLTK creates
// the native windows itself, so we catch them as they are shown.
static void CALLBACK dark_titlebar_hook(HWINEVENTHOOK, DWORD event,
                                        HWND hwnd, LONG idObject,
                                        LONG idChild, DWORD, DWORD)
{
  typedef HRESULT (WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD,
                                                    LPCVOID, DWORD);
  static DwmSetWindowAttributeFn setattr = nullptr;
  static bool loaded = false;
  BOOL dark;

  if (event == EVENT_OBJECT_DESTROY)
    return;
  if ((idObject != OBJID_WINDOW) || (idChild != CHILDID_SELF))
    return;
  if (GetAncestor(hwnd, GA_ROOT) != hwnd)
    return;

  if (!loaded) {
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    if (dwm)
      setattr = (DwmSetWindowAttributeFn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    loaded = true;
  }
  if (!setattr)
    return;

  dark = TRUE;
  // DWMWA_USE_IMMERSIVE_DARK_MODE (20 on Windows 10 20H1 and newer,
  // 19 on older builds)
  if (FAILED(setattr(hwnd, 20, &dark, sizeof(dark))))
    setattr(hwnd, 19, &dark, sizeof(dark));
}
#endif

static void theme_round_frame(bool up, int x, int y, int w, int h,
                              int r, Fl_Color c)
{
  if (r > h/2)
    r = h/2;

  // The outline is drawn in one piece, as separate arcs and lines no
  // longer line up when FLTK scales by a fractional factor
  Fl::set_box_color(light_border(c));
  fl_rounded_rect(x, y, w, h, r);

  // Top
  if (up)
    Fl::set_box_color(light_border(c));
  else
    Fl::set_box_color(dark_border(c));

  fl_xyline(x+r, y, x+w-r-1);

  // Bottom
  if (up)
    Fl::set_box_color(dark_border(c));
  else
    Fl::set_box_color(light_border(c));

  fl_xyline(x+r, y+h-1, x+w-r-1);
}

static void theme_up_frame(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_frame(true, x, y, w, h, RADIUS, c);
}

static void theme_down_frame(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_frame(false, x, y, w, h, RADIUS, c);
}

static void theme_round_rect(int x, int y, int w, int h, int r,
                             Fl_Color c, Fl_Color c2=-1)
{
  if (r > h/2)
   r = h/2;

  if (c2 == (Fl_Color)-1)
    c2 = c;

  // Rounded corners in one piece each, so they line up at any scale.
  // The top half gets the top colour, the bottom corners the bottom
  // colour, and the gradient covers everything in between.
  Fl::set_box_color(c);
  fl_rounded_rectf(x, y, w, h, r);

  Fl::set_box_color(c2);
  fl_rounded_rectf(x, y+h-(r*2), w, r*2, r);

  // Middle
  const int steps = h - r*2;
  for (int i = 0; i < steps; i++) {
    Fl::set_box_color(fl_color_average(c2, c, (double)i/steps));
    fl_rectf(x, y+r+i, w, 1);
  }
}

static void theme_up_box(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_rect(x, y, w, h, RADIUS, raised_face(c));
  theme_up_frame(x, y, w, h, c);
}

static void theme_down_box(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_rect(x, y, w, h, RADIUS, c);
  theme_down_frame(x, y, w, h, c);
}

static void theme_thin_up_box(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_rect(x, y, w, h, RADIUS, c);
  theme_up_frame(x, y, w, h, c);
}

static void theme_thin_down_box(int x, int y, int w, int h, Fl_Color c)
{
  theme_round_rect(x, y, w, h, RADIUS, c);
  theme_down_frame(x, y, w, h, c);
}

static void theme_round_up_box(int x, int y, int w, int h, Fl_Color c)
{
  // Background
  Fl::set_box_color(c);
  fl_pie(x, y, w, h, 0.0, 360.0);

  // Outline
  Fl::set_box_color(light_border(c));
  fl_arc(x, y, w, h, 0.0, 180.0);
  Fl::set_box_color(dark_border(c));
  fl_arc(x, y, w, h, 180.0, 360.0);
  Fl::set_box_color(fl_color_average(light_border(c), dark_border(c), 0.5));
  fl_arc(x, y, w, h, 225.0, 315.0);
}

static void theme_round_down_box(int x, int y, int w, int h, Fl_Color c)
{
  // Background
  Fl::set_box_color(c);
  fl_pie(x, y, w, h, 0.0, 360.0);

  // Outline
  Fl::set_box_color(fl_color_average(light_border(c), dark_border(c), 0.5));
  fl_arc(x, y, w, h, 0.0, 180.0);
  Fl::set_box_color(dark_border(c));
  fl_arc(x, y, w, h, 45.0, 135.0);
  Fl::set_box_color(light_border(c));
  fl_arc(x, y, w, h, 180.0, 360.0);
}

void init_theme()
{
#if defined(WIN32) || defined(__APPLE__)
  static char font_name[256];
#endif

  // Basic text size (10pt @ 96 dpi => 13px)
  FL_NORMAL_SIZE = 13;

  // Modern colors based on the default appearance of Windows 11,
  // macOS 12 and GNOME 41

  // FIXME: Should get these from the system,
  //        Fl::get_system_colors() is unfortunately not very capable
  // FIXME: Should also handle dark mode

#if defined(WIN32)
  dark_mode = system_uses_dark_mode();
  if (dark_mode) {
    // Windows 11 dark
    Fl::foreground(255, 255, 255);
    Fl::background(32, 32, 32);
    Fl::background2(45, 45, 45);
    Fl::set_color(FL_INACTIVE_COLOR, 120, 120, 120);
  } else {
    // Windows 11
    Fl::foreground(26, 26, 26);
    Fl::background(243, 243, 243);
  }
#elif defined(__APPLE__)
  // FIXME: Text is rendered slightly lighter than what we specify here
  //        for some odd reason. The target is (38, 38, 38).
  Fl::foreground(28, 28, 28);
  Fl::background(246, 246, 246);
#else
  // GNOME
  Fl::foreground(46, 52, 54);
  Fl::background(246, 245, 244);
#endif

#if defined(WIN32)
  unsigned char ar, ag, ab;
  if (system_accent_color(&ar, &ag, &ab))
    Fl::set_color(FL_SELECTION_COLOR, ar, ag, ab);
  else if (dark_mode)
    Fl::set_color(FL_SELECTION_COLOR, 76, 194, 255);
  else
    // Windows 11 default accent color
    Fl::set_color(FL_SELECTION_COLOR, 0, 103, 192);

  if (dark_mode)
    SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr,
                    dark_titlebar_hook, GetCurrentProcessId(), 0,
                    WINEVENT_OUTOFCONTEXT);
#elif defined(__APPLE__)
  Fl::set_color(FL_SELECTION_COLOR, 0, 122, 255);
#else
  // GNOME
  Fl::set_color(FL_SELECTION_COLOR, 53, 132, 228);
#endif

  // The arrow on Fl_Return_Button gets a invisible, so let's adjust it
  // to compensate for our lighter buttons
  if (dark_mode) {
    Fl::set_color(FL_LIGHT3, fl_color_average(FL_WHITE, FL_BACKGROUND_COLOR, 0.35));
    Fl::set_color(FL_DARK3, fl_color_average(FL_WHITE, FL_BACKGROUND_COLOR, 0.20));
  } else {
    Fl::set_color(FL_LIGHT3, light_border(fl_color_average(FL_WHITE, FL_BACKGROUND_COLOR, 0.5)));
    Fl::set_color(FL_DARK3, dark_border(fl_color_average(FL_WHITE, FL_BACKGROUND_COLOR, 0.5)));
  }

  // We will override the box types later, but changing scheme affects
  // more things than just those, so we still want to switch from the
  // default
  Fl::scheme("gtk+");

  // Define our box types
  const int PX = 2;
  const int PY = 2;

  // FLTK lacks a bounds check
  assert(THEME_ROUND_DOWN_BOX < 256);

  Fl::set_boxtype(THEME_UP_FRAME, theme_up_frame, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_DOWN_FRAME, theme_down_frame, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_THIN_UP_FRAME, theme_up_frame, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_THIN_DOWN_FRAME, theme_down_frame, PX, PY, PX*2, PY*2);

  Fl::set_boxtype(THEME_UP_BOX, theme_up_box, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_DOWN_BOX, theme_down_box, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_THIN_UP_BOX, theme_thin_up_box, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_THIN_DOWN_BOX, theme_thin_down_box, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_ROUND_UP_BOX, theme_round_up_box, PX, PY, PX*2, PY*2);
  Fl::set_boxtype(THEME_ROUND_DOWN_BOX, theme_round_down_box, PX, PY, PX*2, PY*2);

  // Make them the default
  Fl::set_boxtype(FL_UP_FRAME,        THEME_UP_FRAME);
  Fl::set_boxtype(FL_DOWN_FRAME,      THEME_UP_FRAME);
  Fl::set_boxtype(FL_THIN_UP_FRAME,   THEME_THIN_UP_FRAME);
  Fl::set_boxtype(FL_THIN_DOWN_FRAME, THEME_THIN_DOWN_FRAME);

  Fl::set_boxtype(FL_UP_BOX,          THEME_UP_BOX);
  Fl::set_boxtype(FL_DOWN_BOX,        THEME_DOWN_BOX);
  Fl::set_boxtype(FL_THIN_UP_BOX,     THEME_THIN_UP_BOX);
  Fl::set_boxtype(FL_THIN_DOWN_BOX,   THEME_THIN_DOWN_BOX);
  Fl::set_boxtype(_FL_ROUND_UP_BOX,   THEME_ROUND_UP_BOX);
  Fl::set_boxtype(_FL_ROUND_DOWN_BOX, THEME_ROUND_DOWN_BOX);

#if defined(WIN32)
  NONCLIENTMETRICS metrics;
  metrics.cbSize = sizeof(metrics);
  if (SystemParametersInfo(SPI_GETNONCLIENTMETRICS,
                           sizeof(metrics), &metrics, 0)) {
    strcpy(font_name, metrics.lfMessageFont.lfFaceName);
    Fl::set_font(FL_HELVETICA, font_name);
  }
#elif defined(__APPLE__)
  CTFontRef font;
  CFStringRef name;

  font = CTFontCreateUIFontForLanguage(kCTFontSystemFontType, 0.0, nullptr);
  if (font != nullptr) {
    name = CTFontCopyFullName(font);
    if (name != nullptr) {
      CFStringGetCString(name, font_name, sizeof(font_name),
                         kCFStringEncodingUTF8);

      Fl::set_font(FL_HELVETICA, font_name);

      CFRelease(name);
    }
    CFRelease(font);
  }
#else
  // FIXME: Get font from GTK or QT
#endif
}

bool theme_is_dark()
{
  return dark_mode;
}

// Border colour for unchecked indicators
static Fl_Color indicator_border(bool active)
{
  Fl_Color c;

  c = fl_color_average(FL_FOREGROUND_COLOR, FL_BACKGROUND_COLOR, 0.55);
  return active ? c : fl_inactive(c);
}

static Fl_Color accent(bool active)
{
  return active ? FL_SELECTION_COLOR : fl_inactive(FL_SELECTION_COLOR);
}

static void filled_round_rect(int x, int y, int w, int h, int r, Fl_Color c)
{
  fl_color(c);
  fl_rounded_rectf(x, y, w, h, r);
}

void theme_filled_round_rect(int x, int y, int w, int h, int r, Fl_Color c)
{
  filled_round_rect(x, y, w, h, r, c);
}

void theme_round_corners(Fl_Window* win)
{
#ifdef WIN32
  typedef HRESULT (WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD,
                                                    LPCVOID, DWORD);
  static DwmSetWindowAttributeFn setattr = nullptr;
  static bool loaded = false;
  DWORD pref;
  COLORREF border;

  if (!win || !win->shown())
    return;

  if (!loaded) {
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    if (dwm)
      setattr = (DwmSetWindowAttributeFn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    loaded = true;
  }
  if (!setattr)
    return;

  // DWMWA_WINDOW_CORNER_PREFERENCE = DWMWCP_ROUND
  pref = 2;
  setattr(fl_xid(win), 33, &pref, sizeof(pref));
  // DWMWA_BORDER_COLOR
  border = dark_mode ? RGB(66, 66, 66) : RGB(218, 218, 218);
  setattr(fl_xid(win), 34, &border, sizeof(border));
#else
  (void)win;
#endif
}

void theme_draw_check_indicator(int x, int y, int size, bool on,
                                bool active)
{
  const int r = 3;

  if (on) {
    filled_round_rect(x, y, size, size, r, accent(active));

    // Check mark
    fl_color(active ? FL_WHITE : fl_inactive(FL_WHITE));
    fl_line_style(FL_SOLID | FL_CAP_ROUND | FL_JOIN_ROUND, 2);
    fl_line(x + (int)(size*0.24), y + (int)(size*0.52),
            x + (int)(size*0.42), y + (int)(size*0.70),
            x + (int)(size*0.77), y + (int)(size*0.32));
    fl_line_style(0);
  } else {
    // Outline plus field
    filled_round_rect(x, y, size, size, r, indicator_border(active));
    filled_round_rect(x+1, y+1, size-2, size-2, r-1, FL_BACKGROUND2_COLOR);
  }
}

void theme_draw_radio_indicator(int x, int y, int size, bool on,
                                bool active)
{
  if (on) {
    int d;

    fl_color(accent(active));
    fl_pie(x, y, size, size, 0.0, 360.0);

    d = (size * 2 + 2) / 5;
    if ((size - d) & 1)
      d++;
    fl_color(active ? FL_WHITE : fl_inactive(FL_WHITE));
    fl_pie(x + (size - d)/2, y + (size - d)/2, d, d, 0.0, 360.0);
  } else {
    fl_color(indicator_border(active));
    fl_pie(x, y, size, size, 0.0, 360.0);
    fl_color(FL_BACKGROUND2_COLOR);
    fl_pie(x+1, y+1, size-2, size-2, 0.0, 360.0);
  }
}

/* Sidebar navigation entries */

Fl_Nav_Button::Fl_Nav_Button(int X, int Y, int W, int H, const char* L)
  : Fl_Button(X, Y, W, H, L), hover(false)
{
  box(FL_FLAT_BOX);
  type(FL_RADIO_BUTTON);
  align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
  clear_visible_focus();
}

void Fl_Nav_Button::draw()
{
  Fl_Color bg, hl;
  const int pad = 6;

  bg = parent() ? parent()->color() : FL_BACKGROUND_COLOR;
  fl_rectf(x(), y(), w(), h(), bg);

  if (dark_mode)
    hl = fl_color_average(FL_WHITE, bg, value() ? 0.10 : 0.06);
  else
    hl = fl_color_average(FL_BLACK, bg, value() ? 0.08 : 0.04);

  if (value() || hover)
    filled_round_rect(x() + pad, y() + 2, w() - pad*2, h() - 4, 5, hl);

  // Accent bar on the selected entry
  if (value())
    filled_round_rect(x() + pad, y() + h()/2 - 8, 3, 16, 1,
                      FL_SELECTION_COLOR);

  draw_label(x() + pad + 14, y(), w() - pad*2 - 18, h());
}

int Fl_Nav_Button::handle(int event)
{
  switch (event) {
  case FL_ENTER:
    hover = true;
    redraw();
    break;
  case FL_LEAVE:
    hover = false;
    redraw();
    break;
  }

  return Fl_Button::handle(event);
}

/* Flat buttons */

Fl_Flat_Button::Fl_Flat_Button(int X, int Y, int W, int H, const char* L)
  : Fl_Button(X, Y, W, H, L), hover(false)
{
  box(FL_NO_BOX);
  clear_visible_focus();
}

void Fl_Flat_Button::draw()
{
  Fl_Color bg, hl;

  bg = parent() ? parent()->color() : FL_BACKGROUND_COLOR;
  fl_rectf(x(), y(), w(), h(), bg);

  if (hover || value() || (Fl::pushed() == this)) {
    if (dark_mode)
      hl = fl_color_average(FL_WHITE, bg, (Fl::pushed() == this) ? 0.04 : 0.08);
    else
      hl = fl_color_average(FL_BLACK, bg, (Fl::pushed() == this) ? 0.08 : 0.05);
    filled_round_rect(x(), y(), w(), h(), 4, hl);
  }

  draw_label(x() + 8, y(), w() - 16, h());
}

int Fl_Flat_Button::handle(int event)
{
  switch (event) {
  case FL_ENTER:
    hover = true;
    redraw();
    break;
  case FL_LEAVE:
    hover = false;
    redraw();
    break;
  }

  return Fl_Button::handle(event);
}

#include <FL/Fl_Group.H>

void theme_clear_button_focus(Fl_Group* group)
{
  for (int i = 0; i < group->children(); i++) {
    Fl_Widget* child = group->child(i);
    if (dynamic_cast<Fl_Button*>(child))
      child->clear_visible_focus();
    if (child->as_group())
      theme_clear_button_focus(child->as_group());
  }
}

/* Symbol icons ("?", "!", "i" and "lock") as a label type */

#include <FL/fl_ask.H>

#define THEME_SYMBOL_LABEL ((Fl_Labeltype)(FL_FREE_LABELTYPE + 3))

static void draw_padlock(int x, int y, int w, int h, Fl_Color c)
{
  float scale;
  int s, sw;
  int ox, oy, ow, iw;
  int bx, by, bw, bh;
  int kd, kw;

  // Draw in physical pixels, with every part centred the same way,
  // so the left and right side are rounded identically at fractional
  // scale factors. Only filled shapes, as thick lines and arcs are
  // rounded differently.
  scale = fl_override_scale();
  x = (int)lround(x * scale);
  y = (int)lround(y * scale);
  w = (int)lround(w * scale);
  h = (int)lround(h * scale);

  s = std::min(w, h);
  x += (w - s) / 2;
  y += (h - s) / 2;

  // Widths with the same parity as the icon centre exactly
  auto centred = [s](int v) { return ((s - v) % 2) ? v + 1 : v; };

  // Body
  bw = centred((int)(s * 0.68));
  bh = (int)(s * 0.48);
  bx = x + (s - bw) / 2;
  by = y + (int)(s * 0.44);

  // Shackle: a half ring on two legs that reach into the body
  sw = std::max(2, s / 9);
  ow = centred((int)(s * 0.44) + sw);
  iw = ow - sw * 2;
  ox = x + (s - ow) / 2;
  oy = y + (int)(s * 0.10) - sw / 2;

  fl_color(c);
  fl_pie(ox, oy, ow, ow, 0.0, 180.0);
  fl_rectf(ox, oy + ow / 2, sw, by - (oy + ow / 2) + 1);
  fl_rectf(ox + ow - sw, oy + ow / 2, sw, by - (oy + ow / 2) + 1);

  fl_color(FL_BACKGROUND_COLOR);
  fl_pie(ox + sw, oy + sw, iw, iw, 0.0, 180.0);

  fl_color(c);
  fl_rounded_rectf(bx, by, bw, bh, std::max(2, s / 12));

  // Key hole
  kd = centred(std::max(4, s / 7));
  kw = centred(std::max(2, s / 14));
  fl_color(FL_BACKGROUND_COLOR);
  fl_pie(bx + (bw - kd) / 2, by + bh / 3 - kd / 2, kd, kd, 0.0, 360.0);
  fl_rectf(bx + (bw - kw) / 2, by + bh / 3, kw, bh / 3);

  fl_restore_scale(scale);
}

static void symbol_label_draw(const Fl_Label* o, int X, int Y, int W,
                              int H, Fl_Align)
{
  const char* sym;
  Fl_Color bg;
  int s, cx, cy;

  sym = o->value ? o->value : "";

  if (strcmp(sym, "lock") == 0) {
    draw_padlock(X, Y, W, H, FL_SELECTION_COLOR);
    return;
  }

  // Warnings/errors get a warm colour, everything else the accent
  if (strcmp(sym, "!") == 0)
    bg = fl_rgb_color(234, 162, 33);
  else
    bg = FL_SELECTION_COLOR;

  s = std::min(W, H) - 4;
  cx = X + (W - s) / 2;
  cy = Y + (H - s) / 2;

  fl_color(bg);
  fl_pie(cx, cy, s, s, 0.0, 360.0);

  fl_color(FL_WHITE);
  fl_font(FL_HELVETICA_BOLD, s * 2 / 3);
  fl_draw(sym, cx, cy, s, s, FL_ALIGN_CENTER);
}

static void symbol_label_measure(const Fl_Label*, int& W, int& H)
{
  W = H = 0;
}

void theme_init_symbols()
{
  Fl_Widget* icon;

  Fl::set_labeltype(THEME_SYMBOL_LABEL, symbol_label_draw,
                    symbol_label_measure);

  // Restyle the icon of the standard message boxes
  icon = fl_message_icon();
  icon->box(FL_NO_BOX);
  icon->labeltype(THEME_SYMBOL_LABEL);
}

void theme_make_symbol(Fl_Widget* w, const char* symbol)
{
  w->box(FL_NO_BOX);
  w->labeltype(THEME_SYMBOL_LABEL);
  w->label(symbol);
}
