#define _POSIX_C_SOURCE 200809L
#include "vf_stone_world.h"
#include "vf_world_internal.h"
#include "vf_cmd.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void write_scenario_vf(const char *path) {
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fprintf(f,
        "# VoxelFlow v24 Command Engine + 8-bit Redstone Test Scenario\n"
        "clear 0 4 0 40 12 20\n"
        "pal S=stone D=babbage_drum B=redstone_bus W=redstone_wire A=redstone_alu\n"
        "# Build support floor\n"
        "box 0 4 0 32 4 10 S\n"
        "# 2D ASCII raster map at y=5, x=2, z=2:\n"
        "# Row z=2: Drum at (2,5,2)\n"
        "# Row z=3: Bus at (2,5,3) -> 16 dust blocks at x=3..18 -> 17th dust at x=19\n"
        "map 5 2 2 D/BWWWWWWWWWWWWWWWWW\n"
        "# Program Drum at (2,5,2): R0=173 (0xAD), OUT port 1 (S/+Z) = R0, WAIT 64\n"
        "drum_op 2 5 2 0 10AD\n"
        "drum_op 2 5 2 1 3200\n"
        "drum_op 2 5 2 2 F040\n"
        "tick 4\n"
        "# Verify full 8-bit byte (173) reaches bus, 1st dust, 16th dust, and drops to 0 on 17th\n"
        "assert_sig 2 5 3 173\n"
        "assert_sig 3 5 3 173\n"
        "assert_sig 18 5 3 173\n"
        "assert_sig 19 5 3 0\n"
        "# Switch Drum to preset 0 (Counter 0..255) and advance 2 ticks\n"
        "drum 2 5 2 0\n"
        "tick 2\n"
        "# Test ALU parameter config via rs command\n"
        "set 2 5 7 redstone_alu\n"
        "rs 2 5 7 4 63 1\n"
        "# Test vector primitives: boxh, line, ring, clear\n"
        "boxh 20 6 0 24 9 4 stone\n"
        "assert_blk 20 6 0 stone\n"
        "assert_blk 22 7 2 air\n"
        "line 0 8 0 6 8 6 cobblestone\n"
        "assert_blk 0 8 0 cobblestone\n"
        "assert_blk 3 8 3 cobblestone\n"
        "assert_blk 6 8 6 cobblestone\n"
        "ring 12 9 12 4 1 stone\n"
        "assert_blk 16 9 12 stone\n"
        "assert_blk 12 9 12 air\n"
        "tp 10.5 12.0 10.5 45.0 -15.0\n"
        "time 0.25\n"
        "mode creative\n"
        "mode fly\n"
    );
    fclose(f);
}

int main(void) {
    _Static_assert(sizeof(vf_cmd_t) == 32u, "vf_cmd_t size check");

    vf_stone_init(1u, 2u, 3u, NULL);
    vf_cmd_reset_stats();

    const char *vf_path = "/tmp/vf_test_scenario.vf";
    write_scenario_vf(vf_path);

    int rc = vf_cmd_exec_file(vf_path);
    assert(rc == 0);

    uint32_t ran = vf_cmd_drain_tick();
    assert(ran > 0u);
    assert(vf_cmd_get_fail_count() == 0u);
    assert(vf_cmd_get_pass_count() == 11u);

    /* Verify ALU rs config took effect */
    uint16_t alu_nid = vf_rs_find(&g_rs, 0u, 2, 5, 7);
    assert(alu_nid != VF_RS_NONE);
    assert(g_rs.param[alu_nid] == 4u);
    assert(g_rs.conn_mask[alu_nid] == 63u);
    assert(g_rs.mirror[alu_nid] == 1u);

    /* Verify tp & mode */
    assert(g_creative_mode == 1);
    assert(vf_stone_is_flying() == 1);

    /* Verify live non-blocking POSIX FIFO -> epoll thread -> SPSC ring -> drain */
    int wfd = open(VF_CMD_FIFO_PATH, O_WRONLY | O_NONBLOCK);
    if (wfd >= 0) {
        const char *msg = "set 30 6 0 stone\nassert_blk 30 6 0 stone\n";
        ssize_t wr = write(wfd, msg, strlen(msg));
        assert(wr == (ssize_t)strlen(msg));
        close(wfd);
        for (int tries = 0; tries < 50 && vf_cmd_get_pass_count() < 12u; ++tries) {
            nanosleep(&(struct timespec){0, 2000000L}, NULL);
            (void)vf_cmd_drain_tick();
        }
        assert(vf_cmd_get_pass_count() == 12u);
        assert(vf_cmd_get_fail_count() == 0u);
    }

    /* Idle drain must be O(1) and return 0 */
    assert(vf_cmd_drain_tick() == 0u);

    vf_cmd_shutdown();
    unlink(vf_path);
    printf("ALL CMD ENGINE TESTS PASSED (%u assertions)\n", vf_cmd_get_pass_count());
    return 0;
}
