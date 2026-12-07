cmake_minimum_required(VERSION 3.16)
project(dfu_native_loader C)
enable_language(ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME
    "Include the unqualified native Controller Settings UI in the runtime" ON)
option(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD
    "Include unqualified Phase 75 runtime profile synchronization" ON)
option(DFU_SETUP_GATE_DIAGNOSTICS
    "Emit bounded Phase 114 setup-gate diagnostics" OFF)
if(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME AND
   NOT DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    message(FATAL_ERROR
        "Native Controller Settings requires the controller profile runtime")
endif()

add_library(dfu_diagnostics STATIC src/dfu_diagnostics.c)
target_include_directories(dfu_diagnostics PUBLIC src)
target_compile_options(dfu_diagnostics PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_diagnostics PRIVATE _GNU_SOURCE)
target_link_libraries(dfu_diagnostics PUBLIC dl)

add_library(nxloader STATIC
    src/loader/nxloader/src/nxloader.c
    src/loader/nxloader/src/nxloader_elf32.c
    src/loader/nxloader/src/nxloader_elf64.c
    src/loader/nxloader/src/nxloader_hooks.c
    src/loader/nxloader/src/nxloader_protect.c
    src/loader/nxloader/src/nxloader_registry.c
)
target_include_directories(nxloader PUBLIC
    src/loader/nxloader/include
    src/loader/nxloader/src
)
target_compile_options(nxloader PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_library(dfu_loader STATIC src/dfu_loader.c)
target_include_directories(dfu_loader PUBLIC src src/loader/nxloader/include)
target_link_libraries(dfu_loader PUBLIC nxloader)
target_compile_options(dfu_loader PRIVATE -Wall -Wextra)

add_library(dfu_build_family STATIC src/dfu_build_family.c)
target_include_directories(dfu_build_family PUBLIC src
    src/loader/nxloader/include)
target_compile_options(dfu_build_family PRIVATE -Wall -Wextra)
target_link_libraries(dfu_build_family PUBLIC dfu_loader nxloader)

add_library(dfu_guest_handles STATIC src/dfu_guest_handles.c)
target_include_directories(dfu_guest_handles PUBLIC src src/loader/nxloader/include)
target_compile_options(dfu_guest_handles PRIVATE -Wall -Wextra)
target_link_libraries(dfu_guest_handles PUBLIC nxloader)

add_library(dfu_unity_resolver STATIC src/dfu_unity_resolver.c)
target_include_directories(dfu_unity_resolver PUBLIC src src/loader/nxloader/include)
target_compile_options(dfu_unity_resolver PRIVATE -Wall -Wextra)
target_link_libraries(dfu_unity_resolver PUBLIC nxloader)

add_library(dfu_frame_loop STATIC src/dfu_frame_loop.c
    src/dfu_frame_timing.c src/dfu_frame_trace.c)
target_include_directories(dfu_frame_loop PUBLIC src)
target_compile_options(dfu_frame_loop PRIVATE -Wall -Wextra)
target_link_libraries(dfu_frame_loop PUBLIC pthread)

add_library(dfu_auto_import STATIC src/dfu_auto_import.c)
target_include_directories(dfu_auto_import PUBLIC src src/loader/nxloader/include)
target_compile_options(dfu_auto_import PRIVATE -Wall -Wextra)
target_link_libraries(dfu_auto_import PUBLIC dfu_diagnostics nxloader)

add_library(dfu_streaming_assets STATIC src/dfu_streaming_assets.c)
target_include_directories(dfu_streaming_assets PUBLIC src
    src/loader/nxloader/include)
target_compile_options(dfu_streaming_assets PRIVATE -Wall -Wextra)
target_link_libraries(dfu_streaming_assets PUBLIC dfu_diagnostics dfu_loader
    dfu_build_family nxloader pthread)

add_library(dfu_managed_startup_probe STATIC
    src/dfu_managed_startup_probe.c
    src/dfu_managed_startup_probe_aarch64.S)
target_include_directories(dfu_managed_startup_probe PUBLIC src
    src/loader/nxloader/include)
target_compile_options(dfu_managed_startup_probe PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_managed_startup_probe PRIVATE _GNU_SOURCE)
target_link_libraries(dfu_managed_startup_probe PUBLIC dfu_diagnostics
    dfu_loader nxloader)

add_library(dfu_automated_input STATIC
    src/dfu_automated_input.c
    src/dfu_phase26_mapping.c)
target_include_directories(dfu_automated_input PUBLIC src)
target_compile_options(dfu_automated_input PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_automated_input PRIVATE _GNU_SOURCE)
target_link_libraries(dfu_automated_input PUBLIC dfu_diagnostics pthread)

add_library(dfu_input_observation_probe STATIC
    src/dfu_input_observation_probe.c
    src/dfu_input_observation_probe_aarch64.S)
target_include_directories(dfu_input_observation_probe PUBLIC src
    src/loader/nxloader/include)
target_compile_options(dfu_input_observation_probe PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_input_observation_probe PRIVATE _GNU_SOURCE)
target_link_libraries(dfu_input_observation_probe PUBLIC dfu_diagnostics
    dfu_loader nxloader dfu_automated_input)

add_library(dfu_sdl_identity STATIC src/dfu_sdl_identity.c)
target_include_directories(dfu_sdl_identity PUBLIC src)
target_compile_options(dfu_sdl_identity PRIVATE -Wall -Wextra)

add_library(dfu_controller_profiles STATIC src/dfu_controller_profiles.c)
target_include_directories(dfu_controller_profiles PUBLIC src)
target_compile_options(dfu_controller_profiles PRIVATE -Wall -Wextra)

add_library(dfu_controller_settings STATIC src/dfu_controller_settings.c)
target_include_directories(dfu_controller_settings PUBLIC src)
target_compile_options(dfu_controller_settings PRIVATE -Wall -Wextra)
target_link_libraries(dfu_controller_settings PUBLIC dfu_controller_profiles m)

add_library(dfu_setup_gate_diagnostics STATIC
    src/dfu_setup_gate_diagnostics.c)
target_include_directories(dfu_setup_gate_diagnostics PUBLIC src)
target_compile_options(dfu_setup_gate_diagnostics PRIVATE -Wall -Wextra)
if(DFU_SETUP_GATE_DIAGNOSTICS)
    target_compile_definitions(dfu_setup_gate_diagnostics PUBLIC
        DFU_SETUP_GATE_DIAGNOSTICS=1)
endif()

add_library(dfu_setup_wizard_gate STATIC src/dfu_setup_wizard_gate.c)
target_include_directories(dfu_setup_wizard_gate PUBLIC src
    src/loader/nxloader/include)
target_compile_options(dfu_setup_wizard_gate PRIVATE -Wall -Wextra)
target_link_libraries(dfu_setup_wizard_gate PUBLIC nxloader
    dfu_setup_gate_diagnostics)
if(DFU_SETUP_GATE_DIAGNOSTICS)
    target_compile_definitions(dfu_setup_wizard_gate PRIVATE
        DFU_SETUP_GATE_DIAGNOSTICS=1)
endif()

add_library(dfu_osk_model STATIC src/dfu_osk_model.c)
target_include_directories(dfu_osk_model PUBLIC src)
target_compile_options(dfu_osk_model PRIVATE -Wall -Wextra)

add_library(dfu_ui_activation STATIC src/dfu_ui_activation.c)
target_include_directories(dfu_ui_activation PUBLIC src)
target_compile_options(dfu_ui_activation PRIVATE -Wall -Wextra)

add_library(dfu_ui_snap_geometry STATIC src/dfu_ui_snap_geometry.c)
target_include_directories(dfu_ui_snap_geometry PUBLIC src)
target_compile_options(dfu_ui_snap_geometry PRIVATE -Wall -Wextra)
target_link_libraries(dfu_ui_snap_geometry PUBLIC m)

add_library(dfu_perf_observatory STATIC
    src/dfu_perf_observatory.c
    src/dfu_perf_gl_wrappers.c
    src/dfu_perf_render_graph.c
    src/dfu_render_target_diag.c
    src/dfu_perf_terrain_profile.c
    src/dfu_perf_terrain_profile_aarch64.S)
target_include_directories(dfu_perf_observatory PUBLIC src)
target_compile_options(dfu_perf_observatory PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_perf_observatory PRIVATE _GNU_SOURCE)
target_link_libraries(dfu_perf_observatory PUBLIC dfu_loader nxloader
    dfu_frame_loop pthread dl)

add_library(dfu_adapters STATIC
    src/dfu_bionic.c
    src/dfu_android.c
    src/dfu_exit_gesture.c
    src/dfu_fn_service.c
    src/dfu_graphics.c
    src/dfu_present_queue.c
    src/dfu_osk.c
    src/dfu_performance_osd.c
    src/dfu_ui_snap.c
    src/dfu_ui_snap_owner_hook_aarch64.S
    src/dfu_input_contract.c
    src/dfu_input_policy.c
    src/dfu_pointer.c
    src/dfu_visual_cursor.c
    src/dfu_dladdr.c
    src/dfu_imports.c
    src/dfu_memory.c
    src/dfu_low_glibc_compat.c
)
target_include_directories(dfu_adapters PUBLIC src src/loader/nxloader/include)
target_compile_options(dfu_adapters PRIVATE -Wall -Wextra)
# dfu_graphics.o references the present-queue module in the same archive; a
# single archive scan would leave it unresolved when the member order puts it
# first, so ask CMake to repeat the archive on the link line.
set_target_properties(dfu_adapters PROPERTIES LINK_INTERFACE_MULTIPLICITY 2)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    # Keep signal-handler semaphore lookup in inline lock-free LL/SC code;
    # no compiler runtime/outline-atomic helper is entered from sem_post.
    set_property(SOURCE src/dfu_bionic.c APPEND PROPERTY
        COMPILE_OPTIONS -mno-outline-atomics)
endif()
target_compile_definitions(dfu_adapters PRIVATE _GNU_SOURCE
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3)
if(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    target_compile_definitions(dfu_adapters PRIVATE
        DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=1)
endif()
if(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    target_compile_definitions(dfu_adapters PRIVATE
        DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD=1)
endif()
if(DFU_LOW_GLIBC_COMPAT)
    target_compile_definitions(dfu_adapters PRIVATE DFU_LOW_GLIBC_COMPAT)
endif()
target_link_libraries(dfu_adapters PUBLIC dfu_diagnostics dfu_automated_input
    dfu_sdl_identity dfu_osk_model dfu_ui_activation
    dfu_ui_snap_geometry dfu_guest_handles
    dfu_perf_observatory dfu_loader nxloader pthread dl m)
if(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    target_link_libraries(dfu_adapters PUBLIC dfu_controller_profiles)
endif()
if(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    target_link_libraries(dfu_adapters PUBLIC dfu_controller_settings
        dfu_setup_wizard_gate)
endif()
if(DFU_SETUP_GATE_DIAGNOSTICS)
    target_compile_definitions(dfu_adapters PRIVATE
        DFU_SETUP_GATE_DIAGNOSTICS=1)
endif()

add_library(dfu_runtime STATIC src/dfu_runtime.c src/dfu_exception_probe.c
    src/dfu_preflight.c
    src/dfu_alloc_stats.c
    src/dfu_exception_probe_aarch64.S)
target_include_directories(dfu_runtime PUBLIC src src/loader/nxloader/include)
target_compile_options(dfu_runtime PRIVATE -Wall -Wextra)
target_compile_definitions(dfu_runtime PRIVATE _GNU_SOURCE)
if(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    target_compile_definitions(dfu_runtime PRIVATE
        DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=1)
endif()
target_link_libraries(dfu_runtime PUBLIC dfu_adapters dfu_loader
    dfu_build_family dfu_guest_handles dfu_unity_resolver dfu_frame_loop dfu_jni nxloader
    dfu_auto_import dfu_streaming_assets dfu_managed_startup_probe
    dfu_input_observation_probe pthread dl m)

add_library(dfu_jni STATIC src/dfu_jni.c src/dfu_jni_refs.c src/dfu_audio.c)
target_include_directories(dfu_jni PUBLIC src)
target_compile_options(dfu_jni PRIVATE -Wall -Wextra)
target_link_libraries(dfu_jni PUBLIC dfu_diagnostics dfu_frame_loop pthread dl)

if(NOT CMAKE_CROSSCOMPILING)
    add_library(dfu_jni_choreographer_test STATIC
        src/dfu_jni.c src/dfu_jni_refs.c src/dfu_audio.c)
    target_include_directories(dfu_jni_choreographer_test PUBLIC src)
    target_compile_options(dfu_jni_choreographer_test PRIVATE -Wall -Wextra)
    target_compile_definitions(dfu_jni_choreographer_test PRIVATE
        DFU_CHOREOGRAPHER_TEST_HOOKS)
    target_link_libraries(dfu_jni_choreographer_test PUBLIC dfu_diagnostics
        dfu_frame_loop pthread dl)
endif()

add_executable(dfu-host-inspect src/dfu_inspect.c)
target_link_libraries(dfu-host-inspect PRIVATE dfu_loader nxloader)
target_compile_options(dfu-host-inspect PRIVATE -Wall -Wextra)
target_link_options(dfu-host-inspect PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(dfu-native-loader src/dfu_runtime_main.c)
target_link_libraries(dfu-native-loader PRIVATE dfu_runtime dfu_adapters
    dfu_loader dfu_jni nxloader)
target_compile_options(dfu-native-loader PRIVATE -Wall -Wextra)
target_compile_definitions(dfu-native-loader PRIVATE _GNU_SOURCE)
target_link_options(dfu-native-loader PRIVATE
    -pie -Wl,--export-dynamic -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(dfu-ptrace-supervisor src/dfu_ptrace_supervisor.c
    src/dfu_owner_input_probe_state.c
    src/dfu_owner_input_step.c)
target_compile_options(dfu-ptrace-supervisor PRIVATE -Wall -Wextra)
target_compile_definitions(dfu-ptrace-supervisor PRIVATE _GNU_SOURCE)
target_link_libraries(dfu-ptrace-supervisor PRIVATE dfu_loader)
target_link_options(dfu-ptrace-supervisor PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(dfu-provider-probe src/dfu_provider_probe.c)
target_compile_options(dfu-provider-probe PRIVATE -Wall -Wextra)
target_compile_definitions(dfu-provider-probe PRIVATE _GNU_SOURCE)
target_link_libraries(dfu-provider-probe PRIVATE dl)
target_link_options(dfu-provider-probe PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(dfu-keybinds-install src/dfu_keybinds_install.c)
target_compile_options(dfu-keybinds-install PRIVATE -Wall -Wextra -Werror)
target_compile_definitions(dfu-keybinds-install PRIVATE _GNU_SOURCE)
target_link_options(dfu-keybinds-install PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(dfu-graphics-runtime-probe src/dfu_graphics_runtime_probe.c)
target_include_directories(dfu-graphics-runtime-probe PRIVATE src)
target_compile_options(dfu-graphics-runtime-probe PRIVATE -Wall -Wextra)
target_link_libraries(dfu-graphics-runtime-probe PRIVATE dfu_adapters dfu_jni)
target_link_options(dfu-graphics-runtime-probe PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# The pacing release gate is part of the loader build contract, not an optional
# test suite.  Only the three gate tests and their host qualifier are shipped.
enable_testing()
find_program(DFU_PACING_PYTHON_EXECUTABLE NAMES python3)
if(NOT DFU_PACING_PYTHON_EXECUTABLE)
    message(FATAL_ERROR "Python 3 is required for the mandatory native pacing release gate")
endif()
add_executable(test-dfu-frame-pacing tests/test_dfu_frame_pacing.c src/dfu_frame_loop.c)
target_include_directories(test-dfu-frame-pacing PRIVATE src)
target_compile_definitions(test-dfu-frame-pacing PRIVATE
    clock_gettime=dfu_test_clock_gettime clock_nanosleep=dfu_test_clock_nanosleep)
target_compile_options(test-dfu-frame-pacing PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-frame-pacing PRIVATE dfu_frame_loop)
add_test(NAME dfu_frame_pacing_deterministic COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_frame_pacing.py" "$<TARGET_FILE:test-dfu-frame-pacing>")
add_executable(test-dfu-runtime-pacing tests/test_dfu_runtime_pacing.c)
target_include_directories(test-dfu-runtime-pacing PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-runtime-pacing PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-runtime-pacing PRIVATE dfu_runtime dfu_adapters
    dfu_loader dfu_guest_handles dfu_unity_resolver dfu_jni nxloader)
add_test(NAME dfu_runtime_pacing_default COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_pacing.py" "$<TARGET_FILE:test-dfu-runtime-pacing>")
add_test(NAME dfu_pacing_release_contract COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_pacing_release_contract.py")
set_tests_properties(dfu_frame_pacing_deterministic dfu_runtime_pacing_default
    dfu_pacing_release_contract PROPERTIES LABELS native-pacing-release TIMEOUT 30)
if(CMAKE_CROSSCOMPILING)
    add_custom_target(dfu-pacing-release-gate
        COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
            "${CMAKE_SOURCE_DIR}/scripts/qualify_native_pacing.py"
            --build-dir "${CMAKE_BINARY_DIR}/pacing-host-gate" --host-subbuild
        VERBATIM USES_TERMINAL)
else()
    add_custom_target(dfu-pacing-release-gate
        COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
            "${CMAKE_SOURCE_DIR}/scripts/qualify_native_pacing.py"
            --build-dir "${CMAKE_BINARY_DIR}"
        DEPENDS test-dfu-frame-pacing test-dfu-runtime-pacing
        VERBATIM USES_TERMINAL)
endif()
add_dependencies(dfu-native-loader dfu-pacing-release-gate)
