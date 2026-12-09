/* Copyright (C) 2002-2005 RealVNC Ltd.  All Rights Reserved.
 * Copyright 2011-2025 Pierre Ossman <ossman@cendio.se> for Cendio AB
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

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/time.h>

#include <core/LogWriter.h>
#include <core/string.h>
#include <core/time.h>

#include <rfb/CMsgWriter.h>
#include <rfb/ScreenSet.h>

#include "DesktopWindow.h"
#include "dpi.h"
#include "OptionsDialog.h"
#include "InfoDialog.h"
#include "i18n.h"
#include "parameters.h"
#include "vncviewer.h"
#include "CConn.h"
#include "Surface.h"
#include "Viewport.h"
#include "touch.h"
#include "fltk/event_dispatch_handler.h"

#include <FL/Fl.H>
#include <FL/Fl_Image_Surface.H>
#include <FL/Fl_Scrollbar.H>
#include <FL/fl_draw.H>
#include <FL/x.H>

#ifdef WIN32
#include "win32.h"
#endif

#ifdef __APPLE__
#include "cocoa.h"
#include <Carbon/Carbon.h>
#endif

// width of each "edge" region where scrolling happens,
// as a ratio compared to the window size
// default: 1/16th of the window size
#define EDGE_SCROLL_SIZE 16
// edge width is calculated at runtime; these values are just examples
static int edge_scroll_size_x = 128;
static int edge_scroll_size_y = 96;
// maximum pixels to scroll per frame
#define EDGE_SCROLL_SPEED 16
// how long to wait between viewport scroll position changes
// default: roughly 60 fps for smooth motion
#define EDGE_SCROLL_SECONDS_PER_FRAME 0.016666

// Time before we show an overlay tip again
const time_t OVERLAY_REPEAT_TIMEOUT = 600;

static core::LogWriter vlog("DesktopWindow");

static double rounded_coverage(int x, int y, int rx, int ry, int rw,
                               int rh, int r);
static void blend_pixel(unsigned char* p, unsigned char r,
                        unsigned char g, unsigned char b, double a);

// Global due to http://www.fltk.org/str.php?L2177 and the similar
// issue for Fl::event_dispatch.
static std::set<DesktopWindow *> instances;

DesktopWindow::DesktopWindow(int w, int h, CConn* cc_)
  : Fl_Window(w, h), cc(cc_), offscreen(nullptr),
    firstUpdate(true),
    delayedFullscreen(false), sentDesktopSize(false),
    pendingRemoteResize(false), lastResize({0, 0}),
    keyboardGrabbed(false), mouseGrabbed(false), regrabOnFocus(false),
    statsLastUpdates(0), statsLastPixels(0), statsLastPosition(0),
    statsGraph(nullptr), toolbarSurface(nullptr), toolbarAlpha(0),
    toolbarVisible(false), toolbarHover(-2), toolbarPressed(-1)
{
  Fl_Group* group;

  // The framebuffer size is in physical pixels, but FLTK works in its
  // own (scaled) units
  w = fbToUnits(w, dpi_system_scale());
  h = fbToUnits(h, dpi_system_scale());

  // Dummy group to prevent FLTK from moving our widgets around
  group = new Fl_Group(0, 0, w, h);
  group->resizable(nullptr);
  resizable(group);

  viewport = new Viewport(w, h, cc);

  // Position will be adjusted later
  hscroll = new Fl_Scrollbar(0, 0, 0, 0);
  vscroll = new Fl_Scrollbar(0, 0, 0, 0);
  hscroll->type(FL_HORIZONTAL);
  hscroll->callback(handleScroll, this);
  vscroll->callback(handleScroll, this);

  group->end();

  callback(handleClose, this);

  updateCaption();

  OptionsDialog::addCallback(handleOptions, this);

  // Some events need to be caught globally
  if (instances.size() == 0)
    Fl::add_handler(fltkHandle);
  instances.insert(this);

  // Hack. See below...
  fl_add_event_dispatch(fltkDispatch, this);

  // Support for -geometry option. Note that although we do support
  // negative coordinates, we do not support -XOFF-YOFF (ie
  // coordinates relative to the right edge / bottom edge) at this
  // time.
  int geom_x = 0, geom_y = 0;
  if (strcmp(geometry, "") != 0) {
    int matched;
    matched = sscanf((const char*)geometry, "+%d+%d", &geom_x, &geom_y);
    if (matched == 2) {
      force_position(1);
    } else {
      int geom_w, geom_h;
      matched = sscanf((const char*)geometry, "%dx%d+%d+%d", &geom_w, &geom_h, &geom_x, &geom_y);
      switch (matched) {
      case 4:
        force_position(1);
        /* fall through */
      case 2:
        w = geom_w;
        h = geom_h;
        break;
      default:
        geom_x = geom_y = 0;
        vlog.error(_("Invalid geometry specified!"));
      }
    }
  }

  // Many window managers don't properly resize overly large windows,
  // so we'll have to do some sanity checks ourselves here
  int sx, sy, sw, sh;
  if (force_position()) {
    Fl::screen_work_area(sx, sy, sw, sh, geom_x, geom_y);
  } else {
    int mx, my;

    // If we don't explicitly request a position then we don't know which
    // monitor the window manager might place us on. Assume the popular
    // behaviour of following the cursor.

    Fl::get_mouse(mx, my);
    Fl::screen_work_area(sx, sy, sw, sh, mx, my);
  }
  if ((w > sw) || (h > sh)) {
    vlog.info(_("Reducing window size to fit on current monitor"));
#ifdef HAVE_SCALING
    if (scaleToWindow) {
      // Keep the aspect ratio so the scaled desktop fills the window,
      // and leave room for the title bar
      double s = std::min((double)sw / w, (double)(sh - 40) / h);
      w = (int)lround(w * s);
      h = (int)lround(h * s);
    } else
#endif
    {
      if (w > sw)
        w = sw;
      if (h > sh)
        h = sh;
    }
  }

#ifdef __APPLE__
  // On OS X we can do the maximize thing properly before the
  // window is showned. Other platforms handled further down...
  if (::maximize) {
    int dummy;
    Fl::screen_work_area(dummy, dummy, w, h, geom_x, geom_y);
  }
#endif

  if (force_position()) {
    resize(geom_x, geom_y, w, h);
  } else {
    size(w, h);
  }

  if (fullScreen) {
    // Hack: Window managers seem to be rather crappy at respecting
    // fullscreen hints on initial windows. So on X11 we'll have to
    // wait until after we've been mapped.
#if defined(WIN32) || defined(__APPLE__)
    fullscreen_on();
#else
    delayedFullscreen = true;
#endif
  }

  show();

#ifdef __APPLE__
  // FLTK does its own full screen, so disable the system one
  cocoa_prevent_native_fullscreen(this);
#endif

  // Full screen events are not sent out for a hidden window,
  // so send a fake one here to set up things properly.
  if (fullscreen_active())
    handle(FL_FULLSCREEN);

  // Unfortunately, current FLTK does not allow us to set the
  // maximized property on Windows and X11 before showing the window.
  // See STR #2083 and STR #2178
#ifndef __APPLE__
  if (::maximize) {
    maximizeWindow();
  }
#endif

  // Adjust layout now that we're visible and know our final size
  repositionWidgets();

  // Throughput graph for debugging
  if (vlog.getLevel() >= core::LogWriter::LEVEL_DEBUG) {
    memset(&stats, 0, sizeof(stats));
    Fl::add_timeout(0, handleStatsTimeout, this);
  }

  // Show hint about menu shortcut
  unsigned modifierMask;

  modifierMask = 0;
  for (core::EnumListEntry key : shortcutModifiers)
    modifierMask |= ShortcutHandler::parseModifier(key.getValueStr().c_str());

  if (modifierMask)
    addOverlayTip(_("Press %sM to open the context menu"),
                  ShortcutHandler::modifierPrefix(modifierMask));

  // Briefly show the session toolbar so it can be discovered
  showToolbar(true);
  Fl::add_timeout(3.0, handleToolbarHide, this);

  // By default we get a slight delay when we warp the pointer, something
  // we don't want or we'll get jerky movement
#ifdef __APPLE__
  CGEventSourceRef event = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
  CGEventSourceSetLocalEventsSuppressionInterval(event, 0);
  CFRelease(event);
#endif
}


DesktopWindow::~DesktopWindow()
{
  // Don't leave any dangling grabs as they are not automatically
  // cleaned up on all platforms
  ungrabPointer();
  ungrabKeyboard();

  // Unregister all timeouts in case they get a change tro trigger
  // again later when this object is already gone.
  Fl::remove_timeout(handleResizeTimeout, this);
  Fl::remove_timeout(handleFullscreenTimeout, this);
  Fl::remove_timeout(handleEdgeScroll, this);
  Fl::remove_timeout(handleStatsTimeout, this);
  Fl::remove_timeout(handleToolbarAnim, this);
  Fl::remove_timeout(handleToolbarHide, this);
  Fl::remove_timeout(updateOverlay, this);
  Fl::remove_idle(checkFocus, this);

  OptionsDialog::removeCallback(handleOptions);

  while (!overlays.empty()) {
    delete overlays.front().surface;
    overlays.pop_front();
  }
  delete offscreen;

  delete statsGraph;
  delete toolbarSurface;

  instances.erase(this);

  if (instances.size() == 0)
    Fl::remove_handler(fltkHandle);

  fl_remove_event_dispatch(fltkDispatch, this);

  // FLTK automatically deletes all child widgets, so we shouldn't touch
  // them ourselves here
}


const rfb::PixelFormat &DesktopWindow::getPreferredPF()
{
  return viewport->getPreferredPF();
}


