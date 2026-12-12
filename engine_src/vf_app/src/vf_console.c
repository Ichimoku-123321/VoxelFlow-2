#include "vf_cmd.h"
#include "vf_app_internal.h"
#include "vf_menu.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define VF_CON_HIST_CAP 32u

typedef struct vf_console_s {
    char     log[VF_CONSOLE_LOG_CAP][VF_CONSOLE_LINE_MAX];
    uint32_t log_head;
    uint32_t log_count;
    char     hist[VF_CON_HIST_CAP][VF_CONSOLE_LINE_MAX];
    uint32_t hist_head;
    uint32_t hist_count;
    int      hist_pos;
    char     input[VF_CONSOLE_LINE_MAX];
    uint32_t len;
    uint32_t cursor;
    uint32_t sel_anchor;
    char     tab_hint[VF_CONSOLE_LINE_MAX];
    int      open;
} vf_console_t;

static vf_console_t g_con;
static atomic_flag  g_con_log_lock = ATOMIC_FLAG_INIT;

static const char *const VF_CON_CMDS[] = {
    "set", "box", "boxh", "line", "ring", "clear", "pal", "map",
    "tp", "time", "mode", "rs", "drum", "drum_op", "tick",
    "assert_sig", "assert_blk", "body_detach", "body_drydock",
    "body_rot", "body_set", "body", "assert_body", "helm",
    "pos", "hit", "get", "help", "run", "py"
};

static int con_is_word_ch(unsigned char c) {
    return isalnum(c) || c == '_' || c >= 0x80u;
}

static uint32_t con_utf8_prev(uint32_t pos) {
    if (pos == 0u) return 0u;
    pos--;
    while (pos > 0u && (((unsigned char)g_con.input[pos] & 0xC0u) == 0x80u)) pos--;
    return pos;
}

static uint32_t con_utf8_next(uint32_t pos) {
    if (pos >= g_con.len) return g_con.len;
    pos++;
    while (pos < g_con.len && (((unsigned char)g_con.input[pos] & 0xC0u) == 0x80u)) pos++;
    return pos;
}

static uint32_t con_word_prev(uint32_t pos) {
    while (pos > 0u && isspace((unsigned char)g_con.input[pos - 1u])) pos--;
    if (pos == 0u) return 0u;
    if (con_is_word_ch((unsigned char)g_con.input[pos - 1u])) {
        while (pos > 0u && con_is_word_ch((unsigned char)g_con.input[pos - 1u])) pos--;
    } else {
        while (pos > 0u && !isspace((unsigned char)g_con.input[pos - 1u]) &&
               !con_is_word_ch((unsigned char)g_con.input[pos - 1u])) pos--;
    }
    return pos;
}

static uint32_t con_word_next(uint32_t pos) {
    while (pos < g_con.len && isspace((unsigned char)g_con.input[pos])) pos++;
    if (pos >= g_con.len) return g_con.len;
    if (con_is_word_ch((unsigned char)g_con.input[pos])) {
        while (pos < g_con.len && con_is_word_ch((unsigned char)g_con.input[pos])) pos++;
    } else {
        while (pos < g_con.len && !isspace((unsigned char)g_con.input[pos]) &&
               !con_is_word_ch((unsigned char)g_con.input[pos])) pos++;
    }
    return pos;
}

static void con_sel_range(uint32_t *s0, uint32_t *s1) {
    uint32_t a = (g_con.sel_anchor <= g_con.len) ? g_con.sel_anchor : g_con.len;
    uint32_t b = (g_con.cursor <= g_con.len) ? g_con.cursor : g_con.len;
    *s0 = (a < b) ? a : b;
    *s1 = (a < b) ? b : a;
}

static int con_has_sel(void) {
    return g_con.sel_anchor != g_con.cursor;
}

static void con_delete_range(uint32_t s0, uint32_t s1) {
    if (s0 >= s1 || s1 > g_con.len) return;
    memmove(g_con.input + s0, g_con.input + s1, g_con.len - s1 + 1u);
    g_con.len -= (s1 - s0);
    g_con.cursor = s0;
    g_con.sel_anchor = s0;
    g_con.tab_hint[0] = '\0';
}

