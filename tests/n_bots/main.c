#include "systems_host.h"
#include "sv_game_ai.h"
#include "city.h"
#include "ai_car.h"
#include "sv_game_write.h"
#include "plugin_train.h"
#include "voice_encode.h"
#include "sr_os.h"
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

/* The view of a bot must be the view of the threat aim in player_ai.c for a point. */
static void expect_aim(int p, double x, double y, double z)
{
    vec3 head = sr_humans[sr_players[p].human_id].bones[6].pos;
    double dx = x - head.x, dy = y - head.y - 0.5, dz = z - head.z;
    double yaw = atan2(dx, -dz), pitch = atan2(-dy, sqrt(dx * dx + dz * dz));
    CHECK(fabs(sr_players[p].yaw - yaw) < 0.001 && fabs(sr_players[p].input_pitch - pitch) < 0.001);
}

static void command(const char *text)
{
    sr_players[world_player].godmode = 0;
    CHECK(sv_plugins_command(0, text));
    CHECK(sr_players[world_player].godmode == 1);
}

static int count_type(int type)
{
    int i, n = 0;
    for (i = 0; i < SR_MAX_OBJECT; ++i)
        if (sr_objects[i].active && sr_objects[i].type == type)
            ++n;
    return n;
}

int main(int argc, char **argv)
{
    int bot, driver, scenario, dead, dead_human, released, h;
    int receiver, donor, old_body, donor_body, rider, rider_body;
    float normal_throttle, chase_throttle;
    world_start();
    bot = make_bot("Aim");
    driver = make_bot("Driver");
    scenario = make_bot("Scenario");
    dead = make_bot("Dead");
    dead_human = sr_players[dead].human_id;
    released = make_bot("Release");
    /* A real player with an account and a bot to take the body of. Both bodies are free of accounts. */
    receiver = make_bot("Receiver");
    donor = make_bot("Donor");
    sr_players[receiver].is_bot = 0;
    sr_data_accounts.count = 1;
    sr_players[receiver].account = 0;
    sr_players[receiver].team = sr_players[donor].team = 0;
    old_body = sr_players[receiver].human_id;
    donor_body = sr_players[donor].human_id;
    sr_humans[old_body].account = sr_humans[donor_body].account = -1;
    sr_humans[old_body].team = sr_humans[donor_body].team = 0;
    rider = make_bot("Rider");
    rider_body = sr_players[rider].human_id;
    sr_humans[dead_human].health = -5;
    sr_humans[dead_human].despawn_timer = 3333;
    sr_humans[sr_players[released].human_id].health = -5;
    city_addintersection(0, 0, 0);
    city_addintersection(40, 0, 0);
    addcitystreet(0, 1, 1, 1, "Straight");
    sr_objects[world_object].health = 100;
    sr_objects[world_object].num_seats = 2;
    sr_objects[world_object].driver = driver;
    h = sr_players[driver].human_id;
    sr_humans[h].vehicle_id = world_object;
    sr_humans[h].vehicle_seat = 0;
    sr_humans[rider_body].vehicle_id = world_object;
    sr_humans[rider_body].vehicle_seat = 1;
    sr_players[scenario].ai_chase = 1;
    sv_systems_install();
    sv_game_ready();
    if (argc > 1 && !strcmp(argv[1], "--missing-capability")) {
        command("nbots missing");
        sv_plugins_stop();
        puts("N_BOTS_CAP_PASS");
        return 0;
    }
    command("nbots on");
    sv_ai_after_player(bot);
    playersimulation();
    CHECK(sr_players[bot].move_mode == 2);
    /* The aim posture needs an arm angle, or the gun points 0.78 rad off the view (measured in the real server). */
    CHECK(sr_players[bot].input_extra[0] > 1.5f && sr_players[bot].input_extra[0] < 1.6f);
    CHECK(sr_humans[sr_players[bot].human_id].move_mode == 2);
    CHECK(sr_players[driver].ai_chase == 1);
    CHECK(sr_humans[dead_human].despawn_timer == 100);
    h = sr_players[released].human_id;
    humansimulation();
    CHECK(sr_players[released].human_id == -1 && sr_humans[h].player_id == -1);
    /* The game puts the account of a player on the body of the player when it makes the body. A possession must still work. */
    sr_humans[old_body].account = 3;
    command("nbots possess");
    CHECK(sr_players[receiver].human_id == donor_body && sr_players[donor].human_id == -1);
    CHECK(sr_humans[donor_body].player_id == receiver && sr_humans[old_body].player_id == -1);
    command("nbots unpossess");
    CHECK(sr_players[receiver].human_id == old_body && sr_players[donor].human_id == donor_body);
    CHECK(sr_humans[old_body].player_id == receiver && sr_humans[donor_body].player_id == donor);
    sr_humans[old_body].account = -1;
    /* The teams of the two players differ. The body takes the team of the player, or it keeps its own team with the flag. */
    sr_players[donor].team = 2;
    sr_humans[donor_body].team = 2;
    command("nbots possess-take");
    CHECK(sr_humans[donor_body].team == 0);
    command("nbots unpossess");
    CHECK(sr_humans[donor_body].team == 2 && sr_players[donor].human_id == donor_body);
    command("nbots possess-keep");
    CHECK(sr_players[receiver].human_id == donor_body && sr_humans[donor_body].team == 2);
    /* The old body has no player. The host holds its despawn timer while the possession lasts. */
    sr_humans[old_body].despawn_timer = 100;
    sv_ai_possession_tick();
    CHECK(sr_humans[old_body].despawn_timer == 0xe10);
    command("nbots unpossess");
    CHECK(sr_players[receiver].human_id == old_body && sr_humans[donor_body].team == 2);
    sr_players[donor].team = 0;
    sr_humans[donor_body].team = 0;
    /* The detection of a train off the track: no contact for 96 ticks, or a locomotive on its side. */
    {
        Object saved = sr_objects[200];
        int saved_ticks = (int)sr_game.ticks;
        sr_objects[200].active = 1;
        sr_objects[200].type = 12;
        sr_objects[200].rot[1].y = 1.0f;
        sr_game.ticks = 1000;
        CHECK(sv_train_off_track_ticks(200) == 0 && !sv_train_derailed(200));
        sv_train_contact(200);
        sr_game.ticks = 1050;
        CHECK(sv_train_off_track_ticks(200) == 50 && !sv_train_derailed(200));
        sr_game.ticks = 1096;
        CHECK(sv_train_off_track_ticks(200) == 96 && sv_train_derailed(200));
        sv_train_contact(200);
        CHECK(sv_train_off_track_ticks(200) == 0 && !sv_train_derailed(200));
        sr_objects[200].rot[1].y = 0.0f;
        CHECK(sv_train_derailed(200));
        sr_objects[200].rot[1].y = 1.0f;
        sr_objects[200].type = 5;
        CHECK(!sv_train_derailed(200) && !sv_train_derailed(-1) && !sv_train_derailed(SR_MAX_OBJECT));
        sr_objects[200] = saved;
        sr_game.ticks = saved_ticks;
    }
    h = sr_players[driver].human_id;
    command("nbots off");
    sv_ai_after_player(bot);
    playersimulation();
    CHECK(sr_players[bot].move_mode == 1);
    CHECK(sr_players[bot].input_extra[0] == 0.0f);
    CHECK(sr_humans[sr_players[bot].human_id].move_mode == 1);
    CHECK(sr_players[driver].ai_chase == 0);
    /* A partial override lets the default AI run, then puts the chosen parts over its result for the given updates. */
    command("nbots parts-input");
    CHECK(sv_ai_before_player(bot) == 0);
    sr_players[bot].input_buttons = 1u | 8u;
    sr_players[bot].input_axes[1] = 0.0f;
    sr_players[bot].yaw = 0.25f;
    sv_ai_after_player(bot);
    CHECK((sr_players[bot].input_buttons & 4u) && (sr_players[bot].input_buttons & 9u) == 9u);
    CHECK(sr_players[bot].input_axes[1] == 0.5f && sr_players[bot].yaw == 0.25f);
    sr_players[bot].input_buttons = 0;
    sv_ai_after_player(bot);
    CHECK(sr_players[bot].input_buttons == 4u);
    sr_players[bot].input_buttons = 0;
    sr_players[bot].input_axes[1] = 0.0f;
    sv_ai_after_player(bot);
    CHECK(sr_players[bot].input_buttons == 0 && sr_players[bot].input_axes[1] == 0.0f);
    /* aim_at: the exact view for a point, for an entity and for a passenger. It ends after the given updates. */
    command("nbots aim-at");
    sv_ai_after_player(bot);
    expect_aim(bot, 10, 20, 30);
    sr_players[bot].yaw = 2.0f;
    sv_ai_after_player(bot);
    expect_aim(bot, 10, 20, 30);
    sr_players[bot].yaw = 2.0f;
    sv_ai_after_player(bot);
    CHECK(sr_players[bot].yaw == 2.0f);
    command("nbots aim-entity");
    sv_ai_after_player(bot);
    {
        vec3 torso = sr_humans[dead_human].bones[2].pos;
        expect_aim(bot, torso.x, torso.y, torso.z);
    }
    command("nbots aim-rider");
    sr_players[rider].input_buttons = 0;
    sv_ai_after_player(rider);
    expect_aim(rider, 10, 20, 30);
    CHECK(sr_players[rider].input_buttons & 1u);
    /* Voice rules: deny and force for a pair, the other direction untouched, and the end of a rule. */
    CHECK(sv_voice_mode(bot, receiver) == SV_VOICE_DEFAULT);
    command("nbots voice");
    CHECK(sv_voice_mode(bot, receiver) == SV_VOICE_DENY && sv_voice_mode(receiver, bot) == SV_VOICE_DEFAULT);
    command("nbots voice-force");
    CHECK(sv_voice_mode(bot, receiver) == SV_VOICE_FORCE);
    command("nbots voice-clear");
    CHECK(sv_voice_mode(bot, receiver) == SV_VOICE_DEFAULT);
    command("nbots voice");
    /* The input lock: the held values go over what the client sent, until the lock ends. */
    sr_players[receiver].yaw = 1.0f;
    sr_players[receiver].input_pitch = 0.5f;
    command("nbots lock");
    sr_players[receiver].yaw = 2.0f;
    sr_players[receiver].input_pitch = 0.25f;
    sr_players[receiver].input_axes[0] = sr_players[receiver].input_axes[3] = 1.0f;
    sr_players[receiver].input_buttons = 5;
    sv_input_lock_apply();
    CHECK(sr_players[receiver].input_axes[0] == 0 && sr_players[receiver].input_axes[3] == 0 && sr_players[receiver].input_buttons == 0);
    CHECK(sr_players[receiver].yaw == 1.0f && sr_players[receiver].input_pitch == 0.5f);
    command("nbots unlock");
    sr_players[receiver].yaw = 2.0f;
    sr_players[receiver].input_axes[0] = 1.0f;
    sr_players[receiver].input_buttons = 5;
    sv_input_lock_apply();
    CHECK(sr_players[receiver].input_axes[0] == 1.0f && sr_players[receiver].input_buttons == 5 && sr_players[receiver].yaw == 2.0f);
    /* All parts with all buttons skip the default AI, as override_input does. */
    command("nbots parts-full");
    CHECK(sv_ai_before_player(bot) == 1 && sr_players[bot].input_buttons == 8u);
    sr_objects[world_object].pos = (vec3){80, 5.5f, 2};
    command("nbots street-occupied");
    command("nbots street-blocked");
    command("nbots street-list");
    sr_objects[world_object].pos = (vec3){10, 20, 30};
    g_city.intersections[1].pos.y = 8;
    g_city.intersections[1].y = 1;
    command("nbots street-slope");
    g_city.intersections[1].pos.y = 4;
    g_city.intersections[1].y = 0;
    {
        Player *p = &sr_players[driver];
        Object *o = &sr_objects[world_object];
        p->ai_waypoint = 0;
        p->wait_isec = -1;
        p->waypoints[0].road = p->waypoints[1].road = 0;
        p->waypoints[0].dir = p->waypoints[0].lane = 0;
        p->waypoints[1].turn = 0;
        o->pos = (vec3){80, 4, 2};
        o->rot[0] = (vec3){0, 0, 1};
        o->rot[1] = (vec3){0, 1, 0};
        o->rot[2] = (vec3){-1, 0, 0};
        o->vel = (vec3){0.1f, 0, 0};
        ai_playercar(driver, world_object);
        normal_throttle = p->input_axes[3];
    }
    command("nbots on");
    ai_playercar(driver, world_object);
    CHECK(sr_players[driver].input_axes[3] > normal_throttle);
    chase_throttle = sr_players[driver].input_axes[3];
    /* A base speed of 0 lowers the throttle. -1 gives the speed back. */
    command("nbots speed-cap");
    ai_playercar(driver, world_object);
    CHECK(sr_players[driver].input_axes[3] < chase_throttle);
    command("nbots speed-free");
    ai_playercar(driver, world_object);
    CHECK(sr_players[driver].input_axes[3] == chase_throttle);
    /* A high base speed has no upper bound. The value scales with the turn factor k. */
    command("nbots speed-fast");
    CHECK(sv_ai_speed_base(driver, 0.5f, 9.0f) == 5.0f);
    command("nbots speed-free");
    CHECK(sv_ai_speed_base(driver, 0.5f, 9.0f) == 9.0f);
    /* The parts: lights alone keep the normal speed. Speed with lane change drives faster. All four are the value 1. */
    command("nbots parts-lights");
    CHECK(sr_players[driver].ai_chase == AI_CHASE_LIGHTS);
    command("nbots parts-speed");
    CHECK(sr_players[driver].ai_chase == (AI_CHASE_SPEED | AI_CHASE_LANE));
    command("nbots parts-all");
    CHECK(sr_players[driver].ai_chase == 1);
    command("nbots on");
    sv_ai_after_player(bot);
    /* The aim noise and the sight range: a plugin sets them, and -1 gives the game values back. */
    CHECK(sv_ai_spread(bot) == 1.0f && sv_ai_sight(bot) == 128.0f);
    command("nbots accuracy");
    CHECK(sv_ai_spread(bot) == 0.0f && sv_ai_sight(bot) == 500.0f);
    command("nbots accuracy-free");
    CHECK(sv_ai_spread(bot) == 1.0f && sv_ai_sight(bot) == 128.0f);
    /* A train: the call makes a locomotive and two bogies, and the removal ends the three in the same tick. */
    {
        int ti, loco_before, bogie_before;
        sr_data_numoftracks = 100;
        for (ti = 0; ti < 100; ++ti) {
            sr_data_track[ti].pos.x = (float)(ti * 8);
            sr_data_track[ti].pos.y = 4.0f;
            sr_data_track[ti].pos.z = 20.0f;
        }
        loco_before = count_type(12);
        bogie_before = count_type(13);
        command("nbots train-make");
        CHECK(count_type(12) == loco_before + 1 && count_type(13) == bogie_before + 2);
        command("nbots train-gone");
        objecttimetolive();
        CHECK(count_type(12) == loco_before && count_type(13) == bogie_before);
        while (count_type(12) < 8)
            command("nbots train-make");
        command("nbots train-full");
    }
    /* A WAV file of three frames plays from a bot. The server encodes it in a worker thread. Then it sends one frame for each 20 ms,
     * so three ticks of 16 ms send three frames. Every frame has what the client sends: 38 bytes, mode 1, Speex narrowband mode 5. */
    {
        int head = sr_speex.voice_ring[bot].head & 0x3f, t, f;
        /* The game sets voice_off to 1 for every bot, and a player skips a speaker with that bit. A clip must clear it while it plays. */
        sr_speex.voice_ring[bot].voice_off = 1;
        command("nbots voice-play");
        if (sv_voice_available()) {
            for (t = 0; t < 4000 && sr_speex.voice_ring[bot].head == head; ++t) {
                sv_voice_tick();
                os_sleep(1);
            }
            sv_voice_tick();
            sv_voice_tick();
            CHECK(sr_speex.voice_ring[bot].head == ((head + 3) & 0x3f));
            CHECK(sr_speex.voice_ring[bot].voice_off == 0);
            for (f = 0; f < 3; ++f) {
                int k = (head + f) & 0x3f;
                CHECK(sr_speex.voice_ring[bot].size[k] == 38 && sr_speex.voice_ring[bot].mode[k] == 1);
                CHECK((sr_speex.voice_ring[bot].data[k][0] >> 7) == 0 && ((sr_speex.voice_ring[bot].data[k][0] >> 3) & 15) == 5);
            }
            sv_voice_tick();
            CHECK(sr_speex.voice_ring[bot].head == ((head + 3) & 0x3f));
            CHECK(!sv_voice_busy(sv_entity_at(SV_ENTITY_PLAYER, (uint32_t)bot)));
            CHECK(sr_speex.voice_ring[bot].voice_off == 1);
        }
    }
    /* A looping WAV file plays from an item. The emitter holds the item, the range and the listener. */
    {
        vec3 at = {10, 1, 10}, turn[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        int item = createitem(0, &at, NULL, turn), t;
        char text[64];
        SvEntity entity;
        CHECK(item >= 0);
        entity = sv_entity_at(SV_ENTITY_ITEM, (uint32_t)item);
        sprintf(text, "nbots voice-item %llu", (unsigned long long)entity);
        command(text);
        if (sv_voice_available()) {
            for (t = 0; t < 4000 && sv_voice_emitter_item(0) != item; ++t) {
                sv_voice_tick();
                os_sleep(1);
            }
            CHECK(sv_voice_emitter_item(0) == item && sv_voice_emitter_range(0) == 100.0f);
            CHECK(sv_voice_emitter_hears(0, receiver) && !sv_voice_emitter_hears(0, bot));
            for (t = 0; t < 5; ++t)
                sv_voice_tick();
            CHECK(((const VoiceRing *)sv_voice_emitter_ring(0))->head > 0);
        }
        sprintf(text, "nbots voice-stop %llu", (unsigned long long)entity);
        command(text);
        CHECK(sv_voice_emitter_item(0) == -1);
    }
    command("nbots on");
    sv_ai_after_player(bot);
    sr_humans[h].vehicle_id = 0x40000000;
    command("nbots bad-seat");
    sr_humans[h].vehicle_id = world_object;
    g_city.num_roads = 513;
    command("nbots bad-graph");
    g_city.num_roads = 1;
    g_city.roads[0].ends[0] = 0x40000000;
    command("nbots bad-graph");
    g_city.roads[0].ends[0] = 0;
    /* Give the scenario bot the same valid driver seat for this check. */
    sr_humans[h].vehicle_id = -1;
    h = sr_players[scenario].human_id;
    sr_humans[h].vehicle_id = world_object;
    sr_humans[h].vehicle_seat = 0;
    sr_objects[world_object].driver = scenario;
    command("nbots scenario");
    if (argc > 1 && !strcmp(argv[1], "--reuse")) {
        sv_entity_deleted(SV_ENTITY_PLAYER, (uint32_t)bot);
        sv_entity_created(SV_ENTITY_PLAYER, (uint32_t)bot);
        sv_entity_deleted(SV_ENTITY_PLAYER, (uint32_t)driver);
        sv_entity_created(SV_ENTITY_PLAYER, (uint32_t)driver);
        h = dead_human;
        sv_entity_deleted(SV_ENTITY_HUMAN, (uint32_t)h);
        sv_entity_created(SV_ENTITY_HUMAN, (uint32_t)h);
        sr_humans[h].despawn_timer = 777;
        sv_plugins_stop();
        CHECK(sr_players[bot].move_mode == 2);
        CHECK(sr_players[driver].ai_chase == 1);
        CHECK(sr_humans[h].despawn_timer == 777);
        puts("N_BOTS_REUSE_PASS");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--reset")) {
        sv_game_reset();
        h = dead_human;
        sr_humans[h].despawn_timer = 777;
        sv_plugins_stop();
        CHECK(sr_players[bot].move_mode == 2);
        CHECK(sr_players[driver].ai_chase == 1);
        CHECK(sr_humans[h].despawn_timer == 777);
        puts("N_BOTS_RESET_PASS");
        return 0;
    }
    command("nbots possess");
    CHECK(sr_players[receiver].human_id == donor_body);
    command("nbots lock");
    sv_plugins_stop();
    sr_players[receiver].input_buttons = 5;
    sv_input_lock_apply();
    CHECK(sr_players[receiver].input_buttons == 5);
    CHECK(sv_voice_mode(bot, receiver) == SV_VOICE_DEFAULT);
    CHECK(sr_players[receiver].human_id == old_body && sr_players[donor].human_id == donor_body);
    CHECK(sr_humans[old_body].player_id == receiver && sr_humans[donor_body].player_id == donor);
    CHECK(sr_players[bot].move_mode == 1);
    CHECK((sr_players[bot].input_buttons & 2u) == 0);
    CHECK(sr_players[driver].ai_chase == 0);
    CHECK(sr_players[scenario].ai_chase == 1);
    CHECK(sr_humans[dead_human].despawn_timer == 3333);
    puts("N_BOTS_PASS");
    return 0;
}
