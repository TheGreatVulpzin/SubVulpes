#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stddef.h>
#include "systems_plugin.h"
#include "sv_game_ai.h"

static const SvHost *host;
static const SvGameProps *props;
static const SvGameRead *game;
static const SvGameAi *ai;
static SvEntity normal, normal_body, runner, runner_body, ghost;
static uint32_t scale;

static SvEntity player_named(SvOwner owner, const char *name, SvEntity *body)
{
    SvEntity list[256];
    uint32_t count, next, i;
    if (game->entities(owner, SV_ENTITY_PLAYER, 0, list, 256, &count, &next) != SV_OK)
        return 0;
    for (i = 0; i < count; ++i) {
        SvPlayerState p = {sizeof p};
        if (game->player(owner, list[i], &p) == SV_OK && !strcmp(p.name, name)) {
            if (body)
                *body = p.human;
            return list[i];
        }
    }
    return 0;
}

static int errors(SvOwner owner)
{
    SvValue value = {0};
    SvPropInfo info = {sizeof info};
    SvEntity stale = runner ^ ((uint64_t)1 << 32);
    STEP(ai->size >= offsetof(SvGameAi, move_mode) + sizeof ai->move_mode);
    STEP(ai->move_mode(owner, stale, 0) == SV_NOT_FOUND);
    STEP(ai->move_mode(owner, normal, 0) == SV_DENIED);
    STEP(ai->move_mode(owner, runner, -2) == SV_INVALID);
    STEP(ai->move_mode(owner, runner, 3) == SV_INVALID);
    STEP(ai->move_mode(owner, ghost, 0) == SV_STATE);
    STEP(ai->move_mode(0, runner, 0) == SV_STATE);
    /* An end with no setting is a no-op. */
    STEP(ai->move_mode(owner, runner, -1) == SV_OK);
    STEP(props->find(owner, "human.walk_scale", &scale) == SV_OK);
    STEP(props->info(owner, scale, &info) == SV_OK && info.type == SV_PROP_FLOAT && info.count == 1);
    STEP(props->get(owner, scale, runner_body, 0, &value) == SV_OK && value.f == 1.0f);
    value.f = 0.2f;
    STEP(props->set(owner, scale, runner_body, 0, value) == SV_INVALID);
    value.f = 3.5f;
    STEP(props->set(owner, scale, runner_body, 0, value) == SV_INVALID);
    value.i = 0x7fc00000; /* not a number */
    STEP(props->set(owner, scale, runner_body, 0, value) == SV_INVALID);
    value.f = 2.0f;
    STEP(props->set(owner, scale, runner_body, 1, value) == SV_INVALID);
    STEP(props->add(owner, scale, runner_body, 0, value) == SV_DENIED);
    STEP(props->set(owner, scale, runner, 0, value) == SV_NOT_FOUND);
    /* The client moves the body of a real player. */
    STEP(props->set(owner, scale, normal_body, 0, value) == SV_DENIED);
    STEP(props->set(0, scale, runner_body, 0, value) == SV_STATE);
    STEP(props->get(owner, scale, runner_body, 0, &value) == SV_OK && value.f == 1.0f);
    return 0;
}

static DWORD WINAPI wrong_thread(void *argument)
{
    SvOwner owner = *(SvOwner *)argument;
    SvValue value = {0};
    STEP(ai->move_mode(owner, runner, 0) == SV_STATE);
    value.f = 2.0f;
    STEP(props->set(owner, scale, runner_body, 0, value) == SV_STATE);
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
    STEP(host->get_api(owner, SV_API_AI, SV_GAME_AI_VERSION, &table) == SV_OK);
    ai = table;
    normal = player_named(owner, "Systems test", &normal_body);
    runner = player_named(owner, "Runner", &runner_body);
    ghost = player_named(owner, "Ghost", NULL);
    STEP(normal && normal_body && runner && runner_body && ghost);
    {
        int line = errors(owner);
        if (line) return line;
    }
    thread = CreateThread(NULL, 0, wrong_thread, &owner, 0, NULL);
    STEP(thread != NULL);
    STEP(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    STEP(GetExitCodeThread(thread, &code));
    CloseHandle(thread);
    STEP(code == 0);
    return 0;
}

static int run(SvOwner owner, const char *text)
{
    SvValue value = {0};
    if (!normal) {
        int line = setup(owner);
        if (line) return line;
    }
    if (!strcmp(text, "run")) {
        STEP(ai->move_mode(owner, runner, 0) == SV_OK);
        value.f = 2.0f;
        STEP(props->set(owner, scale, runner_body, 0, value) == SV_OK);
        STEP(props->get(owner, scale, runner_body, 0, &value) == SV_OK && value.f == 2.0f);
    } else if (!strcmp(text, "aim")) {
        STEP(ai->aim_mode(owner, runner, 1) == SV_OK);
    } else if (!strcmp(text, "unaim")) {
        STEP(ai->aim_mode(owner, runner, 0) == SV_OK);
    } else if (!strcmp(text, "end")) {
        STEP(ai->move_mode(owner, runner, -1) == SV_OK);
    } else if (!strcmp(text, "release")) {
        STEP(ai->release(owner, runner) == SV_OK);
    }
    return 0;
}

static SvResult SV_CALL command(SvOwner owner, uint64_t actor, const char *text)
{
    int line = run(owner, text);
    char message[96];
    (void)actor;
    if (line) {
        snprintf(message, sizeof message, "N run test failed at line %d.", line);
        host->log(owner, message);
        return SV_FAILED;
    }
    return systems_godmode(props, owner, normal, 1);
}

static SvResult SV_CALL enable(const SvHost *api, SvOwner owner)
{
    host = api;
    return host->command(owner, "nrun", SV_COMMAND_LOCAL, command);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = abi;
    strcpy(plugin->id, "test.nrun");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