static void con_delete_sel(void) {
    uint32_t s0 = 0u, s1 = 0u;
    con_sel_range(&s0, &s1);
    con_delete_range(s0, s1);
}

static void con_log_push_locked(const char *s, size_t n) {
    if (n == 0u) return;
    if (n >= VF_CONSOLE_LINE_MAX) n = VF_CONSOLE_LINE_MAX - 1u;
    uint32_t slot = g_con.log_head % VF_CONSOLE_LOG_CAP;
    memcpy(g_con.log[slot], s, n);
    g_con.log[slot][n] = '\0';
    g_con.log_head = (g_con.log_head + 1u) % VF_CONSOLE_LOG_CAP;
    if (g_con.log_count < VF_CONSOLE_LOG_CAP) g_con.log_count++;
}

void vf_console_log_append(const char *line) {
    if (!line || !*line) return;
    while (atomic_flag_test_and_set_explicit(&g_con_log_lock, memory_order_acquire)) {}
    const char *p = line;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        while (n > 0u && p[n - 1u] == '\r') n--;
        if (n > 0u) con_log_push_locked(p, n);
        if (!nl) break;
        p = nl + 1;
    }
    atomic_flag_clear_explicit(&g_con_log_lock, memory_order_release);
}

uint32_t vf_console_get_log_count(void) {
    while (atomic_flag_test_and_set_explicit(&g_con_log_lock, memory_order_acquire)) {}
    uint32_t c = g_con.log_count;
    atomic_flag_clear_explicit(&g_con_log_lock, memory_order_release);
    return c;
}

const char *vf_console_get_last_log(void) {
    while (atomic_flag_test_and_set_explicit(&g_con_log_lock, memory_order_acquire)) {}
    const char *res = "";
    if (g_con.log_count > 0u) {
        uint32_t last = (g_con.log_head + VF_CONSOLE_LOG_CAP - 1u) % VF_CONSOLE_LOG_CAP;
        res = g_con.log[last];
    }
    atomic_flag_clear_explicit(&g_con_log_lock, memory_order_release);
    return res;
}

static void con_hist_push(const char *line) {
    if (!line || !*line) return;
    if (g_con.hist_count > 0u) {
        uint32_t prev = (g_con.hist_head + VF_CON_HIST_CAP - 1u) % VF_CON_HIST_CAP;
        if (strcmp(g_con.hist[prev], line) == 0) { g_con.hist_pos = -1; return; }
    }
    uint32_t slot = g_con.hist_head % VF_CON_HIST_CAP;
    snprintf(g_con.hist[slot], VF_CONSOLE_LINE_MAX, "%s", line);
    g_con.hist_head = (g_con.hist_head + 1u) % VF_CON_HIST_CAP;
    if (g_con.hist_count < VF_CON_HIST_CAP) g_con.hist_count++;
    g_con.hist_pos = -1;
}

static void con_set_input(const char *s) {
    size_t n = strlen(s);
    if (n >= VF_CONSOLE_LINE_MAX) n = VF_CONSOLE_LINE_MAX - 1u;
    memcpy(g_con.input, s, n);
    g_con.input[n] = '\0';
    g_con.len = (uint32_t)n;
    g_con.cursor = (uint32_t)n;
    g_con.sel_anchor = (uint32_t)n;
}

static void con_insert_bytes(const char *bytes, uint32_t n) {
    if (n == 0u || g_con.len + n >= VF_CONSOLE_LINE_MAX) return;
    if (g_con.cursor > g_con.len) g_con.cursor = g_con.len;
    memmove(g_con.input + g_con.cursor + n, g_con.input + g_con.cursor, g_con.len - g_con.cursor + 1u);
    memcpy(g_con.input + g_con.cursor, bytes, n);
    g_con.len += n;
    g_con.cursor += n;
    g_con.sel_anchor = g_con.cursor;
    g_con.tab_hint[0] = '\0';
}