void DesktopWindow::updateCaption()
{
  const size_t maxLen = 100;
  std::string windowName;
  const char *labelFormat;
  size_t maxNameSize;
  std::string name;

  // FIXME: All of this consideres bytes, not characters

  if (keyboardGrabbed)
    labelFormat = _("%s - TigerVNC (keyboard grabbed)");
  else
    labelFormat = _("%s - TigerVNC");

  // Ignore the length of '%s' since it is
  // a format marker which won't take up space
  maxNameSize = maxLen - strlen(labelFormat) + 2;

  name = cc->server.name();

  if (name.size() > maxNameSize) {
    if (maxNameSize <= strlen("...")) {
      // Even an ellipsis won't fit
      name.clear();
    }
    else {
      int offset;

      // We need to truncate, add an ellipsis
      offset = maxNameSize - strlen("...");
      name.resize(offset);
      name += "...";
    }
  }

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"

  windowName = core::format(labelFormat, name.c_str());

#pragma GCC diagnostic pop

  copy_label(windowName.c_str());
}


// Copy the areas of the framebuffer that have been changed (damaged)
// to the displayed window.

void DesktopWindow::updateWindow()
{
  if (firstUpdate) {
    firstUpdate = false;
    remoteResize();
  }

  viewport->updateWindow();
}


void DesktopWindow::resizeFramebuffer(int new_w, int new_h)
{
  bool maximized;

  if ((new_w == viewport->fbWidth()) && (new_h == viewport->fbHeight()))
    return;


  maximized = false;

#ifdef WIN32
  WINDOWPLACEMENT wndpl;
  memset(&wndpl, 0, sizeof(WINDOWPLACEMENT));
  wndpl.length = sizeof(WINDOWPLACEMENT);
  GetWindowPlacement(fl_xid(this), &wndpl);
  if (wndpl.showCmd == SW_SHOWMAXIMIZED)
    maximized = true;
#elif defined(__APPLE__)
  if (cocoa_win_is_zoomed(this))
    maximized = true;
#else
  Atom net_wm_state = XInternAtom (fl_display, "_NET_WM_STATE", 0);
  Atom net_wm_state_maximized_vert = XInternAtom (fl_display, "_NET_WM_STATE_MAXIMIZED_VERT", 0);
  Atom net_wm_state_maximized_horz = XInternAtom (fl_display, "_NET_WM_STATE_MAXIMIZED_HORZ", 0);

  Atom type;
  int format;
  unsigned long nitems, remain;
  Atom *atoms;

  XGetWindowProperty(fl_display, fl_xid(this), net_wm_state, 0, 1024, False, XA_ATOM, &type, &format, &nitems, &remain, (unsigned char**)&atoms);

  for (unsigned long n = 0;n < nitems;n++) {
    if ((atoms[n] == net_wm_state_maximized_vert) ||
        (atoms[n] == net_wm_state_maximized_horz)) {
      maximized = true;
      break;
    }
  }

  XFree(atoms);
#endif

  // If we're letting the viewport match the window perfectly, then
  // keep things that way for the new size, otherwise just keep things
  // like they are.
  if (!fullscreen_active() && !maximized) {
    if ((w() == fbToUnits(viewport->fbWidth(), uiScale())) &&
        (h() == fbToUnits(viewport->fbHeight(), uiScale()))) {
      int ww, wh;

      ww = fbToUnits(new_w, uiScale());
      wh = fbToUnits(new_h, uiScale());

#ifdef HAVE_SCALING
      // Don't grow beyond the monitor when we can scale instead
      if (scaleToWindow) {
        int sx, sy, sw, sh;

        Fl::screen_work_area(sx, sy, sw, sh, x(), y());
        if ((ww > sw) || (wh > sh)) {
          double s = std::min((double)sw / ww, (double)(sh - 40) / wh);
          ww = (int)lround(ww * s);
          wh = (int)lround(wh * s);
        }
      }
#endif

      size(ww, wh);
    }
  }

  viewport->setFramebufferSize(new_w, new_h);

  repositionWidgets();
}


void DesktopWindow::updateScaling()
{
  repositionWidgets();
  if (toolbarVisible)
    renderToolbar();
  damage(FL_DAMAGE_ALL);
}


void DesktopWindow::setDesktopSizeDone(unsigned result)
{
  pendingRemoteResize = false;

  if (result != 0)
    return;

  // We might have resized again whilst waiting for the previous
  // request, so check if we are in sync
  remoteResize();
}


void DesktopWindow::setCursor()
{
  viewport->setCursor();
}


void DesktopWindow::setCursorPos(const core::Point& pos)
{
  if (!mouseGrabbed) {
    // Do nothing if we do not have the mouse captured.
    return;
  }
#if defined(WIN32)
  core::Point wpos = viewport->fbToWidget(pos);
  SetCursorPos(wpos.x + (int)lround(x_root() * uiScale()) + viewport->physX(),
               wpos.y + (int)lround(y_root() * uiScale()) + viewport->physY());
#elif defined(__APPLE__)
  CGPoint new_pos;
  core::Point wpos = viewport->fbToWidget(pos);
  new_pos.x = wpos.x + x_root() * uiScale() + viewport->physX();
  new_pos.y = wpos.y + y_root() * uiScale() + viewport->physY();
  CGWarpMouseCursorPosition(new_pos);
#else // Assume this is Xlib
  Window rootwindow = DefaultRootWindow(fl_display);
  core::Point wpos = viewport->fbToWidget(pos);
  XWarpPointer(fl_display, rootwindow, rootwindow, 0, 0, 0, 0,
               wpos.x + (int)lround(x_root() * uiScale()) + viewport->physX(),
               wpos.y + (int)lround(y_root() * uiScale()) + viewport->physY());
#endif
}


void DesktopWindow::show()
{
  Fl_Window::show();

#if !defined(WIN32) && !defined(__APPLE__)
  XEvent e;

  // Request ability to grab keyboard under Xwayland
  e.xany.type = ClientMessage;
  e.xany.window = fl_xid(this);
  e.xclient.message_type = XInternAtom (fl_display, "_XWAYLAND_MAY_GRAB_KEYBOARD", 0);
  e.xclient.format = 32;
  e.xclient.data.l[0] = 1;
  e.xclient.data.l[1] = 0;
  e.xclient.data.l[2] = 0;
  e.xclient.data.l[3] = 0;
  e.xclient.data.l[4] = 0;
  XSendEvent(fl_display, RootWindow(fl_display, fl_screen), 0, SubstructureNotifyMask | SubstructureRedirectMask, &e);
#endif
}


void DesktopWindow::draw()
{
  bool redraw;

  int X, Y, W, H;
  double ps;
  int pw, ph;
  int cx0, cy0, cx1, cy1;

  // Intersects a rectangle in physical pixels with the clip box
  auto physClip = [&](int& ox, int& oy, int& ow, int& oh) {
    int x1, y1;
    x1 = std::min(ox + ow, cx1);
    y1 = std::min(oy + oh, cy1);
    ox = std::max(ox, cx0);
    oy = std::max(oy, cy0);
    ow = std::max(0, x1 - ox);
    oh = std::max(0, y1 - oy);
  };

  // FLTK works in its own units, but the remote desktop and all our
  // layers are drawn in physical pixels to stay sharp
  ps = uiScale();
  pw = (int)lround(w() * ps);
  ph = (int)lround(h() * ps);

  // X11 needs an off screen buffer for compositing to avoid flicker,
  // and alpha blending doesn't work for windows on Win32
#if !defined(__APPLE__)

  // Adjust offscreen surface dimensions
  if ((offscreen == nullptr) ||
      (offscreen->width() != pw) || (offscreen->height() != ph)) {
    delete offscreen;
    offscreen = new Surface(pw, ph);
  }

#endif

  // Active area inside scrollbars
  W = w() - (vscroll->visible() ? vscroll->w() : 0);
  H = h() - (hscroll->visible() ? hscroll->h() : 0);

  // Full redraw?
  redraw = (damage() & ~FL_DAMAGE_CHILD);

  // Simplify the clip region to a simple rectangle in order to
  // properly draw all the layers even if they only partially overlap
  if (redraw)
    X = Y = 0;
  else
    fl_clip_box(0, 0, W, H, X, Y, W, H);
  fl_push_no_clip();
  fl_push_clip(X, Y, W, H);

  // The same clip box in physical pixels
  cx0 = (int)floor(X * ps);
  cy0 = (int)floor(Y * ps);
  cx1 = std::min(pw, (int)ceil((X + W) * ps));
  cy1 = std::min(ph, (int)ceil((Y + H) * ps));

  // Redraw background only on full redraws
  if (redraw) {
    if (offscreen)
      offscreen->clear(18, 18, 18);
    else
      fl_rectf(0, 0, W, H, 18, 18, 18);
  }

  if (offscreen) {
    viewport->draw(offscreen);
    viewport->clear_damage();
  } else {
    if (redraw)
      draw_child(*viewport);
    else
      update_child(*viewport);
  }

  // Debug graph (if active)
  if (statsGraph) {
    int ox, oy, ow, oh;

    ox = X = pw - statsGraph->width() - scaled(30);
    oy = Y = ph - statsGraph->height() - scaled(30);
    ow = statsGraph->width();
    oh = statsGraph->height();

    physClip(ox, oy, ow, oh);

    if ((ow != 0) && (oh != 0)) {
      if (offscreen)
        statsGraph->blend(offscreen, ox - X, oy - Y, ox, oy, ow, oh, 204);
      else
        statsGraph->blend(ox - X, oy - Y, ox, oy, ow, oh, 204);
    }
  }

  // Overlay (if active)
  if (!overlays.empty()) {
    int ox, oy, ow, oh;
    int sx, sy, sw, sh;
    struct Overlay overlay;

    overlay = overlays.front();

    // Make sure it's properly seen by adjusting it relative to the
    // primary screen rather than the entire window
    if (fullscreen_active()) {
      assert(Fl::screen_count() >= 1);

      core::Rect windowRect, screenRect;
      windowRect.setXYWH(x(), y(), w(), h());

      bool foundEnclosedScreen = false;
      for (int idx = 0; idx < Fl::screen_count(); idx++) {
        Fl::screen_xywh(sx, sy, sw, sh, idx);

        // The screen with the smallest index that are enclosed by
        // the viewport will be used for showing the overlay.
        screenRect.setXYWH(sx, sy, sw, sh);
        if (screenRect.enclosed_by(windowRect)) {
          foundEnclosedScreen = true;
          break;
        }
      }

      // If no monitor inside the viewport was found,
      // use the one primary instead.
      if (!foundEnclosedScreen)
        Fl::screen_xywh(sx, sy, sw, sh, 0);

      // Adjust the coordinates so they are relative to the viewport,
      // in physical pixels
      sx = (int)lround((sx - x()) * ps);
      sy = (int)lround((sy - y()) * ps);
      sw = (int)lround(sw * ps);

    } else {
      sx = 0;
      sy = 0;
      sw = pw;
    }

    ox = X = sx + (sw - overlay.surface->width()) / 2;
    oy = Y = sy + scaled(50);
    ow = overlay.surface->width();
    oh = overlay.surface->height();

    physClip(ox, oy, ow, oh);

    if ((ow != 0) && (oh != 0)) {
      if (offscreen)
        overlay.surface->blend(offscreen, ox - X, oy - Y,
                               ox, oy, ow, oh, overlay.alpha);
      else
        overlay.surface->blend(ox - X, oy - Y,
                               ox, oy, ow, oh, overlay.alpha);
    }
  }

  // Session toolbar (if visible)
  if (toolbarSurface && (toolbarAlpha > 0)) {
    int tx, ty, tw, th;
    int ox, oy, ow, oh;

    toolbarRect(tx, ty, tw, th);
    ox = tx;
    oy = ty;
    ow = tw;
    oh = th;
    physClip(ox, oy, ow, oh);

    if ((ow != 0) && (oh != 0)) {
      if (offscreen)
        toolbarSurface->blend(offscreen, ox - tx, oy - ty,
                              ox, oy, ow, oh, toolbarAlpha);
      else
        toolbarSurface->blend(ox - tx, oy - ty,
                              ox, oy, ow, oh, toolbarAlpha);
    }
  }

  // Flush offscreen surface to screen
  if (offscreen) {
    if ((cx1 > cx0) && (cy1 > cy0))
      offscreen->draw(cx0, cy0, cx0, cy0, cx1 - cx0, cy1 - cy0);
  }

  fl_pop_clip();
  fl_pop_clip();

  // Finally the scrollbars

  if (redraw) {
    draw_child(*hscroll);
    draw_child(*vscroll);
  } else {
    update_child(*hscroll);
    update_child(*vscroll);
  }
}


