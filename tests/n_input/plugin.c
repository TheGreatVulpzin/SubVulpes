/* The plugin side of the input override checks (N81). The same source builds two plugins: test.ninput, and test.ninputb with
 * NINPUT_B, so that two owners can meet on one player. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stddef.h>
#include "systems_plugin.h"
#include "sv_game_write.h"
#include "sv_game_ai.h"

#ifdef NINPUT_B
#define PLUGIN_ID "test.ninputb"
#define COMMAND "ninputb"
#else
#define PLUGIN_ID "test.ninput"
#define COMMAND "ninput"
#endif

static const SvHost *host;
static const SvGameProps *props;
static const SvGameRead *game;
static const SvGameWrite *write;
static const SvGameAi *ai;
static SvEntity normal, driver, walker, pilot, ghost;

static SvEntity player_named(SvOwner owner, const char *name)
{
    SvEntity list[256];
    uint32_t count, next, i;
    if (game->entities(owner, SV_ENTITY_PLAYER, 0, list, 256, &count, &next) != SV_OK)
        return 0;
    for (i = 0; i < count; ++i) {
        SvPlayerState p = {sizeof p};
        if (game->player(owner, list[i], &p) == SV_OK && !strcmp(p.name, name))
            return list[i];
    }
    return 0;
}

static SvInputValues values(float a0, float a1, float a2, float a3)
{
    SvInputValues v;
    memset(&v, 0, sizeof v);
    v.size = sizeof v;
    v.axes[0] = a0;
    v.axes[1] = a1;
    v.axes[2] = a2;
    v.axes[3] = a3;
    return v;
}

static SvResult set(SvOwner owner, SvEntity player, SvInputValues v, uint32_t parts, uint32_t ticks, uint32_t flags)
{
    return write->input_override(owner, player, &v, parts, 0, ticks, flags);
}

static int state(SvOwner owner, SvEntity player, SvInputOverrideState *out)
{
    memset(out, 0, sizeof *out);
    out->size = sizeof *out;
    return write->input_override_state(owner, player, out) == SV_OK;
}

/* The bounds and the refusals. The checks that the proofs remove are marked. */
static int errors(SvOwner owner)
{
    SvInputValues v = values(0, 0, 0, 0);
    SvInputOverrideState s;
    SvEntity stale = driver ^ ((uint64_t)1 << 32);
    STEP(write->size >= offsetof(SvGameWrite, input_override_state) + sizeof write->input_override_state);
    STEP(set(owner, stale, v, SV_INPUT_AXIS_1, 1, 0) == SV_NOT_FOUND);
    STEP(set(owner, driver, v, 64, 1, 0) == SV_INVALID);
    STEP(set(owner, pilot, v, SV_INPUT_AXIS_1, 1, 4) == SV_INVALID);
    STEP(set(owner, driver, v, SV_INPUT_AXIS_1, 1, SV_INPUT_YIELD) == SV_INVALID);
    STEP(write->input_override(owner, driver, &v, SV_INPUT_BUTTONS, 0, 1, 0) == SV_INVALID);
    STEP(write->input_override(owner, driver, &v, SV_INPUT_BUTTONS, 0x80000u, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, v, SV_INPUT_AXIS_1, 0, 0) == SV_INVALID);
    STEP(set(owner, driver, v, SV_INPUT_AXIS_1, SV_INPUT_TICKS_MAX + 1, 0) == SV_INVALID);
    /* The fixed limit for a real player. */
    STEP(set(owner, pilot, v, SV_INPUT_AXIS_1, SV_INPUT_PLAYER_TICKS_MAX + 1, 0) == SV_INVALID);
    /* The value limits: axis 0 is -2 to 2, the other axes -1 to 1, and the view and buttons have their own. */
    STEP(set(owner, driver, values(2.01f, 0, 0, 0), SV_INPUT_AXIS_0, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, values(-2.01f, 0, 0, 0), SV_INPUT_AXIS_0, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, values(0, 1.01f, 0, 0), SV_INPUT_AXIS_1, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, values(0, 0, -1.01f, 0), SV_INPUT_AXIS_2, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, values(0, 0, 0, 1.01f), SV_INPUT_AXIS_3, 1, 0) == SV_INVALID);
    STEP(set(owner, driver, values(0, (float)sqrt(-1.0), 0, 0), SV_INPUT_AXIS_1, 1, 0) == SV_INVALID);
    v.yaw = 3.2f;
    STEP(set(owner, driver, v, SV_INPUT_VIEW, 1, 0) == SV_INVALID);
    v.yaw = 0;
    v.pitch = -1.6f;
    STEP(set(owner, driver, v, SV_INPUT_VIEW, 1, 0) == SV_INVALID);
    v.pitch = 0;
    v.buttons = 0x80000u;
    STEP(write->input_override(owner, driver, &v, SV_INPUT_BUTTONS, 1, 1, 0) == SV_INVALID);
    v.buttons = 0;
    v.size = sizeof v - 4;
    STEP(set(owner, driver, v, SV_INPUT_AXIS_1, 1, 0) == SV_INVALID);
    STEP(write->input_override(owner, driver, NULL, SV_INPUT_AXIS_1, 0, 1, 0) == SV_INVALID);
    /* A bot with no body. */
    STEP(set(owner, ghost, values(0, 0, 0, 0), SV_INPUT_AXIS_1, 1, 0) == SV_STATE);
    STEP(set(0, driver, values(0, 0, 0, 0), SV_INPUT_AXIS_1, 1, 0) == SV_STATE);
    /* The limits themselves are valid. An end with no override is a no-op. */
    STEP(set(owner, driver, values(-2, -1, -1, -1), SV_INPUT_AXIS_0, SV_INPUT_TICKS_MAX, 0) == SV_OK);
    STEP(set(owner, driver, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    STEP(set(owner, driver, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    STEP(set(owner, pilot, values(0, 0, 0, 0), SV_INPUT_AXIS_1, SV_INPUT_PLAYER_TICKS_MAX, SV_INPUT_YIELD_PART) == SV_OK);
    STEP(set(owner, pilot, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    s.size = sizeof s - 4;
    STEP(write->input_override_state(owner, driver, &s) == SV_INVALID);
    STEP(write->input_override_state(owner, stale, &s) == SV_NOT_FOUND);
    STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_PLUGIN);
    return 0;
}

static DWORD WINAPI wrong_thread(void *argument)
{
    SvOwner owner = *(SvOwner *)argument;
    STEP(set(owner, driver, values(0, 0, 0, 0), SV_INPUT_AXIS_1, 1, 0) == SV_STATE);
    return 0;
}

static int setup(SvOwner owner)
{
    const void *table;
    HANDLE thread;
    DWORD code;
    STEP(host->get_api(owner, SV_API_GAME_PROPS, 1, &table) == SV_OK);
    props = table;
    STEP(host->get_api(owner, SV_API_GAME_READ, 1, &table) == SV_OK);
    game = table;
    STEP(host->get_api(owner, SV_API_GAME_WRITE, 1, &table) == SV_OK);
    write = table;
    /* The ai table is missing in the mode without the capability. */
    if (host->get_api(owner, SV_API_AI, SV_GAME_AI_VERSION, &table) == SV_OK)
        ai = table;
    normal = player_named(owner, "Systems test");
    driver = player_named(owner, "Driver");
    walker = player_named(owner, "Walker");
    pilot = player_named(owner, "Pilot");
    ghost = player_named(owner, "Ghost");
    STEP(normal && driver && walker && pilot && ghost);
    thread = CreateThread(NULL, 0, wrong_thread, &owner, 0, NULL);
    STEP(thread != NULL);
    STEP(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    STEP(GetExitCodeThread(thread, &code));
    CloseHandle(thread);
    STEP(code == 0);
    return 0;
}

/* The mode without read: the test gives the references of the pilot and of the player that marks a result. The plugin
 * holds the pilot, and applied stays 0 for it, as SvGameRead.player would refuse. */
static int noread(SvOwner owner, const char *text)
{
    const void *table;
    SvInputOverrideState s;
    unsigned long long a = 0, b = 0;
    if (!strncmp(text, "noread ", 7)) {
        STEP(sscanf(text + 7, "%llu %llu", &a, &b) == 2);
        STEP(host->get_api(owner, SV_API_GAME_READ, 1, &table) == SV_DENIED);
        STEP(host->get_api(owner, SV_API_GAME_PROPS, 1, &table) == SV_OK);
        props = table;
        STEP(host->get_api(owner, SV_API_GAME_WRITE, 1, &table) == SV_OK);
        write = table;
        pilot = (SvEntity)a;
        normal = (SvEntity)b;
        STEP(set(owner, pilot, values(0, 0.4f, 0, 0), SV_INPUT_AXIS_1, 600, 0) == SV_OK);
    }
    STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_MINE && s.parts == SV_INPUT_AXIS_1);
    STEP(s.applied.size == sizeof s.applied && s.applied.axes[1] == 0 && s.applied.axes[3] == 0 && !s.applied.buttons);
    return 0;
}

static int run(SvOwner owner, const char *text)
{
    SvInputOverrideState s;
    if (!strncmp(text, "noread", 6))
        return noread(owner, text);
    if (!normal) {
        int line = setup(owner);
        if (line) return line;
    }
    if (!strcmp(text, "errors")) {
        return errors(owner);
    } else if (!strcmp(text, "missing-player-input")) {
        /* Without player_input a real player is refused, and a bot still works with ai. */
        STEP(set(owner, pilot, values(0, 0.5f, 0, 0), SV_INPUT_AXIS_1, 10, 0) == SV_DENIED);
        STEP(set(owner, driver, values(0, 0.5f, 0, 0), SV_INPUT_AXIS_1, 10, 0) == SV_OK);
        STEP(set(owner, driver, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    } else if (!strcmp(text, "missing-ai")) {
        STEP(set(owner, driver, values(0, 0.5f, 0, 0), SV_INPUT_AXIS_1, 10, 0) == SV_DENIED);
        STEP(set(owner, pilot, values(0, 0.5f, 0, 0), SV_INPUT_AXIS_1, 10, 0) == SV_OK);
        STEP(set(owner, pilot, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    } else if (!strcmp(text, "bot-steer")) {
        STEP(set(owner, driver, values(0, 0.5f, 0, -0.25f), SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3, 3, 0) == SV_OK);
        STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_MINE && s.ticks == 3 && s.seat == 0 && s.vehicle);
    } else if (!strcmp(text, "ended-ticks")) {
        STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_TICKS && !s.yielded);
    } else if (!strcmp(text, "reverse")) {
        STEP(set(owner, driver, values(2, 0, 1, 1), SV_INPUT_AXIS_0 | SV_INPUT_AXIS_2 | SV_INPUT_AXIS_3, 1, 0) == SV_OK);
    } else if (!strcmp(text, "hold")) {
        STEP(set(owner, driver, values(0, 0.3f, 0, 0), SV_INPUT_AXIS_1, 100, 0) == SV_OK);
    } else if (!strcmp(text, "conflict")) {
        /* The override of the other plugin: this one sees it, cannot change it, and cannot end it. */
        STEP(set(owner, driver, values(0, -0.3f, 0, 0), SV_INPUT_AXIS_1, 100, 0) == SV_CONFLICT);
        STEP(set(owner, driver, values(0, 0, 0, 0), 0, 0, 0) == SV_CONFLICT);
        STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_OTHER && !s.parts && !s.ticks && s.values.axes[1] == 0);
    } else if (!strcmp(text, "end")) {
        STEP(set(owner, driver, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
        STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_PLUGIN);
    } else if (!strcmp(text, "route")) {
        /* The control of the ai table and the override are apart: no conflict between them. */
        STEP(ai->driver_speed(owner, driver, 0.5f) == SV_OK);
    } else if (!strcmp(text, "steer")) {
        STEP(set(owner, driver, values(0, -0.7f, 0, 0), SV_INPUT_AXIS_1, 50, 0) == SV_OK);
    } else if (!strcmp(text, "route-again")) {
        STEP(ai->driver_speed(owner, driver, 0.4f) == SV_OK);
        STEP(ai->release(owner, driver) == SV_OK);
    } else if (!strcmp(text, "mine")) {
        STEP(state(owner, driver, &s) && s.owner == SV_INPUT_OWNER_MINE && s.parts == SV_INPUT_AXIS_1 &&
            s.values.axes[1] == -0.7f);
    } else if (!strcmp(text, "legacy")) {
        SvAiInput in;
        memset(&in, 0, sizeof in);
        in.size = sizeof in;
        in.axes[0] = in.axes[1] = in.axes[2] = in.axes[3] = 0.1f;
        STEP(ai->override_input_partial(owner, walker, &in, SV_AI_PART_AXES, 0, 5) == SV_OK);
    } else if (!strcmp(text, "walker")) {
        STEP(set(owner, walker, values(0, 0, 0, 0.9f), SV_INPUT_AXIS_3, 5, 0) == SV_OK);
    } else if (!strcmp(text, "lock")) {
        STEP(set(owner, pilot, values(0, 0, 0, 0.5f), SV_INPUT_AXIS_3, 600, 0) == SV_OK);
        STEP(write->input_lock(owner, pilot, SV_INPUT_LOCK_BODY) == SV_OK);
    } else if (!strcmp(text, "unlock")) {
        STEP(write->input_lock(owner, pilot, 0) == SV_OK);
    } else if (!strcmp(text, "pilot-short")) {
        STEP(set(owner, pilot, values(0, 0.4f, 0, 0), SV_INPUT_AXIS_1, 2, 0) == SV_OK);
    } else if (!strcmp(text, "ended-ticks-pilot")) {
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_TICKS);
    } else if (!strcmp(text, "applied")) {
        STEP(state(owner, pilot, &s) && s.applied.axes[3] == 0.5f && s.applied.axes[1] == 0.25f && s.applied.size == sizeof s.applied);
    } else if (!strcmp(text, "yield")) {
        STEP(set(owner, pilot, values(0, 0.8f, 0, 0.6f), SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3, 600, SV_INPUT_YIELD) == SV_OK);
    } else if (!strcmp(text, "yielded")) {
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_YIELD &&
            s.yielded == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3));
    } else if (!strcmp(text, "yield-part")) {
        STEP(set(owner, pilot, values(0, 0.8f, 0, 0.6f), SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3, 600, SV_INPUT_YIELD_PART) == SV_OK);
        STEP(state(owner, pilot, &s) && !s.yielded && !s.ended);
    } else if (!strcmp(text, "part-yielded")) {
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_MINE && s.parts == SV_INPUT_AXIS_1 &&
            s.yielded == SV_INPUT_AXIS_3 && s.ended == SV_INPUT_END_NONE);
        /* A renewal takes the part back and clears yielded: a plugin that respects the player stops renewing. */
        STEP(set(owner, pilot, values(0, 0.8f, 0, 0.6f), SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3, 600, SV_INPUT_YIELD_PART) == SV_OK);
        STEP(state(owner, pilot, &s) && s.parts == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3) && !s.yielded);
    } else if (!strcmp(text, "end-pilot")) {
        STEP(set(owner, pilot, values(0, 0, 0, 0), 0, 0, 0) == SV_OK);
    } else if (!strcmp(text, "buttons")) {
        /* The override holds button 4 up. */
        SvInputValues v = values(0, 0, 0, 0);
        STEP(write->input_override(owner, pilot, &v, SV_INPUT_BUTTONS, 4, 600, SV_INPUT_YIELD) == SV_OK);
    } else if (!strcmp(text, "renew")) {
        SvInputValues v = values(0, 0, 0, 0);
        STEP(write->input_override(owner, pilot, &v, SV_INPUT_BUTTONS, 4, 600, SV_INPUT_YIELD) == SV_OK);
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_MINE && s.ticks == 600);
    } else if (!strcmp(text, "button-yielded")) {
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_NONE && s.yielded == SV_INPUT_BUTTONS);
    } else if (!strcmp(text, "pilot")) {
        STEP(set(owner, pilot, values(0, 0.4f, 0, 0), SV_INPUT_AXIS_1, 600, 0) == SV_OK);
    } else if (!strcmp(text, "ended-body")) {
        STEP(state(owner, pilot, &s) && s.owner == SV_INPUT_OWNER_NONE && s.ended == SV_INPUT_END_BODY);
    } else if (!strcmp(text, "dead")) {
        STEP(set(owner, pilot, values(0, 0.4f, 0, 0), SV_INPUT_AXIS_1, 600, 0) == SV_STATE);
    } else if (!strcmp(text, "hold-all")) {
        STEP(set(owner, driver, values(0, 0.3f, 0, 0), SV_INPUT_AXIS_1, 3600, 0) == SV_OK);
        STEP(set(owner, pilot, values(0, 0.3f, 0, 0), SV_INPUT_AXIS_1, 600, 0) == SV_OK);
    } else {
        return __LINE__;
    }
    return 0;
}

static SvResult SV_CALL command(SvOwner owner, uint64_t actor, const char *text)
{
    int line = run(owner, text);
    char message[96];
    (void)actor;
    if (line) {
        snprintf(message, sizeof message, "N input test failed at line %d (%s).", line, text);
        host->log(owner, message);
        return SV_FAILED;
    }
    return systems_godmode(props, owner, normal, 1);
}

static SvResult SV_CALL enable(const SvHost *api, SvOwner owner)
{
    host = api;
    return host->command(owner, COMMAND, SV_COMMAND_LOCAL, command);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = abi;
    strcpy(plugin->id, PLUGIN_ID);
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