static void con_tab_complete(void) {
    if (con_has_sel()) g_con.sel_anchor = g_con.cursor;
    uint32_t cur = g_con.cursor;
    if (cur > g_con.len) cur = g_con.len;
    uint32_t ws = cur;
    while (ws > 0u && !isspace((unsigned char)g_con.input[ws - 1u])) ws--;
    int is_first = 1;
    for (uint32_t i = 0u; i < ws; ++i) {
        if (!isspace((unsigned char)g_con.input[i])) { is_first = 0; break; }
    }
    uint32_t pfx_start = ws;
    if (is_first && pfx_start < cur && g_con.input[pfx_start] == '/') pfx_start++;
    uint32_t plen = cur - pfx_start;
    char pfx[96];
    if (plen >= sizeof(pfx)) return;
    memcpy(pfx, g_con.input + pfx_start, plen);
    pfx[plen] = '\0';

    const char *matches[64];
    uint32_t mcnt = 0u;
    if (is_first) {
        size_t ncmd = sizeof(VF_CON_CMDS) / sizeof(VF_CON_CMDS[0]);
        for (size_t i = 0u; i < ncmd && mcnt < 64u; ++i) {
            if (strncmp(VF_CON_CMDS[i], pfx, plen) == 0) matches[mcnt++] = VF_CON_CMDS[i];
        }
    } else {
        static const char *const SPECIALS[2] = { "@hit", "@place" };
        for (int i = 0; i < 2 && mcnt < 64u; ++i) {
            if (strncmp(SPECIALS[i], pfx, plen) == 0) matches[mcnt++] = SPECIALS[i];
        }
        int blk_cnt = vf_stone_get_block_count();
        for (int i = 1; i < blk_cnt && mcnt < 64u; ++i) {
            const char *nm = vf_stone_get_block_name((uint16_t)i);
            if (nm && nm[0] && strncmp(nm, pfx, plen) == 0) matches[mcnt++] = nm;
        }
    }
    if (mcnt == 0u) {
        snprintf(g_con.tab_hint, sizeof(g_con.tab_hint), "No matches for '%s'", pfx);
        return;
    }

    size_t lcp = strlen(matches[0]);
    for (uint32_t i = 1u; i < mcnt; ++i) {
        size_t k = 0u;
        while (k < lcp && matches[0][k] == matches[i][k]) k++;
        lcp = k;
    }
    if (lcp > plen) con_insert_bytes(matches[0] + plen, (uint32_t)(lcp - plen));
    if (mcnt == 1u && g_con.cursor == g_con.len) {
        con_insert_bytes(" ", 1u);
        g_con.tab_hint[0] = '\0';
    } else {
        size_t pos = 0u;
        g_con.tab_hint[0] = '\0';
        for (uint32_t i = 0u; i < mcnt && i < 5u; ++i) {
            int w = snprintf(g_con.tab_hint + pos, sizeof(g_con.tab_hint) - pos,
                             "%s%s", (i > 0u) ? "  " : "", matches[i]);
            if (w <= 0 || pos + (size_t)w >= sizeof(g_con.tab_hint)) break;
            pos += (size_t)w;
        }
    }
}

int vf_console_is_open(void) { return g_con.open; }

void vf_console_toggle(int open, char prefix_char) {
    g_con.open = (open != 0) ? 1 : 0;
    g_con.input[0] = '\0';
    g_con.len = 0u;
    g_con.cursor = 0u;
    g_con.sel_anchor = 0u;
    g_con.hist_pos = -1;
    g_con.tab_hint[0] = '\0';
    if (g_con.open && prefix_char >= 32 && prefix_char < 127) {
        g_con.input[0] = prefix_char;
        g_con.input[1] = '\0';
        g_con.len = 1u;
        g_con.cursor = 1u;
        g_con.sel_anchor = 1u;
    }
}