void DesktopWindow::setLEDState(unsigned int state)
{
  viewport->setLEDState(state);
}


void DesktopWindow::handleClipboardRequest()
{
  viewport->handleClipboardRequest();
}

void DesktopWindow::handleClipboardAnnounce(bool available)
{
  viewport->handleClipboardAnnounce(available);
}

void DesktopWindow::handleClipboardData(const char* data)
{
  viewport->handleClipboardData(data);
}


void DesktopWindow::resize(int x, int y, int w, int h)
{
  bool resizing;


#if ! (defined(WIN32) || defined(__APPLE__))
  // X11 window managers will treat a resize to cover the entire
  // monitor as a request to go full screen. Make sure we avoid this.
  if (!fullscreen_active()) {
    bool resize_req;

    // If there is no X11 window, then this must be a resize request,
    // not a notification from the X server.
    if (!shown())
      resize_req = true;
    else {
      // Otherwise we need to get the real window coordinates to tell
      // the difference
      XWindowAttributes actual;
      Window cr;
      int wx, wy;

      XGetWindowAttributes(fl_display, fl_xid(this), &actual);
      XTranslateCoordinates(fl_display, fl_xid(this), actual.root,
                            0, 0, &wx, &wy, &cr);

      // Actual resize request? (the X server uses physical pixels)
      double ps = uiScale();
      if ((lround(wx / ps) != x) || (lround(wy / ps) != y) ||
          (lround(actual.width / ps) != w) ||
          (lround(actual.height / ps) != h))
        resize_req = true;
      else
        resize_req = false;
    }

    if (resize_req) {
      for (int idx = 0;idx < Fl::screen_count();idx++) {
        int sx, sy, sw, sh;

        Fl::screen_xywh(sx, sy, sw, sh, idx);

        // We can't trust x and y if the window isn't mapped as the
        // window manager might adjust those numbers
        if (shown() && ((sx != x) || (sy != y)))
            continue;

        if ((sw != w) || (sh != h))
            continue;

        vlog.info(_("Adjusting window size to avoid accidental full-screen request"));
        // Assume a panel of some form and adjust the height
        h -= 40;
      }
    }
  }
#endif

  if ((this->w() != w) || (this->h() != h))
    resizing = true;
  else
    resizing = false;

  Fl_Window::resize(x, y, w, h);

  if (resizing) {
    remoteResize();

    repositionWidgets();
  }
}

void DesktopWindow::addOverlayTip(const char* text, ...)
{
  va_list ap;
  char textbuf[1024];

  std::map<std::string, time_t>::iterator iter;

  va_start(ap, text);
  vsnprintf(textbuf, sizeof(textbuf), text, ap);
  textbuf[sizeof(textbuf)-1] = '\0';
  va_end(ap);

  // Purge all old entries
  for (iter = overlayTimes.begin(); iter != overlayTimes.end(); ) {
    if ((time(nullptr) - iter->second) >= OVERLAY_REPEAT_TIMEOUT)
      overlayTimes.erase(iter++);
    else
      iter++;
  }

  // Recently shown?
  if (overlayTimes.count(textbuf) > 0)
    return;

  overlayTimes[textbuf] = time(nullptr);

  addOverlay(textbuf);
}

void DesktopWindow::addOverlayError(const char* text, ...)
{
  va_list ap;
  char textbuf[1024];

  va_start(ap, text);
  vsnprintf(textbuf, sizeof(textbuf), text, ap);
  textbuf[sizeof(textbuf)-1] = '\0';
  va_end(ap);

  addOverlay(textbuf);
}

void DesktopWindow::addOverlay(const char *text)
{
  const Fl_Fontsize fontsize = scaled(15);
  const int margin = scaled(12);
  const int radius = scaled(12);

  Fl_Image_Surface *surface;

  Fl_RGB_Image* imageText;
  Fl_RGB_Image* image;

  unsigned char* buffer;

  int x, y;
  int w, h;

  unsigned char* a;
  const unsigned char* b;

  struct Overlay overlay;

#if !defined(WIN32) && !defined(__APPLE__)
  // FLTK < 1.3.5 crashes if fl_gc is unset
  if (!fl_gc)
    fl_gc = XDefaultGC(fl_display, 0);
#endif

  fl_font(FL_HELVETICA, fontsize);
  w = 0;
  fl_measure(text, w, h);

  // Margins
  w += margin * 2 * 2;
  h += margin * 2;

  surface = new Fl_Image_Surface(w, h);
  surface->set_current();

  fl_rectf(0, 0, w, h, 0, 0, 0);

  fl_font(FL_HELVETICA, fontsize);
  fl_color(FL_WHITE);
  fl_draw(text, 0, 0, w, h, FL_ALIGN_CENTER);

  imageText = surface->image();
  delete surface;

  Fl_Display_Device::display_device()->set_current();

  buffer = new unsigned char[w * h * 4];
  memset(buffer, 0, w * h * 4);
  image = new Fl_RGB_Image(buffer, w, h, 4);

  // Rounded, slightly translucent pill with a faint outline
  a = buffer;
  b = (const unsigned char*)imageText->data()[0];
  for (y = 0;y < h;y++) {
    for (x = 0;x < w;x++) {
      double cov, inner;

      cov = rounded_coverage(x, y, 0, 0, w, h, radius);
      if (cov > 0.0) {
        blend_pixel(a, 70, 70, 70, cov * 0.94);
        inner = rounded_coverage(x, y, 1, 1, w - 2, h - 2, radius - 1);
        blend_pixel(a, 32, 32, 32, inner * 0.94);
        blend_pixel(a, 255, 255, 255, (*b / 255.0) * cov);
      }
      a += 4;
      b += imageText->d();
    }
    if (imageText->ld() != 0)
      b += imageText->ld() - w * imageText->d();
  }

  delete imageText;

  overlay.surface = new Surface(image);
  overlay.alpha = 0;
  memset(&overlay.start, 0, sizeof(overlay.start));
  overlays.push_back(overlay);

  delete image;
  delete [] buffer;

  if (overlays.size() == 1)
    Fl::add_timeout(0.5, updateOverlay, this);
}

