/* Copyright 2011 Pierre Ossman <ossman@cendio.se> for Cendio AB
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

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <FL/Fl.H>
#include <FL/fl_ask.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Return_Button.H>
#include <FL/Fl_Pixmap.H>

#include <core/Exception.h>

#include <rfb/CConnection.h>
#include <rfb/Exception.h>
#include <rfb/obfuscate.h>

#include "MessageDialog.h"
#include "fltk/layout.h"
#include "fltk/theme.h"
#include "fltk/util.h"
#include "i18n.h"
#include "parameters.h"
#include "UserDialog.h"

std::string UserDialog::savedUsername;
std::string UserDialog::savedPassword;

static long ret_val = 0;

static void button_cb(Fl_Widget *widget, long val) {
  Fl_Window* win;

  ret_val = val;

  assert(widget != nullptr);
  win = dynamic_cast<Fl_Window*>(widget);
  if (win == nullptr)
    win = widget->window();
  assert(win != nullptr);
  win->hide();
}

UserDialog::UserDialog()
{
}

UserDialog::~UserDialog()
{
}

void UserDialog::resetPassword()
{
  savedUsername.clear();
  savedPassword.clear();
}

void UserDialog::getUserPasswd(bool secure_, std::string* user,
                               std::string* password)
{
  const char *passwordFileName(passwordFile);

  assert(password);
  char *envUsername = getenv("VNC_USERNAME");
  char *envPassword = getenv("VNC_PASSWORD");

  if(user && envUsername && envPassword) {
    *user = envUsername;
    *password = envPassword;
    return;
  }

  if (!user && envPassword) {
    *password = envPassword;
    return;
  }

  if (user && !savedUsername.empty() && !savedPassword.empty()) {
    *user = savedUsername;
    *password = savedPassword;
    return;
  }

  if (!user && !savedPassword.empty()) {
    *password = savedPassword;
    return;
  }

  if (!user && passwordFileName[0]) {
    std::vector<uint8_t> obfPwd(8);
    FILE* fp;

    fp = fopen(passwordFileName, "rb");
    if (!fp)
      throw core::posix_error(_("Opening password file failed"), errno);

    obfPwd.resize(fread(obfPwd.data(), 1, obfPwd.size(), fp));
    fclose(fp);

    *password = rfb::deobfuscate(obfPwd.data(), obfPwd.size());

    return;
  }

  Fl_Window *win;
  Fl_Box *box;
  Fl_Input *username;
  Fl_Secret_Input *passwd;
  Fl_Button *button;
  Fl_Check_Button *keepPasswdCheckbox;
  Fl_Group *footer;

  const int margin = 24;
  const int iconSize = 44;
  const int fieldH = 32;
  const int footerH = 64;

  int x, y, fw;

  win = new Fl_Window(460, 0, _("VNC authentication"));
  win->callback(button_cb, 1);

  // Header: padlock, title and connection security

  box = new Fl_Box(margin, margin + 2, iconSize, iconSize);
  theme_make_symbol(box, "lock");

  x = margin + iconSize + 16;
  fw = win->w() - x - margin;
  y = margin;

  box = new Fl_Box(x, y, fw, 26, _("Sign in"));
  box->labelsize(20);
  box->labelfont(FL_HELVETICA_BOLD);
  box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
  y += 26 + 2;

  box = new Fl_Box(x, y, fw, 20);
  box->copy_label((std::string("●  ") +
                   (secure_ ? _("This connection is secure") :
                              _("This connection is not secure"))).c_str());
  box->labelsize(13);
  box->labelcolor(secure_ ? fl_rgb_color(108, 203, 95) :
                            fl_rgb_color(234, 162, 33));
  box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
  y += 20 + 20;

  // Fields, with their labels above them

  if (user) {
    box = new Fl_Box(x, y, fw, 18, _("Username"));
    box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    y += 18 + 4;
    username = new Fl_Input(x, y, fw, fieldH);
    username->textsize(14);
    y += fieldH + 14;
  } else {
    /*
     * Compiler is not bright enough to understand that
     * username won't be used further down...
     */
    username = nullptr;
  }

  box = new Fl_Box(x, y, fw, 18, _("Password"));
  box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
  y += 18 + 4;
  passwd = new Fl_Secret_Input(x, y, fw, fieldH);
  passwd->textsize(14);
  y += fieldH + 14;

  if (reconnectOnError) {
    keepPasswdCheckbox = new Fl_Theme_Check_Button(LBLRIGHT(x, y,
                                                      CHECK_MIN_WIDTH,
                                                      CHECK_HEIGHT,
                                                      _("Keep password for reconnect")));
    y += CHECK_HEIGHT + 10;
  } else {
    keepPasswdCheckbox = nullptr;
  }

  y += margin - 10;

  // Footer

  footer = new Fl_Group(0, y, win->w(), footerH);
  footer->box(FL_FLAT_BOX);
  footer->color(theme_is_dark() ?
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.25) :
                fl_color_average(FL_BLACK, FL_BACKGROUND_COLOR, 0.04));

  x = win->w() - margin - 110;
  button = new Fl_Accent_Button(x, y + (footerH - BUTTON_HEIGHT) / 2,
                                110, BUTTON_HEIGHT, _("Sign in"));
  button->clear_visible_focus();
  button->callback(button_cb, 0);

  x -= 110 + 8;
  button = new Fl_Button(x, y + (footerH - BUTTON_HEIGHT) / 2,
                         110, BUTTON_HEIGHT, fl_cancel);
  button->clear_visible_focus();
  button->callback(button_cb, 1);
  button->shortcut(FL_Escape);

  footer->end();

  y += footerH;

  win->end();

  win->size(win->w(), y);

  // Start typing straight away
  if (username)
    username->take_focus();
  else
    passwd->take_focus();

  win->set_modal();

  ret_val = -1;

  win->show();
  while (win->shown()) Fl::wait();

  if (ret_val == 0) {
    bool keepPasswd;

    if (reconnectOnError)
      keepPasswd = keepPasswdCheckbox->value();
    else
      keepPasswd = false;

    if (user) {
      *user = username->value();
      if (keepPasswd)
        savedUsername = username->value();
    }
    *password = passwd->value();
    if (keepPasswd)
      savedPassword = passwd->value();
  }

  delete win;

  if (ret_val != 0)
    throw rfb::auth_cancelled();
}

bool UserDialog::showMsgBox(rfb::MsgBoxFlags flags,
                            const char* title, const char* text)
{
  MessageKind kind;

  switch (flags & 0xf0) {
  case rfb::M_ICONERROR:
  case rfb::M_ICONWARNING:
    kind = MESSAGE_WARNING;
    break;
  case rfb::M_ICONQUESTION:
    kind = MESSAGE_QUESTION;
    break;
  default:
    kind = MESSAGE_INFO;
  }

  message_title(title);

  switch (flags & 0xf) {
  case rfb::M_OKCANCEL:
    return message_dialog(kind, text, fl_cancel, fl_ok, nullptr) == 1;
  case rfb::M_YESNO:
    if (kind == MESSAGE_INFO)
      kind = MESSAGE_QUESTION;
    return message_dialog(kind, text, fl_no, fl_yes, nullptr) == 1;
  case rfb::M_OK:
  default:
    message_dialog(kind, text, nullptr, fl_ok, nullptr);
    return true;
  }
}