uint32_t vf_console_copy_selection(char *out_buf, uint32_t cap, int cut) {
    if (!g_con.open || !out_buf || cap == 0u) return 0u;
    uint32_t s0 = 0u, s1 = 0u;
    con_sel_range(&s0, &s1);
    if (s0 == s1) { out_buf[0] = '\0'; return 0u; }
    uint32_t n = s1 - s0;
    if (n >= cap) n = cap - 1u;
    memcpy(out_buf, g_con.input + s0, n);
    out_buf[n] = '\0';
    if (cut) con_delete_range(s0, s1);
    return n;
}

void vf_console_paste_text(const char *utf8_str) {
    if (!g_con.open || !utf8_str || !*utf8_str) return;
    if (con_has_sel()) con_delete_sel();
    uint32_t avail = (g_con.len + 1u < VF_CONSOLE_LINE_MAX)
                     ? (VF_CONSOLE_LINE_MAX - 1u - g_con.len) : 0u;
    if (avail == 0u) return;
    char clean[VF_CONSOLE_LINE_MAX];
    uint32_t out_n = 0u;
    const unsigned char *p = (const unsigned char *)utf8_str;
    while (*p && out_n < avail) {
        unsigned char c = *p;
        if (c == '\r' || c == '\n' || c == '\t') {
            clean[out_n++] = ' ';
            p++;
        } else if (c < 0x20u || c == 0x7Fu) {
            p++;
        } else if (c < 0x80u) {
            clean[out_n++] = (char)c;
            p++;
        } else {
            uint32_t seq = (c < 0xE0u) ? 2u : ((c < 0xF0u) ? 3u : 4u);
            if (out_n + seq > avail) break;
            uint32_t ok = 1u;
            for (uint32_t k = 1u; k < seq; ++k) {
                if ((p[k] & 0xC0u) != 0x80u) { ok = 0u; break; }
            }
            if (!ok) { p++; continue; }
            for (uint32_t k = 0u; k < seq; ++k) clean[out_n++] = (char)p[k];
            p += seq;
        }
    }
    con_insert_bytes(clean, out_n);
}