void DesktopWindow::updateOverlay(void *data)
{
  DesktopWindow *self;
  struct Overlay* overlay;
  unsigned elapsed;

  self = (DesktopWindow*)data;

  if (self->overlays.empty())
    return;

  overlay = &self->overlays.front();

  if (overlay->start.tv_sec == 0)
    gettimeofday(&overlay->start, nullptr);

  elapsed = core::msSince(&overlay->start);

  if (elapsed < 500) {
    overlay->alpha = (unsigned)255 * elapsed / 500;
    Fl::add_timeout(1.0/60, updateOverlay, self);
  } else if (elapsed < 3500) {
    overlay->alpha = 255;
    Fl::add_timeout(3.0, updateOverlay, self);
  } else if (elapsed < 4000) {
    overlay->alpha = (unsigned)255 * (4000 - elapsed) / 500;
    Fl::add_timeout(1.0/60, updateOverlay, self);
  } else {
    delete overlay->surface;
    self->overlays.pop_front();
    if (!self->overlays.empty())
      Fl::add_timeout(0.5, updateOverlay, self);
  }

  // FIXME: Only damage relevant area
  self->damage(FL_DAMAGE_USER1);
}


int DesktopWindow::handle(int event)
{
  int tb;

  tb = handleToolbarEvent(event);
  if (tb >= 0)
    return tb;

  switch (event) {
  case FL_FULLSCREEN:
    fullScreen.setParam(fullscreen_active());

    if (toolbarVisible)
      renderToolbar();

    // Update scroll bars
    repositionWidgets();

    // Show how to get out of full screen
    if (fullscreen_active()) {
      unsigned modifierMask;

      modifierMask = 0;
      for (core::EnumListEntry key : shortcutModifiers)
        modifierMask |= ShortcutHandler::parseModifier(key.getValueStr().c_str());

      if (modifierMask)
        addOverlayTip(_("Press %sEnter to leave full-screen mode"),
                      ShortcutHandler::modifierPrefix(modifierMask));
    }

#ifdef __APPLE__
    // Complain to the user if we won't have permission to grab keyboard
    if (fullscreenSystemKeys && fullscreen_active()) {
      // FIXME: There is some race during initial full screen where we
      //        fail to give focus to the popup, but we can work around
      //        it using a timer
      Fl::add_timeout(0, [](void*) { cocoa_is_trusted(true); }, nullptr);
    }
#endif

    // Automatically toggle keyboard grab?
    if (fullscreenSystemKeys) {
      if (fullscreen_active())
        grabKeyboard();
      else
        ungrabKeyboard();
    }

    // The window manager respected our full screen request, so stop
    // waiting and delaying the session resize
    if (delayedFullscreen && fullscreen_active()) {
      Fl::remove_timeout(handleFullscreenTimeout, this);
      delayedFullscreen = false;
      remoteResize();
    }

    break;

  case FL_ENTER:
      if (keyboardGrabbed)
          grabPointer();
      /* fall through */
  case FL_LEAVE:
  case FL_DRAG:
  case FL_MOVE:
    if (mouseGrabbed) {
      // We don't get FL_LEAVE with a grabbed pointer, so check manually
      if ((Fl::event_x() < 0) || (Fl::event_x() >= w()) ||
          (Fl::event_y() < 0) || (Fl::event_y() >= h())) {
        ungrabPointer();
      }
#if !defined(WIN32) && !defined(__APPLE__)
      Window root, child;
      int x, y, wx, wy;
      unsigned int mask;

      // We also don't get sensible coordinates on zaphod setups
      if (XQueryPointer(fl_display, fl_xid(this), &root, &child,
                        &x, &y, &wx, &wy, &mask) &&
          (root != XRootWindow(fl_display, fl_screen))) {
        ungrabPointer();
      }
#endif
    }
    if (fullscreen_active()) {
      // calculate width of "edge" regions
      edge_scroll_size_x = w() / EDGE_SCROLL_SIZE;
      edge_scroll_size_y = h() / EDGE_SCROLL_SIZE;
      // if cursor is near the edge of the window, scroll
      if (((viewport->x() < 0) && (Fl::event_x() < edge_scroll_size_x)) ||
          ((viewport->x() + viewport->w() >= w()) && (Fl::event_x() >= w() - edge_scroll_size_x)) ||
          ((viewport->y() < 0) && (Fl::event_y() < edge_scroll_size_y)) ||
          ((viewport->y() + viewport->h() >= h()) && (Fl::event_y() >= h() - edge_scroll_size_y))) {
        if (!Fl::has_timeout(handleEdgeScroll, this))
          Fl::add_timeout(EDGE_SCROLL_SECONDS_PER_FRAME, handleEdgeScroll, this);
      }
    }
    // Continue processing so that the viewport also gets mouse events
    break;
  }

  return Fl_Window::handle(event);
}


int DesktopWindow::fltkDispatch(int event, Fl_Window *win, void *)
{
  // FLTK keeps spamming bogus FL_MOVE events if _any_ X event is
  // received with the mouse pointer outside our windows
  // https://github.com/fltk/fltk/issues/76
  if ((event == FL_MOVE) && (win == nullptr))
    return 0;

#if !defined(WIN32) && !defined(__APPLE__)
  // FLTK passes through the fake grab focus events that can cause us
  // to end up in an infinite loop
  // https://github.com/fltk/fltk/issues/295
  if ((event == FL_FOCUS) || (event == FL_UNFOCUS)) {
    const XFocusChangeEvent* xfocus = &fl_xevent->xfocus;
    if ((xfocus->mode == NotifyGrab) || (xfocus->mode == NotifyUngrab))
      return 0;
  }
#endif

  DesktopWindow *dw = dynamic_cast<DesktopWindow*>(win);

  if (dw) {
    switch (event) {
    // This is hackish and the result of the dodgy focus handling in FLTK.
    // The basic problem is that FLTK's view of focus and the system's tend
    // to differ, and as a result we do not see all the FL_FOCUS events we
    // need. Fortunately we can grab them here...
    case FL_FOCUS:
    case FL_UNFOCUS:
      Fl::add_idle(checkFocus, dw);
      // We will not see the release of a toolbar click if focus is
      // lost while the button is held
      if ((event == FL_UNFOCUS) && (dw->toolbarPressed >= 0)) {
        dw->toolbarPressed = -1;
        dw->renderToolbar();
        dw->damage(FL_DAMAGE_USER1);
      }
      break;

    case FL_SHOW:
      // In this particular place, FL_SHOW means an actual MapNotify,
      // which means we can continue enabling initial fullscreen.
      if (dw->delayedFullscreen) {
        // Hack: Fullscreen requests may be ignored, so we need a
        // timeout for when we should stop waiting. We also really need
        // to wait for the resize, which can come after the fullscreen
        // event.
        Fl::add_timeout(0.5, handleFullscreenTimeout, dw);
        dw->fullscreen_on();
      }
      break;

    case FL_RELEASE:
      // We usually fail to grab the mouse if a mouse button was
      // pressed when we gained focus (e.g. clicking on our window),
      // so we may need to try again when the button is released.
      // (We do it here rather than handle() because a window does not
      // see FL_RELEASE events if a child widget grabs it first)
      if (dw->keyboardGrabbed && !dw->mouseGrabbed)
        dw->grabPointer();
      break;
    }
  }

  return 0;
}

int DesktopWindow::fltkHandle(int event)
{
  switch (event) {
  case FL_SCREEN_CONFIGURATION_CHANGED:
    // Screens removed or added. Recreate fullscreen window if
    // necessary. On Windows, adding a second screen only works
    // reliable if we are using a timer. Otherwise, the window will
    // not be resized to cover the new screen. A timer makes sense
    // also on other systems, to make sure that whatever desktop
    // environment has a chance to deal with things before we do.
    Fl::remove_timeout(reconfigureFullscreen);
    Fl::add_timeout(0.5, reconfigureFullscreen);
  }

  return 0;
}

void DesktopWindow::fullscreen_on()
{
  bool allMonitors = fullScreenMode == "all";
  bool selectedMonitors = fullScreenMode == "selected";
  int top, bottom, left, right;


  if (not selectedMonitors and not allMonitors) {
    top = bottom = left = right = Fl::screen_num(x(), y(), w(), h());
  } else {
    int top_y, bottom_y, left_x, right_x;

    int sx, sy, sw, sh;

    std::set<int> monitors;

    if (selectedMonitors and not allMonitors) {
      std::set<int> selected = fullScreenSelectedMonitors.getMonitors();
      monitors.insert(selected.begin(), selected.end());
    } else {
      for (int idx = 0; idx < Fl::screen_count(); idx++)
        monitors.insert(idx);
    }

    // If no monitors were found in the selected monitors case, we want
    // to explicitly use the window's current monitor.
    if (monitors.size() == 0) {
      monitors.insert(Fl::screen_num(x(), y(), w(), h()));
    }

    // If there are monitors selected, calculate the dimensions
    // of the frame buffer, expressed in the monitor indices that
    // limits it.
    std::set<int>::iterator it = monitors.begin();

    // Get first monitor dimensions.
    Fl::screen_xywh(sx, sy, sw, sh, *it);
    top = bottom = left = right = *it;
    top_y = sy;
    bottom_y = sy + sh;
    left_x = sx;
    right_x = sx + sw;

    // Keep going through the rest of the monitors.
    for (; it != monitors.end(); it++) {
      Fl::screen_xywh(sx, sy, sw, sh, *it);

      if (sy < top_y) {
        top = *it;
        top_y = sy;
      }

      if ((sy + sh) > bottom_y) {
        bottom = *it;
        bottom_y = sy + sh;
      }

      if (sx < left_x) {
        left = *it;
        left_x = sx;
      }

      if ((sx + sw) > right_x) {
        right = *it;
        right_x = sx + sw;
      }
    }

  }

  fullscreen_screens(top, bottom, left, right);

  if (!fullscreen_active())
    fullscreen();
}

void DesktopWindow::fullscreen_off()
{

  Fl_Window::fullscreen_off();
}

double DesktopWindow::uiScale()
{
  if (shown())
    return dpi_window_scale(this);
  return dpi_system_scale();
}

