#ifndef NAVIPUTER_MENUS_H
#define NAVIPUTER_MENUS_H

#include <screen.h>



class Welcome : public MenuBase {
public:
    explicit Welcome()
        : MenuBase("") {
    }

    void setParent(KeyboardListener *p) override;
    void display() override;
    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;

private:

    void goToMain();
};


KeyboardListener* getRootMenu();

#endif //NAVIPUTER_MENUS_H