void vf_console_input_event(int kind, int key_or_codepoint, int mods) {
    if (!g_con.open) return;

    if (kind == VF_CON_EV_TEXT) {
        uint32_t cp = (uint32_t)key_or_codepoint;
        if (cp < 32u || cp == 127u) return;
        if (con_has_sel()) con_delete_sel();
        char utf8[4];
        uint32_t n = 0u;
        if (cp < 0x80u) {
            utf8[0] = (char)cp; n = 1u;
        } else if (cp < 0x800u) {
            utf8[0] = (char)(0xC0u | (cp >> 6u));
            utf8[1] = (char)(0x80u | (cp & 0x3Fu));
            n = 2u;
        } else if (cp < 0x10000u) {
            utf8[0] = (char)(0xE0u | (cp >> 12u));
            utf8[1] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
            utf8[2] = (char)(0x80u | (cp & 0x3Fu));
            n = 3u;
        }
        con_insert_bytes(utf8, n);
        return;
    }

    if (kind != VF_CON_EV_KEY) return;
    int shift = (mods & VF_CON_MOD_SHIFT) != 0;
    int ctrl  = (mods & VF_CON_MOD_CTRL)  != 0;
    switch (key_or_codepoint) {
        case VF_CON_KEY_ESC:
            vf_console_toggle(0, 0);
            break;
        case VF_CON_KEY_SELECT_ALL:
            g_con.sel_anchor = 0u;
            g_con.cursor = g_con.len;
            break;
        case VF_CON_KEY_ENTER:
            if (g_con.len > 0u) {
                char echo[VF_CONSOLE_LINE_MAX + 4u];
                snprintf(echo, sizeof(echo), "> %s", g_con.input);
                vf_console_log_append(echo);
                con_hist_push(g_con.input);
                (void)vf_cmd_exec_line(g_con.input);
            }
            g_con.input[0] = '\0';
            g_con.len = 0u;
            g_con.cursor = 0u;
            g_con.sel_anchor = 0u;
            g_con.tab_hint[0] = '\0';
            if (shift) g_con.open = 0;
            break;
        case VF_CON_KEY_BS:
            if (con_has_sel()) {
                con_delete_sel();
            } else if (g_con.cursor > 0u && g_con.len > 0u) {
                uint32_t d = ctrl ? con_word_prev(g_con.cursor) : con_utf8_prev(g_con.cursor);
                con_delete_range(d, g_con.cursor);
            }
            break;
        case VF_CON_KEY_DEL:
            if (con_has_sel()) {
                con_delete_sel();
            } else if (g_con.cursor < g_con.len) {
                uint32_t e = ctrl ? con_word_next(g_con.cursor) : con_utf8_next(g_con.cursor);
                con_delete_range(g_con.cursor, e);
            }
            break;
        case VF_CON_KEY_LEFT: {
            uint32_t s0 = 0u, s1 = 0u;
            con_sel_range(&s0, &s1);
            if (!shift && !ctrl && s0 != s1) {
                g_con.cursor = s0;
                g_con.sel_anchor = s0;
            } else {
                g_con.cursor = ctrl ? con_word_prev(g_con.cursor) : con_utf8_prev(g_con.cursor);
                if (!shift) g_con.sel_anchor = g_con.cursor;
            }
            break;
        }
        case VF_CON_KEY_RIGHT: {
            uint32_t s0 = 0u, s1 = 0u;
            con_sel_range(&s0, &s1);
            if (!shift && !ctrl && s0 != s1) {
                g_con.cursor = s1;
                g_con.sel_anchor = s1;
            } else {
                g_con.cursor = ctrl ? con_word_next(g_con.cursor) : con_utf8_next(g_con.cursor);
                if (!shift) g_con.sel_anchor = g_con.cursor;
            }
            break;
        }
        case VF_CON_KEY_HOME:
            g_con.cursor = 0u;
            if (!shift) g_con.sel_anchor = 0u;
            break;
        case VF_CON_KEY_END:
            g_con.cursor = g_con.len;
            if (!shift) g_con.sel_anchor = g_con.len;
            break;
        case VF_CON_KEY_UP:
            if (g_con.hist_count > 0u) {
                if (g_con.hist_pos < 0) g_con.hist_pos = 0;
                else if ((uint32_t)(g_con.hist_pos + 1) < g_con.hist_count) g_con.hist_pos++;
                uint32_t idx = (g_con.hist_head + VF_CON_HIST_CAP - 1u - (uint32_t)g_con.hist_pos) % VF_CON_HIST_CAP;
                con_set_input(g_con.hist[idx]);
            }
            break;
        case VF_CON_KEY_DOWN:
            if (g_con.hist_pos > 0) {
                g_con.hist_pos--;
                uint32_t idx = (g_con.hist_head + VF_CON_HIST_CAP - 1u - (uint32_t)g_con.hist_pos) % VF_CON_HIST_CAP;
                con_set_input(g_con.hist[idx]);
            } else if (g_con.hist_pos == 0) {
                g_con.hist_pos = -1;
                con_set_input("");
            }
            break;
        case VF_CON_KEY_TAB:
            con_tab_complete();
            break;
        default:
            break;
    }
}

void vf_menu_draw_console(int fb_w, int fb_h) {
    if (!g_con.open) return;
    while (atomic_flag_test_and_set_explicit(&g_con_log_lock, memory_order_acquire)) {}
    uint32_t s0 = 0u, s1 = 0u;
    con_sel_range(&s0, &s1);
    vf_console_view_t v;
    v.lines     = (const char (*)[VF_CONSOLE_LINE_MAX])g_con.log;
    v.log_head  = g_con.log_head;
    v.log_count = g_con.log_count;
    v.input     = g_con.input;
    v.len       = g_con.len;
    v.cursor    = g_con.cursor;
    v.sel_start = s0;
    v.sel_end   = s1;
    v.open      = g_con.open;
    v.tab_hint  = g_con.tab_hint;
    vf_menu_render_console_view(fb_w, fb_h, &v);
    atomic_flag_clear_explicit(&g_con_log_lock, memory_order_release);
}
