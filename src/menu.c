/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - the menu loop. */
#include "loader.h"
#include "os.h"
#include "util.h"

void menu_run(void)
{
    int cursor = 0, scroll = 0, key;

    scan_addins();
    fail_set = 0;
    /* V1OSAPP: an add-in handed over to one of Casio's apps: TOOLS goes back into it */
    cursor = return_pick();
    if (cursor >= 0) {
        launch(cursor);
        if (osapp_pos >= 0)
            return;
        scan_addins();
    } else
        cursor = 0;
    for (;;) {
        if (cursor >= addin_count)
            cursor = addin_count > 0 ? addin_count - 1 : 0;
        scroll = nav_scroll(cursor, scroll);
        draw_menu(cursor, scroll);
        if (fail_set) {
            show_failure();
            fail_set = 0;
            GetKey(&key);               /* this key only closes the box */
            continue;
        }
        GetKey(&key);
        switch (key) {
        case KEY_EXIT:
        case KEY_MENU:
        case KEY_TOOLS:
            return;
        case KEY_CATALOG:
            USBConnectPopup();
            scan_addins();
            break;
        case KEY_VARS:
            if (addin_count > 0) {
                draw_details(addins[cursor]);
                GetKey(&key);
            }
            break;
        case KEY_EXE:
            if (addin_count > 0) {
                launch(cursor);
                if (osapp_pos >= 0)
                    return;                 /* V1OSAPP: on to Casio's app */
                scan_addins();
            }
            break;
        case KEY_SETTINGS:
            usb_load(cursor, scroll);
            scan_addins();
            break;
        default:
            cursor = nav_move(addin_count, cursor, key);
            break;
        }
    }
}
