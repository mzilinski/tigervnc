/* Modern information dialog (about box, connection info)
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __INFODIALOG_H__
#define __INFODIALOG_H__

#include <string>
#include <utility>
#include <vector>

typedef std::vector<std::pair<std::string, std::string> > InfoRows;

// Shows a modal dialog with a large heading, a dimmed sub heading, a
// two column table of key/value rows and an optional foot note. If
// allowCopy is set, a button copies all rows to the clipboard.
void show_info_dialog(const char* title, const char* heading,
                      const char* subheading, const InfoRows& rows,
                      const char* footnote, bool allowCopy);

#endif
