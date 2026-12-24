#ifndef NAVIPUTER_MENUS_H
#define NAVIPUTER_MENUS_H

#include <screen.h>


// The first page, and where Opt goes: the splash image, full screen. Any key opens the main menu
/*
 * The way in: the splash, or, when damage to the files is recorded (files_marked), a word of it instead, and Enter to
 * the file check, which repairs what it finds (the user, 2026-12-18). Any other key goes on to the menu
 */
class Welcome : public View {
public:
    Welcome(Page *main, Page *check)
        : View(""), mainMenu(main), fileCheck(check) {
    }

protected:
    void enter() override;

    // - and = the backlight, other keys on to the menu
    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    // Day or night, in turn: easy to reach, from anywhere by Opt, for one stuck in the wrong mode in the dark or the sun
    void notifyEsc() override;

    void leaveView() override;

private:
    // Damage told at the way in, instead of the splash
    void showDamage();

    Page *const mainMenu;
    Page *const fileCheck;
    bool damageShown = false;
};


/*
 * The main menu, with a mark under its entries while anything is less than sound (the user, 2026-12-23; law 2): files
 * marked for repair, or a flash that does not mount. It stays until the repair, as the way in tells it only once
 */
class MainMenu : public MenuBase {
public:
    MainMenu() : MenuBase("Main") { }

protected:
    void enter() override;
};

// Builds the menu tree, once, and returns its root
Page *getRootMenu();

#endif //NAVIPUTER_MENUS_H
