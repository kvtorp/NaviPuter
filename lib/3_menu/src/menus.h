#ifndef NAVIPUTER_MENUS_H
#define NAVIPUTER_MENUS_H

#include <screen.h>


// The first page, and where Opt goes: the splash image, full screen. Any key opens the main menu
class Welcome : public View {
public:
    explicit Welcome(Page *main)
        : View(""), mainMenu(main) {
    }

protected:
    void enter() override;

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    void leaveView() override;

private:
    Page *const mainMenu;
};


// Builds the menu tree, once, and returns its root
Page *getRootMenu();

#endif //NAVIPUTER_MENUS_H
