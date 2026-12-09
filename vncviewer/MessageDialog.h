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

#ifndef __MESSAGEDIALOG_H__
#define __MESSAGEDIALOG_H__

// Message boxes in the style of the other dialogs, replacing FLTK's
// fl_alert(), fl_message() and fl_choice()

enum MessageKind {
  MESSAGE_INFO,
  MESSAGE_WARNING,
  MESSAGE_QUESTION,
};

// Works like fl_choice(): b1 is the default button (Enter), and 0 is
// returned for b0 as well as when the dialog is closed or Escape is
// pressed. Any button may be null. A blank line in the text separates
// a heading from the rest.
int message_dialog(MessageKind kind, const char* text,
                   const char* b0, const char* b1, const char* b2);

// Window title of the next message (like fl_message_title())
void message_title(const char* title);

void message_alert(const char* fmt, ...)
  __attribute__((__format__ (__printf__, 1, 2)));
void message_info(const char* fmt, ...)
  __attribute__((__format__ (__printf__, 1, 2)));
int message_choice(const char* fmt,
                   const char* b0, const char* b1, const char* b2, ...)
  __attribute__((__format__ (__printf__, 1, 5)));

#endif
