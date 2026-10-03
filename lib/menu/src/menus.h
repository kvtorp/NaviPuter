#ifndef NAVI_MENUS_H
#define NAVI_MENUS_H

#include <screen.h>



class Welcome : public MenuBase {
public:
  explicit Welcome()
    : MenuBase("") {
  }

  void setParent(KeyboardListener *p) override;
  void display() override;
  bool notifyCharacter(const char c) override;
  void notifyEsc() override;
  void notifyTab() override;
  void notifyDel() override;
  void notifyEnter() override;

private:

  void goToMain();
};


KeyboardListener* getRootMenu();

#endif
