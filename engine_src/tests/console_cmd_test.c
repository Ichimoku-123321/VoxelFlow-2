#define _POSIX_C_SOURCE 200809L
#include "vf_app_internal.h"
#include "vf_cmd.h"
#include "vf_menu.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static void send_text(const char *s) {
    for (size_t i = 0u; s[i]; ++i) {
        vf_console_input_event(VF_CON_EV_TEXT, (unsigned char)s[i], 0);
    }
}

static void get_console_line(char *buf, uint32_t cap) {
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_SELECT_ALL, VF_CON_MOD_CTRL);
    uint32_t n = vf_console_copy_selection(buf, cap, 0);
    buf[n] = '\0';
}

static void test_smart_coords_and_queries(void) {
    g_phys.tiles[0].px[0] = 10.5f;
    g_phys.tiles[0].py[0] = 20.0f;
    g_phys.tiles[0].pz[0] = 30.5f;
    g_last_yaw = 0.0f;
    g_last_pitch = 0.0f;

    assert(vf_cmd_exec_line("/set ~2 ~0 ~-1 stone 5") == 0);
    vf_cmd_drain_tick();
    uint16_t cell = get_block_world(12, 20, 29);
    assert(VF_CELL_ID(cell) == VF_ST_STONE);
    assert(VF_CELL_META(cell) == 5u);

    assert(vf_cmd_exec_line("set ^0 ^0 ^3 dirt") == 0);
    vf_cmd_drain_tick();
    assert(VF_CELL_ID(get_block_world(10, 21, 33)) == VF_ST_DIRT);

    g_last_pitch = 90.0f;
    assert(vf_cmd_exec_line("set ^1 ^0 ^2 cobble") == 0);
    vf_cmd_drain_tick();
    assert(VF_CELL_ID(get_block_world(11, 19, 30)) == VF_ST_COBBLE);

    g_last_pitch = -90.0f;
    assert(vf_cmd_exec_line("set ^0 ^0 ^2 stone") == 0);
    vf_cmd_drain_tick();
    assert(VF_CELL_ID(get_block_world(10, 23, 30)) == VF_ST_STONE);
    g_last_pitch = 0.0f;

    assert(vf_cmd_exec_line("set ^0 ~0 0 stone") < 0);
    assert(vf_cmd_exec_line("set 0 ^0 0 stone") < 0);

    g_hit_valid = 1; g_hit_body_id = 0u;
    g_hit_x = 14; g_hit_y = 20; g_hit_z = 30;
    g_hit_nx = 0; g_hit_ny = 1; g_hit_nz = 0;
    assert(vf_cmd_exec_line("set @hit stone") == 0);
    assert(vf_cmd_exec_line("set @place dirt") == 0);
    vf_cmd_drain_tick();
    assert(VF_CELL_ID(get_block_world(14, 20, 30)) == VF_ST_STONE);
    assert(VF_CELL_ID(get_block_world(14, 21, 30)) == VF_ST_DIRT);

    uint32_t before = vf_console_get_log_count();
    assert(vf_cmd_exec_line("/pos") == 0);
    assert(vf_cmd_exec_line("/hit") == 0);
    assert(vf_cmd_exec_line("/get @hit") == 0);
    assert(vf_cmd_exec_line("/body list") == 0);
    assert(vf_cmd_exec_line("/help") == 0);
    vf_cmd_drain_tick();
    assert(vf_console_get_log_count() > before);

    printf("  [PASS] smart_coords_and_queries\n");
}

static void test_console_input_and_tab(void) {
    assert(vf_console_is_open() == 0);
    vf_console_toggle(1, '/');
    assert(vf_console_is_open() == 1);

    send_text("po");
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_TAB, 0); /* completes "/pos " */
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_ENTER, 0);
    assert(vf_console_is_open() == 1); /* plain Enter keeps console open */
    vf_cmd_drain_tick();
    assert(strstr(vf_console_get_last_log(), "POS ") != NULL);

    /* UP recalls "/pos ", Shift+Enter executes & closes console */
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_UP, 0);
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_ENTER, VF_CON_MOD_SHIFT);
    assert(vf_console_is_open() == 0);
    vf_cmd_drain_tick();
    assert(strstr(vf_console_get_last_log(), "POS ") != NULL);

    printf("  [PASS] console_input_and_tab\n");
}

