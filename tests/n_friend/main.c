#include "systems_host.h"
#include "plugin_props.h"
#include "logic.h"

enum { GUARD_TEAM = 2, OTHER_TEAM = 3, WALKER_TEAM = 7 };

static int make_bot(const char *name, int team, float x, float z)
{
    float pos[3];
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    int p = createplayer(), h;
    pos[0] = x;
    pos[1] = 20;
    pos[2] = z;
    CHECK(p >= 0);
    strcpy(sr_players[p].name, name);
    sr_players[p].is_bot = 1;
    sr_players[p].team = team;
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

/* 1 when the bot has the human in its threat list. */
static int threatens(int player, int human)
{
    int j;
    for (j = 0; j < sr_players[player].num_threats; ++j)
        if (sr_players[player].threats[j].human == human)
            return 1;
    return 0;
}

/* Runs the perception of the bot a few times, as the bot AI does in each tick. */
static void look(int player)
{
    int i;
    for (i = 0; i < 4; ++i)
        ai_assessthreats(player, sr_players[player].human_id);
}

/* 1 when the guard holds fire because a human stands on the line to the far end. */
static int holds_fire(int guard)
{
    Human *me = &sr_humans[sr_players[guard].human_id];
    vec3 end = me->bones[2].pos;
    end.z -= 40;
    return ai_friend_in_line(guard, sr_players[guard].human_id, &me->bones[2].pos, &end, 128.0f);
}

int main(int argc, char **argv)
{
    int guard, other, walker, walker_body;
    world_start();
    /* The identity frame looks to -z: the walker stands 10 units in front of both bots. */
    guard = make_bot("Guard", GUARD_TEAM, 200, 200);
    other = make_bot("Other", OTHER_TEAM, 202, 200);
    walker = make_bot("Walker", WALKER_TEAM, 200, 190);
    walker_body = sr_players[walker].human_id;
    sv_systems_install();
    sv_game_ready();

    /* The game takes a human of another team as a threat, and shoots through it. */
    look(guard);
    look(other);
    CHECK(threatens(guard, walker_body) && threatens(other, walker_body));
    CHECK(!holds_fire(guard));
    command("nfriend check");
    CHECK(!sv_props_ai_friend(walker_body, GUARD_TEAM));

    /* The bit of the guard team: the guard drops the threat at once and holds fire, the other bot does not. */
    command("nfriend guard");
    CHECK(sv_props_ai_friend(walker_body, GUARD_TEAM) && !sv_props_ai_friend(walker_body, OTHER_TEAM));
    ai_assessthreats(guard, sr_players[guard].human_id);
    CHECK(!threatens(guard, walker_body));
    CHECK(holds_fire(guard));
    look(other);
    CHECK(threatens(other, walker_body));
    /* A target that a plugin gives still wins over the perception. */
    command("nfriend target");
    look(guard);
    sv_ai_after_threats(guard);
    CHECK(sr_players[guard].num_threats == 1 && threatens(guard, walker_body));
    command("nfriend untarget");
    /* All bots. */
    command("nfriend all");
    look(guard);
    look(other);
    CHECK(!threatens(guard, walker_body) && !threatens(other, walker_body));
    /* Mask 0 gives the normal targets back. */
    command("nfriend none");
    look(guard);
    CHECK(threatens(guard, walker_body));
    command("nfriend all");

    if (argc > 1 && !strcmp(argv[1], "--reuse")) {
        /* A new body in the slot is a normal target. */
        sv_entity_deleted(SV_ENTITY_HUMAN, (uint32_t)walker_body);
        sv_entity_created(SV_ENTITY_HUMAN, (uint32_t)walker_body);
        CHECK(!sv_props_ai_friend(walker_body, GUARD_TEAM));
        look(guard);
        CHECK(threatens(guard, walker_body));
        sv_plugins_stop();
        puts("N_FRIEND_REUSE_PASS");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--reset")) {
        sv_game_reset();
        CHECK(!sv_props_ai_friend(walker_body, GUARD_TEAM));
        sv_plugins_stop();
        puts("N_FRIEND_RESET_PASS");
        return 0;
    }
    /* A disabled plugin gives the normal targets back while the world goes on. */
    CHECK(sv_plugins_disable("test.nfriend") == SV_OK);
    CHECK(!sv_props_ai_friend(walker_body, GUARD_TEAM));
    look(guard);
    CHECK(threatens(guard, walker_body));
    CHECK(!holds_fire(guard));
    sv_plugins_stop();
    puts("N_FRIEND_PASS");
    return 0;
}
