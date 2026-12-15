cmake_minimum_required(VERSION 3.20)
project(SubVulpes LANGUAGES C)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "SubVulpes needs MSVC x86 (32-bit). Use tools/build_hook.bat.")
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# The item types, the kick list and the tables of the game take their sizes from src/overrosa/common/content_limits.h.
add_compile_definitions(SR_OVERROSA_TABLES)

file(GLOB SV_GAME_SOURCES CONFIGURE_DEPENDS src/common/*.c src/net/*.c src/game/*.c src/server/*.c src/plugins/*.c)
list(APPEND SV_GAME_SOURCES src/platform/os_calls.c)
# Lua 5.4 runs the script plugins. tools/sdk/fetch_runtimes.py --only lua fetches it into build/runtimes, with a pinned hash. Without it the
# server builds, and a Lua plugin cannot start.
set(SV_LUA_DIR "${CMAKE_SOURCE_DIR}/build/runtimes/lua-5.4.9/src")
set(SV_LUA_SOURCES)
if(EXISTS "${SV_LUA_DIR}/lua.h")
    file(GLOB SV_LUA_SOURCES CONFIGURE_DEPENDS "${SV_LUA_DIR}/*.c")
    list(REMOVE_ITEM SV_LUA_SOURCES "${SV_LUA_DIR}/lua.c" "${SV_LUA_DIR}/luac.c")
    list(APPEND SV_GAME_SOURCES ${SV_LUA_SOURCES})
endif()
# Speex gives the voice encoder of voice_play. tools/voice/fetch_speex.ps1 fetches it into third_party/speex. Without it the server builds
# and voice_play answers SV_INCOMPATIBLE.
set(SV_SPEEX_DIR "${CMAKE_SOURCE_DIR}/third_party/speex")
set(SV_SPEEX_GEN "${CMAKE_BINARY_DIR}/speex_gen")
set(SV_SPEEX_SOURCES)
if(EXISTS "${SV_SPEEX_DIR}/libspeex/speex.c")
    file(GLOB SV_SPEEX_SOURCES CONFIGURE_DEPENDS "${SV_SPEEX_DIR}/libspeex/*.c")
    file(WRITE "${SV_SPEEX_GEN}/speex/speex_config_types.h"
        "#ifndef SV_SPEEX_CONFIG_TYPES_H\n#define SV_SPEEX_CONFIG_TYPES_H\n#include <stdint.h>\n"
        "typedef int16_t spx_int16_t;\ntypedef uint16_t spx_uint16_t;\ntypedef int32_t spx_int32_t;\ntypedef uint32_t spx_uint32_t;\n#endif\n")
    list(APPEND SV_GAME_SOURCES ${SV_SPEEX_SOURCES})
endif()
add_executable(subvulpes-server
    src/standalone/main.c src/standalone/banner.c src/standalone/server_log.c src/standalone/server_status.c
    src/platform/x87_math.c
    ${SV_GAME_SOURCES})
target_include_directories(subvulpes-server PRIVATE
    src/include src/platform src/common src/net src/game src/plugins)
target_compile_definitions(subvulpes-server PRIVATE _CRT_SECURE_NO_WARNINGS SR_STANDALONE)
set(SV_SERVER_VERSION "" CACHE STRING "The version that the server reports and compares with server_min (empty for a development build)")
if(SV_SERVER_VERSION)
    target_compile_definitions(subvulpes-server PRIVATE SV_SERVER_VERSION="${SV_SERVER_VERSION}")
endif()
target_compile_options(subvulpes-server PRIVATE /W4 /WX /utf-8)
set_source_files_properties(${SV_GAME_SOURCES} PROPERTIES COMPILE_OPTIONS "/arch:IA32;/Z7")
set_source_files_properties(src/game/ai_car.c
    PROPERTIES COMPILE_OPTIONS "/arch:IA32;/W0;/WX-;/we4013;/Z7")
if(SV_LUA_SOURCES)
    # The Lua files are not our code: no warning stops the build.
    set_source_files_properties(${SV_LUA_SOURCES} PROPERTIES
        COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS"
        INCLUDE_DIRECTORIES "${SV_LUA_DIR}"
        COMPILE_OPTIONS "/arch:IA32;/W0;/WX-;/Z7")
    set_source_files_properties(src/plugins/runtime_lua.c PROPERTIES
        COMPILE_DEFINITIONS "SV_HAVE_LUA"
        INCLUDE_DIRECTORIES "${SV_LUA_DIR}")
endif()
if(SV_SPEEX_SOURCES)
    # The Speex files are not our code: no warning stops the build.
    set_source_files_properties(${SV_SPEEX_SOURCES} PROPERTIES
        COMPILE_DEFINITIONS "FLOATING_POINT;USE_KISS_FFT;USE_ALLOCA;EXPORT=;_CRT_SECURE_NO_WARNINGS"
        INCLUDE_DIRECTORIES "${SV_SPEEX_DIR}/include;${SV_SPEEX_DIR}/libspeex;${SV_SPEEX_GEN}"
        COMPILE_OPTIONS "/arch:IA32;/W0;/WX-;/Z7")
    set_source_files_properties(src/plugins/voice_encode.c PROPERTIES
        COMPILE_DEFINITIONS "SV_HAVE_SPEEX;EXPORT="
        INCLUDE_DIRECTORIES "${SV_SPEEX_DIR}/include;${SV_SPEEX_GEN}")
endif()
# miniz packs the old logs into gzip files. tools/log/fetch_miniz.ps1 fetches it into third_party/miniz. Without it the server
# builds, and an old log is renamed but not packed.
set(SV_MINIZ_DIR "${CMAKE_SOURCE_DIR}/third_party/miniz")
if(EXISTS "${SV_MINIZ_DIR}/miniz.c")
    target_sources(subvulpes-server PRIVATE "${SV_MINIZ_DIR}/miniz.c")
    set_source_files_properties("${SV_MINIZ_DIR}/miniz.c" PROPERTIES
        COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS"
        COMPILE_OPTIONS "/W0;/WX-;/Z7")
    set_source_files_properties(src/standalone/server_log.c PROPERTIES
        COMPILE_DEFINITIONS "SV_HAVE_MINIZ"
        INCLUDE_DIRECTORIES "${SV_MINIZ_DIR}")
endif()

set(SV_STORAGE_HEADERS)
foreach(header sr_types.h sr_runtime.h sr_storage.h sr_storage_types.h sr_limits.h)
    list(APPEND SV_STORAGE_HEADERS "${CMAKE_SOURCE_DIR}/src/include/${header}")
endforeach()
set_property(SOURCE ${SV_GAME_SOURCES} src/standalone/main.c src/platform/x87_math.c
    APPEND PROPERTY OBJECT_DEPENDS "${SV_STORAGE_HEADERS}")
file(GLOB SV_PLUGIN_HEADERS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/plugins/*.h")
set_property(SOURCE ${SV_GAME_SOURCES} src/standalone/main.c plugins/status/status.c
    tests/plugin_fixture.c tests/plugin_api_fixture.c tests/plugin_host_test.c tests/plugin_game_fixture.c tests/plugin_game_test.c tests/plugin_runtime_fixture.c tests/infra_host.c tests/infra_plugin.c
    APPEND PROPERTY OBJECT_DEPENDS "${SV_PLUGIN_HEADERS}")
set_property(SOURCE src/game/human_body.c src/game/human_arms.c src/game/human_pose.c
    src/game/humans.c src/game/item_physics.c src/game/objects.c src/game/wheels.c tests/physics_bounds.c
    APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/game/bonds.h;${CMAKE_SOURCE_DIR}/src/game/objects.h")
target_link_options(subvulpes-server PRIVATE /LARGEADDRESSAWARE /MAP /DEBUG)
set_target_properties(subvulpes-server PROPERTIES OUTPUT_NAME subvulpes_server)

# The vendored OverRosa host module (src/overrosa). It builds as an OBJECT library with its own
# include order so its files.h wins over the SVS one (the SVS game code never sees src/overrosa).
# SV_OVERROSA_COMPAT compiles the host and the glue; the runtime option overrosa_compat decides
# whether the host starts.
option(SV_OVERROSA_COMPAT "Compile the OverRosa host and glue" ON)
# src/game/assets.c includes assets.h always, so the vendored common headers are always in the path
# (src/common comes first, so the SVS files.h wins).
target_include_directories(subvulpes-server PRIVATE src/overrosa/common)
if(SV_OVERROSA_COMPAT)
    file(GLOB SV_OVERROSA_SOURCES CONFIGURE_DEPENDS src/overrosa/host/*.c src/overrosa/common/*.c)
    add_library(sv-overrosa-host OBJECT ${SV_OVERROSA_SOURCES})
    target_include_directories(sv-overrosa-host PRIVATE src/overrosa/host src/overrosa/common)
    target_compile_definitions(sv-overrosa-host PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-overrosa-host PRIVATE /arch:IA32 /W0 /WX- /Z7)
    target_sources(subvulpes-server PRIVATE $<TARGET_OBJECTS:sv-overrosa-host>)
    target_include_directories(subvulpes-server PRIVATE src/overrosa/host src/overrosa/common)
    target_compile_definitions(subvulpes-server PRIVATE SV_OVERROSA_COMPAT)
endif()

include(tools/sdk/sv_plugin.cmake)
sv_add_plugin(sv-status ID sv.status MANIFEST "${CMAKE_SOURCE_DIR}/plugins/status/plugin.ini"
    SOURCES plugins/status/status.c)
# Package inspection uses the installer shipped beside the server.
configure_file(tools/plugins/install_plugin.ps1 "${CMAKE_BINARY_DIR}/install_plugin.ps1" COPYONLY)
# Core checks use this fixture profile. Releases use build/embedded/plugins.ini.
file(WRITE "${CMAKE_BINARY_DIR}/plugins/plugins.ini" "[plugins]\nsv.status=disabled\n")

# The SDK package: the public headers, a template plugin, the tools and the pages of the API.
set(SV_SDK_VERSION "v0.0.0-dev" CACHE STRING "The version of the SDK package")

set(SV_LAUNCHER "${CMAKE_SOURCE_DIR}/build/launcher/subvulpes_launcher.exe")
add_custom_command(OUTPUT "${SV_LAUNCHER}"
    COMMAND cmd /c "${CMAKE_SOURCE_DIR}/tools/launcher/build.bat"
    DEPENDS tools/launcher/Launcher.cs tools/launcher/LauncherUi.cs tools/launcher/LauncherUiMore.cs tools/launcher/LauncherServer.cs tools/launcher/LauncherSettings.cs tools/launcher/LauncherPlugins.cs tools/launcher/LauncherOverRosa.cs tools/launcher/LauncherFolders.cs tools/launcher/LauncherHelp.cs tools/launcher/LauncherStore.cs tools/launcher/help.md tools/launcher/index-public.pem tools/release/version-names.csv tools/launcher/build.bat tools/release/default-config.ini
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" VERBATIM)
add_custom_target(subvulpes-launcher ALL DEPENDS "${SV_LAUNCHER}")

include(CTest)
if(BUILD_TESTING)
    add_library(sv-status-update MODULE plugins/status/status.c)
    target_include_directories(sv-status-update PRIVATE src/plugins)
    target_compile_definitions(sv-status-update PRIVATE _CRT_SECURE_NO_WARNINGS SV_STATUS_VERSION="0.1.1")
    target_compile_options(sv-status-update PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-status-update PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-status-update PROPERTIES PREFIX "" OUTPUT_NAME status-update
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-plugin-fixture MODULE tests/plugin_fixture.c)
    target_include_directories(sv-plugin-fixture PRIVATE src/plugins)
    target_compile_definitions(sv-plugin-fixture PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-fixture PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-plugin-fixture PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-plugin-fixture PROPERTIES PREFIX "" OUTPUT_NAME fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    # One source makes a library plugin and a plugin that uses its API.
    foreach(role library consumer)
        add_library(sv-plugin-${role} MODULE tests/plugin_api_fixture.c)
        target_include_directories(sv-plugin-${role} PRIVATE src/plugins)
        target_compile_definitions(sv-plugin-${role} PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(sv-plugin-${role} PRIVATE /W4 /WX /utf-8)
        target_link_options(sv-plugin-${role} PRIVATE /EXPORT:sv_plugin_entry)
        set_target_properties(sv-plugin-${role} PROPERTIES PREFIX "" OUTPUT_NAME ${role}
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    endforeach()
    target_compile_definitions(sv-plugin-library PRIVATE FIXTURE_LIBRARY)
    add_library(sv-plugin-ayalog MODULE tests/plugin_ayalog_fixture.c)
    target_include_directories(sv-plugin-ayalog PRIVATE src/plugins)
    target_compile_definitions(sv-plugin-ayalog PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-ayalog PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-plugin-ayalog PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-plugin-ayalog PROPERTIES PREFIX "" OUTPUT_NAME ayalog-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-plugin-bridge MODULE tests/plugin_bridge_fixture.c)
    target_include_directories(sv-plugin-bridge PRIVATE src/plugins)
    target_compile_definitions(sv-plugin-bridge PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-bridge PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-plugin-bridge PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-plugin-bridge PROPERTIES PREFIX "" OUTPUT_NAME bridge-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-plugin-helper SHARED tests/plugin_dependency_helper.c)
    set_target_properties(sv-plugin-helper PROPERTIES PREFIX "" OUTPUT_NAME sv_test_helper_0e9b6
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-plugin-dependent MODULE tests/plugin_dependency_fixture.c)
    target_include_directories(sv-plugin-dependent PRIVATE src/plugins)
    target_compile_definitions(sv-plugin-dependent PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-dependent PRIVATE /W4 /WX /utf-8)
    target_link_libraries(sv-plugin-dependent PRIVATE sv-plugin-helper)
    target_link_options(sv-plugin-dependent PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-plugin-dependent PROPERTIES PREFIX "" OUTPUT_NAME dependent
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-trust-fixture MODULE tests/runner/trust_fixture.c)
    target_include_directories(sv-trust-fixture PRIVATE src/plugins)
    target_compile_definitions(sv-trust-fixture PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-trust-fixture PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-trust-fixture PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-trust-fixture PROPERTIES PREFIX "" OUTPUT_NAME trust-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_executable(sv-plugin-test tests/plugin_host_test.c src/plugins/plugin_host.c
        src/plugins/plugin_files.c src/plugins/plugin_control.c src/plugins/plugin_events.c src/plugins/plugin_config.c
        src/plugins/plugin_manifest.c src/plugins/svmod.c src/plugins/runtime_lua.c ${SV_LUA_SOURCES})
    target_include_directories(sv-plugin-test PRIVATE src/plugins)
    target_compile_definitions(sv-plugin-test PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-test PRIVATE /W4 /WX /utf-8)
    set_target_properties(sv-plugin-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_executable(sv-capability-test tests/sdk_caps_test.c src/plugins/plugin_manifest.c
        src/plugins/plugin_config.c src/plugins/plugin_files.c tests/runtime_stub.c)
    target_include_directories(sv-capability-test PRIVATE src/plugins)
    target_compile_definitions(sv-capability-test PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-capability-test PRIVATE /W4 /WX /utf-8)
    set_target_properties(sv-capability-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME capability-bits COMMAND sv-capability-test)
    # The drive helper of the SDK (sv_drive.h) with fake tables: no server code.
    add_executable(sv-drive-test tests/sdk_drive_test.c tests/sdk_drive_names.c)
    target_include_directories(sv-drive-test PRIVATE src/plugins)
    target_compile_options(sv-drive-test PRIVATE /W4 /WX /utf-8)
    set_target_properties(sv-drive-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME sdk-drive-helper COMMAND sv-drive-test)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    # A native library whose Lua bridge comes from the generator of the SDK.
    set(SV_GENBRIDGE_DIR "${CMAKE_BINARY_DIR}/genbridge")
    add_custom_command(OUTPUT "${SV_GENBRIDGE_DIR}/sv_genlib_lua.c" "${SV_GENBRIDGE_DIR}/sv_genlib_lua.h"
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_SOURCE_DIR}/tools/sdk/gen_bridge.py"
            "${CMAKE_SOURCE_DIR}/tests/genbridge/sv_genlib.h" -I "${CMAKE_SOURCE_DIR}/src/plugins" -o "${SV_GENBRIDGE_DIR}"
        DEPENDS tools/sdk/gen_bridge.py tools/sdk/gen_bindings.py tests/genbridge/sv_genlib.h src/plugins/sv_lua_bridge.h
        VERBATIM)
    add_library(sv-plugin-genlib MODULE tests/plugin_genlib_fixture.c "${SV_GENBRIDGE_DIR}/sv_genlib_lua.c")
    target_include_directories(sv-plugin-genlib PRIVATE src/plugins tests/genbridge "${SV_GENBRIDGE_DIR}")
    target_compile_definitions(sv-plugin-genlib PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-plugin-genlib PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-plugin-genlib PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-plugin-genlib PROPERTIES PREFIX "" OUTPUT_NAME genlib-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_executable(sv-abi-snapshot tests/abi_snapshot.c)
    set_property(SOURCE tests/abi_snapshot.c APPEND PROPERTY OBJECT_DEPENDS "${SV_PLUGIN_HEADERS}")
    target_include_directories(sv-abi-snapshot PRIVATE src/plugins)
    target_compile_options(sv-abi-snapshot PRIVATE /W4 /WX /utf-8 /arch:IA32)
    set_target_properties(sv-abi-snapshot PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME abi-snapshot COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_abi_snapshot.py" "$<TARGET_FILE:sv-abi-snapshot>"
        "${CMAKE_SOURCE_DIR}/tests/abi_snapshot.txt")
    add_test(NAME abi-additive COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_abi_additive.py")
    add_test(NAME sdk-runtime-download COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/sdk/test_runtime_download.py")
    add_test(NAME plugin-lifecycle COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_plugins.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME lua-services COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_lua_services.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME lua-limits COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_lua_limits.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME gen-bridge COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_SOURCE_DIR}/tests/test_gen_bridge.py")
    add_test(NAME lua-genbridge COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_lua_genbridge.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME plugin-inspect COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/sdk_inspect_test.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME plugin-trust COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/sdk_trust_test.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME plugin-approved-install COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/sdk_approval_install_test.py" "${CMAKE_BINARY_DIR}")
    # Package inspection has a 30-second PowerShell deadline. Keep SDK builds out of these checks.
    set_tests_properties(plugin-inspect plugin-approved-install PROPERTIES RUN_SERIAL TRUE)
    add_test(NAME plugin-development COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/sdk_dev_plugins_test.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME manifest-rules COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_manifest.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME mod-manifest-rules COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_mod_manifest.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME svmod-unpack COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/svmod_test.py" "${CMAKE_BINARY_DIR}")
    add_test(NAME version-names COMMAND "${Python3_EXECUTABLE}" "-I"
        "${CMAKE_SOURCE_DIR}/tests/test_version_names.py")
    add_executable(sv-codec-test tests/codec_bounds.c tests/platform_support.c
        src/platform/x87_math.c ${SV_GAME_SOURCES})
    target_include_directories(sv-codec-test PRIVATE src/include src/platform src/common src/net src/game src/plugins)
    target_compile_definitions(sv-codec-test PRIVATE _CRT_SECURE_NO_WARNINGS SR_STANDALONE)
    target_compile_options(sv-codec-test PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-codec-test PRIVATE /LARGEADDRESSAWARE)
    set_target_properties(sv-codec-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME codec-bounds COMMAND sv-codec-test)
    add_executable(sv-game-test tests/plugin_game_test.c tests/plugin_cost.c tests/physics_bounds.c tests/infra_host.c tests/platform_support.c
        src/platform/x87_math.c ${SV_GAME_SOURCES})
    target_include_directories(sv-game-test PRIVATE src/include src/platform src/common src/net src/game src/plugins)
    target_compile_definitions(sv-game-test PRIVATE _CRT_SECURE_NO_WARNINGS SR_STANDALONE)
    target_compile_options(sv-game-test PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-game-test PRIVATE /LARGEADDRESSAWARE)
    set_target_properties(sv-game-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-game-read-fixture MODULE tests/plugin_game_fixture.c tests/infra_plugin.c)
    target_include_directories(sv-game-read-fixture PRIVATE src/plugins)
    target_compile_definitions(sv-game-read-fixture PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-game-read-fixture PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-game-read-fixture PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-game-read-fixture PROPERTIES PREFIX "" OUTPUT_NAME game-read-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_library(sv-game-runtime-fixture MODULE tests/plugin_runtime_fixture.c)
    target_include_directories(sv-game-runtime-fixture PRIVATE src/plugins)
    target_compile_definitions(sv-game-runtime-fixture PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-game-runtime-fixture PRIVATE /W4 /WX /utf-8)
    target_link_options(sv-game-runtime-fixture PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-game-runtime-fixture PROPERTIES PREFIX "" OUTPUT_NAME runtime-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME game-api COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_game_api.py" "${CMAKE_BINARY_DIR}")
    add_library(sv-cost-fixture MODULE tests/plugin_cost_fixture.c)
    target_include_directories(sv-cost-fixture PRIVATE src/plugins)
    target_compile_definitions(sv-cost-fixture PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sv-cost-fixture PRIVATE /W4 /WX /utf-8 /arch:IA32)
    target_link_options(sv-cost-fixture PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(sv-cost-fixture PROPERTIES PREFIX "" OUTPUT_NAME cost-fixture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME plugin-cost COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/test_plugin_cost.py" "${CMAKE_BINARY_DIR}")
    include(tests/systems/systems.cmake)
    add_executable(sv-handle-test tests/plugin_handles_test.c src/plugins/plugin_handles.c)
    target_include_directories(sv-handle-test PRIVATE src/plugins)
    target_compile_options(sv-handle-test PRIVATE /W4 /WX /utf-8)
    set_target_properties(sv-handle-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME entity-handles COMMAND sv-handle-test)
    if(SV_SPEEX_SOURCES)
        add_executable(sv-voice-test tests/voice_encode_test.c src/plugins/voice_encode.c ${SV_SPEEX_SOURCES})
        target_include_directories(sv-voice-test PRIVATE src/plugins "${SV_SPEEX_DIR}/include" "${SV_SPEEX_GEN}")
        target_compile_definitions(sv-voice-test PRIVATE _CRT_SECURE_NO_WARNINGS)
        set_source_files_properties(tests/voice_encode_test.c src/plugins/voice_encode.c APPEND PROPERTY COMPILE_OPTIONS "/W4;/WX;/utf-8")
        set_target_properties(sv-voice-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
        add_test(NAME voice-encode COMMAND sv-voice-test)
    endif()
    set(SV_LAUNCHER_TEST "${CMAKE_SOURCE_DIR}/build/launcher/launcher-update-tests.exe")
    add_custom_command(OUTPUT "${SV_LAUNCHER_TEST}"
        COMMAND cmd /c "${CMAKE_SOURCE_DIR}/tools/launcher/build.bat" test
        DEPENDS tools/launcher/Launcher.cs tools/launcher/LauncherUi.cs tools/launcher/LauncherUiMore.cs tools/launcher/LauncherServer.cs tools/launcher/LauncherSettings.cs tools/launcher/LauncherPlugins.cs tools/launcher/LauncherOverRosa.cs tools/launcher/LauncherFolders.cs tools/launcher/LauncherHelp.cs tools/launcher/LauncherStore.cs tools/launcher/help.md tools/launcher/index-public.pem tools/release/version-names.csv tools/launcher/build.bat tests/launcher_update_test.cs
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" VERBATIM)
    add_custom_target(sv-launcher-tests ALL DEPENDS "${SV_LAUNCHER_TEST}")
    add_test(NAME launcher-update-paths COMMAND "${SV_LAUNCHER_TEST}" "${CMAKE_BINARY_DIR}")
    add_test(NAME plugin-package-install COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_SOURCE_DIR}/tests/plugin_install_test.ps1" -BuildDir "${CMAKE_BINARY_DIR}")
    add_test(NAME sdk-package COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_SOURCE_DIR}/tests/sdk_package_test.ps1" -BuildDir "${CMAKE_BINARY_DIR}")
    add_test(NAME sdk-clean COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_SOURCE_DIR}/tests/sdk_clean_test.ps1" -BuildDir "${CMAKE_BINARY_DIR}")
    add_test(NAME package-contents COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_SOURCE_DIR}/tests/package_test.ps1" -BuildDir "${CMAKE_BINARY_DIR}")
endif()

if(BUILD_TESTING)
    target_sources(sv-game-test PRIVATE tests/plugin_world_test.c)
    target_sources(sv-game-read-fixture PRIVATE tests/plugin_world_fixture.c)
endif()

# The game files include the headers of the vendored OverRosa common code. The test programs that build
# them need the same include folder as the server. src/common stays first, so its files.h wins.
get_property(SV_ALL_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(sv_target IN LISTS SV_ALL_TARGETS)
    get_target_property(sv_type ${sv_target} TYPE)
    if(sv_type STREQUAL "EXECUTABLE" AND NOT sv_target STREQUAL "subvulpes-server")
        target_include_directories(${sv_target} PRIVATE src/overrosa/common)
        # A program that builds the game files also needs the code of the host that they call.
        get_target_property(sv_sources ${sv_target} SOURCES)
        if(SV_OVERROSA_COMPAT AND sv_sources MATCHES "block_mesh\\.c")
            target_sources(${sv_target} PRIVATE $<TARGET_OBJECTS:sv-overrosa-host>)
        endif()
    endif()
endforeach()