int DesktopWindow::fbToUnits(int v, double scale)
{
  // Round up so that the whole framebuffer fits, but ignore tiny
  // floating point errors
  return (int)ceil(v / scale - 0.001);
}

int DesktopWindow::scaled(int v)
{
  return (int)lround(v * uiScale());
}

bool DesktopWindow::hasFocus()
{
  Fl_Widget* focus;

  focus = Fl::grab();
  if (!focus)
    focus = Fl::focus();

  if (!focus)
    return false;

  return focus->window() == this;
}

void DesktopWindow::checkFocus(void *data)
{
  Fl::remove_idle(checkFocus, data);

  DesktopWindow *dw = (DesktopWindow*)data;
  // Focus might not stay with us just because we have grabbed the
  // keyboard. E.g. we might have sub windows, or the user clicked on
  // another application. Make sure we update our grabs with the focus
  // changes.
  if (!dw->hasFocus()) {
    // If the grab is active when we lose focus, the user likely wants
    // the grab to remain once we regain focus
    if (dw->keyboardGrabbed)
      dw->regrabOnFocus = true;
    dw->ungrabKeyboard();
  } else {
    if (dw->regrabOnFocus ||
        (fullscreenSystemKeys && dw->fullscreen_active()))
      dw->grabKeyboard();
    dw->regrabOnFocus = false;
  }
}

void DesktopWindow::grabKeyboard()
{
  unsigned modifierMask;

  // Grabbing the keyboard is fairly safe as FLTK reroutes events to the
  // correct widget regardless of which low level window got the system
  // event.

  // FIXME: Push this stuff into FLTK.

  if (keyboardGrabbed)
    return;

  if (!hasFocus())
    return;

#if defined(WIN32)
  int ret;
  
  ret = win32_enable_lowlevel_keyboard(fl_xid(this));
  if (ret != 0) {
    vlog.error(_("Failure grabbing control of the keyboard"));
    addOverlayError(_("Failure grabbing control of the keyboard"));
    return;
  }
#elif defined(__APPLE__)
  bool ret;

  ret = cocoa_tap_keyboard();
  if (!ret) {
    vlog.error(_("Failure grabbing control of the keyboard"));
    addOverlayError(_("Failure grabbing control of the keyboard"));
    return;
  }
#else
  int ret;

  ret = XGrabKeyboard(fl_display, fl_xid(this), True,
                      GrabModeAsync, GrabModeAsync, CurrentTime);
  if (ret) {
    if (ret == AlreadyGrabbed) {
      // It seems like we can race with the WM in some cases, e.g. when
      // the WM holds the keyboard as part of handling Alt+Tab.
      // Repeat the request a few times and see if we get it...
      for (int attempt = 0; attempt < 5; attempt++) {
        usleep(100000);
        // Also throttle based on how busy the X server is
        XSync(fl_display, False);
        ret = XGrabKeyboard(fl_display, fl_xid(this), True,
                            GrabModeAsync, GrabModeAsync, CurrentTime);
        if (ret != AlreadyGrabbed)
          break;
      }
    }

    if (ret) {
      vlog.error(_("Failure grabbing control of the keyboard"));
      addOverlayError(_("Failure grabbing control of the keyboard"));
      return;
    }
  }
#endif

  keyboardGrabbed = true;

  if (contains(Fl::belowmouse()))
    grabPointer();

  updateCaption();

  modifierMask = 0;
  for (core::EnumListEntry key : shortcutModifiers)
    modifierMask |= ShortcutHandler::parseModifier(key.getValueStr().c_str());

  if (modifierMask)
    addOverlayTip(_("Press %s to release keyboard control from the session"),
                  ShortcutHandler::modifierPrefix(modifierMask, true));
}


void DesktopWindow::ungrabKeyboard()
{
  keyboardGrabbed = false;

  ungrabPointer();

  updateCaption();

#if defined(WIN32)
  win32_disable_lowlevel_keyboard(fl_xid(this));
#elif defined(__APPLE__)
  cocoa_untap_keyboard();
#else
  // FLTK has a grab so lets not mess with it
  if (Fl::grab())
    return;

  XUngrabKeyboard(fl_display, CurrentTime);
#endif
}


void DesktopWindow::grabPointer()
{
#if !defined(WIN32) && !defined(__APPLE__)
  // We also need to grab the pointer as some WMs like to grab buttons
  // combined with modifies (e.g. Alt+Button0 in metacity).

  // Having a button pressed prevents us from grabbing, we make
  // a new attempt in fltkHandle()
  if (!x11_grab_pointer(fl_xid(this)))
    return;
#endif

  mouseGrabbed = true;
}


void DesktopWindow::ungrabPointer()
{
  mouseGrabbed = false;

#if !defined(WIN32) && !defined(__APPLE__)
  x11_ungrab_pointer(fl_xid(this));
#endif
}


#define _NET_WM_STATE_ADD           1  /* add/set property */
void DesktopWindow::maximizeWindow()
{
#if defined(WIN32)
  // We cannot use ShowWindow() in full screen mode as it will
  // resize things implicitly. Fortunately modifying the style
  // directly results in a maximized state once we leave full screen.
  if (fullscreen_active()) {
    WINDOWINFO wi;
    wi.cbSize = sizeof(WINDOWINFO);
    GetWindowInfo(fl_xid(this), &wi);
    SetWindowLongPtr(fl_xid(this), GWL_STYLE, wi.dwStyle | WS_MAXIMIZE);
  } else
    ShowWindow(fl_xid(this), SW_MAXIMIZE);
#elif defined(__APPLE__)
  if (fullscreen_active())
    return;
  cocoa_win_zoom(this);
#else
  // X11
  fl_open_display();
  Atom net_wm_state = XInternAtom (fl_display, "_NET_WM_STATE", 0);
  Atom net_wm_state_maximized_vert = XInternAtom (fl_display, "_NET_WM_STATE_MAXIMIZED_VERT", 0);
  Atom net_wm_state_maximized_horz = XInternAtom (fl_display, "_NET_WM_STATE_MAXIMIZED_HORZ", 0);

  XEvent e;
  e.xany.type = ClientMessage;
  e.xany.window = fl_xid(this);
  e.xclient.message_type = net_wm_state;
  e.xclient.format = 32;
  e.xclient.data.l[0] = _NET_WM_STATE_ADD;
  e.xclient.data.l[1] = net_wm_state_maximized_vert;
  e.xclient.data.l[2] = net_wm_state_maximized_horz;
  e.xclient.data.l[3] = 0;
  e.xclient.data.l[4] = 0;
  XSendEvent(fl_display, RootWindow(fl_display, fl_screen), 0, SubstructureNotifyMask | SubstructureRedirectMask, &e);
#endif
}


void DesktopWindow::handleResizeTimeout(void *data)
{
  DesktopWindow *self = (DesktopWindow *)data;

  assert(self);

  self->remoteResize();
}


void DesktopWindow::reconfigureFullscreen(void* /*data*/)
{
  std::set<DesktopWindow *>::iterator iter;

  for (iter = instances.begin(); iter != instances.end(); ++iter) {
    if ((*iter)->fullscreen_active())
      (*iter)->fullscreen_on();
  }
}


