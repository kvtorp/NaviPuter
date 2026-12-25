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
 * The start page, a hub (info/menus.md, proposal C over A, the user, 2026-12-25): what the device knows now on the top
 * lines, Now, the last fix and the course and speed, and under them the choices on the block of keys, each row of keys
 * a line, with short labels: the sights' three steps, then the menus. While anything is less than sound (the user,
 * 2026-12-23; law 2), files marked for repair or a flash that does not mount, the warning takes the place of the first
 * three lines, so that it is plain something is broken; it stays until the repair, as the way in tells it only once
 */
class MainMenu : public MenuBase {
public:
    MainMenu() : MenuBase("Start", CHOICE_KEYS) { }

    // An entry under the next choice key, with its label on the start page
    template<typename T> T *add(T *entry, const char *label) {
        labels[entryCount] = label;
        MenuBase::add(static_cast<Page *>(entry));
        return entry;
    }

protected:
    void enter() override;

private:
    const char *labels[CHOICE_KEYS] = {};

    // The top lines: the warning, or what the device knows now
    void printStatus();
};

// Builds the menu tree, once, and returns its root
Page *getRootMenu();

#endif //NAVIPUTER_MENUS_H
