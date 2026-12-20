/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - host test: render the 15 reference screens to out/NN.ppm. */
#include <stdio.h>
#include <string.h>
#include "loader.h"
#include "os.h"
#include "host.h"

static const char *const names[12] = {
    "Abyss", "BadApple", "CGDoom", "CGOS", "DCGE", "Duet", "Maverick", "MOMENTO",
    "NESizm", "Pips", "Prizoop", "ProtoMin",
};

static void files(int n, int broken)
{
    char name[64], path[128];
    int i;
    fs_reset();
    for (i = 0; i < n; i++) {
        snprintf(name, sizeof(name), "%s.g3a", names[i]);
        snprintf(path, sizeof(path), "testdata/g3a/%s.g3a", names[i]);
        fs_add(name, path);
    }
    if (broken)
        fs_add_fake("Broken.g3a", 40000, -5, 0);
    scan_addins();
}

static void menu(int cursor, int scroll)
{
    draw_menu(cursor, nav_scroll(cursor, scroll));
}

static void save(int n)
{
    char path[64];
    snprintf(path, sizeof(path), "out/%02d.ppm", n);
    write_ppm(path);
}

int main(void)
{
    int c, s, k;

    if (host_init("testdata/os/os-2.20-stock-876.bin")) {
        printf("FAIL cannot read the OS image for fonts\n");
        return 1;
    }
    files(4, 0); menu(0, 0); save(1);
    menu(1, 0); save(2);
    menu(3, 0); save(3);
    files(4, 1); menu(0, 0); save(4);
    menu(4, 0); save(5);
    files(12, 0); menu(0, 0); save(6);
    for (c = 0, s = 0, k = 0; k < 3; k++) {
        c = nav_move(addin_count, c, KEY_DOWN);
        s = nav_scroll(c, s);
    }
    menu(c, s); save(7);
    menu(nav_move(addin_count, 0, KEY_LEFT), 0); save(8);
    files(0, 0); menu(0, 0); save(9);
    files(0, 0); fs_set_find_err(-5); scan_addins(); menu(0, 0); save(10);
    files(4, 0); menu(0, 0);
    fail_code = ERR_TOO_BIG;
    strcpy(fail_name, display_name(addins[0]));
    show_failure(); save(11);
    menu(0, 0); fail_code = -5; show_failure(); save(12);
    usb_screen(0, 0); save(13);
    draw_details(addins[0]); save(14);
    files(4, 1); draw_details(addins[4]); save(15);
    free_addins();
    return 0;
}