void DesktopWindow::remoteResize()
{
  int width, height;
  rfb::ScreenSet layout;
  rfb::ScreenSet::const_iterator iter;


  if (viewOnly)
    return;

  if (!::remoteResize)
    return;
  if (!cc->server.supportsSetDesktopSize)
    return;

  // Don't pester the server with a resize until we have our final size
  if (delayedFullscreen)
    return;

  // Rate limit to one pending resize at a time
  if (pendingRemoteResize)
    return;

  // And no more than once every 100ms
  if (core::msSince(&lastResize) < 100) {
    Fl::remove_timeout(handleResizeTimeout, this);
    Fl::add_timeout((100.0 - core::msSince(&lastResize)) / 1000.0,
                    handleResizeTimeout, this);
    return;
  }

  // The server wants physical pixels
  double ps = uiScale();
  int pw = (int)lround(w() * ps);
  int ph = (int)lround(h() * ps);

  width = pw;
  height = ph;

  if (!sentDesktopSize && (strcmp(desktopSize, "") != 0)) {
    // An explicit size has been requested

    if (sscanf(desktopSize, "%dx%d", &width, &height) != 2)
      return;

    sentDesktopSize = true;
  }

  if (!fullscreen_active() || (width > pw) || (height > ph)) {
    // In windowed mode (or the framebuffer is so large that we need
    // to scroll) we just report a single virtual screen that covers
    // the entire framebuffer.

    layout = cc->server.screenLayout();

    // Not sure why we have no screens, but adding a new one should be
    // safe as there is nothing to conflict with...
    if (layout.num_screens() == 0)
      layout.add_screen(rfb::Screen());
    else if (layout.num_screens() != 1) {
      // More than one screen. Remove all but the first (which we
      // assume is the "primary").

      while (true) {
        iter = layout.begin();
        ++iter;

        if (iter == layout.end())
          break;

        layout.remove_screen(iter->id);
      }
    }

    // Resize the remaining single screen to the complete framebuffer
    layout.begin()->dimensions.tl.x = 0;
    layout.begin()->dimensions.tl.y = 0;
    layout.begin()->dimensions.br.x = width;
    layout.begin()->dimensions.br.y = height;
  } else {
    uint32_t id;
    int sx, sy, sw, sh;
    core::Rect viewport_rect, screen_rect;

    // In full screen we report all screens that are fully covered.

    viewport_rect.setXYWH((int)lround(x() * ps) + (pw - width)/2,
                          (int)lround(y() * ps) + (ph - height)/2,
                          width, height);

    // If we can find a matching screen in the existing set, we use
    // that, otherwise we create a brand new screen.
    //
    // FIXME: We should really track screens better so we can handle
    //        a resized one.
    //
    for (int idx = 0;idx < Fl::screen_count();idx++) {
      Fl::screen_xywh(sx, sy, sw, sh, idx);

      // FLTK units to physical pixels
      sx = (int)lround(sx * ps);
      sy = (int)lround(sy * ps);
      sw = (int)lround(sw * ps);
      sh = (int)lround(sh * ps);

      // Check that the screen is fully inside the framebuffer
      screen_rect.setXYWH(sx, sy, sw, sh);
      if (!screen_rect.enclosed_by(viewport_rect))
        continue;

      // Adjust the coordinates so they are relative to our viewport
      sx -= viewport_rect.tl.x;
      sy -= viewport_rect.tl.y;

      // Look for perfectly matching existing screen that is not yet present in
      // in the screen layout...
      for (iter = cc->server.screenLayout().begin();
           iter != cc->server.screenLayout().end(); ++iter) {
        if ((iter->dimensions.tl.x == sx) &&
            (iter->dimensions.tl.y == sy) &&
            (iter->dimensions.width() == sw) &&
            (iter->dimensions.height() == sh) &&
            (std::find(layout.begin(), layout.end(), *iter) == layout.end()))
          break;
      }

      // Found it?
      if (iter != cc->server.screenLayout().end()) {
        layout.add_screen(*iter);
        continue;
      }

      // Need to add a new one, which means we need to find an unused id
      while (true) {
        id = rand();
        for (iter = cc->server.screenLayout().begin();
             iter != cc->server.screenLayout().end(); ++iter) {
          if (iter->id == id)
            break;
        }

        if (iter == cc->server.screenLayout().end())
          break;
      }

      layout.add_screen(rfb::Screen(id, sx, sy, sw, sh, 0));
    }

    // If the viewport doesn't match a physical screen, then we might
    // end up with no screens in the layout. Add a fake one...
    if (layout.num_screens() == 0)
      layout.add_screen(rfb::Screen(0, 0, 0, width, height, 0));
  }

  // Do we actually change anything?
  if ((width == cc->server.width()) &&
      (height == cc->server.height()) &&
      (layout == cc->server.screenLayout()))
    return;

  vlog.debug("Requesting framebuffer resize from %dx%d to %dx%d",
             cc->server.width(), cc->server.height(), width, height);

  char buffer[2048];
  layout.print(buffer, sizeof(buffer));
  if (!layout.validate(width, height)) {
    vlog.error(_("Invalid screen layout computed for resize request!"));
    vlog.error("%s", buffer);
    return;
  } else {
    vlog.debug("%s", buffer);
  }

  pendingRemoteResize = true;
  gettimeofday(&lastResize, nullptr);
  cc->writer()->writeSetDesktopSize(width, height, layout);
}


void DesktopWindow::repositionWidgets()
{
  int new_x, new_y;
  int new_w, new_h;

  // Viewport size (the framebuffer is in physical pixels)

  double ps = uiScale();

  new_w = fbToUnits(viewport->fbWidth(), ps);
  new_h = fbToUnits(viewport->fbHeight(), ps);

#ifdef HAVE_SCALING
  if (scaleToWindow &&
      (viewport->fbWidth() > 0) && (viewport->fbHeight() > 0)) {
    double s;

    // Fit the whole remote desktop inside the window, keeping the
    // aspect ratio (letterboxing the rest)
    s = std::min(w() * ps / viewport->fbWidth(),
                 h() * ps / viewport->fbHeight());
    // Snap to 1:1 if we're close enough, as scaling would only blur
    // things (the slightly larger window just gets a border)
    if ((s > 1.0) && (s < 1.002))
      s = 1.0;
    if (s != 1.0) {
      new_w = std::max(1, (int)lround(viewport->fbWidth() * s / ps));
      new_h = std::max(1, (int)lround(viewport->fbHeight() * s / ps));
    }
  }
#endif

  if ((new_w != viewport->w()) || (new_h != viewport->h())) {
    viewport->size(new_w, new_h);
    damage(FL_DAMAGE_ALL);
  }

  // Viewport position

  new_x = viewport->x();
  new_y = viewport->y();

  if (w() > viewport->w())
    new_x = (w() - viewport->w()) / 2;
  else {
    if (viewport->x() > 0)
      new_x = 0;
    else if (w() > (viewport->x() + viewport->w()))
      new_x = w() - viewport->w();
  }

  // Same thing for y axis
  if (h() > viewport->h())
    new_y = (h() - viewport->h()) / 2;
  else {
    if (viewport->y() > 0)
      new_y = 0;
    else if (h() > (viewport->y() + viewport->h()))
      new_y = h() - viewport->h();
  }

  if ((new_x != viewport->x()) || (new_y != viewport->y())) {
    viewport->position(new_x, new_y);
    damage(FL_DAMAGE_SCROLL);
  }

  int sbsize = Fl::scrollbar_size();

  // Scrollbars visbility

  if (fullscreen_active()) {
    hscroll->hide();
    vscroll->hide();
  } else {
    // Decide whether to show a scrollbar by checking if the window
    // size (possibly minus scrollbar_size) is less than the viewport
    // (remote framebuffer) size.
    //
    // We decide whether to subtract scrollbar_size on an axis by
    // checking if the other axis *definitely* needs a scrollbar.  You
    // might be tempted to think that this becomes a weird recursive
    // problem, but it isn't: If the window size is less than the
    // viewport size (without subtracting the scrollbar_size), then
    // that axis *definitely* needs a scrollbar; if the check changes
    // when we subtract scrollbar_size, then that axis only *maybe*
    // needs a scrollbar.  If both axes only "maybe" need a scrollbar,
    // then neither does; so we don't need to recurse on the "maybe"
    // cases.

    if (w() - (h() < viewport->h() ? sbsize : 0) < viewport->w())
      hscroll->show();
    else
      hscroll->hide();

    if (h() - (w() < viewport->w() ? sbsize : 0) < viewport->h())
      vscroll->show();
    else
      vscroll->hide();
  }

  // Scrollbars positions

  hscroll->resize(0, h() - sbsize,
                  w() - (vscroll->visible() ? sbsize : 0),
                  sbsize);
  vscroll->resize(w() - sbsize, 0,
                  sbsize,
                  h() - (hscroll->visible() ? sbsize : 0));

  // Scrollbars range

  hscroll->value(-viewport->x(),
                 w() - (vscroll->visible() ? vscroll->w() : 0),
                 0, viewport->w());
  vscroll->value(-viewport->y(),
                 h() - (hscroll->visible() ? hscroll->h() : 0),
                 0, viewport->h());
  hscroll->value(hscroll->clamp(hscroll->value()));
  vscroll->value(vscroll->clamp(vscroll->value()));
}

void DesktopWindow::handleClose(Fl_Widget* /*wnd*/, void* /*data*/)
{
  disconnect();
}


void DesktopWindow::handleOptions(void *data)
{
  DesktopWindow *self = (DesktopWindow*)data;

  // Call fullscreen_on even if active since it handles
  // fullScreenMode
  if (fullScreen)
    self->fullscreen_on();
  else if (!fullScreen && self->fullscreen_active())
    self->fullscreen_off();

  self->updateScaling();
}

void DesktopWindow::handleFullscreenTimeout(void *data)
{
  DesktopWindow *self = (DesktopWindow *)data;

  assert(self);

  self->delayedFullscreen = false;
  self->remoteResize();
}

void DesktopWindow::scrollTo(int x, int y)
{
  x = hscroll->clamp(x);
  y = vscroll->clamp(y);

  hscroll->value(x);
  vscroll->value(y);

  // Scrollbar position results in inverse movement of
  // the viewport widget
  x = -x;
  y = -y;

  if ((viewport->x() == x) && (viewport->y() == y))
    return;

  viewport->position(x, y);
  damage(FL_DAMAGE_SCROLL);
}

void DesktopWindow::handleScroll(Fl_Widget* /*widget*/, void *data)
{
  DesktopWindow *self = (DesktopWindow *)data;

  self->scrollTo(self->hscroll->value(), self->vscroll->value());
}

void DesktopWindow::handleEdgeScroll(void *data)
{
  DesktopWindow *self = (DesktopWindow *)data;

  int mx, my;
  int dx, dy;

  assert(self);

  if (!self->fullscreen_active())
    return;

  mx = Fl::event_x();
  my = Fl::event_y();

  dx = dy = 0;

  // Clamp mouse position in case it is outside the window
  if (mx < 0)
    mx = 0;
  if (mx > self->w())
    mx = self->w();
  if (my < 0)
    my = 0;
  if (my > self->h())
    my = self->h();

  if ((self->viewport->x() < 0) && (mx < edge_scroll_size_x))
    dx = EDGE_SCROLL_SPEED -
         EDGE_SCROLL_SPEED * mx / edge_scroll_size_x;
  if ((self->viewport->x() + self->viewport->w() >= self->w()) &&
      (mx >= self->w() - edge_scroll_size_x))
    dx = EDGE_SCROLL_SPEED * (self->w() - mx) / edge_scroll_size_x -
         EDGE_SCROLL_SPEED - 1;
  if ((self->viewport->y() < 0) && (my < edge_scroll_size_y))
    dy = EDGE_SCROLL_SPEED -
         EDGE_SCROLL_SPEED * my / edge_scroll_size_y;
  if ((self->viewport->y() + self->viewport->h() >= self->h()) &&
      (my >= self->h() - edge_scroll_size_y))
    dy = EDGE_SCROLL_SPEED * (self->h() - my) / edge_scroll_size_y -
         EDGE_SCROLL_SPEED - 1;

  if ((dx == 0) && (dy == 0))
    return;

  self->scrollTo(self->hscroll->value() - dx, self->vscroll->value() - dy);

  Fl::repeat_timeout(EDGE_SCROLL_SECONDS_PER_FRAME, handleEdgeScroll, data);
}

