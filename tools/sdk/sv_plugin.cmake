# sv_add_plugin(TARGET ID MANIFEST path SOURCES file... [DEFINITIONS name...] [OFFICIAL])
#
# Builds a native plugin as a 32-bit DLL, puts it with its plugin.ini in build/plugins/ID, and adds the target
# TARGET-package. That target makes build/packages/ID-VERSION-native.svplugin with tools/sdk/pack.ps1.
# The version and the library name come from the manifest, so no value sits in two places.
# OFFICIAL supplies identity macros for Workshop plugins. The release pin controls package inclusion.
#
# sv_add_lua_bridge(HEADER path TARGETS target...)
#
# Writes the Lua bridge of a library from the header of its table (tools/gen_bridge.py, Python 3) and adds the generated file to each
# target. The library calls NAME_lua_provide in "enable", after its own "provide", and Lua plugins can then call it. NAME is the
# name of the header without .h. A new function in the table needs no other step: the next build runs the generator again.
set(SV_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}")
# In the SDK package the headers are in ../include. In the source tree they are in src/plugins.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../include/sv_plugin.h")
    set(SV_PLUGIN_INCLUDE_DEFAULT "${CMAKE_CURRENT_LIST_DIR}/../include")
else()
    set(SV_PLUGIN_INCLUDE_DEFAULT "${CMAKE_CURRENT_LIST_DIR}/../../src/plugins")
endif()
set(SV_PLUGIN_INCLUDE_DIR "${SV_PLUGIN_INCLUDE_DEFAULT}" CACHE PATH "The folder of the public sv_*.h headers")
# The package target needs the server program, which holds the manifest rules. The server build has the target
# subvulpes-server. An author passes -DSV_SERVER_EXE=PATH.
set(SV_SERVER_EXE "" CACHE FILEPATH "The path of subvulpes_server.exe, for the -package target")

function(sv_add_plugin target)
    cmake_parse_arguments(PLUGIN "OFFICIAL" "ID;MANIFEST" "SOURCES;DEFINITIONS" ${ARGN})
    if(NOT PLUGIN_ID OR NOT PLUGIN_MANIFEST OR NOT PLUGIN_SOURCES)
        message(FATAL_ERROR "sv_add_plugin needs ID, MANIFEST and SOURCES.")
    endif()
    file(STRINGS "${PLUGIN_MANIFEST}" manifest_lines REGEX "^(id|library|version|name)=")
    set(manifest_id "")
    set(manifest_library "")
    set(manifest_version "")
    set(manifest_name "")
    foreach(line IN LISTS manifest_lines)
        if(line MATCHES "^id=(.+)$")
            set(manifest_id "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^library=(.+)$")
            set(manifest_library "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^version=(.+)$")
            set(manifest_version "${CMAKE_MATCH_1}")
        elseif(line MATCHES "^name=(.+)$")
            set(manifest_name "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    if(NOT manifest_id STREQUAL PLUGIN_ID)
        message(FATAL_ERROR "The manifest ${PLUGIN_MANIFEST} does not declare id=${PLUGIN_ID}.")
    endif()
    if(NOT manifest_library MATCHES "^[A-Za-z0-9_.-]+\\.dll$")
        message(FATAL_ERROR "The manifest ${PLUGIN_MANIFEST} needs a library=NAME.dll line.")
    endif()
    get_filename_component(library_name "${manifest_library}" NAME_WE)
    set(plugin_dir "${CMAKE_BINARY_DIR}/plugins/${PLUGIN_ID}")
    add_library(${target} MODULE ${PLUGIN_SOURCES})
    target_include_directories(${target} PRIVATE "${SV_PLUGIN_INCLUDE_DIR}")
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS ${PLUGIN_DEFINITIONS})
    target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
    target_link_options(${target} PRIVATE /EXPORT:sv_plugin_entry)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${library_name}" PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${plugin_dir}" LIBRARY_OUTPUT_DIRECTORY "${plugin_dir}")
    file(MAKE_DIRECTORY "${plugin_dir}")
    configure_file("${PLUGIN_MANIFEST}" "${plugin_dir}/plugin.ini" COPYONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PLUGIN_MANIFEST}")
    if(TARGET subvulpes-server)
        set(server_exe "$<TARGET_FILE:subvulpes-server>")
        set(server_depends subvulpes-server)
    else()
        set(server_exe "${SV_SERVER_EXE}")
        set(server_depends "")
    endif()
    add_custom_target(${target}-package
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${SV_SDK_DIR}/pack.ps1"
            -Folder "${plugin_dir}" -OutputDir "${CMAKE_BINARY_DIR}/packages" -ServerExe "${server_exe}"
        DEPENDS ${target} ${server_depends} VERBATIM)
    if(PLUGIN_OFFICIAL)
        target_compile_definitions(${target} PRIVATE SV_OFFICIAL_ID="${manifest_id}"
            SV_OFFICIAL_VERSION="${manifest_version}" SV_OFFICIAL_NAME="${manifest_name}")
        set_property(GLOBAL APPEND PROPERTY SV_OFFICIAL_PLUGIN_IDS "${PLUGIN_ID}")
        set_property(GLOBAL APPEND PROPERTY SV_OFFICIAL_PLUGIN_TARGETS "${target}")
    endif()
endfunction()

function(sv_add_lua_bridge)
    cmake_parse_arguments(BRIDGE "" "HEADER" "TARGETS" ${ARGN})
    if(NOT BRIDGE_HEADER OR NOT BRIDGE_TARGETS)
        message(FATAL_ERROR "sv_add_lua_bridge needs HEADER and TARGETS.")
    endif()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    get_filename_component(header_dir "${BRIDGE_HEADER}" DIRECTORY)
    get_filename_component(stem "${BRIDGE_HEADER}" NAME_WE)
    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/lua-bridge")
    add_custom_command(OUTPUT "${out_dir}/${stem}_lua.c" "${out_dir}/${stem}_lua.h"
        COMMAND "${Python3_EXECUTABLE}" -I "${SV_SDK_DIR}/gen_bridge.py" "${BRIDGE_HEADER}"
            -I "${SV_PLUGIN_INCLUDE_DIR}" -o "${out_dir}"
        DEPENDS "${SV_SDK_DIR}/gen_bridge.py" "${SV_SDK_DIR}/gen_bindings.py" "${BRIDGE_HEADER}" VERBATIM)
    add_custom_target(${stem}_lua_bridge DEPENDS "${out_dir}/${stem}_lua.c" "${out_dir}/${stem}_lua.h")
    foreach(target IN LISTS BRIDGE_TARGETS)
        add_dependencies(${target} ${stem}_lua_bridge)
        target_sources(${target} PRIVATE "${out_dir}/${stem}_lua.c")
        target_include_directories(${target} PRIVATE "${out_dir}" "${header_dir}")
    endforeach()
endfunction()
