/* The host side of the input override checks (N81). The test plays the parts of the main loop by hand: the default AI writes
 * the input of a bot, sv_input_client stands for a packet of a client, and sv_input_apply runs where the main loop calls it. */
#include "systems_host.h"
#include "sv_game_write.h"
#include "sv_game_ai.h"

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

/* The car of the test world, or a new one. */
static int make_car(int fresh)
{
    static const vec3 position = {210, 20, 200};
    static const vec3 rotation[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    int o = fresh ? createobject(0, &position, NULL, rotation, 0) : world_object;
    CHECK(o >= 0);
    sr_objects[o].health = 100;
    sr_objects[o].num_seats = 2;
    return o;
}

static void seat(int player, int object)
{
    int h = sr_players[player].human_id;
    sr_objects[object].driver = player;
    sr_humans[h].vehicle_id = object;
    sr_humans[h].vehicle_seat = 0;
}

static void command(const char *text)
{
    sr_players[world_player].godmode = 0;
    CHECK(sv_plugins_command(0, text));
    CHECK(sr_players[world_player].godmode == 1);
}

static void put(int p, float a0, float a1, float a2, float a3, uint32_t buttons)
{
    sr_players[p].input_axes[0] = a0;
    sr_players[p].input_axes[1] = a1;
    sr_players[p].input_axes[2] = a2;
    sr_players[p].input_axes[3] = a3;
    sr_players[p].input_buttons = buttons;
}

/* A packet of a client: the server reads the input into the player, then the override sees it. */
static void packet(int p, float a0, float a1, float a2, float a3, uint32_t buttons)
{
    put(p, a0, a1, a2, a3, buttons);
    sv_input_client(p);
}

static int axes(int p, float a0, float a1, float a2, float a3)
{
    const float *a = sr_players[p].input_axes;
    return a[0] == a0 && a[1] == a1 && a[2] == a2 && a[3] == a3;
}

/* The plugins hold the driver and the pilot. Each mode below ends them in another way, and then nothing is written. */
static void cleanup_mode(const char *mode, int driver, int pilot)
{
    packet(pilot, 0, 0, 0, 0, 0);
    command("ninput hold-all");
    put(driver, 1, 0.2f, 1, 0.9f, 0);
    sv_input_apply();
    CHECK(axes(driver, 1, 0.3f, 1, 0.9f));
    if (!strcmp(mode, "--stop")) {
        /* The stop gives the parts of the bot back as 0, as any end does. */
        CHECK(sv_plugins_disable("test.ninput") == SV_OK);
        put(driver, 1, 0.3f, 1, 0.9f, 0);
        sv_input_before_ai(driver);
        CHECK(axes(driver, 1, 0, 1, 0.9f));
        /* A real player gets the input of its client back with no new packet. */
        sv_input_apply();
        CHECK(axes(pilot, 0, 0, 0, 0));
    } else if (!strcmp(mode, "--reset")) {
        sv_game_reset();
    } else {
        /* The player leaves and a new one takes the slot. */
        sv_entity_deleted(SV_ENTITY_PLAYER, (uint32_t)driver);
        sv_entity_created(SV_ENTITY_PLAYER, (uint32_t)driver);
        sv_entity_deleted(SV_ENTITY_PLAYER, (uint32_t)pilot);
        sv_entity_created(SV_ENTITY_PLAYER, (uint32_t)pilot);
    }
    put(driver, 1, 0.2f, 1, 0.9f, 0);
    packet(pilot, 0, 0, 0, 0, 0);
    sv_input_apply();
    CHECK(axes(driver, 1, 0.2f, 1, 0.9f));
    CHECK(axes(pilot, 0, 0, 0, 0));
}

int main(int argc, char **argv)
{
    int driver, walker, ghost, pilot, body, car;
    world_start();
    driver = make_bot("Driver");
    walker = make_bot("Walker");
    ghost = make_bot("Ghost");
    pilot = make_bot("Pilot");
    /* Pilot is a real player. */
    sr_players[pilot].is_bot = 0;
    body = sr_players[pilot].human_id;
    /* A bot with no body. */
    sr_humans[sr_players[ghost].human_id].player_id = -1;
    sr_players[ghost].human_id = -1;
    seat(driver, make_car(0));
    car = make_car(1);
    seat(pilot, car);
    sr_players[driver].input_mode = 2;
    sr_players[pilot].input_mode = 2;
    sv_systems_install();
    sv_game_ready();

    if (argc > 1 && !strcmp(argv[1], "--missing-player-input")) {
        command("ninput missing-player-input");
        sv_plugins_stop();
        puts("N_INPUT_PLAYER_CAP_PASS");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--missing-ai")) {
        command("ninput missing-ai");
        sv_plugins_stop();
        puts("N_INPUT_AI_CAP_PASS");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--missing-read")) {
        /* Without read the plugin finds no player by name, so the test gives the references. applied stays 0. */
        char text[96];
        packet(pilot, 0, 0.5f, 0, 0.7f, 0);
        sv_input_apply();
        snprintf(text, sizeof text, "ninput noread %llu %llu", (unsigned long long)sv_entity_at(SV_ENTITY_PLAYER, (uint32_t)pilot),
            (unsigned long long)sv_entity_at(SV_ENTITY_PLAYER, (uint32_t)world_player));
        command(text);
        sv_input_apply();
        command("ninput noread-check");
        sv_plugins_stop();
        puts("N_INPUT_READ_CAP_PASS");
        return 0;
    }
    if (argc > 1) {
        cleanup_mode(argv[1], driver, pilot);
        sv_plugins_stop();
        printf("N_INPUT_CLEANUP_PASS %s\n", argv[1]);
        return 0;
    }
    command("ninput errors");

    /* A bot driver: the steering and the throttle of the plugin go over the default AI, for 3 ticks. The shifter and the
     * gear pedal stay with the AI, and the input mode of the car does not change. */
    command("ninput bot-steer");
    {
        int k;
        for (k = 0; k < 4; ++k) {
            sv_input_before_ai(driver);
            /* The AI of a driver with no route writes only the gears. The ended override gives the steering and the
             * throttle back as 0 before the AI runs, so the car does not keep the plugin values. */
            if (k == 3)
                CHECK(axes(driver, 1, 0, 1, 0));
            put(driver, 1, 0.2f, 1, 0.9f, 0);
            sv_input_apply();
            CHECK(k < 3 ? axes(driver, 1, 0.5f, 1, -0.25f) : axes(driver, 1, 0.2f, 1, 0.9f));
            CHECK(sr_players[driver].input_mode == 2);
        }
    }
    command("ninput ended-ticks");
    /* The neutral step runs once. */
    put(driver, 1, 0.5f, 1, -0.25f, 0);
    sv_input_before_ai(driver);
    CHECK(axes(driver, 1, 0.5f, 1, -0.25f));
    /* The reverse gear needs axis 0 at 2. */
    command("ninput reverse");
    put(driver, 1, 0.2f, 1, 0.9f, 0);
    sv_input_apply();
    CHECK(axes(driver, 2, 0.2f, 1, 1));

    /* Two owners: the second plugin gets SV_CONFLICT on the override of the first. */
    command("ninput hold");
    command("ninputb conflict");
    command("ninput end");

    /* The control of the ai table (here the driver speed) and an override of another plugin live together. The release of
     * the ai table does not end the override. */
    command("ninput route");
    command("ninputb steer");
    CHECK(sv_ai_speed_base(driver, 1.0f, 9.0f) == 0.5f);
    put(driver, 1, 0.2f, 1, 0.9f, 0);
    sv_input_apply();
    CHECK(axes(driver, 1, -0.7f, 1, 0.9f));
    command("ninput route-again");
    command("ninputb mine");
    put(driver, 1, 0.2f, 1, 0.9f, 0);
    sv_input_apply();
    CHECK(axes(driver, 1, -0.7f, 1, 0.9f));
    command("ninputb end");

    /* The old override_input_partial and input_override on one bot: input_override wins on its parts, and the old
     * override keeps the others. */
    command("ninput legacy");
    command("ninputb walker");
    sr_players[walker].input_mode = 1;
    put(walker, 0.5f, 0.5f, 0.5f, 0.5f, 0);
    sv_ai_after_player(walker);
    sv_input_apply();
    CHECK(axes(walker, 0.1f, 0.1f, 0.1f, 0.9f));

    /* The input lock wins over the override, and the applied input is what the simulation uses. */
    command("ninput lock");
    packet(pilot, 0, 0.25f, 0, 0.3f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0, 0, 0));
    command("ninput unlock");
    packet(pilot, 0, 0.25f, 0, 0.3f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.25f, 0, 0.5f));
    /* With read, applied is the input of the player. */
    command("ninput applied");
    command("ninput end-pilot");

    /* Yield: the server reads the input of the client before it writes the override. A move is a change from the input at
     * the start: here the player already steers 0.25 and holds the throttle at 0.3, which is no move. A tick with no packet
     * leaves the written values in the player, and they are not a move either. */
    command("ninput yield");
    packet(pilot, 0, 0.25f, 0, 0.3f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.8f, 0, 0.6f));
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.8f, 0, 0.6f));
    packet(pilot, 0, 0.3f, 0, 0.35f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.8f, 0, 0.6f));
    packet(pilot, 0, 0.9f, 0, 0.3f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.9f, 0, 0.3f));
    command("ninput yielded");
    /* With no packet before it, the first packet after the start is the start input: a held throttle does not end it. */
    command("ninput yield-part");
    packet(pilot, 0, 0.9f, 0, 0.3f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.8f, 0, 0.6f));
    /* Yield only the parts that the player moved: letting go of the throttle is a move too. */
    packet(pilot, 0, 0.9f, 0, 0, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.8f, 0, 0));
    command("ninput part-yielded");
    command("ninput end-pilot");
    /* A button that is down when the override starts is not a move. A new press is, also after a renewal. */
    packet(pilot, 0, 0, 0, 0, 4);
    sv_input_apply();
    command("ninput buttons");
    packet(pilot, 0, 0, 0, 0, 4);
    sv_input_apply();
    CHECK(sr_players[pilot].input_buttons == 0);
    packet(pilot, 0, 0, 0, 0, 0);
    sv_input_apply();
    command("ninput renew");
    packet(pilot, 0, 0, 0, 0, 4);
    sv_input_apply();
    CHECK(sr_players[pilot].input_buttons == 4);
    command("ninput button-yielded");

    /* When the override of a real player ends and the next packet is late, the parts that it held get the last input of the
     * client back: after an end by the plugin, by the time limit, by a seat change and by death. */
    packet(pilot, 0, 0.1f, 0, 0.2f, 0);
    command("ninput pilot");
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.4f, 0, 0.2f));
    command("ninput end-pilot");
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.1f, 0, 0.2f));
    command("ninput pilot-short");
    sv_input_apply();
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.4f, 0, 0.2f));
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.1f, 0, 0.2f));
    command("ninput ended-ticks-pilot");
    /* A packet in the tick of the end wins over the stored input. */
    command("ninput pilot-short");
    sv_input_apply();
    sv_input_apply();
    packet(pilot, 0, -0.5f, 0, 0.2f, 0);
    sv_input_apply();
    CHECK(axes(pilot, 0, -0.5f, 0, 0.2f));
    packet(pilot, 0, 0.1f, 0, 0.2f, 0);
    /* The override ends when the body leaves its seat, and when the body dies. */
    command("ninput pilot");
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.4f, 0, 0.2f));
    sr_humans[body].vehicle_id = -1;
    sr_objects[car].driver = -1;
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.1f, 0, 0.2f));
    command("ninput ended-body");
    command("ninput pilot");
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.4f, 0, 0.2f));
    sr_humans[body].health = 0;
    sv_input_apply();
    CHECK(axes(pilot, 0, 0.1f, 0, 0.2f));
    command("ninput ended-body");
    command("ninput dead");
    sv_plugins_stop();
    puts("N_INPUT_PASS");
    return 0;
}