void DesktopWindow::handleStatsTimeout(void *data)
{
  DesktopWindow *self = (DesktopWindow*)data;

  const size_t statsCount = sizeof(self->stats)/sizeof(self->stats[0]);

  unsigned updates, pixels, pos;
  unsigned elapsed;

  const unsigned statsWidth = 200;
  const unsigned statsHeight = 100;
  const unsigned graphWidth = statsWidth - 10;
  const unsigned graphHeight = statsHeight - 25;

  Fl_Image_Surface *surface;
  Fl_RGB_Image *image;

  unsigned maxUPS, maxPPS, maxBPS;
  size_t i;

  char buffer[256];

  updates = self->cc->getUpdateCount();
  pixels = self->cc->getPixelCount();
  pos = self->cc->getPosition();
  elapsed = core::msSince(&self->statsLastTime);
  if (elapsed < 1)
    elapsed = 1;

  memmove(&self->stats[0], &self->stats[1], sizeof(self->stats[0])*(statsCount-1));

  self->stats[statsCount-1].ups = (updates - self->statsLastUpdates) * 1000 / elapsed;
  self->stats[statsCount-1].pps = (pixels - self->statsLastPixels) * 1000 / elapsed;
  self->stats[statsCount-1].bps = (pos - self->statsLastPosition) * 1000 / elapsed;

  gettimeofday(&self->statsLastTime, nullptr);
  self->statsLastUpdates = updates;
  self->statsLastPixels = pixels;
  self->statsLastPosition = pos;

#if !defined(WIN32) && !defined(__APPLE__)
  // FLTK < 1.3.5 crashes if fl_gc is unset
  if (!fl_gc)
    fl_gc = XDefaultGC(fl_display, 0);
#endif

  surface = new Fl_Image_Surface(statsWidth, statsHeight);
  surface->set_current();

  fl_rectf(0, 0, statsWidth, statsHeight, FL_BLACK);

  fl_rect(5, 5, graphWidth, graphHeight, FL_WHITE);

  maxUPS = maxPPS = maxBPS = 0;
  for (i = 0;i < statsCount;i++) {
    if (self->stats[i].ups > maxUPS)
      maxUPS = self->stats[i].ups;
    if (self->stats[i].pps > maxPPS)
      maxPPS = self->stats[i].pps;
    if (self->stats[i].bps > maxBPS)
      maxBPS = self->stats[i].bps;
  }

  if (maxUPS != 0) {
    fl_color(FL_GREEN);
    for (i = 0;i < statsCount-1;i++) {
      fl_line(5 + i * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i].ups / maxUPS,
              5 + (i+1) * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i+1].ups / maxUPS);
    }
  }

  if (maxPPS != 0) {
    fl_color(FL_YELLOW);
    for (i = 0;i < statsCount-1;i++) {
      fl_line(5 + i * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i].pps / maxPPS,
              5 + (i+1) * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i+1].pps / maxPPS);
    }
  }

  if (maxBPS != 0) {
    fl_color(FL_RED);
    for (i = 0;i < statsCount-1;i++) {
      fl_line(5 + i * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i].bps / maxBPS,
              5 + (i+1) * graphWidth / statsCount,
              5 + graphHeight - graphHeight * self->stats[i+1].bps / maxBPS);
    }
  }

  fl_font(FL_HELVETICA, 10);

  fl_color(FL_GREEN);
  snprintf(buffer, sizeof(buffer), "%u upd/s", self->stats[statsCount-1].ups);
  fl_draw(buffer, 5, statsHeight - 5);

  fl_color(FL_YELLOW);
  fl_draw(core::siPrefix(self->stats[statsCount-1].pps, "pix/s").c_str(),
          5 + (statsWidth-10)/3, statsHeight - 5);

  fl_color(FL_RED);
  fl_draw(core::siPrefix(self->stats[statsCount-1].bps * 8, "bps").c_str(),
          5 + (statsWidth-10)*2/3, statsHeight - 5);

  image = surface->image();
  delete surface;

  Fl_Display_Device::display_device()->set_current();

  delete self->statsGraph;
  self->statsGraph = new Surface(image);
  delete image;

  self->damage(FL_DAMAGE_CHILD, self->w() - statsWidth - 30,
               self->h() - statsHeight - 30,
               statsWidth, statsHeight);

  Fl::repeat_timeout(0.5, handleStatsTimeout, data);
}


/* Floating session toolbar */

enum { TB_NAME = -1, TB_FULLSCREEN, TB_SCALE, TB_OPTIONS, TB_MORE, TB_INFO,
       TB_DISCONNECT };

static const int TB_HEIGHT = 40;
static const int TB_PAD_X = 14;
static const int TB_GAP = 2;
static const int TB_RADIUS = 12;
static const int TB_TOP = 8;
static const Fl_Fontsize TB_FONTSIZE = 14;

// Anti-aliased coverage of a rounded rectangle at pixel (x, y)
static double rounded_coverage(int x, int y, int rx, int ry, int rw,
                               int rh, int r)
{
  double cx, cy, dx, dy, d;

  if ((x < rx) || (y < ry) || (x >= rx + rw) || (y >= ry + rh))
    return 0.0;

  if (r > rh / 2)
    r = rh / 2;

  cx = x + 0.5;
  cy = y + 0.5;

  if (cx < rx + r)
    dx = rx + r - cx;
  else if (cx > rx + rw - r)
    dx = cx - (rx + rw - r);
  else
    return 1.0;

  if (cy < ry + r)
    dy = ry + r - cy;
  else if (cy > ry + rh - r)
    dy = cy - (ry + rh - r);
  else
    return 1.0;

  d = sqrt(dx*dx + dy*dy);
  if (d <= r - 0.5)
    return 1.0;
  if (d >= r + 0.5)
    return 0.0;
  return r + 0.5 - d;
}

static void blend_pixel(unsigned char* p, unsigned char r,
                        unsigned char g, unsigned char b, double a)
{
  // p is straight (non-premultiplied) RGBA
  double pa, na;

  if (a <= 0.0)
    return;

  pa = p[3] / 255.0;
  na = a + pa * (1.0 - a);
  if (na <= 0.0)
    return;

  p[0] = (unsigned char)((r * a + p[0] * pa * (1.0 - a)) / na + 0.5);
  p[1] = (unsigned char)((g * a + p[1] * pa * (1.0 - a)) / na + 0.5);
  p[2] = (unsigned char)((b * a + p[2] * pa * (1.0 - a)) / na + 0.5);
  p[3] = (unsigned char)(na * 255.0 + 0.5);
}

