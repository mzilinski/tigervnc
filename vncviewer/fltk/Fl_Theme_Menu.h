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

#ifndef __FL_THEME_MENU_H__
#define __FL_THEME_MENU_H__

#include <string>
#include <vector>

#include <FL/Fl_Double_Window.H>

// A modern looking popup menu: rounded hover highlight, check marks
// instead of check boxes, right aligned shortcut hints and no
// underlined mnemonics. Only flat menus are supported.

class Fl_Theme_Menu : public Fl_Double_Window {
public:
  Fl_Theme_Menu();

  // label may contain '&' mnemonics from existing translations, they
  // are removed
  void add(const char* label, int id, const char* shortcut = nullptr);
  void add_toggle(const char* label, int id, bool checked,
                  const char* shortcut = nullptr);
  void add_divider();

  void set_active(int id, bool active);
  void set_danger(int id);

  // Shows the menu with its top left corner at the given screen
  // position (moved to stay on screen) and returns the id of the
  // chosen entry, or -1
  // abort is polled while the menu is open, it is closed (returning
  // -1) once that returns true
  int popup(int X, int Y, bool (*abort)() = nullptr);

protected:
  void draw() override;
  int handle(int event) override;

private:
  struct Item {
    std::string label;
    std::string shortcut;
    int id;
    bool divider;
    bool toggle;
    bool checked;
    bool active;
    bool danger;
    int y, h;
  };

  void layout();
  int itemAt(int ex, int ey);
  void moveHover(int dir);
  void select(int index);

  std::vector<Item> items;
  int hover;
  bool pressed;
  bool done;
  int result;
};

#endif
