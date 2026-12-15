#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include "systems_plugin.h"
#include "sv_game_ai.h"

static const SvHost *host;
static const SvGameProps *props;
static const SvGameRead *game;
static const SvGameAi *ai;
static SvEntity normal, guard, walker, walker_body;
static uint32_t friend_id;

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
    SvEntity stale = walker_body ^ ((uint64_t)1 << 32);
    STEP(props->find(owner, "human.ai_friend", &friend_id) == SV_OK);
    STEP(props->info(owner, friend_id, &info) == SV_OK && info.type == SV_PROP_INT && info.count == 1);
    STEP(props->get(owner, friend_id, walker_body, 0, &value) == SV_OK && value.i == 0);
    value.i = 256;
    STEP(props->set(owner, friend_id, walker_body, 0, value) == SV_INVALID);
    value.i = -1;
    STEP(props->set(owner, friend_id, walker_body, 0, value) == SV_INVALID);
    value.i = 255;
    STEP(props->set(owner, friend_id, walker_body, 1, value) == SV_INVALID);
    STEP(props->add(owner, friend_id, walker_body, 0, value) == SV_DENIED);
    STEP(props->set(owner, friend_id, walker, 0, value) == SV_NOT_FOUND);
    STEP(props->set(owner, friend_id, stale, 0, value) == SV_NOT_FOUND);
    STEP(props->set(0, friend_id, walker_body, 0, value) == SV_STATE);
    STEP(props->get(owner, friend_id, walker_body, 0, &value) == SV_OK && value.i == 0);
    return 0;
}

static DWORD WINAPI wrong_thread(void *argument)
{
    SvOwner owner = *(SvOwner *)argument;
    SvValue value = {0};
    value.i = 255;
    STEP(props->set(owner, friend_id, walker_body, 0, value) == SV_STATE);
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
    normal = player_named(owner, "Systems test", NULL);
    guard = player_named(owner, "Guard", NULL);
    walker = player_named(owner, "Walker", &walker_body);
    STEP(normal && guard && walker && walker_body);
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

static int mask(SvOwner owner, int32_t bits)
{
    SvValue value = {0};
    value.i = bits;
    STEP(props->set(owner, friend_id, walker_body, 0, value) == SV_OK);
    STEP(props->get(owner, friend_id, walker_body, 0, &value) == SV_OK && value.i == bits);
    return 0;
}

static int run(SvOwner owner, const char *text)
{
    if (!normal) {
        int line = setup(owner);
        if (line) return line;
    }
    if (!strcmp(text, "guard"))
        return mask(owner, 1 << 2);
    if (!strcmp(text, "all"))
        return mask(owner, 255);
    if (!strcmp(text, "none"))
        return mask(owner, 0);
    if (!strcmp(text, "target"))
        STEP(ai->target(owner, guard, walker_body) == SV_OK);
    else if (!strcmp(text, "untarget"))
        STEP(ai->release(owner, guard) == SV_OK);
    return 0;
}

static SvResult SV_CALL command(SvOwner owner, uint64_t actor, const char *text)
{
    int line = run(owner, text);
    char message[96];
    (void)actor;
    if (line) {
        snprintf(message, sizeof message, "N friend test failed at line %d.", line);
        host->log(owner, message);
        return SV_FAILED;
    }
    return systems_godmode(props, owner, normal, 1);
}

static SvResult SV_CALL enable(const SvHost *api, SvOwner owner)
{
    host = api;
    return host->command(owner, "nfriend", SV_COMMAND_LOCAL, command);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = abi;
    strcpy(plugin->id, "test.nfriend");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
