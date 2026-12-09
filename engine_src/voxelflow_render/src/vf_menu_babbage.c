#include "vf_menu_internal.h"

int vf_menu_draw_babbage_ui(int fb_w, int fb_h, float mouse_x, float mouse_y,
                            int lmb_edge, int rmb_edge, int shift_down) {
    (void)shift_down;
    /* 8B/20 REDSTONE: Babbage Analytical Drum Hybrid Punch-Card Editor + Live Debugger */
    {
        int od = vf_stone_get_open_drum();
        if (od >= 0) {
            static int s_bb_scroll = 0;
            static const char *OP_NAMES[16] = {
                "NOP","LDI","IN ","OUT","ADD","SUB","AND","OR ",
                "XOR","SHL","SHR","JMP","JZ ","JNZ","JLT","WAT"
            };
            static const char *PRESET_NAMES[5] = {
                "СЧЁТЧИК", "МИГАЛКА", "WFE-ДВЕРЬ", "N+E->S", "ПОРОГ 200"
            };
            uint8_t pc = 0, wt = 0, wfe = 0, paused = 0, cid = 0;
            uint8_t regs[8] = {0}, pin[6] = {0}, pout[6] = {0};
            uint16_t code[64];
            char clab[16];
            vf_stone_drum_get_state(od, &pc, &wt, &wfe, &paused, &cid, regs, pin, pout);
            vf_stone_drum_get_code(od, code, clab);

            if (g_inv_wheel_dy != 0.0f) {
                s_bb_scroll += (g_inv_wheel_dy > 0.0f) ? -2 : 2;
                if (s_bb_scroll < 0) s_bb_scroll = 0;
                if (s_bb_scroll > 54) s_bb_scroll = 54;
                g_inv_wheel_dy = 0.0f;
            }

            uint32_t bg_c  = vf_ui_rgba(32, 34, 42, 245);
            uint32_t sl_c  = vf_ui_rgba(48, 52, 62, 240);
            uint32_t brd_c = vf_ui_rgba(92, 98, 112, 255);
            uint32_t acc_c = vf_ui_rgba(195, 72, 48, 255);
            uint32_t tx_c  = vf_ui_rgba(242, 244, 248, 255);
            #define BB_HIT(R) ((mouse_x) >= (R).x && (mouse_x) <= (R).x + (R).w && (mouse_y) >= (R).y && (mouse_y) <= (R).y + (R).h)

            static const char PORT_CH[8] = { 'N','S','E','W','U','D','?','?' };
            float pw = 708.0f, ph = 520.0f;
            vf_rect_t win = vf_ui_rect_center(pw, ph);
            vf_ui_rect(VF_UI_LAYER_MENU, 0.0f, 0.0f, (float)fb_w, (float)fb_h,
                       vf_ui_rgba(0, 0, 0, 155), 0u, 0.0f, 0.0f);
            vf_ui_rect(VF_UI_LAYER_MENU, win.x, win.y, win.w, win.h, bg_c, brd_c, 6.0f, 2.0f);

            char hdr[96];
            snprintf(hdr, sizeof(hdr), "БАРАБАН БЭББИДЖА #%d  |  КАРТА #%u [%s]", od, (unsigned)cid, clab);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 16.0f, win.y + 12.0f, 1.8f, tx_c, hdr);

            /* Top controls: PAUSE, STEP, RESET, EJECT/NEW, CLOSE */
            const char *top_lbl[5] = { paused ? "ПУСК" : "ПАУЗА", "ШАГ", "СБРОС", cid ? "ВЫНУТЬ" : "НОВАЯ", "Х" };
            for (int bi = 0; bi < 5; ++bi) {
                float bw = (bi == 4) ? 34.0f : 86.0f;
                float bx = win.x + 16.0f + (float)bi * 94.0f;
                if (bi == 4) bx = win.x + win.w - 48.0f;
                vf_rect_t br = { bx, win.y + 42.0f, bw, 28.0f };
                int hov = BB_HIT(br);
                vf_ui_rect(VF_UI_LAYER_MENU, br.x, br.y, br.w, br.h, hov ? acc_c : sl_c, brd_c, 3.0f, 1.5f);
                vf_ui_text(VF_UI_LAYER_MENU, br.x + 8.0f, br.y + 7.0f, 1.35f, tx_c, top_lbl[bi]);
                if (lmb_edge && hov) {
                    if (bi == 0) vf_stone_drum_ui_action(od, 0, 0, 0);
                    else if (bi == 1) vf_stone_drum_ui_action(od, 1, 0, 0);
                    else if (bi == 2) vf_stone_drum_ui_action(od, 2, 0, 0);
                    else if (bi == 3) vf_stone_drum_ui_action(od, cid ? 4 : 5, 0, 0);
                    else vf_stone_close_drum();
                }
            }

            /* 1-line Live Debugger: PC, status, R0..R7, 6 ports */
            char dbg1[160], dbg2[160];
            const char *st_str = paused ? "PAUSE" : (wfe ? "WFE(0%)" : (wt ? "WAIT" : "RUN"));
            snprintf(dbg1, sizeof(dbg1), "PC:%02u [%s]  R0:%u R1:%u R2:%u R3:%u R4:%u R5:%u R6:%u R7:%u",
                     (unsigned)pc, st_str, regs[0], regs[1], regs[2], regs[3], regs[4], regs[5], regs[6], regs[7]);
            snprintf(dbg2, sizeof(dbg2), "IN  N:%u S:%u E:%u W:%u U:%u D:%u  |  OUT N:%u S:%u E:%u W:%u U:%u D:%u",
                     pin[0], pin[1], pin[2], pin[3], pin[4], pin[5],
                     pout[0], pout[1], pout[2], pout[3], pout[4], pout[5]);
            vf_ui_rect(VF_UI_LAYER_MENU, win.x + 14.0f, win.y + 78.0f, win.w - 28.0f, 44.0f,
                       vf_ui_rgba(18, 20, 26, 235), brd_c, 3.0f, 1.0f);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 22.0f, win.y + 84.0f, 1.25f, vf_ui_rgba(120, 245, 165, 255), dbg1);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 22.0f, win.y + 102.0f, 1.20f, vf_ui_rgba(245, 210, 120, 255), dbg2);

            /* 5 Presets row */
            for (int pi = 0; pi < 5; ++pi) {
                vf_rect_t pr = { win.x + 16.0f + (float)pi * 136.0f, win.y + 130.0f, 130.0f, 26.0f };
                int hov = BB_HIT(pr);
                vf_ui_rect(VF_UI_LAYER_MENU, pr.x, pr.y, pr.w, pr.h, hov ? acc_c : sl_c, brd_c, 3.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, pr.x + 8.0f, pr.y + 6.0f, 1.25f, tx_c, PRESET_NAMES[pi]);
                if (lmb_edge && hov) vf_stone_drum_ui_action(od, 3, pi, 0);
            }

            /* 10 visible Punch-Card rows + decoded ISA + 4|3|3|6 grouped punch holes */
            for (int r = 0; r < 10; ++r) {
                int row = s_bb_scroll + r;
                if (row >= 64) break;
                uint16_t ins  = code[row];
                uint8_t  op   = (uint8_t)(ins >> 12u);
                uint8_t  rd   = (uint8_t)((ins >> 9u) & 7u);
                uint8_t  ra   = (uint8_t)((ins >> 6u) & 7u);
                uint8_t  imm  = (uint8_t)((ins >> 5u) & 1u);
                uint8_t  v5   = (uint8_t)(ins & 31u);
                uint8_t  a6   = (uint8_t)(ins & 63u);
                uint8_t  lo   = (uint8_t)(ins & 0xFFu);
                uint8_t  wmod = (uint8_t)((ins >> 11u) & 1u);
                float ry = win.y + 166.0f + (float)r * 32.0f;
                int is_pc = (row == (int)pc);
                vf_ui_rect(VF_UI_LAYER_MENU, win.x + 16.0f, ry, win.w - 32.0f, 28.0f,
                           is_pc ? vf_ui_rgba(72, 42, 32, 235) : vf_ui_rgba(28, 30, 36, 220),
                           is_pc ? acc_c : brd_c, 2.0f, 1.0f);

                char rbuf[24];
                snprintf(rbuf, sizeof(rbuf), "%02d:", row);
                vf_ui_text(VF_UI_LAYER_MENU, win.x + 20.0f, ry + 7.0f, 1.25f, tx_c, rbuf);

                /* OP button */
                const char *op_txt = (op == 15u && wmod) ? "WFE" : OP_NAMES[op];
                vf_rect_t rop = { win.x + 50.0f, ry + 3.0f, 52.0f, 22.0f };
                int hop = BB_HIT(rop);
                vf_ui_rect(VF_UI_LAYER_MENU, rop.x, rop.y, rop.w, rop.h, hop ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rop.x + 8.0f, rop.y + 5.0f, 1.25f, tx_c, op_txt);
                if (lmb_edge && hop) vf_stone_drum_ui_action(od, 6, row, 0);

                /* RD / Port / Wait-Mode button */
                vf_rect_t rrd = { win.x + 106.0f, ry + 3.0f, 48.0f, 22.0f };
                int hrd = BB_HIT(rrd);
                vf_ui_rect(VF_UI_LAYER_MENU, rrd.x, rrd.y, rrd.w, rrd.h, hrd ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                if (op == 0u || op == 11u)      snprintf(rbuf, sizeof(rbuf), "---");
                else if (op == 3u)              snprintf(rbuf, sizeof(rbuf), "P:%c", PORT_CH[rd]);
                else if (op == 15u)             snprintf(rbuf, sizeof(rbuf), "%s", wmod ? "EVT" : "TKS");
                else                            snprintf(rbuf, sizeof(rbuf), "R%u", (unsigned)rd);
                vf_ui_text(VF_UI_LAYER_MENU, rrd.x + 8.0f, rrd.y + 5.0f, 1.25f, tx_c, rbuf);
                if (lmb_edge && hrd) vf_stone_drum_ui_action(od, 7, row, 0);

                /* Decoded operand - / arg / + */
                vf_rect_t rm = { win.x + 158.0f, ry + 3.0f, 22.0f, 22.0f };
                vf_rect_t rp = { win.x + 286.0f, ry + 3.0f, 22.0f, 22.0f };
                int hm = BB_HIT(rm);
                int hp = BB_HIT(rp);
                vf_ui_rect(VF_UI_LAYER_MENU, rm.x, rm.y, rm.w, rm.h, hm ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rm.x + 6.0f, rm.y + 5.0f, 1.25f, tx_c, "-");

                if (op == 0u) {
                    snprintf(rbuf, sizeof(rbuf), "---");
                } else if (op == 1u) {
                    snprintf(rbuf, sizeof(rbuf), "#%03u", (unsigned)lo);
                } else if (op == 2u) {
                    snprintf(rbuf, sizeof(rbuf), "P:%c", PORT_CH[ins & 7u]);
                } else if (op == 3u) {
                    if (imm) snprintf(rbuf, sizeof(rbuf), "#%02u", (unsigned)v5);
                    else     snprintf(rbuf, sizeof(rbuf), "R%u", (unsigned)ra);
                } else if (op >= 4u && op <= 10u) {
                    if (imm) snprintf(rbuf, sizeof(rbuf), "R%u,#%02u", (unsigned)ra, (unsigned)v5);
                    else     snprintf(rbuf, sizeof(rbuf), "R%u,R%u", (unsigned)ra, (unsigned)(v5 & 7u));
                } else if (op >= 11u && op <= 13u) {
                    snprintf(rbuf, sizeof(rbuf), "@%02u", (unsigned)a6);
                } else if (op == 14u) {
                    snprintf(rbuf, sizeof(rbuf), "R%u,@%02u", (unsigned)ra, (unsigned)a6);
                } else if (wmod == 0u) {
                    snprintf(rbuf, sizeof(rbuf), "%03uT", (unsigned)(lo ? lo : 1u));
                } else {
                    char mstr[8]; int mn = 0;
                    for (int pb = 0; pb < 6; ++pb) if ((lo >> pb) & 1u) mstr[mn++] = PORT_CH[pb];
                    mstr[mn] = '\0';
                    snprintf(rbuf, sizeof(rbuf), "M:%s", mn ? mstr : "-");
                }
                vf_ui_text(VF_UI_LAYER_MENU, win.x + 185.0f, ry + 7.0f, 1.25f, tx_c, rbuf);
                vf_ui_rect(VF_UI_LAYER_MENU, rp.x, rp.y, rp.w, rp.h, hp ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rp.x + 6.0f, rp.y + 5.0f, 1.25f, tx_c, "+");
                if (hm && (lmb_edge || rmb_edge)) vf_stone_drum_ui_action(od, 8, row, rmb_edge ? -16 : -1);
                if (hp && (lmb_edge || rmb_edge)) vf_stone_drum_ui_action(od, 8, row, rmb_edge ? 16 : 1);

                /* 16-bit visual punch-card holes grouped by ISA fields [4 | 3 | 3 | 6] */
                float hx0 = win.x + 318.0f;
                for (int bit = 15; bit >= 0; --bit) {
                    int idx = 15 - bit;
                    float gap = (idx >= 4 ? 5.0f : 0.0f) + (idx >= 7 ? 5.0f : 0.0f) + (idx >= 10 ? 5.0f : 0.0f);
                    int set = (ins >> bit) & 1u;
                    float bx = hx0 + (float)idx * 21.0f + gap;
                    vf_ui_rect(VF_UI_LAYER_MENU, bx, ry + 7.0f, 14.0f, 14.0f,
                               set ? vf_ui_rgba(245, 195, 70, 255) : vf_ui_rgba(45, 48, 56, 255),
                               brd_c, 2.0f, 1.0f);
                }
            }

            #undef BB_HIT
            vf_ui_end();
            return 1;
        }
    }

    return 0;
}