static void test_console_selection_clipboard_and_614_tab(void) {
    char buf[512];
    vf_console_toggle(1, 0);
    send_text("set 0 0 0 stone");

    /* Shift+Left x5 selects "stone" */
    for (int i = 0; i < 5; ++i) {
        vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_LEFT, VF_CON_MOD_SHIFT);
    }
    uint32_t n = vf_console_copy_selection(buf, sizeof(buf), 0);
    assert(n == 5u && strcmp(buf, "stone") == 0);

    /* Cut selection removes "stone" */
    n = vf_console_copy_selection(buf, sizeof(buf), 1);
    assert(n == 5u && strcmp(buf, "stone") == 0);

    /* Paste with \r\n\t sanitizes control chars to spaces */
    vf_console_paste_text("dirt\r\n\t5");
    get_console_line(buf, sizeof(buf));
    assert(strcmp(buf, "set 0 0 0 dirt   5") == 0);

    /* Typing while everything is selected replaces entire line */
    send_text("alpha beta gamma");
    /* Ctrl+BS deletes "gamma" */
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_BS, VF_CON_MOD_CTRL);
    /* Ctrl+Left jumps to "beta", Ctrl+Del deletes "beta" */
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_LEFT, VF_CON_MOD_CTRL);
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_DEL, VF_CON_MOD_CTRL);
    get_console_line(buf, sizeof(buf));
    assert(strcmp(buf, "alpha  ") == 0);

    /* Overflow protection: 400B paste clamps safely below VF_CONSOLE_LINE_MAX */
    char big[401];
    memset(big, 'x', 400);
    big[400] = '\0';
    vf_console_paste_text(big);
    get_console_line(buf, sizeof(buf));
    assert(strlen(buf) == VF_CONSOLE_LINE_MAX - 1u);

    /* 614-block Tab completion: "set 0 0 0 pro" -> "set 0 0 0 propeller " */
    vf_console_toggle(1, 0);
    send_text("set 0 0 0 pro");
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_TAB, 0);
    get_console_line(buf, sizeof(buf));
    assert(strcmp(buf, "set 0 0 0 propeller ") == 0);

    /* "set ~ ~ ~ lift_" -> "set ~ ~ ~ lift_balloon " */
    vf_console_toggle(1, 0);
    send_text("set ~ ~ ~ lift_");
    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_TAB, 0);
    get_console_line(buf, sizeof(buf));
    assert(strcmp(buf, "set ~ ~ ~ lift_balloon ") == 0);

    vf_console_input_event(VF_CON_EV_KEY, VF_CON_KEY_ESC, 0);
    assert(vf_console_is_open() == 0);
    printf("  [PASS] console_selection_clipboard_and_614_tab\n");
}

static void test_py_security_validation(void) {
    assert(vf_cmd_exec_line("py ../evil") < 0);
    assert(vf_cmd_exec_line("py foo/bar") < 0);
    assert(vf_cmd_exec_line("py bad;cmd") < 0);
    assert(vf_cmd_exec_line("py nonexistent_script_xyz") < 0);
    printf("  [PASS] py_security_validation\n");
}

static void test_unix_socket_roundtrip(void) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(fd >= 0);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", VF_CMD_SOCK_PATH);

    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    assert(rc == 0);

    const char *req = "set 18 22 18 stone\nget 18 22 18\n";
    ssize_t wr = send(fd, req, strlen(req), 0);
    assert(wr == (ssize_t)strlen(req));

    char resp[512];
    size_t got = 0u;
    memset(resp, 0, sizeof(resp));
    for (int iter = 0; iter < 100 && got < sizeof(resp) - 1u; ++iter) {
        vf_cmd_drain_tick();
        ssize_t n = recv(fd, resp + got, sizeof(resp) - 1u - got, MSG_DONTWAIT);
        if (n > 0) {
            got += (size_t)n;
            resp[got] = '\0';
            if (strstr(resp, "BLK 18 22 18") != NULL) break;
        }
        { struct timespec ts = { 0, 5000000L }; nanosleep(&ts, NULL); }
    }
    close(fd);

    assert(strstr(resp, "OK") != NULL);
    assert(strstr(resp, "BLK 18 22 18") != NULL);
    assert(strstr(resp, "name=stone") != NULL);
    printf("  [PASS] unix_socket_roundtrip\n");
}

int main(void) {
    printf("[console_cmd_test] starting...\n");
    vf_stone_init(1, 2, 0, NULL);
    vf_cmd_init();
    test_smart_coords_and_queries();
    test_console_input_and_tab();
    test_console_selection_clipboard_and_614_tab();
    test_py_security_validation();
    test_unix_socket_roundtrip();
    vf_cmd_shutdown();
    printf("[console_cmd_test] ALL PASS!\n");
    return 0;
}
