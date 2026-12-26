#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <vitaGL.h>

#include <system/epoc.h>
#include <services/applist/applist.h>
#include <package/manager.h>

#include "../../src/external/stb/stb_easy_font.h"

namespace vita_launcher {

static inline void draw_rect(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    glColor4ub(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

static inline void draw_text(float x, float y, const char *text, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    static char vbuf[99999];
    uint8_t col[4] = {r, g, b, a};
    int num_quads = stb_easy_font_print(x, y, const_cast<char *>(text), col, vbuf, sizeof(vbuf));
    if (num_quads <= 0)
        return;

    struct Vtx {
        float x, y, z;
        uint8_t c[4];
    };
    const Vtx *v = reinterpret_cast<const Vtx *>(vbuf);
    glColor4ub(r, g, b, a);
    glBegin(GL_QUADS);
    for (int i = 0; i < num_quads * 4; ++i) {
        glVertex2f(v[i].x, v[i].y);
    }
    glEnd();
}

static inline std::string to_lower_ascii(std::string s) {
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static inline bool ends_with(const std::string &s, const char *suffix) {
    std::string ls = to_lower_ascii(s);
    std::string lf = to_lower_ascii(suffix);
    if (ls.size() < lf.size())
        return false;
    return ls.compare(ls.size() - lf.size(), lf.size(), lf) == 0;
}

template <typename CapT>
static inline std::string cap_to_ascii(CapT &cap) {
    std::string out;
    auto u16 = cap.to_std_string(nullptr);
    for (char16_t ch : u16) {
        if (ch >= 32 && ch < 127)
            out.push_back(static_cast<char>(ch));
        else if (ch > 127)
            out.push_back('?');
    }
    return out;
}

struct Item {
    enum Kind { KIND_PKG_SIS, KIND_PKG_NGAGE, KIND_APP };
    Kind kind;
    std::string label;
    std::string path;
    uint32_t uid = 0;
    bool is_sys = false;
};

static inline std::vector<Item> scan_items(eka2l1::applist_server *alserv, bool show_sys) {
    std::vector<Item> items;

    static const char *GAMES_DIR = "ux0:data/eka2l1/games";
    sceIoMkdir(GAMES_DIR, 0777);

    SceUID dfd = sceIoDopen(GAMES_DIR);
    if (dfd >= 0) {
        SceIoDirent ent{};
        while (sceIoDread(dfd, &ent) > 0) {
            if (SCE_S_ISDIR(ent.d_stat.st_mode))
                continue;
            std::string name(ent.d_name);
            bool is_sis = ends_with(name, ".sis") || ends_with(name, ".sisx");
            bool is_ng = ends_with(name, ".n-gage");
            if (!is_sis && !is_ng)
                continue;
            Item it{};
            it.kind = is_ng ? Item::KIND_PKG_NGAGE : Item::KIND_PKG_SIS;
            it.path = std::string(GAMES_DIR) + "/" + name;
            it.label = std::string(is_ng ? "[N-GAGE] " : "[SIS] ") + name;
            items.push_back(std::move(it));
        }
        sceIoDclose(dfd);
    }

    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        return a.label < b.label;
    });

    std::vector<Item> apps;
    if (alserv) {
        auto &regs = alserv->get_registerations();
        for (auto &entry : regs) {
            bool sys = entry.is_system_app();
            if (sys && !show_sys)
                continue;
            std::string name = cap_to_ascii(entry.mandatory_info.long_caption);
            if (name.empty())
                name = cap_to_ascii(entry.mandatory_info.short_caption);
            if (name.empty())
                name = "App";
            char buf[160];
            snprintf(buf, sizeof(buf), "%s %s  (0x%08X)",
                sys ? "[SYS]" : "[APP]",
                name.c_str(),
                static_cast<unsigned>(entry.mandatory_info.uid));
            Item it{};
            it.kind = Item::KIND_APP;
            it.uid = static_cast<uint32_t>(entry.mandatory_info.uid);
            it.is_sys = sys;
            it.label = buf;
            apps.push_back(std::move(it));
        }
    }

    std::sort(apps.begin(), apps.end(), [](const Item &a, const Item &b) {
        return a.label < b.label;
    });

    items.insert(items.end(), apps.begin(), apps.end());
    return items;
}

static inline void render_frame(const std::vector<Item> &items, int sel, int scroll, bool show_sys, const std::string &status) {
    glViewport(0, 0, 960, 544);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 480.0, 272.0, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glClearColor(0.06f, 0.08f, 0.13f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Header
    draw_rect(0, 0, 480, 28, 18, 28, 48);
    draw_text(10, 10, "EKA2L1 VITA LAUNCHER", 240, 245, 255);
    char right[64];
    snprintf(right, sizeof(right), "ITEMS: %d  [%s]", static_cast<int>(items.size()), show_sys ? "ALL" : "USER");
    draw_text(320, 10, right, 160, 195, 255);

    // List
    const int visible = 16;
    const float row_h = 12.5f;
    const float y0 = 36.0f;

    if (items.empty()) {
        draw_text(16, 60, "No apps or packages found.", 220, 180, 100);
        draw_text(16, 76, "Put .sis / .sisx / .n-gage into ux0:data/eka2l1/games/", 180, 190, 210);
    } else {
        for (int i = 0; i < visible; ++i) {
            int idx = scroll + i;
            if (idx >= static_cast<int>(items.size()))
                break;
            float y = y0 + i * row_h;
            if (idx == sel) {
                draw_rect(8, y - 2, 464, row_h, 38, 92, 168);
            }
            uint8_t cr = 220, cg = 225, cb = 235;
            if (items[idx].kind == Item::KIND_PKG_SIS || items[idx].kind == Item::KIND_PKG_NGAGE) {
                cr = 120; cg = 235; cb = 145;
            } else if (items[idx].is_sys) {
                cr = 155; cg = 165; cb = 185;
            }
            std::string txt = items[idx].label;
            if (txt.size() > 74)
                txt = txt.substr(0, 71) + "...";
            draw_text(14, y, txt.c_str(), cr, cg, cb);
        }
    }

    // Footer
    draw_rect(0, 240, 480, 32, 16, 22, 36);
    draw_text(10, 245, status.c_str(), 255, 220, 130);
    draw_text(10, 258, "X: RUN/INSTALL  O: RESCAN  TRIANGLE: SYS  L/R: PAGE  START: LAUNCH.TXT", 160, 175, 200);

    vglSwapBuffers(GL_FALSE);
}

static inline uint32_t run_launcher(eka2l1::system &emulator, eka2l1::applist_server *alserv, uint32_t fallback_uid) {
    bool show_sys = false;
    std::string status = "Ready (games folder: ux0:data/eka2l1/games)";
    auto items = scan_items(alserv, show_sys);
    int sel = 0;
    int scroll = 0;
    const int visible = 16;

    uint32_t prev_buttons = 0;
    int hold_frames = 0;

    // Подождать отпускания кнопок со старта
    SceCtrlData pad{};
    sceCtrlPeekBufferPositive(0, &pad, 1);
    prev_buttons = pad.buttons;

    while (true) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        uint32_t pressed = pad.buttons & ~prev_buttons;

        bool move_up = (pressed & SCE_CTRL_UP) != 0;
        bool move_dn = (pressed & SCE_CTRL_DOWN) != 0;
        if (pad.buttons & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
            if (++hold_frames > 18 && (hold_frames % 3 == 0)) {
                if (pad.buttons & SCE_CTRL_UP) move_up = true;
                if (pad.buttons & SCE_CTRL_DOWN) move_dn = true;
            }
        } else {
            hold_frames = 0;
        }
        prev_buttons = pad.buttons;

        int n = static_cast<int>(items.size());
        if (n > 0) {
            if (move_up && sel > 0) --sel;
            if (move_dn && sel < n - 1) ++sel;
            if ((pressed & SCE_CTRL_LTRIGGER) != 0) sel = std::max(0, sel - 8);
            if ((pressed & SCE_CTRL_RTRIGGER) != 0) sel = std::min(n - 1, sel + 8);
            if (sel < scroll) scroll = sel;
            if (sel >= scroll + visible) scroll = sel - visible + 1;
        }

        if (pressed & SCE_CTRL_TRIANGLE) {
            show_sys = !show_sys;
            items = scan_items(alserv, show_sys);
            sel = 0; scroll = 0;
            status = show_sys ? "Showing ALL apps" : "Showing USER apps only";
        }

        if (pressed & SCE_CTRL_CIRCLE) {
            items = scan_items(alserv, show_sys);
            sel = 0; scroll = 0;
            status = "Rescanned ux0:data/eka2l1/games";
        }

        if (pressed & SCE_CTRL_START) {
            glDisable(GL_BLEND);
            return fallback_uid;
        }

        if ((pressed & SCE_CTRL_CROSS) && n > 0) {
            const Item chosen = items[sel];
            if (chosen.kind == Item::KIND_APP) {
                glDisable(GL_BLEND);
                return chosen.uid;
            } else if (chosen.kind == Item::KIND_PKG_SIS) {
                render_frame(items, sel, scroll, show_sys, "Installing SIS package, please wait...");
                auto rc = emulator.get_packages()->install_package(
                    eka2l1::host_path(chosen.path), drive_c, nullptr, nullptr, true);
                if (rc == eka2l1::package::installation_result_success) {
                    alserv->rescan_registries(emulator.get_io_system());
                    items = scan_items(alserv, show_sys);
                    sel = 0; scroll = 0;
                    status = "Installed OK! Select app below to launch.";
                } else {
                    char msg[96];
                    snprintf(msg, sizeof(msg), "SIS install failed (rc=%d)", static_cast<int>(rc));
                    status = msg;
                }
            } else if (chosen.kind == Item::KIND_PKG_NGAGE) {
                render_frame(items, sel, scroll, show_sys, "Installing N-Gage game card, please wait...");
                std::string gname;
                auto rc = emulator.install_ngage_game_card(
                    eka2l1::host_path(chosen.path),
                    [&](std::string found) { gname = std::move(found); },
                    nullptr);
                if (static_cast<int>(rc) == 0) {
                    alserv->rescan_registries(emulator.get_io_system());
                    items = scan_items(alserv, show_sys);
                    sel = 0; scroll = 0;
                    status = gname.empty() ? "N-Gage installed OK!" : ("Installed: " + gname);
                } else {
                    render_frame(items, sel, scroll, show_sys, "Trying .n-gage as SIS package...");
                    auto sis_rc = emulator.get_packages()->install_package(
                        eka2l1::host_path(chosen.path), drive_c, nullptr, nullptr, true);
                    if (sis_rc == eka2l1::package::installation_result_success) {
                        alserv->rescan_registries(emulator.get_io_system());
                        items = scan_items(alserv, show_sys);
                        sel = 0; scroll = 0;
                        status = "Installed OK (as SIS)! Select app below.";
                    } else {
                        char msg[96];
                        snprintf(msg, sizeof(msg), "Install failed (ng=%d sis=%d)", static_cast<int>(rc), static_cast<int>(sis_rc));
                        status = msg;
                    }
                }
            }
        }

        render_frame(items, sel, scroll, show_sys, status);
        sceKernelDelayThread(16000);
    }
}

} // namespace vita_launcher
