#include "systems_host.h"
#include "plugin_props.h"
#include "humans.h"
#include <math.h>

static int make_bot(const char *name)
{
    float pos[3] = {200, 20, 200};
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    int p = createplayer(), h;
    CHECK(p >= 0);
    strcpy(sr_players[p].name, name);
    sr_players[p].is_bot = 1;
    sr_players[p].move_mode = 1;
    h = createhuman(pos, rot, p);
    CHECK(h >= 0);
    sr_players[p].human_id = h;
    return p;
}

static void command(const char *text)
{
    sr_players[world_player].godmode = 0;
    CHECK(sv_plugins_command(0, text));
    CHECK(sr_players[world_player].godmode == 1);
}

/* The flat speed of bone 0 after the walk of the game ran 300 times on a still floor, running forward. The test world has
 * no level, so it runs human_walk itself and puts the body back after. */
static double walk_speed(int h)
{
    static Human saved;
    Human *hu = &sr_humans[h];
    const vec3 floor = {0, 0, 0};
    double speed;
    int i;
    saved = *hu;
    hu->move_mode = 0;
    hu->input_axes[1] = 0;
    hu->input_axes[3] = 1;
    hu->input_buttons = 0;
    hu->axis = 0;
    hu->body_strength = 1;
    hu->bones[0].vel = floor;
    for (i = 0; i < 300; ++i)
        human_walk(hu, &floor);
    speed = sqrt((double)hu->bones[0].vel.x * hu->bones[0].vel.x + (double)hu->bones[0].vel.z * hu->bones[0].vel.z);
    *hu = saved;
    return speed;
}

static void expect_mode(int p, int mode)
{
    sv_ai_after_player(p);
    playersimulation();
    CHECK(sr_players[p].move_mode == mode);
    CHECK(sr_humans[sr_players[p].human_id].move_mode == mode);
}

int main(int argc, char **argv)
{
    int runner, ghost, body;
    double normal, fast;
    world_start();
    runner = make_bot("Runner");
    ghost = make_bot("Ghost");
    body = sr_players[runner].human_id;
    /* A bot with no body. */
    sr_humans[sr_players[ghost].human_id].player_id = -1;
    sr_players[ghost].human_id = -1;
    sv_systems_install();
    sv_game_ready();
    normal = walk_speed(body);
    /* The limit of the change and the 5% drag stop a body that runs near 0.089 in each tick. */
    CHECK(normal > 0.085 && normal < 0.095);
    command("nrun check");
    CHECK(sv_props_walk_scale(body) == 1.0f);
    CHECK(sv_props_walk_scale(world_human) == 1.0f);

    /* Run, with twice the speed of the game. */
    command("nrun run");
    expect_mode(runner, 0);
    CHECK(sv_props_walk_scale(body) == 2.0f);
    fast = walk_speed(body);
    /* The top speed is the scale times the speed of the game. */
    CHECK(fast > 1.98 * normal && fast < 2.02 * normal);
    /* aim_mode 1 keeps the posture of the aim, and aim_mode 0 gives the walk mode back. */
    command("nrun aim");
    expect_mode(runner, 2);
    command("nrun unaim");
    expect_mode(runner, 0);
    /* The end of the setting gives mode 1 at once. */
    command("nrun end");
    CHECK(sr_players[runner].move_mode == 1);
    expect_mode(runner, 1);
    command("nrun run");
    expect_mode(runner, 0);
    command("nrun release");
    expect_mode(runner, 1);
    command("nrun run");
    expect_mode(runner, 0);

    if (argc > 1 && !strcmp(argv[1], "--reuse")) {
        /* A new bot and a new body in the slots start with the walk of the game. The old lease ends without a write. */
        sv_entity_deleted(SV_ENTITY_PLAYER, (uint32_t)runner);
        sv_entity_created(SV_ENTITY_PLAYER, (uint32_t)runner);
        sv_entity_deleted(SV_ENTITY_HUMAN, (uint32_t)body);
        sv_entity_created(SV_ENTITY_HUMAN, (uint32_t)body);
        CHECK(sv_props_walk_scale(body) == 1.0f);
        sv_ai_after_player(runner);
        CHECK(sr_players[runner].move_mode == 0);
        sv_plugins_stop();
        CHECK(sr_players[runner].move_mode == 0);
        puts("N_RUN_REUSE_PASS");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--reset")) {
        sv_game_reset();
        CHECK(sv_props_walk_scale(body) == 1.0f);
        sv_plugins_stop();
        CHECK(sr_players[runner].move_mode == 0);
        puts("N_RUN_RESET_PASS");
        return 0;
    }
    /* A body that a real player takes walks at the speed of the game, whatever the scale says. */
    sr_players[runner].is_bot = 0;
    CHECK(sv_props_walk_scale(body) == 1.0f);
    sr_players[runner].is_bot = 1;
    CHECK(sv_props_walk_scale(body) == 2.0f);
    /* A disabled plugin gives the walk back while the world goes on. */
    CHECK(sv_plugins_disable("test.nrun") == SV_OK);
    CHECK(sr_players[runner].move_mode == 1);
    CHECK(sv_props_walk_scale(body) == 1.0f);
    CHECK(walk_speed(body) == normal);
    sv_plugins_stop();
    puts("N_RUN_PASS");
    return 0;
}