void DesktopWindow::renderToolbar()
{
  int W, H, x;
  Fl_Image_Surface *surface;
  Fl_RGB_Image *mask, *image;
  unsigned char *buffer;
  unsigned char ar, ag, ab;
  std::string name;
  const int tbHeight = scaled(TB_HEIGHT);
  const int tbPadX = scaled(TB_PAD_X);
  const int tbGap = scaled(TB_GAP);
  const int tbRadius = scaled(TB_RADIUS);
  const Fl_Fontsize tbFontSize = scaled(TB_FONTSIZE);
  const int s1 = scaled(1), s3 = scaled(3), s4 = scaled(4);
  const int s5 = scaled(5), s7 = scaled(7), s8 = scaled(8);
  const int s10 = scaled(10), s11 = scaled(11), s16 = scaled(16);

  toolbarItems.clear();

  name = cc->server.name();
  if (name.size() > 32) {
    size_t len = 30;
    // Don't cut a UTF-8 sequence in half
    while ((len > 0) && ((name[len] & 0xc0) == 0x80))
      len--;
    name = name.substr(0, len) + "...";
  }

  toolbarItems.push_back({TB_NAME, name, 0, 0, false});
  toolbarItems.push_back({TB_FULLSCREEN,
                          fullscreen_active() ? _("Exit full screen") :
                                                _("Full screen"),
                          0, 0, false});
#ifdef HAVE_SCALING
  toolbarItems.push_back({TB_SCALE, _("Fit to window"), 0, 0,
                          (bool)scaleToWindow});
#endif
  toolbarItems.push_back({TB_OPTIONS, _("Options"), 0, 0, false});
  toolbarItems.push_back({TB_MORE, _("More"), 0, 0, false});
  toolbarItems.push_back({TB_INFO, _("Info"), 0, 0, false});
  toolbarItems.push_back({TB_DISCONNECT, _("Disconnect"), 0, 0, false});

  // Layout

  fl_font(FL_HELVETICA, tbFontSize);
  x = scaled(6);
  for (ToolbarItem& item : toolbarItems) {
    int tw, th;

    tw = th = 0;
    fl_measure(item.label.c_str(), tw, th, 0);
    item.x = x;
    item.w = tw + tbPadX * 2;
    x += item.w + tbGap;
    // Extra room for the separator after the name
    if (item.id == TB_NAME)
      x += scaled(8);
  }
  W = x - tbGap + scaled(6);
  H = tbHeight;

  // Text mask

#if !defined(WIN32) && !defined(__APPLE__)
  if (!fl_gc)
    fl_gc = XDefaultGC(fl_display, 0);
#endif

  surface = new Fl_Image_Surface(W, H);
  surface->set_current();
  fl_rectf(0, 0, W, H, 0, 0, 0);
  fl_font(FL_HELVETICA, tbFontSize);
  fl_color(FL_WHITE);
  for (const ToolbarItem& item : toolbarItems)
    fl_draw(item.label.c_str(), item.x, 0, item.w, H, FL_ALIGN_CENTER);
  mask = surface->image();
  delete surface;
  Fl_Display_Device::display_device()->set_current();

  Fl::get_color(FL_SELECTION_COLOR, ar, ag, ab);

  // Compose the bar

  buffer = new unsigned char[W * H * 4];
  memset(buffer, 0, W * H * 4);

  const unsigned char* m = (const unsigned char*)mask->data()[0];
  const int mld = mask->ld() ? mask->ld() : mask->w() * mask->d();

  for (int py = 0; py < H; py++) {
    for (int px = 0; px < W; px++) {
      unsigned char* p = buffer + (py * W + px) * 4;
      double cov, inner;

      // Background pill with a faint outline
      cov = rounded_coverage(px, py, 0, 0, W, H, tbRadius);
      if (cov <= 0.0)
        continue;
      blend_pixel(p, 70, 70, 70, cov * 0.95);
      inner = rounded_coverage(px, py, 1, 1, W - 2, H - 2, tbRadius - 1);
      blend_pixel(p, 32, 32, 32, inner * 0.95);

      for (size_t n = 0; n < toolbarItems.size(); n++) {
        const ToolbarItem& item = toolbarItems[n];
        double c;

        // Separator after the name
        if ((item.id == TB_NAME) && (px == item.x + item.w + s4) &&
            (py >= s11) && (py < H - s11))
          blend_pixel(p, 90, 90, 90, 1.0);

        if (item.id == TB_NAME)
          continue;

        // Hover / pressed highlight
        if (((int)n == toolbarHover) || ((int)n == toolbarPressed)) {
          c = rounded_coverage(px, py, item.x, s5, item.w,
                               H - s10, s7);
          if (item.id == TB_DISCONNECT)
            blend_pixel(p, 196, 43, 28, c);
          else
            blend_pixel(p, 255, 255, 255,
                        c * (((int)n == toolbarPressed) ? 0.08 : 0.12));
        }

        // Accent marker under toggled entries
        if (item.toggled) {
          c = rounded_coverage(px, py, item.x + item.w/2 - s8,
                               H - s8, s16, s3, s1);
          blend_pixel(p, ar, ag, ab, c);
        }
      }

      // Text
      {
        double t;
        unsigned char tc;

        t = m[py * mld + px * mask->d()] / 255.0;
        if (t <= 0.0)
          continue;

        tc = 255;
        if ((px >= toolbarItems[0].x) &&
            (px < toolbarItems[0].x + toolbarItems[0].w))
          tc = 170;
        blend_pixel(p, tc, tc, tc, t * cov);
      }
    }
  }

  delete mask;

  image = new Fl_RGB_Image(buffer, W, H, 4);
  delete toolbarSurface;
  toolbarSurface = new Surface(image);
  delete image;
  delete [] buffer;
}

void DesktopWindow::toolbarRect(int &tx, int &ty, int &tw, int &th)
{
  if (!toolbarSurface) {
    tx = ty = tw = th = 0;
    return;
  }

  tw = toolbarSurface->width();
  th = toolbarSurface->height();
  tx = (int)lround((w() - (vscroll->visible() ? vscroll->w() : 0)) *
                   uiScale() - tw) / 2;
  ty = scaled(TB_TOP);
}

int DesktopWindow::toolbarItemAt(int ex, int ey)
{
  int tx, ty, tw, th;

  toolbarRect(tx, ty, tw, th);
  if ((ex < tx) || (ey < ty) || (ex >= tx + tw) || (ey >= ty + th))
    return -2;

  for (size_t n = 0; n < toolbarItems.size(); n++) {
    if (toolbarItems[n].id == TB_NAME)
      continue;
    if ((ex >= tx + toolbarItems[n].x) &&
        (ex < tx + toolbarItems[n].x + toolbarItems[n].w))
      return n;
  }

  return -1;
}

void DesktopWindow::showToolbar(bool show)
{
  Fl::remove_timeout(handleToolbarHide, this);

  if (show == toolbarVisible)
    return;

  toolbarVisible = show;

  if (show) {
    toolbarHover = -2;
    toolbarPressed = -1;
    renderToolbar();
  }

  if (!Fl::has_timeout(handleToolbarAnim, this))
    Fl::add_timeout(0, handleToolbarAnim, this);
}

void DesktopWindow::handleToolbarAnim(void *data)
{
  DesktopWindow *self = (DesktopWindow*)data;
  int target;

  target = self->toolbarVisible ? 255 : 0;

  if (self->toolbarAlpha < target)
    self->toolbarAlpha = std::min(target, self->toolbarAlpha + 40);
  else if (self->toolbarAlpha > target)
    self->toolbarAlpha = std::max(target, self->toolbarAlpha - 30);

  self->damage(FL_DAMAGE_USER1);

  if (self->toolbarAlpha != target)
    Fl::repeat_timeout(1.0/60, handleToolbarAnim, self);
}

void DesktopWindow::handleToolbarHide(void *data)
{
  DesktopWindow *self = (DesktopWindow*)data;

  self->showToolbar(false);
}

void DesktopWindow::toolbarAction(int id)
{
  switch (id) {
  case TB_FULLSCREEN:
    if (fullscreen_active()) {
      fullScreen.setParam(false);
      fullscreen_off();
    } else {
      fullScreen.setParam(true);
      fullscreen_on();
    }
    break;
  case TB_SCALE:
    scaleToWindow.setParam(!scaleToWindow);
    updateScaling();
    break;
  case TB_OPTIONS:
    {
      OptionsDialog::showDialog();
    }
    break;
  case TB_INFO:
    {
      show_info_dialog(_("VNC connection info"), cc->server.name(),
                     _("Connection details"), cc->connectionInfoRows(),
                     nullptr, true);
    }
    break;
  case TB_MORE:
    {
      int tx, ty, tw, th;

      int ox, oy;
      bool found;

      // Open right below the button
      toolbarRect(tx, ty, tw, th);
      found = false;
      ox = oy = 0;
      for (const ToolbarItem& item : toolbarItems) {
        if (item.id != TB_MORE)
          continue;
        ox = tx + item.x - (int)lround(Fl::event_x() * uiScale());
        oy = ty + th + scaled(6) - (int)lround(Fl::event_y() * uiScale());
        found = true;
        break;
      }

      // The menu runs its own event loop, which may rebuild
      // toolbarItems, so nothing of it may be used after this
      if (found)
        viewport->popupContextMenu(true, ox, oy);
    }
    break;
  case TB_DISCONNECT:
    disconnect_to_dialog();
    return;
  }

  // Labels/toggles may have changed
  if (toolbarVisible) {
    renderToolbar();
    damage(FL_DAMAGE_USER1);
  }
}

// Returns -1 if the event should get normal processing, otherwise the
// value handle() should return
int DesktopWindow::handleToolbarEvent(int event)
{
  int ex, ey, item;

  switch (event) {
  case FL_MOVE:
  case FL_DRAG:
  case FL_PUSH:
  case FL_RELEASE:
  case FL_MOUSEWHEEL:
    break;
  case FL_LEAVE:
    if (toolbarVisible && (toolbarPressed < 0) &&
        !Fl::has_timeout(handleToolbarHide, this))
      Fl::add_timeout(1.0, handleToolbarHide, this);
    return -1;
  default:
    return -1;
  }

  // The toolbar is laid out in physical pixels
  ex = (int)lround(Fl::event_x() * uiScale());
  ey = (int)lround(Fl::event_y() * uiScale());

  // Touching the top edge reveals the toolbar
  if ((event == FL_MOVE) && (ey <= scaled(2)) && !toolbarVisible)
    showToolbar(true);

  // A click that started on the toolbar stays with it
  if (toolbarPressed >= 0) {
    if ((event == FL_RELEASE) &&
        (Fl::event_button() == FL_LEFT_MOUSE)) {
      int pressed = toolbarPressed;

      toolbarPressed = -1;
      item = toolbarItemAt(ex, ey);
      renderToolbar();
      damage(FL_DAMAGE_USER1);
      if (item == pressed)
        toolbarAction(toolbarItems[pressed].id);
    }
    return 1;
  }

  // Drags that started in the session belong to the session, even
  // when they pass over the toolbar
  if ((event == FL_DRAG) || (event == FL_RELEASE))
    return -1;

  item = toolbarVisible ? toolbarItemAt(ex, ey) : -2;

  if (item >= -1) {
    // Pointer is over the toolbar
    Fl::remove_timeout(handleToolbarHide, this);

    if (item != toolbarHover) {
      if (toolbarHover == -2)
        cursor(FL_CURSOR_DEFAULT);
      toolbarHover = item;
      renderToolbar();
      damage(FL_DAMAGE_USER1);
    }
    cursor(FL_CURSOR_DEFAULT);

    if ((event == FL_PUSH) && (item >= 0) &&
        (Fl::event_button() == FL_LEFT_MOUSE)) {
      toolbarPressed = item;
      renderToolbar();
      damage(FL_DAMAGE_USER1);
    }

    return 1;
  }

  if (toolbarVisible) {
    if (toolbarHover != -2) {
      // Just left the toolbar
      toolbarHover = -2;
      renderToolbar();
      damage(FL_DAMAGE_USER1);
      viewport->showCursor();
    }

    // Hide once the pointer has moved well away from it
    if ((ey > scaled(TB_TOP + TB_HEIGHT + 40)) &&
        !Fl::has_timeout(handleToolbarHide, this))
      Fl::add_timeout(0.6, handleToolbarHide, this);
  }

  return -1;
}
