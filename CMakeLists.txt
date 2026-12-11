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

add_executable(test-dfu-owner-input-probe-state
    tests/test_dfu_owner_input_probe_state.c
    src/dfu_owner_input_probe_state.c)
target_include_directories(test-dfu-owner-input-probe-state PRIVATE src)
target_compile_options(test-dfu-owner-input-probe-state PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-owner-input-probe-state PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-owner-input-step
    tests/test_dfu_owner_input_step.c
    src/dfu_owner_input_step.c)
target_include_directories(test-dfu-owner-input-step PRIVATE src)
target_compile_options(test-dfu-owner-input-step PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-owner-input-step PRIVATE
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

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(benchmark-dfu-graphics tests/benchmark_dfu_graphics.c)
    target_include_directories(benchmark-dfu-graphics PRIVATE src)
    target_compile_options(benchmark-dfu-graphics PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(benchmark-dfu-graphics PRIVATE dfu_adapters dfu_jni)
    add_test(NAME dfu_qemu_runner_contract COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_qemu_runner.py")
    set_tests_properties(dfu_qemu_runner_contract PROPERTIES TIMEOUT 30)
endif()

if(NOT CMAKE_CROSSCOMPILING)
    add_library(dfu_provider_probe_fixture SHARED
        tests/dfu_provider_probe_fixture.c)
    target_compile_options(dfu_provider_probe_fixture PRIVATE -Wall -Wextra)
    set_target_properties(dfu_provider_probe_fixture PROPERTIES
        OUTPUT_NAME dfu-provider-probe-fixture)
endif()

add_executable(test-dfu-loader tests/test_dfu_loader.c)
target_link_libraries(test-dfu-loader PRIVATE dfu_loader dfu_build_family nxloader)
target_compile_options(test-dfu-loader PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-loader PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-imports tests/test_dfu_imports.c)
target_include_directories(test-dfu-imports PRIVATE src src/loader/nxloader/include)
target_link_libraries(test-dfu-imports PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family nxloader)
target_compile_options(test-dfu-imports PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-imports PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-semaphore-bridge
    tests/test_dfu_semaphore_bridge.c src/dfu_bionic.c)
target_include_directories(test-dfu-semaphore-bridge PRIVATE src)
target_compile_options(test-dfu-semaphore-bridge PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-semaphore-bridge PRIVATE
    _GNU_SOURCE DFU_BIONIC_SEMAPHORE_TEST_HOOKS)
target_link_libraries(test-dfu-semaphore-bridge PRIVATE
    dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-semaphore-bridge PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-bionic-sync tests/test_dfu_bionic_sync.c)
target_include_directories(test-dfu-bionic-sync PRIVATE src)
target_compile_options(test-dfu-bionic-sync PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-bionic-sync PRIVATE
    dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-bionic-sync PRIVATE
    -Wl,--wrap=calloc,--wrap=free,--wrap=snprintf,--wrap=__snprintf_chk,--wrap=sem_wait
    -Wl,--wrap=pthread_mutexattr_init,--wrap=pthread_condattr_init
    -Wl,--wrap=pthread_mutexattr_destroy,--wrap=pthread_condattr_destroy
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_bionic_sync_contract COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_bionic_sync.py"
    $<TARGET_FILE:test-dfu-bionic-sync>)
set_tests_properties(dfu_bionic_sync_contract PROPERTIES TIMEOUT 150)

add_executable(test-dfu-bionic-threads tests/test_dfu_bionic_threads.c)
target_include_directories(test-dfu-bionic-threads PRIVATE src)
target_compile_options(test-dfu-bionic-threads PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-bionic-threads PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-bionic-threads PRIVATE
    -Wl,--wrap=pthread_key_create,--wrap=pthread_getspecific,--wrap=pthread_setspecific,--wrap=pthread_create,--wrap=free)
add_test(NAME dfu_bionic_thread_lifecycle COMMAND test-dfu-bionic-threads)
set_tests_properties(dfu_bionic_thread_lifecycle PROPERTIES TIMEOUT 30)

add_executable(test-dfu-bionic-publication tests/test_dfu_bionic_publication.c)
target_include_directories(test-dfu-bionic-publication PRIVATE src)
target_compile_options(test-dfu-bionic-publication PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-bionic-publication PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-bionic-publication PRIVATE
    -Wl,--wrap=calloc,--wrap=free,--wrap=pthread_mutex_init,--wrap=pthread_cond_init,--wrap=pthread_rwlock_init)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_bionic_lazy_publication COMMAND test-dfu-bionic-publication)
    set_tests_properties(dfu_bionic_lazy_publication PROPERTIES TIMEOUT 30)
endif()

add_executable(test-dfu-dladdr tests/test_dfu_dladdr.c)
target_include_directories(test-dfu-dladdr PRIVATE src)
target_link_libraries(test-dfu-dladdr PRIVATE dfu_adapters dl)
target_compile_options(test-dfu-dladdr PRIVATE -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-dladdr PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-dladdr PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-runtime tests/test_dfu_runtime.c)
target_include_directories(test-dfu-runtime PRIVATE src src/loader/nxloader/include)
target_link_libraries(test-dfu-runtime PRIVATE dfu_runtime dfu_adapters
    dfu_loader dfu_guest_handles dfu_unity_resolver dfu_jni nxloader)
target_compile_options(test-dfu-runtime PRIVATE -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-runtime PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-runtime PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-frame-timing tests/test_dfu_frame_timing.c)
target_link_libraries(test-dfu-frame-timing PRIVATE dfu_frame_loop)
target_compile_options(test-dfu-frame-timing PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-frame-timing PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_frame_timing COMMAND test-dfu-frame-timing)

add_executable(test-dfu-exception-probe tests/test_dfu_exception_probe.c)
target_include_directories(test-dfu-exception-probe PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-exception-probe PRIVATE dfu_runtime dfu_adapters
    dfu_loader dfu_guest_handles dfu_unity_resolver dfu_jni nxloader)
target_compile_options(test-dfu-exception-probe PRIVATE -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-exception-probe PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-exception-probe PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-frame-loop tests/test_dfu_frame_loop.c)
target_include_directories(test-dfu-frame-loop PRIVATE src)
target_link_libraries(test-dfu-frame-loop PRIVATE dfu_frame_loop pthread)
target_compile_options(test-dfu-frame-loop PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-frame-loop PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Substitute only the scheduling translation unit's clocks. The normal
# library, trace recorder and installed loader retain the real POSIX clocks.
find_program(DFU_PACING_PYTHON_EXECUTABLE NAMES python3)
if(NOT DFU_PACING_PYTHON_EXECUTABLE)
    message(FATAL_ERROR "Python 3 is required for the mandatory native pacing release gate")
endif()
add_executable(test-dfu-frame-pacing tests/test_dfu_frame_pacing.c
    src/dfu_frame_loop.c)
target_include_directories(test-dfu-frame-pacing PRIVATE src)
target_compile_definitions(test-dfu-frame-pacing PRIVATE
    clock_gettime=dfu_test_clock_gettime
    clock_nanosleep=dfu_test_clock_nanosleep)
target_compile_options(test-dfu-frame-pacing PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-frame-pacing PRIVATE dfu_frame_loop)
add_test(NAME dfu_frame_pacing_deterministic COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_frame_pacing.py"
    "$<TARGET_FILE:test-dfu-frame-pacing>")
set_tests_properties(dfu_frame_pacing_deterministic PROPERTIES TIMEOUT 30)

add_executable(test-dfu-runtime-pacing tests/test_dfu_runtime_pacing.c)
target_include_directories(test-dfu-runtime-pacing PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-runtime-pacing PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-runtime-pacing PRIVATE dfu_runtime dfu_adapters
    dfu_loader dfu_guest_handles dfu_unity_resolver dfu_jni nxloader)
add_test(NAME dfu_runtime_pacing_default COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_pacing.py"
    "$<TARGET_FILE:test-dfu-runtime-pacing>")
add_test(NAME dfu_pacing_release_contract COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
    "${CMAKE_SOURCE_DIR}/tests/test_dfu_pacing_release_contract.py")
set_tests_properties(dfu_frame_pacing_deterministic dfu_runtime_pacing_default
    dfu_pacing_release_contract PROPERTIES LABELS native-pacing-release TIMEOUT 30)

add_executable(test-dfu-auto-import tests/test_dfu_auto_import.c)
target_include_directories(test-dfu-auto-import PRIVATE src src/loader/nxloader/include)
target_link_libraries(test-dfu-auto-import PRIVATE dfu_auto_import)
target_compile_options(test-dfu-auto-import PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-auto-import PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-streaming-assets tests/test_dfu_streaming_assets.c)
target_include_directories(test-dfu-streaming-assets PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-streaming-assets PRIVATE dfu_streaming_assets)
target_compile_options(test-dfu-streaming-assets PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-streaming-assets PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-build-family tests/test_dfu_build_family.c)
target_include_directories(test-dfu-build-family PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-build-family PRIVATE dfu_build_family
    dfu_loader nxloader)
target_compile_options(test-dfu-build-family PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_options(test-dfu-build-family PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-managed-startup-probe
    tests/test_dfu_managed_startup_probe.c)
target_include_directories(test-dfu-managed-startup-probe PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-managed-startup-probe PRIVATE
    dfu_managed_startup_probe)
target_compile_options(test-dfu-managed-startup-probe PRIVATE
    -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-managed-startup-probe PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-managed-startup-probe PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-input-observation-probe
    tests/test_dfu_input_observation_probe.c)
target_include_directories(test-dfu-input-observation-probe PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-input-observation-probe PRIVATE
    dfu_input_observation_probe)
target_compile_options(test-dfu-input-observation-probe PRIVATE
    -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-input-observation-probe PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-input-observation-probe PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-resolver tests/test_dfu_resolver.c)
target_include_directories(test-dfu-resolver PRIVATE src src/loader/nxloader/include)
target_link_libraries(test-dfu-resolver PRIVATE dfu_unity_resolver
    dfu_guest_handles nxloader)
target_compile_options(test-dfu-resolver PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-resolver PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-diagnostics tests/test_dfu_diagnostics.c)
add_executable(test-dfu-diagnostic-io tests/test_dfu_diagnostic_io.c)
target_include_directories(test-dfu-diagnostic-io PRIVATE src)
target_compile_options(test-dfu-diagnostic-io PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-diagnostic-io PRIVATE pthread dl)
target_include_directories(test-dfu-diagnostics PRIVATE src)
target_link_libraries(test-dfu-diagnostics PRIVATE dfu_diagnostics)
target_compile_options(test-dfu-diagnostics PRIVATE -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-diagnostics PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-diagnostics PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-adapters tests/test_dfu_adapters.c)
target_include_directories(test-dfu-adapters PRIVATE src src/loader/nxloader/include)
target_link_libraries(test-dfu-adapters PRIVATE dfu_adapters dfu_jni nxloader pthread dl m)
target_compile_options(test-dfu-adapters PRIVATE -Wall -Wextra -UNDEBUG)
target_compile_definitions(test-dfu-adapters PRIVATE _GNU_SOURCE)
target_link_options(test-dfu-adapters PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-memory tests/test_dfu_memory.c)
target_include_directories(test-dfu-memory PRIVATE src)
target_link_libraries(test-dfu-memory PRIVATE dfu_adapters)
target_compile_options(test-dfu-memory PRIVATE -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-memory PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-memory-monitor tests/test_dfu_memory_monitor.c)
target_include_directories(test-dfu-memory-monitor PRIVATE src)
target_link_libraries(test-dfu-memory-monitor PRIVATE dfu_adapters)
target_compile_options(test-dfu-memory-monitor PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-memory-monitor PRIVATE
    -Wl,--wrap=fopen,--wrap=fgets,--wrap=fclose,--wrap=realloc,--wrap=strdup,--wrap=free,--wrap=malloc_trim)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_memory_monitor COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_memory_monitor.py"
        "$<TARGET_FILE:test-dfu-memory-monitor>")
    set_tests_properties(dfu_memory_monitor PROPERTIES TIMEOUT 60)
endif()

add_executable(test-dfu-jni-refs tests/test_dfu_jni_refs.c src/dfu_jni_refs.c)
target_include_directories(test-dfu-jni-refs PRIVATE src)
target_compile_options(test-dfu-jni-refs PRIVATE -Wall -Wextra -UNDEBUG)
target_link_libraries(test-dfu-jni-refs PRIVATE dfu_frame_loop pthread)
target_link_options(test-dfu-jni-refs PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-jni tests/test_dfu_jni.c src/dfu_android.c)
target_include_directories(test-dfu-jni PRIVATE src)
target_compile_options(test-dfu-jni PRIVATE -Wall -Wextra -UNDEBUG)
target_link_libraries(test-dfu-jni PRIVATE dfu_jni pthread)
target_link_options(test-dfu-jni PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-jni-hotpath tests/test_dfu_jni_hotpath.c src/dfu_android.c)
target_include_directories(test-dfu-jni-hotpath PRIVATE src)
target_compile_options(test-dfu-jni-hotpath PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-jni-hotpath PRIVATE dfu_jni pthread)
target_link_options(test-dfu-jni-hotpath PRIVATE
    -Wl,--wrap=dfu_jni_ref_is_managed,--wrap=malloc,--wrap=calloc,--wrap=strdup,--wrap=setpriority)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_jni_hotpath COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_jni_hotpath.py"
        "$<TARGET_FILE:test-dfu-jni-hotpath>")
    set_tests_properties(dfu_jni_hotpath PROPERTIES TIMEOUT 120)
endif()

# The fixture includes the real JNI translation unit to inspect private list
# invariants. No introspection/fault-injection hooks enter the runtime binary.
add_executable(test-dfu-jni-cold tests/test_dfu_jni_cold.c
    src/dfu_jni_refs.c src/dfu_audio.c src/dfu_android.c)
target_include_directories(test-dfu-jni-cold PRIVATE src)
target_compile_options(test-dfu-jni-cold PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-jni-cold PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-jni-cold PRIVATE
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=strdup,--wrap=free)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_jni_cold_ownership COMMAND ${DFU_PACING_PYTHON_EXECUTABLE}
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_jni_cold.py"
        "$<TARGET_FILE:test-dfu-jni-cold>")
    set_tests_properties(dfu_jni_cold_ownership PROPERTIES TIMEOUT 120)
endif()

add_executable(test-dfu-jni-initialization tests/test_dfu_jni_initialization.c
    src/dfu_jni_refs.c src/dfu_audio.c src/dfu_android.c)
target_include_directories(test-dfu-jni-initialization PRIVATE src)
target_compile_options(test-dfu-jni-initialization PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-jni-initialization PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
target_link_options(test-dfu-jni-initialization PRIVATE
    -Wl,--wrap=pthread_once,--wrap=malloc,--wrap=calloc,--wrap=strdup)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_jni_initialization_ownership COMMAND test-dfu-jni-initialization)
    set_tests_properties(dfu_jni_initialization_ownership PROPERTIES TIMEOUT 30)
    add_executable(benchmark-dfu-jni-fields tests/benchmark_dfu_jni_fields.c
        src/dfu_audio.c src/dfu_android.c)
    target_include_directories(benchmark-dfu-jni-fields PRIVATE src)
    target_compile_options(benchmark-dfu-jni-fields PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(benchmark-dfu-jni-fields PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
    target_link_options(benchmark-dfu-jni-fields PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=strdup,--wrap=pthread_mutex_lock)
endif()

add_executable(test-dfu-pointer tests/test_dfu_pointer.c src/dfu_pointer.c)
target_include_directories(test-dfu-pointer PRIVATE src)
target_compile_options(test-dfu-pointer PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-pointer PRIVATE m)
target_link_options(test-dfu-pointer PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-input-policy tests/test_dfu_input_policy.c
    src/dfu_input_policy.c)
target_include_directories(test-dfu-input-policy PRIVATE src)
target_compile_options(test-dfu-input-policy PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_options(test-dfu-input-policy PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-fn-performance
    tests/test_dfu_fn_performance.c
    src/dfu_fn_service.c
    src/dfu_performance_osd.c)
target_include_directories(test-dfu-fn-performance PRIVATE src)
target_compile_options(test-dfu-fn-performance PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-fn-performance PRIVATE m)
target_link_options(test-dfu-fn-performance PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-observatory
    tests/test_dfu_perf_observatory.c)
target_include_directories(test-dfu-perf-observatory PRIVATE src)
target_compile_options(test-dfu-perf-observatory PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-perf-observatory PRIVATE
    dfu_perf_observatory pthread dl)
target_link_options(test-dfu-perf-observatory PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-render-graph
    tests/test_dfu_perf_render_graph.c)
target_include_directories(test-dfu-perf-render-graph PRIVATE src)
target_compile_options(test-dfu-perf-render-graph PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-perf-render-graph PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-perf-render-graph PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-render-graph-receipts
    tests/test_dfu_perf_render_graph_receipts.c)
target_include_directories(test-dfu-perf-render-graph-receipts PRIVATE src)
target_compile_options(test-dfu-perf-render-graph-receipts PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-perf-render-graph-receipts PRIVATE
    _GNU_SOURCE)
target_link_libraries(test-dfu-perf-render-graph-receipts PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-perf-render-graph-receipts PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-render-graph-phase51
    tests/test_dfu_perf_render_graph_phase51.c)
target_include_directories(test-dfu-perf-render-graph-phase51 PRIVATE src)
target_compile_options(test-dfu-perf-render-graph-phase51 PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-perf-render-graph-phase51 PRIVATE
    _GNU_SOURCE)
target_link_libraries(test-dfu-perf-render-graph-phase51 PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-perf-render-graph-phase51 PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-render-target-diag
    tests/test_dfu_render_target_diag.c)
target_include_directories(test-dfu-render-target-diag PRIVATE src)
target_compile_options(test-dfu-render-target-diag PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-render-target-diag PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-render-target-diag PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-terrain-profile
    tests/test_dfu_perf_terrain_profile.c)
target_include_directories(test-dfu-perf-terrain-profile PRIVATE src)
target_compile_options(test-dfu-perf-terrain-profile PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-perf-terrain-profile PRIVATE _GNU_SOURCE)
target_link_libraries(test-dfu-perf-terrain-profile PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-perf-terrain-profile PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-perf-terrain-profile-phase51
    tests/test_dfu_perf_terrain_profile_phase51.c)
target_include_directories(test-dfu-perf-terrain-profile-phase51 PRIVATE src)
target_compile_options(test-dfu-perf-terrain-profile-phase51 PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-perf-terrain-profile-phase51 PRIVATE
    _GNU_SOURCE)
target_link_libraries(test-dfu-perf-terrain-profile-phase51 PRIVATE
    dfu_perf_observatory pthread)
target_link_options(test-dfu-perf-terrain-profile-phase51 PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-exit-gesture
    tests/test_dfu_exit_gesture.c
    src/dfu_exit_gesture.c)
target_include_directories(test-dfu-exit-gesture PRIVATE src)
target_compile_options(test-dfu-exit-gesture PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_options(test-dfu-exit-gesture PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-input-contract tests/test_dfu_input_contract.c
    src/dfu_input_contract.c)
target_include_directories(test-dfu-input-contract PRIVATE src)
target_compile_options(test-dfu-input-contract PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_libraries(test-dfu-input-contract PRIVATE m)
target_link_options(test-dfu-input-contract PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Compile the real graphics event route under both configurations. The OFF
# fixture retains the Phase 128 failure as an explicit reproduction; the ON
# fixture requires balanced JNI delivery and gameplay pass-through.
foreach(DFU_MANAGER_ROUTE_FEATURES IN ITEMS on off)
    add_executable(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
        tests/test_dfu_manager_event_route.c)
    target_include_directories(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
        PRIVATE src src/loader/nxloader/include)
    target_compile_options(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
        PRIVATE -Wall -Wextra -UNDEBUG)
    target_compile_definitions(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
        PRIVATE _GNU_SOURCE DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3)
    if(DFU_MANAGER_ROUTE_FEATURES STREQUAL "on")
        target_compile_definitions(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
            PRIVATE DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=1
                    DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD=1)
    endif()
    target_link_libraries(test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES}
        PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
    if(NOT CMAKE_CROSSCOMPILING)
        add_test(NAME dfu_manager_event_route_${DFU_MANAGER_ROUTE_FEATURES}
            COMMAND test-dfu-manager-event-route-${DFU_MANAGER_ROUTE_FEATURES})
    endif()
endforeach()

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test-dfu-input-lifecycle tests/test_dfu_input_lifecycle.c)
    target_include_directories(test-dfu-input-lifecycle PRIVATE src src/loader/nxloader/include)
    target_compile_options(test-dfu-input-lifecycle PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-input-lifecycle PRIVATE _GNU_SOURCE
        DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3
        DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=1 DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD=1)
    target_link_libraries(test-dfu-input-lifecycle PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
    target_link_options(test-dfu-input-lifecycle PRIVATE -Wl,--wrap=snprintf,--wrap=__snprintf_chk)
    add_test(NAME dfu_input_event_lifecycle COMMAND test-dfu-input-lifecycle)
    set_tests_properties(dfu_input_event_lifecycle PROPERTIES TIMEOUT 120)
    add_executable(test-dfu-diagnostic-overhead tests/test_dfu_diagnostic_overhead.c)
    target_include_directories(test-dfu-diagnostic-overhead PRIVATE src src/loader/nxloader/include)
    target_compile_options(test-dfu-diagnostic-overhead PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-diagnostic-overhead PRIVATE _GNU_SOURCE
        DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3
        DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME=1 DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD=1)
    target_link_libraries(test-dfu-diagnostic-overhead PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
    target_link_options(test-dfu-diagnostic-overhead PRIVATE -Wl,--wrap=snprintf,--wrap=__snprintf_chk)
    add_test(NAME dfu_diagnostic_disabled_overhead COMMAND test-dfu-diagnostic-overhead)
    set_tests_properties(dfu_diagnostic_disabled_overhead PROPERTIES TIMEOUT 60)
endif()

add_executable(test-dfu-automated-input tests/test_dfu_automated_input.c)
target_include_directories(test-dfu-automated-input PRIVATE src)
target_compile_options(test-dfu-automated-input PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_compile_definitions(test-dfu-automated-input PRIVATE _GNU_SOURCE)
target_link_libraries(test-dfu-automated-input PRIVATE dfu_automated_input)
target_link_options(test-dfu-automated-input PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-phase26m-dpad-observer
    tests/test_dfu_phase26m_dpad_observer.c)
target_include_directories(test-dfu-phase26m-dpad-observer PRIVATE src)
target_compile_options(test-dfu-phase26m-dpad-observer PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase26m-dpad-observer PRIVATE
    dfu_automated_input)
target_link_options(test-dfu-phase26m-dpad-observer PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-sdl-identity tests/test_dfu_sdl_identity.c)
target_include_directories(test-dfu-sdl-identity PRIVATE src)
target_compile_options(test-dfu-sdl-identity PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_libraries(test-dfu-sdl-identity PRIVATE dfu_sdl_identity)
target_link_options(test-dfu-sdl-identity PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-controller-profiles
    tests/test_dfu_controller_profiles.c)
target_include_directories(test-dfu-controller-profiles PRIVATE src)
target_compile_options(test-dfu-controller-profiles PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-controller-profiles PRIVATE
    dfu_controller_profiles)

target_link_options(test-dfu-controller-profiles PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-controller-settings
    tests/test_dfu_controller_settings.c)
target_include_directories(test-dfu-controller-settings PRIVATE src)
target_compile_options(test-dfu-controller-settings PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-controller-settings PRIVATE
    dfu_controller_settings dfu_controller_profiles)
target_link_options(test-dfu-controller-settings PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-setup-wizard-gate
    tests/test_dfu_setup_wizard_gate.c)
target_include_directories(test-dfu-setup-wizard-gate PRIVATE src
    src/loader/nxloader/include)
target_compile_options(test-dfu-setup-wizard-gate PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-setup-wizard-gate PRIVATE
    dfu_setup_wizard_gate dfu_build_family dfu_controller_settings)
target_link_options(test-dfu-setup-wizard-gate PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-setup-gate-diagnostics
    tests/test_dfu_setup_gate_diagnostics.c)
target_include_directories(test-dfu-setup-gate-diagnostics PRIVATE src)
target_compile_options(test-dfu-setup-gate-diagnostics PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-setup-gate-diagnostics PRIVATE
    dfu_setup_gate_diagnostics)
target_link_options(test-dfu-setup-gate-diagnostics PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-visual-cursor tests/test_dfu_visual_cursor.c
    src/dfu_visual_cursor.c src/dfu_pointer.c src/dfu_input_contract.c
    src/dfu_input_policy.c)
target_include_directories(test-dfu-visual-cursor PRIVATE src)
target_compile_options(test-dfu-visual-cursor PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_options(test-dfu-visual-cursor PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-present-queue tests/test_dfu_present_queue.c)
target_include_directories(test-dfu-present-queue PRIVATE src)
target_compile_options(test-dfu-present-queue PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_libraries(test-dfu-present-queue PRIVATE dfu_adapters dfu_jni)
target_link_options(test-dfu-present-queue PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-osk tests/test_dfu_osk.c src/dfu_android.c)
target_include_directories(test-dfu-osk PRIVATE src)
target_compile_options(test-dfu-osk PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-osk PRIVATE dfu_adapters dfu_jni)
target_link_options(test-dfu-osk PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-osk-console tests/test_dfu_osk_console.c)
target_include_directories(test-dfu-osk-console PRIVATE src)
target_compile_options(test-dfu-osk-console PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-osk-console PRIVATE dfu_adapters dfu_jni)
target_link_options(test-dfu-osk-console PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-activation tests/test_dfu_ui_activation.c)
target_include_directories(test-dfu-ui-activation PRIVATE src)
target_compile_options(test-dfu-ui-activation PRIVATE -Wall -Wextra -Werror
    -UNDEBUG)
target_link_libraries(test-dfu-ui-activation PRIVATE dfu_ui_activation)
target_link_options(test-dfu-ui-activation PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-snap tests/test_dfu_ui_snap.c)
target_include_directories(test-dfu-ui-snap PRIVATE src)
target_compile_options(test-dfu-ui-snap PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-ui-snap PRIVATE dfu_ui_snap_geometry m)
target_link_options(test-dfu-ui-snap PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-snap-managed tests/test_dfu_ui_snap_managed.c
    src/dfu_ui_snap.c src/dfu_ui_snap_owner_hook_aarch64.S)
target_include_directories(test-dfu-ui-snap-managed PRIVATE src
    src/loader/nxloader/include)
target_compile_options(test-dfu-ui-snap-managed PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-ui-snap-managed PRIVATE
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=1)
target_link_libraries(test-dfu-ui-snap-managed PRIVATE dfu_ui_snap_geometry
    dfu_diagnostics dfu_loader nxloader dl m)
target_link_options(test-dfu-ui-snap-managed PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-snap-candidate-b tests/test_dfu_ui_snap_managed.c
    src/dfu_ui_snap.c src/dfu_ui_snap_owner_hook_aarch64.S)
target_include_directories(test-dfu-ui-snap-candidate-b PRIVATE src
    src/loader/nxloader/include)
target_compile_options(test-dfu-ui-snap-candidate-b PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-ui-snap-candidate-b PRIVATE
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=2
    DFU_UI_SNAP_CANDIDATE_B_TEST=1)
target_link_libraries(test-dfu-ui-snap-candidate-b PRIVATE dfu_ui_snap_geometry
    dfu_diagnostics dfu_loader nxloader dl m)
target_link_options(test-dfu-ui-snap-candidate-b PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-snap-candidate-c tests/test_dfu_ui_snap_managed.c
    src/dfu_ui_snap.c src/dfu_ui_snap_owner_hook_aarch64.S)
target_include_directories(test-dfu-ui-snap-candidate-c PRIVATE src
    src/loader/nxloader/include)
target_compile_options(test-dfu-ui-snap-candidate-c PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-ui-snap-candidate-c PRIVATE
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3
    DFU_UI_SNAP_CANDIDATE_C_TEST=1)
target_link_libraries(test-dfu-ui-snap-candidate-c PRIVATE dfu_ui_snap_geometry
    dfu_diagnostics dfu_loader nxloader dl m)
target_link_options(test-dfu-ui-snap-candidate-c PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-ui-snap-phase46-messagebox
    tests/test_dfu_ui_snap_managed.c src/dfu_ui_snap.c
    src/dfu_ui_snap_owner_hook_aarch64.S)
target_include_directories(test-dfu-ui-snap-phase46-messagebox PRIVATE src
    src/loader/nxloader/include)
target_compile_options(test-dfu-ui-snap-phase46-messagebox PRIVATE
    -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(test-dfu-ui-snap-phase46-messagebox PRIVATE
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME=3
    DFU_UI_SNAP_PHASE46_MESSAGEBOX_TEST=1)
target_link_libraries(test-dfu-ui-snap-phase46-messagebox PRIVATE
    dfu_ui_snap_geometry dfu_diagnostics dfu_loader nxloader dl m)
target_link_options(test-dfu-ui-snap-phase46-messagebox PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_executable(test-dfu-choreographer tests/test_dfu_choreographer.c
    src/dfu_android.c)
target_include_directories(test-dfu-choreographer PRIVATE src)
target_compile_options(test-dfu-choreographer PRIVATE -Wall -Wextra -UNDEBUG)
target_link_libraries(test-dfu-choreographer PRIVATE dfu_jni pthread)
target_link_options(test-dfu-choreographer PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test-dfu-choreographer-contract
        tests/test_dfu_choreographer_contract.c src/dfu_android.c)
    target_include_directories(test-dfu-choreographer-contract PRIVATE src)
    target_compile_options(test-dfu-choreographer-contract PRIVATE
        -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-choreographer-contract PRIVATE
        _GNU_SOURCE DFU_CHOREOGRAPHER_TEST_HOOKS)
    target_link_libraries(test-dfu-choreographer-contract PRIVATE
        dfu_jni_choreographer_test pthread dl)
    target_link_options(test-dfu-choreographer-contract PRIVATE
        -pie -Wl,-z,relro,-z,now,-z,noexecstack)

    add_executable(test-dfu-choreographer-stress
        tests/test_dfu_choreographer_stress.c src/dfu_android.c)
    target_include_directories(test-dfu-choreographer-stress PRIVATE src)
    target_compile_options(test-dfu-choreographer-stress PRIVATE
        -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-choreographer-stress PRIVATE
        _GNU_SOURCE DFU_CHOREOGRAPHER_TEST_HOOKS)
    target_link_libraries(test-dfu-choreographer-stress PRIVATE
        dfu_jni_choreographer_test pthread dl)
    target_link_options(test-dfu-choreographer-stress PRIVATE
        -Wl,--wrap=pthread_join
        -pie -Wl,-z,relro,-z,now,-z,noexecstack)

    add_executable(test-dfu-choreographer-receipt
        tests/test_dfu_choreographer_receipt.c src/dfu_jni_refs.c
        src/dfu_audio.c src/dfu_android.c)
    target_include_directories(test-dfu-choreographer-receipt PRIVATE src)
    target_compile_options(test-dfu-choreographer-receipt PRIVATE
        -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-choreographer-receipt PRIVATE
        DFU_CHOREOGRAPHER_TEST_HOOKS)
    target_link_libraries(test-dfu-choreographer-receipt PRIVATE
        dfu_diagnostics dfu_frame_loop pthread dl)
    target_link_options(test-dfu-choreographer-receipt PRIVATE
        -Wl,--wrap=pthread_mutex_lock -pie -Wl,-z,relro,-z,now,-z,noexecstack)

    add_executable(test-dfu-choreographer-lifecycle
        tests/test_dfu_choreographer_lifecycle.c src/dfu_jni_refs.c
        src/dfu_audio.c src/dfu_android.c)
    target_include_directories(test-dfu-choreographer-lifecycle PRIVATE src)
    target_compile_options(test-dfu-choreographer-lifecycle PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-choreographer-lifecycle PRIVATE _GNU_SOURCE DFU_CHOREOGRAPHER_TEST_HOOKS)
    target_link_libraries(test-dfu-choreographer-lifecycle PRIVATE dfu_diagnostics dfu_frame_loop pthread dl)
    target_link_options(test-dfu-choreographer-lifecycle PRIVATE
        -Wl,--wrap=pthread_create,--wrap=pthread_join,--wrap=pthread_cond_init,--wrap=pthread_mutex_lock
        -pie -Wl,-z,relro,-z,now,-z,noexecstack)

    add_executable(test-dfu-priority tests/test_dfu_priority.c src/dfu_android.c)
    target_include_directories(test-dfu-priority PRIVATE src)
    target_compile_options(test-dfu-priority PRIVATE
        -Wall -Wextra -Werror -UNDEBUG)
    target_compile_definitions(test-dfu-priority PRIVATE _GNU_SOURCE)
    target_link_libraries(test-dfu-priority PRIVATE dfu_jni pthread dl)
    target_link_options(test-dfu-priority PRIVATE
        -pie -Wl,-z,relro,-z,now,-z,noexecstack)
endif()

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(benchmark-dfu-audio tests/benchmark_dfu_audio.c src/dfu_android.c)
    target_include_directories(benchmark-dfu-audio PRIVATE src)
    target_compile_options(benchmark-dfu-audio PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(benchmark-dfu-audio PRIVATE dfu_jni pthread dl)
    target_link_options(benchmark-dfu-audio PRIVATE
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=strdup,--wrap=dlsym,--wrap=pthread_mutex_lock
        -Wl,--wrap=pthread_cond_broadcast,--wrap=getenv,--wrap=lstat)
endif()

add_executable(test-dfu-audio-ownership tests/test_dfu_audio_ownership.c src/dfu_android.c)
target_include_directories(test-dfu-audio-ownership PRIVATE src)
target_compile_options(test-dfu-audio-ownership PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-audio-ownership PRIVATE dfu_jni pthread dl)
target_link_options(test-dfu-audio-ownership PRIVATE
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=strdup,--wrap=free,--wrap=dlopen,--wrap=dlsym,--wrap=dlclose
    -Wl,--wrap=pthread_create,--wrap=pthread_join,--wrap=pthread_mutex_lock)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_audio_ownership_lifecycle COMMAND test-dfu-audio-ownership)
    set_tests_properties(dfu_audio_ownership_lifecycle PROPERTIES TIMEOUT 50)
endif()

add_executable(test-dfu-audio tests/test_dfu_audio.c src/dfu_android.c)
target_include_directories(test-dfu-audio PRIVATE src)
target_compile_options(test-dfu-audio PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-audio PRIVATE dfu_jni pthread dl)
target_link_options(test-dfu-audio PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

enable_testing()
set(DFU_ELF_DIR "${CMAKE_SOURCE_DIR}/private/phase001-apk/lib/arm64-v8a")
add_test(NAME dfu_loader_contract
    COMMAND test-dfu-loader
        "${DFU_ELF_DIR}/lib_burst_generated.so"
        "${DFU_ELF_DIR}/libil2cpp.so"
        "${DFU_ELF_DIR}/libmain.so"
        "${DFU_ELF_DIR}/libunity.so")
add_test(NAME dfu_import_provider_coverage
    COMMAND test-dfu-imports
        "${DFU_ELF_DIR}/lib_burst_generated.so"
        "${DFU_ELF_DIR}/libil2cpp.so"
        "${DFU_ELF_DIR}/libmain.so"
        "${DFU_ELF_DIR}/libunity.so")
add_test(NAME dfu_guest_aware_dladdr COMMAND test-dfu-dladdr)
add_test(NAME dfu_runtime_lifecycle
    COMMAND test-dfu-runtime "${DFU_ELF_DIR}/libmain.so")
add_test(NAME dfu_exception_probe_contract
    COMMAND test-dfu-exception-probe)
add_test(NAME dfu_bounded_frame_loop
    COMMAND test-dfu-frame-loop)
add_test(NAME dfu_auto_import_contract COMMAND test-dfu-auto-import)
add_executable(test-dfu-streaming-assets-guard-dispatch
    tests/test_dfu_streaming_assets_guard_dispatch.c)
target_include_directories(test-dfu-streaming-assets-guard-dispatch PRIVATE src
    src/loader/nxloader/include)
target_link_libraries(test-dfu-streaming-assets-guard-dispatch PRIVATE
    dfu_diagnostics dfu_loader dfu_build_family nxloader pthread)
target_compile_options(test-dfu-streaming-assets-guard-dispatch PRIVATE
    -Wall -Wextra -UNDEBUG)
target_link_options(test-dfu-streaming-assets-guard-dispatch PRIVATE
    -pie -Wl,-z,relro,-z,now,-z,noexecstack)

add_test(NAME dfu_streaming_assets_contract COMMAND test-dfu-streaming-assets)
add_test(NAME dfu_streaming_assets_guard_dispatch
    COMMAND test-dfu-streaming-assets-guard-dispatch)

add_test(NAME dfu_build_family_contract COMMAND test-dfu-build-family)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_frame_work_family_adaptation
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_frame_work_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_compact_cooked_runtime_optional
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_compact_cooked_runtime_optional.sh")
    add_test(NAME dfu_compact_cooked_runtime_portable_find
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_compact_cooked_runtime_optional.sh")
    set_tests_properties(dfu_compact_cooked_runtime_portable_find PROPERTIES
        ENVIRONMENT "DFU_FORCE_PORTABLE_FIND=1")
    add_test(NAME dfu_preparation_manifest_fast_path
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_preparation_manifest_fast_path.sh")
    add_test(NAME dfu_preparation_manifest_portable_find
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_preparation_manifest_fast_path.sh")
    set_tests_properties(dfu_preparation_manifest_portable_find PROPERTIES
        ENVIRONMENT "DFU_FORCE_PORTABLE_FIND=1")
    add_test(NAME dfu_portable_tools_stat
        COMMAND bash "${CMAKE_SOURCE_DIR}/scripts/test_portable_tools.sh")
    add_test(NAME dfu_prepare_publish_recovery
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_prepare_publish_recovery.sh")
    add_test(NAME dfu_display_profile
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_display_profile.sh")
    add_test(NAME dfu_stage_prune_recycled_pid
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_stage_prune.sh")
    add_test(NAME dfu_portmaster_launcher
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_portmaster_launcher.sh")
    add_test(NAME dfu_splash_contract
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_splash_contract.sh"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_zram_contract
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_zram_contract.sh")
    add_test(NAME dfu_settings_path_alias
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_settings_path_alias.sh")
    add_test(NAME dfu_clean_performance_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_clean_performance_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_runtime_v2_global_array_clean_performance_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_global_array_clean_performance_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_terrain_solid_albedo_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_terrain_solid_albedo_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_terrain_solid_albedo_release_equivalent_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_terrain_solid_albedo_release_equivalent_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_rk3326_low_end_renderer_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_rk3326_low_end_renderer_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_rk3326_hybrid_nature_distance_tiers_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_rk3326_hybrid_nature_distance_tiers_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only_family_qualification
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>"
            "$<TARGET_FILE:dfu-native-loader>")
    set(DFU_RUNTIME_V2_RK3326_LOW_END_RENDERER_20260928_01_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_RK3326_LowEnd_Renderer_Release_ARM64_20260928_01.apk")
    if(EXISTS "${DFU_RUNTIME_V2_RK3326_LOW_END_RENDERER_20260928_01_APK}")
        add_test(NAME dfu_runtime_v2_rk3326_low_end_renderer_20260928_01_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_rk3326_low_end_renderer_20260928_01_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_rk3326_low_end_renderer_20260928_01_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_GENERIC_DIAGNOSTIC_TOOLBOX_RELEASE_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_DiagnosticToolbox_Release_ARM64_20261006_130555_391.apk")
    if(EXISTS "${DFU_RUNTIME_V2_GENERIC_DIAGNOSTIC_TOOLBOX_RELEASE_APK}")
        add_test(NAME dfu_runtime_v2_generic_diagnostic_toolbox_release_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_generic_diagnostic_toolbox_release_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_generic_diagnostic_toolbox_release_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261010_084837_560_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_RK3326_Production_Release_ARM64_20261010_084837_560.apk")
    if(EXISTS "${DFU_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261010_084837_560_APK}")
        add_test(NAME dfu_runtime_v2_rk3326_production_release_20261010_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_rk3326_production_release_20261010_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_rk3326_production_release_20261010_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_CITYLIGHTS_ABC_DIAGNOSTIC_RELEASE_20261011_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_CityLights_ABC_Diagnostic_Release_ARM64_GLES3_20261011.apk")
    if(EXISTS "${DFU_RUNTIME_V2_CITYLIGHTS_ABC_DIAGNOSTIC_RELEASE_20261011_APK}")
        add_test(NAME dfu_runtime_v2_citylights_abc_diagnostic_release_20261011_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_citylights_abc_diagnostic_release_20261011_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_citylights_abc_diagnostic_release_20261011_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261011_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_RK3326_Production_Release_ARM64_20261011_194929_282.apk")
    if(EXISTS "${DFU_RUNTIME_V2_RK3326_PRODUCTION_RELEASE_20261011_APK}")
        add_test(NAME dfu_runtime_v2_rk3326_production_release_20261011_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_rk3326_production_release_20261011_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_rk3326_production_release_20261011_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_ONLY_DIAGNOSTIC_RELEASE_20261020_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAROnly_Diagnostic_Release_ARM64_GLES3_20261020_061826_666.apk")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_ONLY_DIAGNOSTIC_RELEASE_20261020_APK}")
        add_test(NAME dfu_runtime_v2_r36s_far_only_diagnostic_release_20261020_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_only_diagnostic_release_20261020_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_only_diagnostic_release_20261020_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_202606_984_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_TierActivation_Snapshot_Diagnostic_Release_ARM64_GLES3_20261020_202606_984.apk")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_TIER_ACTIVATION_SNAPSHOT_DIAGNOSTIC_RELEASE_20261020_202606_984_APK}")
        add_test(NAME dfu_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_202606_984_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_202606_984_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_202606_984_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_MESH_STAGE_DIAGNOSTIC_RELEASE_20261021_163840_256_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_TierActivation_Snapshot_Diagnostic_Release_ARM64_GLES3_20261021_163840_256.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_MESH_STAGE_DIAGNOSTIC_RELEASE_20261021_163840_256_DEBUG
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_MESH_STAGE_DIAGNOSTIC_RELEASE_20261021_163840_256_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_MESH_STAGE_DIAGNOSTIC_RELEASE_20261021_163840_256_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_mesh_stage_diagnostic_release_20261021_163840_256_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_mesh_stage_diagnostic_release_20261021_163840_256_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_mesh_stage_diagnostic_release_20261021_163840_256_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_UV_PARITY_DIAGNOSTIC_RELEASE_20261021_192104_467_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_TierActivation_Snapshot_Diagnostic_Release_ARM64_GLES3_20261021_192104_467.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_UV_PARITY_DIAGNOSTIC_RELEASE_20261021_192104_467_DEBUG
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_UV_PARITY_DIAGNOSTIC_RELEASE_20261021_192104_467_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_UV_PARITY_DIAGNOSTIC_RELEASE_20261021_192104_467_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_uv_parity_diagnostic_release_20261021_192104_467_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_uv_parity_diagnostic_release_20261021_192104_467_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_uv_parity_diagnostic_release_20261021_192104_467_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_142910_115_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_RuntimeCooker_POC_Diagnostic_Release_ARM64_GLES3_20261022_142910_115.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_142910_115_DEBUG
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_142910_115_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_142910_115_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_142910_115_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_142910_115_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_142910_115_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_183808_181_APK
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_RuntimeCooker_POC_Diagnostic_Release_ARM64_GLES3_20261022_183808_181.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_183808_181_DEBUG
        "/mnt/c/Users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_183808_181_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261022_183808_181_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_183808_181_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_183808_181_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261022_183808_181_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261023_092309_463_APK
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_RuntimeCooker_POC_Diagnostic_Release_ARM64_GLES3_20261023_092309_463.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261023_092309_463_DEBUG
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261023_092309_463_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261023_092309_463_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261023_092309_463_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261023_092309_463_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261023_092309_463_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261024_151022_842_APK
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_FAR_RuntimeCooker_POC_Diagnostic_Release_ARM64_GLES3_20261024_151022_842.apk")
    set(DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261024_151022_842_DEBUG
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261024_151022_842_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_R36S_FAR_RUNTIME_COOKER_POC_DIAGNOSTIC_RELEASE_20261024_151022_842_DEBUG}")
        add_test(NAME dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261024_151022_842_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261024_151022_842_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_r36s_far_runtime_cooker_poc_diagnostic_release_20261024_151022_842_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_063936_819_APK
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_ArrayRuntimeActivation_OptimizationManager_Diagnostic_Release_ARM64_GLES3_20261025_063936_819.apk")
    set(DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_063936_819_DEBUG
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_063936_819_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_063936_819_DEBUG}")
        add_test(NAME dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_063936_819_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_063936_819_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_063936_819_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
    set(DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_APK
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Builds/RuntimeV2_R36S_ArrayRuntimeActivation_OptimizationManager_Diagnostic_Release_ARM64_GLES3_20261025_102442_186.apk")
    set(DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_UNITY_DEBUG
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/libunity/arm64-v8a/libunity.dbg.so")
    set(DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_IL2CPP_DEBUG
        "/mnt/c/users/a_tri/source/DaggerfallUnity_Android_v1.1.1.9_V2/Library/Bee/artifacts/Android/il2cppOutput/build/arm64-v8a/libil2cpp.dbg.so")
    if(EXISTS "${DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_APK}"
       AND EXISTS "${DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_UNITY_DEBUG}"
       AND EXISTS "${DFU_RUNTIME_V2_ARRAY_RUNTIME_ACTIVATION_OPTIMIZATION_MANAGER_DIAGNOSTIC_RELEASE_20261025_102442_186_IL2CPP_DEBUG}")
        add_test(NAME dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_102442_186_family_qualification
            COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_102442_186_family.sh"
                "$<TARGET_FILE:test-dfu-build-family>"
                "$<TARGET_FILE:dfu-native-loader>")
        set_tests_properties(dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_102442_186_family_qualification
            PROPERTIES ENVIRONMENT "TMPDIR=${CMAKE_BINARY_DIR}/test-tmp")
    endif()
endif()
add_test(NAME dfu_managed_startup_probe_contract
    COMMAND test-dfu-managed-startup-probe)
add_test(NAME dfu_input_observation_probe_contract
    COMMAND test-dfu-input-observation-probe)
add_test(NAME dfu_unity_resolver_and_guest_handles
    COMMAND test-dfu-resolver)
add_test(NAME dfu_bionic_android_graphics_adapters COMMAND test-dfu-adapters)
add_test(NAME dfu_semaphore_bridge COMMAND test-dfu-semaphore-bridge)
set_tests_properties(dfu_semaphore_bridge PROPERTIES TIMEOUT 30)
set_tests_properties(dfu_bionic_android_graphics_adapters PROPERTIES
    ENVIRONMENT "DFU_HOST_HEADLESS=1")
add_test(NAME dfu_memory_pressure COMMAND test-dfu-memory)
add_test(NAME dfu_jni_reference_ownership COMMAND test-dfu-jni-refs)
add_test(NAME dfu_jni_dispatch COMMAND test-dfu-jni)
add_test(NAME dfu_pointer_bridge_contract COMMAND test-dfu-pointer)
add_test(NAME dfu_input_policy_contract COMMAND test-dfu-input-policy)
add_test(NAME dfu_controller_profiles COMMAND test-dfu-controller-profiles)
add_test(NAME dfu_controller_settings COMMAND test-dfu-controller-settings)
add_test(NAME dfu_setup_wizard_gate COMMAND test-dfu-setup-wizard-gate)
add_test(NAME dfu_setup_gate_diagnostics
    COMMAND test-dfu-setup-gate-diagnostics)
add_test(NAME dfu_single_launcher_contract
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_controller_launcher_integration.sh")
add_test(NAME dfu_controller_profile_integration
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_controller_profile_integration.sh")
add_test(NAME dfu_fn_service_performance_osd
    COMMAND test-dfu-fn-performance)
add_test(NAME dfu_phase47_performance_observatory
    COMMAND test-dfu-perf-observatory)
add_test(NAME dfu_phase50_render_graph_contract
    COMMAND test-dfu-perf-render-graph)
add_test(NAME dfu_phase50_render_graph_receipts
    COMMAND test-dfu-perf-render-graph-receipts)
add_test(NAME dfu_phase51_render_graph_receipts
    COMMAND test-dfu-perf-render-graph-phase51)
add_test(NAME dfu_phase52_render_target_diag
    COMMAND test-dfu-render-target-diag)
add_test(NAME dfu_phase50_terrain_profile_contract
    COMMAND test-dfu-perf-terrain-profile)
add_test(NAME dfu_phase50_terrain_profile_atlas_contract
    COMMAND test-dfu-perf-terrain-profile atlas)
foreach(DFU_PHASE51_PROFILE
        TERRAIN_SOLID_COLOR
        TERRAIN_LAST_MIP
        TERRAIN_FIXED_LAYER
        TERRAIN_ULTRA_COARSE
        GLOBAL_RENDER_320X240
        TERRAIN_ONE_TILE
        TERRAIN_NO_NATURE
        TERRAIN_DRAW_OFF
        TERRAIN_LIGHTWEIGHT)
    add_test(NAME dfu_phase51_terrain_profile_${DFU_PHASE51_PROFILE}
        COMMAND test-dfu-perf-terrain-profile-phase51
                ${DFU_PHASE51_PROFILE})
endforeach()
if(NOT CMAKE_CROSSCOMPILING)
    find_program(DFU_PYTHON3_EXECUTABLE NAMES python3)
    if(DFU_PYTHON3_EXECUTABLE)
        add_test(NAME dfu_launcher_install_path
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dfu_launcher_install_path.py)
        add_test(NAME dfu_release_input_features
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/verify_dfu_release_input_features.py
                --loader $<TARGET_FILE:dfu-native-loader>
                --cmake-cache ${CMAKE_BINARY_DIR}/CMakeCache.txt
                --readelf ${CMAKE_READELF})
        add_test(NAME dfu_ui_snap_release_gate
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_dfu_ui_snap_release_gate.py
                $<TARGET_FILE:dfu-native-loader>)
        add_test(NAME dfu_phase47_performance_tools
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase47_perf_tools.py)
        add_test(NAME dfu_phase47_observatory_production_paths
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase47_observatory_production.py
                $<TARGET_FILE:test-dfu-perf-observatory>)
        add_test(NAME dfu_phase50_render_graph_analyzer
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase50_render_graph_analyzer.py)
        add_test(NAME dfu_phase50_manual_capture_helper
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase50_manual_capture_helper.py)
        add_test(NAME dfu_phase50_terrain_profile_helper
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase50_terrain_profile_helper.py)
        add_test(NAME dfu_phase51_render_graph_analyzer
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase51_render_graph_analyzer.py)
        add_test(NAME dfu_phase51_capture_helper
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase51_capture_helper.py)
        add_test(NAME dfu_phase52_render_target_analyzer
            COMMAND ${DFU_PYTHON3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_phase52_render_target_analyzer.py)
    endif()
endif()
add_test(NAME dfu_double_start_select_exit_gesture
    COMMAND test-dfu-exit-gesture)
add_test(NAME dfu_input_contract COMMAND test-dfu-input-contract)
add_test(NAME dfu_automated_input_schedule COMMAND test-dfu-automated-input)
add_test(NAME dfu_sdl_identity_contract COMMAND test-dfu-sdl-identity)
add_test(NAME dfu_automated_input_lifecycle_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_automated_input_source.sh")
add_test(NAME dfu_phase5_controller_play_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase5_controller_play_source.sh")
add_test(NAME dfu_phase6_title_to_gameplay_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase6_title_to_gameplay_source.sh")
add_test(NAME dfu_phase7_character_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase7_character_source.sh")
add_test(NAME dfu_phase8_character_world_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase8_character_world_source.sh")
add_test(NAME dfu_phase9_manual_race_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase9_manual_race_source.sh")
add_test(NAME dfu_phase10_confirm_race_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase10_confirm_race_source.sh")
add_test(NAME dfu_phase11_duplicate_b_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase11_duplicate_b_source.sh")
add_test(NAME dfu_phase12_user_session_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase12_user_session_source.sh")
add_test(NAME dfu_phase12_manual_settings_retention
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase12_manual_settings_retention.sh")
add_test(NAME dfu_phase13_physical_a_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase13_physical_a_source.sh")
add_test(NAME dfu_phase13_stop_no_relaunch_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase13_stop_no_relaunch_source.sh")
add_test(NAME dfu_phase14_race_hittest_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase14_race_hittest_source.sh")
add_test(NAME dfu_phase19_black_observer_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase19_black_observer_source.sh")
add_test(NAME dfu_phase20_manual_harness_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase20_manual_harness_source.sh")
add_test(NAME dfu_phase21_startup_observer_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase21_startup_observer_source.sh")
add_test(NAME dfu_phase22_autonomous_play_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase22_autonomous_play_source.sh")
add_test(NAME dfu_phase24_vidplayer_capture_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase24_vidplayer_capture_source.sh")
add_test(NAME dfu_phase25_full_manual_session_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase25_full_manual_session_source.sh")
add_test(NAME dfu_phase25_full_manual_postflight
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase25_full_manual_postflight.sh")
add_test(NAME dfu_phase26_go_super_mapping_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26_go_super_mapping_source.sh")
add_test(NAME dfu_phase26i_unity_axis_contract
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26i_unity_axis_contract.sh")
add_test(NAME dfu_phase26j_keybinds
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26j_keybinds.sh")
add_test(NAME dfu_phase26m_dpad_observer
    COMMAND test-dfu-phase26m-dpad-observer)
add_test(NAME dfu_phase26m_dpad_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26m_dpad_observer_source.sh")
add_test(NAME dfu_phase26n_dpad_correction
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26n_dpad_correction.sh")
add_test(NAME dfu_phase26o_managed_bindings
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26o_managed_bindings.sh")
add_test(NAME dfu_phase26p_keybinds_migration
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26p_keybinds_migration.sh")
add_test(NAME dfu_phase26r_keybinds_delivery
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase26r_keybinds_delivery.sh"
            "$<TARGET_FILE:dfu-keybinds-install>")
add_test(NAME dfu_phase4d_harness_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase4d_harness_source.sh")
add_test(NAME dfu_phase4d_cursor_observation
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase4d_cursor_observation.sh")
add_test(NAME dfu_phase4d_cursor_analyzer
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase4d_cursor_analyzer.sh")
add_test(NAME dfu_phase4d_capture_export
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase4d_capture_export.sh")
add_test(NAME dfu_uinput_permission_preflight
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_uinput_permission_preflight.sh")
add_test(NAME dfu_owner_input_ptrace_probe_source
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_owner_input_ptrace_probe_source.sh")
add_test(NAME dfu_owner_input_probe_thread_state
    COMMAND test-dfu-owner-input-probe-state)
add_test(NAME dfu_owner_input_step_contract
    COMMAND test-dfu-owner-input-step)
add_test(NAME dfu_phase4d_transaction_safety
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_phase4d_transaction_safety.sh")
add_test(NAME dfu_visual_cursor_contract COMMAND test-dfu-visual-cursor)
add_test(NAME dfu_present_queue_contract COMMAND test-dfu-present-queue)
add_test(NAME dfu_osk_model_contract COMMAND test-dfu-osk)
add_test(NAME dfu_osk_console_owner_contract COMMAND test-dfu-osk-console)
add_test(NAME dfu_ui_activation_contract COMMAND test-dfu-ui-activation)
add_test(NAME dfu_ui_snap_geometry_contract COMMAND test-dfu-ui-snap)
add_test(NAME dfu_ui_snap_managed_contract COMMAND test-dfu-ui-snap-managed)
add_test(NAME dfu_ui_snap_owner_hook_profiles_api
         COMMAND test-dfu-ui-snap-managed --profiles)
add_test(NAME dfu_ui_snap_hook_profiles
         COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_ui_snap_hook_profiles.sh")
add_test(NAME dfu_ui_snap_hook_profile_ownership
         COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_ui_snap_hook_profile_ownership.sh")
add_test(NAME dfu_ui_snap_candidate_b_lifecycle
         COMMAND test-dfu-ui-snap-candidate-b)
add_test(NAME dfu_ui_snap_candidate_c_lifecycle
         COMMAND test-dfu-ui-snap-candidate-c)
add_test(NAME dfu_ui_snap_phase46_messagebox_modal
         COMMAND test-dfu-ui-snap-phase46-messagebox)
add_test(NAME dfu_jni_choreographer_dispatch COMMAND test-dfu-choreographer)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_jni_choreographer_contract
             COMMAND test-dfu-choreographer-contract)
    add_test(NAME dfu_jni_choreographer_stress
             COMMAND test-dfu-choreographer-stress)
    add_test(NAME dfu_jni_choreographer_receipt_boundaries
             COMMAND test-dfu-choreographer-receipt)
    add_test(NAME dfu_jni_choreographer_lifecycle COMMAND test-dfu-choreographer-lifecycle)
    set_tests_properties(dfu_jni_choreographer_lifecycle PROPERTIES TIMEOUT 90)
    set_tests_properties(dfu_jni_choreographer_stress PROPERTIES TIMEOUT 120)
    set_tests_properties(dfu_jni_choreographer_receipt_boundaries PROPERTIES TIMEOUT 30)
    add_test(NAME dfu_thread_priority_jni_contract
             COMMAND test-dfu-priority)
endif()
add_test(NAME dfu_audio_fmod_audiotrack_bridge COMMAND test-dfu-audio)
add_test(NAME dfu_diagnostics COMMAND test-dfu-diagnostics)
add_test(NAME dfu_diagnostic_io_safety COMMAND test-dfu-diagnostic-io)
set_tests_properties(dfu_diagnostic_io_safety PROPERTIES TIMEOUT 30)
if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test-dfu-perf-output-safety tests/test_dfu_perf_output_safety.c)
    target_include_directories(test-dfu-perf-output-safety PRIVATE src)
    target_compile_options(test-dfu-perf-output-safety PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test-dfu-perf-output-safety PRIVATE dfu_perf_observatory dfu_frame_loop)
target_link_options(test-dfu-perf-output-safety PRIVATE -Wl,--wrap=fdopen,--wrap=fclose,--wrap=atexit)
    add_test(NAME dfu_perf_output_safety COMMAND test-dfu-perf-output-safety)
    set_tests_properties(dfu_perf_output_safety PROPERTIES TIMEOUT 60)
endif()
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_phase052_ptrace_signal_attribution
        COMMAND bash
                "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase052_ptrace_signal_attribution.sh"
                "$<TARGET_FILE:dfu-ptrace-supervisor>")
    add_test(NAME dfu_ptrace_supervisor_parent_death
        COMMAND bash
                "${CMAKE_SOURCE_DIR}/tests/test_dfu_ptrace_supervisor_parent_death.sh"
                "$<TARGET_FILE:dfu-ptrace-supervisor>")
    set_tests_properties(dfu_ptrace_supervisor_parent_death PROPERTIES TIMEOUT 60)
endif()
add_test(NAME dfu_stage_supervisor_contract
    COMMAND bash "${CMAKE_SOURCE_DIR}/scripts/run_dfu_stage_ladder.sh"
            --self-test)
add_test(NAME dfu_stage_provider_shim_contract
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_provider_shim.sh")
add_test(NAME dfu_portable_development_addressables
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_portable_development_addressables.sh")
add_test(NAME dfu_safe_pointer_preflight
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_safe_pointer_preflight.sh")
add_test(NAME dfu_visual_cursor_preflight
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_visual_cursor_preflight.sh")
if(TARGET dfu_provider_probe_fixture)
    add_test(NAME dfu_provider_probe_contract
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_provider_probe.sh"
                "$<TARGET_FILE:dfu-provider-probe>"
                "$<TARGET_FILE:dfu_provider_probe_fixture>")
endif()

if(NOT CMAKE_CROSSCOMPILING)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(DFU_SDL2 QUIET IMPORTED_TARGET sdl2)
        pkg_check_modules(DFU_EGL QUIET IMPORTED_TARGET egl)
        pkg_check_modules(DFU_GLES2 QUIET IMPORTED_TARGET glesv2)
    endif()
    if(TARGET PkgConfig::DFU_SDL2 AND TARGET PkgConfig::DFU_EGL AND
       TARGET PkgConfig::DFU_GLES2)
        add_executable(dfu-graphics-link-probe src/dfu_graphics_probe.c)
        target_link_libraries(dfu-graphics-link-probe PRIVATE
            PkgConfig::DFU_SDL2 PkgConfig::DFU_EGL PkgConfig::DFU_GLES2)
        target_compile_options(dfu-graphics-link-probe PRIVATE -Wall -Wextra)
        target_link_options(dfu-graphics-link-probe PRIVATE
            -pie -Wl,-z,relro,-z,now,-z,noexecstack)
        add_test(NAME dfu_graphics_link_probe COMMAND dfu-graphics-link-probe)
    endif()
endif()

# Exact Phase 116 owner-binary hooks; no guest execution.
add_test(NAME dfu_phase116_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase116_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>")
set_tests_properties(dfu_phase116_exact_family_qualification PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 180)

# Historical exact-owner release requirements. Missing private artifacts fail
# these tests; registration must not disappear merely because Bee changed.
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_historical_family_29_exact_owner
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261020_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_historical_family_30_exact_owner
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_historical_family_30.sh"
            "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_historical_family_36_exact_owner
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_r36s_far_tier_activation_snapshot_diagnostic_release_20261021_112912_546_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_historical_family_45_exact_owner
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_runtime_v2_array_runtime_activation_optimization_manager_diagnostic_release_20261025_083057_783_family.sh"
            "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:dfu-native-loader>")
    add_test(NAME dfu_historical_family_48_exact_owner
        COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_historical_family_48.sh"
            "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:dfu-native-loader>")
    set_tests_properties(dfu_historical_family_29_exact_owner
        dfu_historical_family_30_exact_owner dfu_historical_family_36_exact_owner
        dfu_historical_family_45_exact_owner dfu_historical_family_48_exact_owner
        PROPERTIES TIMEOUT 180)
    if(DFU_PYTHON3_EXECUTABLE)
        add_test(NAME dfu_owner_method_evidence_contract
            COMMAND "${DFU_PYTHON3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_dfu_owner_method_evidence.py")
        set_tests_properties(dfu_owner_method_evidence_contract PROPERTIES TIMEOUT 90)
    endif()
endif()

# Phase 119 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase119_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase119_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>")
set_tests_properties(dfu_phase119_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 121 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase121_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase121_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>")
set_tests_properties(dfu_phase121_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 123 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase123_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase123_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>")
set_tests_properties(dfu_phase123_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 124 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase124_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase124_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>"
        "$<TARGET_FILE:test-dfu-phase124-owner-elf>")
set_tests_properties(dfu_phase124_exact_family_qualification PROPERTIES TIMEOUT 180)

add_executable(test-dfu-phase124-owner-elf tests/test_dfu_phase124_owner_elf.c)
target_include_directories(test-dfu-phase124-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase124-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase124-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
target_link_options(test-dfu-phase124-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Phase 126 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase126_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase126_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>"
        "$<TARGET_FILE:test-dfu-phase126-owner-elf>")
set_tests_properties(dfu_phase126_exact_family_qualification PROPERTIES TIMEOUT 180)

add_executable(test-dfu-phase126-owner-elf tests/test_dfu_phase126_owner_elf.c)
target_include_directories(test-dfu-phase126-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase126-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase126-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
target_link_options(test-dfu-phase126-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Phase 128 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase128_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase128_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>"
        "$<TARGET_FILE:test-dfu-phase128-owner-elf>")
set_tests_properties(dfu_phase128_exact_family_qualification PROPERTIES TIMEOUT 180)

add_executable(test-dfu-phase128-owner-elf tests/test_dfu_phase128_owner_elf.c)
target_include_directories(test-dfu-phase128-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase128-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase128-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
target_link_options(test-dfu-phase128-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Phase 130 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase130_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase130_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>"
        "$<TARGET_FILE:test-dfu-phase130-owner-elf>")
set_tests_properties(dfu_phase130_exact_family_qualification PROPERTIES TIMEOUT 180)

add_executable(test-dfu-phase130-owner-elf tests/test_dfu_phase130_owner_elf.c)
target_include_directories(test-dfu-phase130-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase130-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase130-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
target_link_options(test-dfu-phase130-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Phase 131 exact-owner qualification; Android guest execution is forbidden.
add_test(NAME dfu_phase131_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase131_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>"
        "$<TARGET_FILE:test-dfu-phase131-owner-elf>")
set_tests_properties(dfu_phase131_exact_family_qualification PROPERTIES TIMEOUT 180)

add_executable(test-dfu-phase131-owner-elf tests/test_dfu_phase131_owner_elf.c)
target_include_directories(test-dfu-phase131-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase131-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase131-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader dfu_build_family nxloader)
target_link_options(test-dfu-phase131-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)

# Phase 137 bounded native timing; host execution contains no guest code.
add_executable(test-dfu-frame-trace tests/test_dfu_frame_trace.c)
if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test-dfu-trace-lifecycle tests/test_dfu_trace_lifecycle.c)
    target_link_libraries(test-dfu-trace-lifecycle PRIVATE dfu_frame_loop pthread)
    target_compile_options(test-dfu-trace-lifecycle PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME dfu_trace_lifecycle_safety COMMAND test-dfu-trace-lifecycle)
    set_tests_properties(dfu_trace_lifecycle_safety PROPERTIES TIMEOUT 60)
    add_test(NAME dfu_trace_analysis_integrity COMMAND python3
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_trace_analysis.py")
    set_tests_properties(dfu_trace_analysis_integrity PROPERTIES TIMEOUT 30)
endif()
target_link_libraries(test-dfu-frame-trace PRIVATE dfu_frame_loop pthread)
target_compile_options(test-dfu-frame-trace PRIVATE -Wall -Wextra -Werror -UNDEBUG)
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_frame_trace COMMAND python3
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_frame_trace.py"
        "$<TARGET_FILE:test-dfu-frame-trace>")
    set_tests_properties(dfu_frame_trace PROPERTIES TIMEOUT 30)
endif()
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME dfu_perf_memory_only COMMAND python3
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_perf_memory_only.py"
        "$<TARGET_FILE:test-dfu-perf-observatory>")
endif()

# Phase 137 exact family 61: static owner contract, never guest execution.
add_executable(test-dfu-phase137-owner-elf tests/test_dfu_phase137_owner_elf.c)
target_include_directories(test-dfu-phase137-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase137-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase137-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase137-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase137_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase137_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase137-owner-elf>")
set_tests_properties(dfu_phase137_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 143 exact family 62 (dormant memory counters): static owner contract, never guest execution.
add_executable(test-dfu-phase143-owner-elf tests/test_dfu_phase143_owner_elf.c)
target_include_directories(test-dfu-phase143-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase143-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase143-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase143-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase143_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase143_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase143-owner-elf>")
set_tests_properties(dfu_phase143_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 144 exact family 63 (dormant memory snapshots): static owner contract, never guest execution.
add_executable(test-dfu-phase144-owner-elf tests/test_dfu_phase144_owner_elf.c)
target_include_directories(test-dfu-phase144-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase144-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase144-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase144-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase144_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase144_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase144-owner-elf>")
set_tests_properties(dfu_phase144_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 145 exact family 64 (dormant stale-reader release fix): static owner contract, never guest execution.
add_executable(test-dfu-phase145-owner-elf tests/test_dfu_phase145_owner_elf.c)
target_include_directories(test-dfu-phase145-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase145-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase145-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase145-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase145_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase145_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase145-owner-elf>")
set_tests_properties(dfu_phase145_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 146 exact family 65 (dormant Arena2 storage-policy experiment): static owner contract, never guest execution.
add_executable(test-dfu-phase146-owner-elf tests/test_dfu_phase146_owner_elf.c)
target_include_directories(test-dfu-phase146-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase146-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase146-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase146-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase146_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase146_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase146-owner-elf>")
set_tests_properties(dfu_phase146_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 147 exact family 66 (dormant 16-bit texture-memory experiment): static owner contract, never guest execution.
add_executable(test-dfu-phase147-owner-elf tests/test_dfu_phase147_owner_elf.c)
target_include_directories(test-dfu-phase147-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase147-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase147-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase147-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase147_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase147_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase147-owner-elf>")
set_tests_properties(dfu_phase147_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 148 exact family 67 (dormant external-cache ASTC probe): static owner contract, never guest execution.
add_executable(test-dfu-phase148-owner-elf tests/test_dfu_phase148_owner_elf.c)
target_include_directories(test-dfu-phase148-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase148-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase148-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase148-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase148_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase148_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase148-owner-elf>")
set_tests_properties(dfu_phase148_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 148b exact family 68 (ASTC probe alphaIndex/miss-diagnostic rebuild): static owner contract, never guest execution.
add_executable(test-dfu-phase148b-owner-elf tests/test_dfu_phase148b_owner_elf.c)
target_include_directories(test-dfu-phase148b-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase148b-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase148b-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase148b-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase148b_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase148b_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase148b-owner-elf>")
set_tests_properties(dfu_phase148b_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150 exact family 69 (on-device ASTC texture job): static owner contract, never guest execution.
add_executable(test-dfu-phase150-owner-elf tests/test_dfu_phase150_owner_elf.c)
target_include_directories(test-dfu-phase150-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150-owner-elf>")
set_tests_properties(dfu_phase150_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150b exact family 70 (in-process native ASTC plugin build): static owner contract, never guest execution.
add_executable(test-dfu-phase150b-owner-elf tests/test_dfu_phase150b_owner_elf.c)
target_include_directories(test-dfu-phase150b-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150b-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150b-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150b-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150b_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150b_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150b-owner-elf>")
set_tests_properties(dfu_phase150b_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150c exact family 71 (texture UI, dependency and prepare-all build): static owner contract.
add_executable(test-dfu-phase150c-owner-elf tests/test_dfu_phase150c_owner_elf.c)
target_include_directories(test-dfu-phase150c-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150c-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150c-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150c-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150c_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150c_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150c-owner-elf>")
set_tests_properties(dfu_phase150c_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150d exact family 72 (temperate city scope build): static owner contract.
add_executable(test-dfu-phase150d-owner-elf tests/test_dfu_phase150d_owner_elf.c)
target_include_directories(test-dfu-phase150d-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150d-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150d-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150d-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150d_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150d_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150d-owner-elf>")
set_tests_properties(dfu_phase150d_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150e exact family 73 (complete texture UI, dedup and resumable city build): static owner contract.
add_executable(test-dfu-phase150e-owner-elf tests/test_dfu_phase150e_owner_elf.c)
target_include_directories(test-dfu-phase150e-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150e-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150e-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150e-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150e_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150e_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150e-owner-elf>")
set_tests_properties(dfu_phase150e_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150f exact family 74 (ASTC toggle, preset/block selectors, reordered root menu): static owner contract.
add_executable(test-dfu-phase150f-owner-elf tests/test_dfu_phase150f_owner_elf.c)
target_include_directories(test-dfu-phase150f-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150f-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150f-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150f-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150f_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150f_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150f-owner-elf>")
set_tests_properties(dfu_phase150f_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150g exact family 75 (Optimization Manager rework, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150g-owner-elf tests/test_dfu_phase150g_owner_elf.c)
target_include_directories(test-dfu-phase150g-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150g-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150g-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150g-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150g_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150g_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150g-owner-elf>")
set_tests_properties(dfu_phase150g_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150h exact family 76 (menu cleanup and lead state, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150h-owner-elf tests/test_dfu_phase150h_owner_elf.c)
target_include_directories(test-dfu-phase150h-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150h-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150h-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150h-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150h_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150h_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150h-owner-elf>")
set_tests_properties(dfu_phase150h_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150i exact family 77 (root prepare-all and variant gates, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150i-owner-elf tests/test_dfu_phase150i_owner_elf.c)
target_include_directories(test-dfu-phase150i-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150i-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150i-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150i-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150i_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150i_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150i-owner-elf>")
set_tests_properties(dfu_phase150i_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150j exact family 78 (back-row restore, preset persistence, marquee, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150j-owner-elf tests/test_dfu_phase150j_owner_elf.c)
target_include_directories(test-dfu-phase150j-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150j-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150j-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150j-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150j_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150j_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150j-owner-elf>")
set_tests_properties(dfu_phase150j_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150k exact family 79 (full FAR stage and transaction result, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150k-owner-elf tests/test_dfu_phase150k_owner_elf.c)
target_include_directories(test-dfu-phase150k-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150k-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150k-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150k-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150k_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150k_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150k-owner-elf>")
set_tests_properties(dfu_phase150k_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150l exact family 80 (FAR pipeline token retained, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150l-owner-elf tests/test_dfu_phase150l_owner_elf.c)
target_include_directories(test-dfu-phase150l-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150l-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150l-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150l-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150l_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150l_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150l-owner-elf>")
set_tests_properties(dfu_phase150l_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150m exact family 81 (FAR checkpoint binds to source Array, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150m-owner-elf tests/test_dfu_phase150m_owner_elf.c)
target_include_directories(test-dfu-phase150m-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150m-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150m-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150m-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150m_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150m_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150m-owner-elf>")
set_tests_properties(dfu_phase150m_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150n exact family 82 (FAR coordinator continues across RMBs, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150n-owner-elf tests/test_dfu_phase150n_owner_elf.c)
target_include_directories(test-dfu-phase150n-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150n-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150n-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150n-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150n_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150n_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150n-owner-elf>")
set_tests_properties(dfu_phase150n_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150o exact family 83 (cancelled result and counters, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150o-owner-elf tests/test_dfu_phase150o_owner_elf.c)
target_include_directories(test-dfu-phase150o-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150o-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150o-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150o-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150o_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150o_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150o-owner-elf>")
set_tests_properties(dfu_phase150o_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150p exact family 84 (FAR start distance and parent-row restore, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150p-owner-elf tests/test_dfu_phase150p_owner_elf.c)
target_include_directories(test-dfu-phase150p-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150p-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150p-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150p-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150p_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150p_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150p-owner-elf>")
set_tests_properties(dfu_phase150p_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150q exact family 85 (block-wide no-renderer fast path, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150q-owner-elf tests/test_dfu_phase150q_owner_elf.c)
target_include_directories(test-dfu-phase150q-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150q-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150q-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150q-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150q_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150q_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150q-owner-elf>")
set_tests_properties(dfu_phase150q_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150r exact family 86 (cancelled result and 10 ms cook slice, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150r-owner-elf tests/test_dfu_phase150r_owner_elf.c)
target_include_directories(test-dfu-phase150r-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150r-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150r-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150r-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150r_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150r_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150r-owner-elf>")
set_tests_properties(dfu_phase150r_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150s exact family 87 (condition material and texture identity cache, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150s-owner-elf tests/test_dfu_phase150s_owner_elf.c)
target_include_directories(test-dfu-phase150s-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150s-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150s-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150s-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150s_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150s_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150s-owner-elf>")
set_tests_properties(dfu_phase150s_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150t exact family 88 (SetClimate split diagnostics, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150t-owner-elf tests/test_dfu_phase150t_owner_elf.c)
target_include_directories(test-dfu-phase150t-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150t-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150t-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150t-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150t_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150t_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150t-owner-elf>")
set_tests_properties(dfu_phase150t_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150u exact family 89 (cook validates explicit climate materials, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150u-owner-elf tests/test_dfu_phase150u_owner_elf.c)
target_include_directories(test-dfu-phase150u-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150u-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150u-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150u-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150u_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150u_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150u-owner-elf>")
set_tests_properties(dfu_phase150u_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150v exact family 90 (material identity rejection diagnostics, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150v-owner-elf tests/test_dfu_phase150v_owner_elf.c)
target_include_directories(test-dfu-phase150v-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150v-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150v-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150v-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150v_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150v_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150v-owner-elf>")
set_tests_properties(dfu_phase150v_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150w exact family 91 (explicit climate fields before validation, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150w-owner-elf tests/test_dfu_phase150w_owner_elf.c)
target_include_directories(test-dfu-phase150w-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150w-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150w-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150w-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150w_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150w_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150w-owner-elf>")
set_tests_properties(dfu_phase150w_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150x exact family 92 (condition climate passed to validation, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150x-owner-elf tests/test_dfu_phase150x_owner_elf.c)
target_include_directories(test-dfu-phase150x-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150x-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150x-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150x-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150x_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150x_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150x-owner-elf>")
set_tests_properties(dfu_phase150x_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150y exact family 93 (live material name and climate diagnostics, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150y-owner-elf tests/test_dfu_phase150y_owner_elf.c)
target_include_directories(test-dfu-phase150y-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150y-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150y-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150y-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150y_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150y_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150y-owner-elf>")
set_tests_properties(dfu_phase150y_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 150z exact family 94 (tiny-source classification and failure reporting, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase150z-owner-elf tests/test_dfu_phase150z_owner_elf.c)
target_include_directories(test-dfu-phase150z-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase150z-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase150z-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase150z-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase150z_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase150z_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase150z-owner-elf>")
set_tests_properties(dfu_phase150z_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160a exact family 95 (FAR string-pool memory reduction, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160a-owner-elf tests/test_dfu_phase160a_owner_elf.c)
target_include_directories(test-dfu-phase160a-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160a-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160a-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160a-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160a_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160a_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160a-owner-elf>")
set_tests_properties(dfu_phase160a_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160b exact family 96 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160b-owner-elf tests/test_dfu_phase160b_owner_elf.c)
target_include_directories(test-dfu-phase160b-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160b-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160b-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160b-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160b_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160b_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160b-owner-elf>")
set_tests_properties(dfu_phase160b_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160c exact family 97 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160c-owner-elf tests/test_dfu_phase160c_owner_elf.c)
target_include_directories(test-dfu-phase160c-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160c-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160c-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160c-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160c_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160c_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160c-owner-elf>")
set_tests_properties(dfu_phase160c_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160d exact family 98 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160d-owner-elf tests/test_dfu_phase160d_owner_elf.c)
target_include_directories(test-dfu-phase160d-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160d-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160d-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160d-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160d_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160d_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160d-owner-elf>")
set_tests_properties(dfu_phase160d_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160e exact family 99 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160e-owner-elf tests/test_dfu_phase160e_owner_elf.c)
target_include_directories(test-dfu-phase160e-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160e-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160e-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160e-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160e_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160e_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160e-owner-elf>")
set_tests_properties(dfu_phase160e_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160f exact family 100 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160f-owner-elf tests/test_dfu_phase160f_owner_elf.c)
target_include_directories(test-dfu-phase160f-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160f-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160f-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160f-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160f_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160f_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160f-owner-elf>")
set_tests_properties(dfu_phase160f_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160g exact family 101 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160g-owner-elf tests/test_dfu_phase160g_owner_elf.c)
target_include_directories(test-dfu-phase160g-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160g-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160g-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160g-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160g_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160g_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160g-owner-elf>")
set_tests_properties(dfu_phase160g_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160h exact family 102 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160h-owner-elf tests/test_dfu_phase160h_owner_elf.c)
target_include_directories(test-dfu-phase160h-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160h-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160h-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160h-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160h_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160h_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160h-owner-elf>")
set_tests_properties(dfu_phase160h_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160i exact family 103 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160i-owner-elf tests/test_dfu_phase160i_owner_elf.c)
target_include_directories(test-dfu-phase160i-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160i-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160i-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160i-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160i_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160i_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160i-owner-elf>")
set_tests_properties(dfu_phase160i_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160j exact family 104 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160j-owner-elf tests/test_dfu_phase160j_owner_elf.c)
target_include_directories(test-dfu-phase160j-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160j-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160j-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160j-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160j_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160j_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160j-owner-elf>")
set_tests_properties(dfu_phase160j_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160k exact family 105 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160k-owner-elf tests/test_dfu_phase160k_owner_elf.c)
target_include_directories(test-dfu-phase160k-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160k-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160k-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160k-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160k_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160k_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160k-owner-elf>")
set_tests_properties(dfu_phase160k_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160l exact family 106 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160l-owner-elf tests/test_dfu_phase160l_owner_elf.c)
target_include_directories(test-dfu-phase160l-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160l-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160l-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160l-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160l_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160l_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160l-owner-elf>")
set_tests_properties(dfu_phase160l_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160m exact family 107 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160m-owner-elf tests/test_dfu_phase160m_owner_elf.c)
target_include_directories(test-dfu-phase160m-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160m-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160m-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160m-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160m_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160m_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160m-owner-elf>")
set_tests_properties(dfu_phase160m_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160n exact family 108 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160n-owner-elf tests/test_dfu_phase160n_owner_elf.c)
target_include_directories(test-dfu-phase160n-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160n-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160n-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160n-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160n_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160n_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160n-owner-elf>")
set_tests_properties(dfu_phase160n_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160o exact family 109 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160o-owner-elf tests/test_dfu_phase160o_owner_elf.c)
target_include_directories(test-dfu-phase160o-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160o-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160o-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160o-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160o_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160o_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160o-owner-elf>")
set_tests_properties(dfu_phase160o_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160p exact family 110 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160p-owner-elf tests/test_dfu_phase160p_owner_elf.c)
target_include_directories(test-dfu-phase160p-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160p-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160p-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160p-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160p_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160p_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160p-owner-elf>")
set_tests_properties(dfu_phase160p_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160q exact family 111 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160q-owner-elf tests/test_dfu_phase160q_owner_elf.c)
target_include_directories(test-dfu-phase160q-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160q-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160q-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160q-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160q_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160q_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160q-owner-elf>")
set_tests_properties(dfu_phase160q_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160r exact family 112 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160r-owner-elf tests/test_dfu_phase160r_owner_elf.c)
target_include_directories(test-dfu-phase160r-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160r-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160r-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160r-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160r_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160r_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160r-owner-elf>")
set_tests_properties(dfu_phase160r_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160s exact family 113 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160s-owner-elf tests/test_dfu_phase160s_owner_elf.c)
target_include_directories(test-dfu-phase160s-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160s-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160s-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160s-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160s_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160s_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160s-owner-elf>")
set_tests_properties(dfu_phase160s_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160t exact family 114 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160t-owner-elf tests/test_dfu_phase160t_owner_elf.c)
target_include_directories(test-dfu-phase160t-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160t-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160t-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160t-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160t_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160t_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160t-owner-elf>")
set_tests_properties(dfu_phase160t_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160u exact family 115 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160u-owner-elf tests/test_dfu_phase160u_owner_elf.c)
target_include_directories(test-dfu-phase160u-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160u-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160u-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160u-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160u_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160u_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160u-owner-elf>")
set_tests_properties(dfu_phase160u_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160v exact family 116 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160v-owner-elf tests/test_dfu_phase160v_owner_elf.c)
target_include_directories(test-dfu-phase160v-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160v-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160v-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160v-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160v_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160v_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160v-owner-elf>")
set_tests_properties(dfu_phase160v_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160w exact family 117 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160w-owner-elf tests/test_dfu_phase160w_owner_elf.c)
target_include_directories(test-dfu-phase160w-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160w-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160w-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160w-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160w_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160w_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160w-owner-elf>")
set_tests_properties(dfu_phase160w_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160x exact family 118 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160x-owner-elf tests/test_dfu_phase160x_owner_elf.c)
target_include_directories(test-dfu-phase160x-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160x-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160x-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160x-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160x_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160x_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160x-owner-elf>")
set_tests_properties(dfu_phase160x_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160y exact family 119 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160y-owner-elf tests/test_dfu_phase160y_owner_elf.c)
target_include_directories(test-dfu-phase160y-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160y-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160y-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160y-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160y_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160y_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160y-owner-elf>")
set_tests_properties(dfu_phase160y_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 160z exact family 120 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase160z-owner-elf tests/test_dfu_phase160z_owner_elf.c)
target_include_directories(test-dfu-phase160z-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase160z-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase160z-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase160z-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase160z_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase160z_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase160z-owner-elf>")
set_tests_properties(dfu_phase160z_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161a exact family 121 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161a-owner-elf tests/test_dfu_phase161a_owner_elf.c)
target_include_directories(test-dfu-phase161a-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161a-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161a-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161a-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161a_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161a_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161a-owner-elf>")
set_tests_properties(dfu_phase161a_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161b exact family 122 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161b-owner-elf tests/test_dfu_phase161b_owner_elf.c)
target_include_directories(test-dfu-phase161b-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161b-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161b-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161b-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161b_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161b_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161b-owner-elf>")
set_tests_properties(dfu_phase161b_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161c exact family 123 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161c-owner-elf tests/test_dfu_phase161c_owner_elf.c)
target_include_directories(test-dfu-phase161c-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161c-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161c-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161c-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161c_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161c_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161c-owner-elf>")
set_tests_properties(dfu_phase161c_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161d exact family 124 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161d-owner-elf tests/test_dfu_phase161d_owner_elf.c)
target_include_directories(test-dfu-phase161d-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161d-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161d-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161d-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161d_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161d_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161d-owner-elf>")
set_tests_properties(dfu_phase161d_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161x exact family 125 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161x-owner-elf tests/test_dfu_phase161x_owner_elf.c)
target_include_directories(test-dfu-phase161x-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161x-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161x-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161x-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161x_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161x_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161x-owner-elf>")
set_tests_properties(dfu_phase161x_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161z exact family 126 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161z-owner-elf tests/test_dfu_phase161z_owner_elf.c)
target_include_directories(test-dfu-phase161z-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161z-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161z-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161z-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161z_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161z_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161z-owner-elf>")
set_tests_properties(dfu_phase161z_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161aa exact family 127 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161aa-owner-elf tests/test_dfu_phase161aa_owner_elf.c)
target_include_directories(test-dfu-phase161aa-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161aa-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161aa-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161aa-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161aa_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161aa_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161aa-owner-elf>")
set_tests_properties(dfu_phase161aa_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ac exact family 128 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ac-owner-elf tests/test_dfu_phase161ac_owner_elf.c)
target_include_directories(test-dfu-phase161ac-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ac-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ac-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ac-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ac_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ac_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ac-owner-elf>")
set_tests_properties(dfu_phase161ac_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ad exact family 129 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ad-owner-elf tests/test_dfu_phase161ad_owner_elf.c)
target_include_directories(test-dfu-phase161ad-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ad-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ad-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ad-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ad_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ad_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ad-owner-elf>")
set_tests_properties(dfu_phase161ad_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ae exact family 130 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ae-owner-elf tests/test_dfu_phase161ae_owner_elf.c)
target_include_directories(test-dfu-phase161ae-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ae-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ae-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ae-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ae_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ae_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ae-owner-elf>")
set_tests_properties(dfu_phase161ae_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161af exact family 131 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161af-owner-elf tests/test_dfu_phase161af_owner_elf.c)
target_include_directories(test-dfu-phase161af-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161af-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161af-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161af-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161af_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161af_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161af-owner-elf>")
set_tests_properties(dfu_phase161af_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ag exact family 132 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ag-owner-elf tests/test_dfu_phase161ag_owner_elf.c)
target_include_directories(test-dfu-phase161ag-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ag-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ag-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ag-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ag_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ag_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ag-owner-elf>")
set_tests_properties(dfu_phase161ag_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ah exact family 133 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ah-owner-elf tests/test_dfu_phase161ah_owner_elf.c)
target_include_directories(test-dfu-phase161ah-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ah-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ah-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ah-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ah_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ah_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ah-owner-elf>")
set_tests_properties(dfu_phase161ah_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ai exact family 134 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ai-owner-elf tests/test_dfu_phase161ai_owner_elf.c)
target_include_directories(test-dfu-phase161ai-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ai-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ai-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ai-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ai_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ai_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ai-owner-elf>")
set_tests_properties(dfu_phase161ai_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ak exact family 135 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ak-owner-elf tests/test_dfu_phase161ak_owner_elf.c)
target_include_directories(test-dfu-phase161ak-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ak-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ak-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ak-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ak_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ak_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ak-owner-elf>")
set_tests_properties(dfu_phase161ak_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161al exact family 136 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161al-owner-elf tests/test_dfu_phase161al_owner_elf.c)
target_include_directories(test-dfu-phase161al-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161al-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161al-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161al-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161al_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161al_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161al-owner-elf>")
set_tests_properties(dfu_phase161al_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161am exact family 137 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161am-owner-elf tests/test_dfu_phase161am_owner_elf.c)
target_include_directories(test-dfu-phase161am-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161am-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161am-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161am-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161am_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161am_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161am-owner-elf>")
set_tests_properties(dfu_phase161am_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161an exact family 138 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161an-owner-elf tests/test_dfu_phase161an_owner_elf.c)
target_include_directories(test-dfu-phase161an-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161an-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161an-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161an-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161an_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161an_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161an-owner-elf>")
set_tests_properties(dfu_phase161an_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ao exact family 139 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ao-owner-elf tests/test_dfu_phase161ao_owner_elf.c)
target_include_directories(test-dfu-phase161ao-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ao-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ao-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ao-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ao_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ao_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ao-owner-elf>")
set_tests_properties(dfu_phase161ao_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ap exact family 140 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ap-owner-elf tests/test_dfu_phase161ap_owner_elf.c)
target_include_directories(test-dfu-phase161ap-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ap-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ap-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ap-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ap_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ap_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ap-owner-elf>")
set_tests_properties(dfu_phase161ap_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161aq exact family 141 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161aq-owner-elf tests/test_dfu_phase161aq_owner_elf.c)
target_include_directories(test-dfu-phase161aq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161aq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161aq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161aq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161aq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161aq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161aq-owner-elf>")
set_tests_properties(dfu_phase161aq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ar exact family 142 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ar-owner-elf tests/test_dfu_phase161ar_owner_elf.c)
target_include_directories(test-dfu-phase161ar-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ar-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ar-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ar-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ar_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ar_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ar-owner-elf>")
set_tests_properties(dfu_phase161ar_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161at exact family 143 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161at-owner-elf tests/test_dfu_phase161at_owner_elf.c)
target_include_directories(test-dfu-phase161at-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161at-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161at-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161at-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161at_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161at_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161at-owner-elf>")
set_tests_properties(dfu_phase161at_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161au exact family 144 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161au-owner-elf tests/test_dfu_phase161au_owner_elf.c)
target_include_directories(test-dfu-phase161au-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161au-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161au-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161au-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161au_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161au_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161au-owner-elf>")
set_tests_properties(dfu_phase161au_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161av exact family 145 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161av-owner-elf tests/test_dfu_phase161av_owner_elf.c)
target_include_directories(test-dfu-phase161av-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161av-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161av-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161av-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161av_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161av_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161av-owner-elf>")
set_tests_properties(dfu_phase161av_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161aw exact family 146 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161aw-owner-elf tests/test_dfu_phase161aw_owner_elf.c)
target_include_directories(test-dfu-phase161aw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161aw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161aw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161aw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161aw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161aw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161aw-owner-elf>")
set_tests_properties(dfu_phase161aw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ax exact family 147 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ax-owner-elf tests/test_dfu_phase161ax_owner_elf.c)
target_include_directories(test-dfu-phase161ax-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ax-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ax-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ax-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ax_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ax_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ax-owner-elf>")
set_tests_properties(dfu_phase161ax_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ay exact family 148 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ay-owner-elf tests/test_dfu_phase161ay_owner_elf.c)
target_include_directories(test-dfu-phase161ay-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ay-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ay-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ay-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ay_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ay_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ay-owner-elf>")
set_tests_properties(dfu_phase161ay_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161az exact family 149 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161az-owner-elf tests/test_dfu_phase161az_owner_elf.c)
target_include_directories(test-dfu-phase161az-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161az-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161az-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161az-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161az_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161az_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161az-owner-elf>")
set_tests_properties(dfu_phase161az_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ba exact family 150 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ba-owner-elf tests/test_dfu_phase161ba_owner_elf.c)
target_include_directories(test-dfu-phase161ba-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ba-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ba-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ba-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ba_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ba_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ba-owner-elf>")
set_tests_properties(dfu_phase161ba_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bb exact family 151 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bb-owner-elf tests/test_dfu_phase161bb_owner_elf.c)
target_include_directories(test-dfu-phase161bb-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bb-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bb-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bb-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bb_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bb_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bb-owner-elf>")
set_tests_properties(dfu_phase161bb_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bc exact family 152 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bc-owner-elf tests/test_dfu_phase161bc_owner_elf.c)
target_include_directories(test-dfu-phase161bc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bc-owner-elf>")
set_tests_properties(dfu_phase161bc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bd exact family 153 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bd-owner-elf tests/test_dfu_phase161bd_owner_elf.c)
target_include_directories(test-dfu-phase161bd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bd-owner-elf>")
set_tests_properties(dfu_phase161bd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161be exact family 154 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161be-owner-elf tests/test_dfu_phase161be_owner_elf.c)
target_include_directories(test-dfu-phase161be-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161be-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161be-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161be-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161be_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161be_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161be-owner-elf>")
set_tests_properties(dfu_phase161be_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bf exact family 155 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bf-owner-elf tests/test_dfu_phase161bf_owner_elf.c)
target_include_directories(test-dfu-phase161bf-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bf-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bf-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bf-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bf_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bf_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bf-owner-elf>")
set_tests_properties(dfu_phase161bf_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bg exact family 156 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bg-owner-elf tests/test_dfu_phase161bg_owner_elf.c)
target_include_directories(test-dfu-phase161bg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bg-owner-elf>")
set_tests_properties(dfu_phase161bg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bh exact family 157 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bh-owner-elf tests/test_dfu_phase161bh_owner_elf.c)
target_include_directories(test-dfu-phase161bh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bh-owner-elf>")
set_tests_properties(dfu_phase161bh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bi exact family 158 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bi-owner-elf tests/test_dfu_phase161bi_owner_elf.c)
target_include_directories(test-dfu-phase161bi-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bi-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bi-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bi-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bi_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bi_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bi-owner-elf>")
set_tests_properties(dfu_phase161bi_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bj exact family 159 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bj-owner-elf tests/test_dfu_phase161bj_owner_elf.c)
target_include_directories(test-dfu-phase161bj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bj-owner-elf>")
set_tests_properties(dfu_phase161bj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bk exact family 160 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bk-owner-elf tests/test_dfu_phase161bk_owner_elf.c)
target_include_directories(test-dfu-phase161bk-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bk-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bk-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bk-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bk_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bk_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bk-owner-elf>")
set_tests_properties(dfu_phase161bk_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bl exact family 161 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bl-owner-elf tests/test_dfu_phase161bl_owner_elf.c)
target_include_directories(test-dfu-phase161bl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bl-owner-elf>")
set_tests_properties(dfu_phase161bl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bm exact family 162 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bm-owner-elf tests/test_dfu_phase161bm_owner_elf.c)
target_include_directories(test-dfu-phase161bm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bm-owner-elf>")
set_tests_properties(dfu_phase161bm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bn exact family 163 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bn-owner-elf tests/test_dfu_phase161bn_owner_elf.c)
target_include_directories(test-dfu-phase161bn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bn-owner-elf>")
set_tests_properties(dfu_phase161bn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bo exact family 165 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bo-owner-elf tests/test_dfu_phase161bo_owner_elf.c)
target_include_directories(test-dfu-phase161bo-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bo-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bo-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bo-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bo_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bo_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bo-owner-elf>")
set_tests_properties(dfu_phase161bo_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bp exact family 166 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bp-owner-elf tests/test_dfu_phase161bp_owner_elf.c)
target_include_directories(test-dfu-phase161bp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bp-owner-elf>")
set_tests_properties(dfu_phase161bp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bq exact family 168 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bq-owner-elf tests/test_dfu_phase161bq_owner_elf.c)
target_include_directories(test-dfu-phase161bq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bq-owner-elf>")
set_tests_properties(dfu_phase161bq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161br exact family 169 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161br-owner-elf tests/test_dfu_phase161br_owner_elf.c)
target_include_directories(test-dfu-phase161br-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161br-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161br-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161br-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161br_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161br_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161br-owner-elf>")
set_tests_properties(dfu_phase161br_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bs exact family 171 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bs-owner-elf tests/test_dfu_phase161bs_owner_elf.c)
target_include_directories(test-dfu-phase161bs-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bs-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bs-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bs-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bs_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bs_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bs-owner-elf>")
set_tests_properties(dfu_phase161bs_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bt exact family 172 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bt-owner-elf tests/test_dfu_phase161bt_owner_elf.c)
target_include_directories(test-dfu-phase161bt-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bt-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bt-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bt-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bt_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bt_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bt-owner-elf>")
set_tests_properties(dfu_phase161bt_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bu exact family 173 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bu-owner-elf tests/test_dfu_phase161bu_owner_elf.c)
target_include_directories(test-dfu-phase161bu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bu-owner-elf>")
set_tests_properties(dfu_phase161bu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bv exact family 174 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bv-owner-elf tests/test_dfu_phase161bv_owner_elf.c)
target_include_directories(test-dfu-phase161bv-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bv-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bv-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bv-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bv_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bv_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bv-owner-elf>")
set_tests_properties(dfu_phase161bv_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bw exact family 175 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bw-owner-elf tests/test_dfu_phase161bw_owner_elf.c)
target_include_directories(test-dfu-phase161bw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bw-owner-elf>")
set_tests_properties(dfu_phase161bw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bx exact family 176 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bx-owner-elf tests/test_dfu_phase161bx_owner_elf.c)
target_include_directories(test-dfu-phase161bx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bx-owner-elf>")
set_tests_properties(dfu_phase161bx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161by exact family 177 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161by-owner-elf tests/test_dfu_phase161by_owner_elf.c)
target_include_directories(test-dfu-phase161by-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161by-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161by-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161by-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161by_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161by_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161by-owner-elf>")
set_tests_properties(dfu_phase161by_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161bz exact family 178 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161bz-owner-elf tests/test_dfu_phase161bz_owner_elf.c)
target_include_directories(test-dfu-phase161bz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161bz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161bz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161bz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161bz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161bz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161bz-owner-elf>")
set_tests_properties(dfu_phase161bz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ca exact family 179 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ca-owner-elf tests/test_dfu_phase161ca_owner_elf.c)
target_include_directories(test-dfu-phase161ca-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ca-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ca-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ca-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ca_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ca_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ca-owner-elf>")
set_tests_properties(dfu_phase161ca_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cb exact family 180 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cb-owner-elf tests/test_dfu_phase161cb_owner_elf.c)
target_include_directories(test-dfu-phase161cb-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cb-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cb-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cb-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cb_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cb_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cb-owner-elf>")
set_tests_properties(dfu_phase161cb_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cc exact family 181 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cc-owner-elf tests/test_dfu_phase161cc_owner_elf.c)
target_include_directories(test-dfu-phase161cc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cc-owner-elf>")
set_tests_properties(dfu_phase161cc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cd exact family 182 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cd-owner-elf tests/test_dfu_phase161cd_owner_elf.c)
target_include_directories(test-dfu-phase161cd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cd-owner-elf>")
set_tests_properties(dfu_phase161cd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ce exact family 183 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ce-owner-elf tests/test_dfu_phase161ce_owner_elf.c)
target_include_directories(test-dfu-phase161ce-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ce-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ce-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ce-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ce_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ce_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ce-owner-elf>")
set_tests_properties(dfu_phase161ce_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cf exact family 184 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cf-owner-elf tests/test_dfu_phase161cf_owner_elf.c)
target_include_directories(test-dfu-phase161cf-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cf-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cf-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cf-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cf_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cf_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cf-owner-elf>")
set_tests_properties(dfu_phase161cf_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cg exact family 185 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cg-owner-elf tests/test_dfu_phase161cg_owner_elf.c)
target_include_directories(test-dfu-phase161cg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cg-owner-elf>")
set_tests_properties(dfu_phase161cg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ch exact family 186 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ch-owner-elf tests/test_dfu_phase161ch_owner_elf.c)
target_include_directories(test-dfu-phase161ch-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ch-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ch-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ch-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ch_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ch_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ch-owner-elf>")
set_tests_properties(dfu_phase161ch_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ci exact family 187 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ci-owner-elf tests/test_dfu_phase161ci_owner_elf.c)
target_include_directories(test-dfu-phase161ci-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ci-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ci-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ci-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ci_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ci_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ci-owner-elf>")
set_tests_properties(dfu_phase161ci_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cj exact family 188 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cj-owner-elf tests/test_dfu_phase161cj_owner_elf.c)
target_include_directories(test-dfu-phase161cj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cj-owner-elf>")
set_tests_properties(dfu_phase161cj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ck exact family 189 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ck-owner-elf tests/test_dfu_phase161ck_owner_elf.c)
target_include_directories(test-dfu-phase161ck-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ck-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ck-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ck-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ck_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ck_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ck-owner-elf>")
set_tests_properties(dfu_phase161ck_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cl exact family 190 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cl-owner-elf tests/test_dfu_phase161cl_owner_elf.c)
target_include_directories(test-dfu-phase161cl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cl-owner-elf>")
set_tests_properties(dfu_phase161cl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cm exact family 191 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cm-owner-elf tests/test_dfu_phase161cm_owner_elf.c)
target_include_directories(test-dfu-phase161cm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cm-owner-elf>")
set_tests_properties(dfu_phase161cm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cn exact family 192 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cn-owner-elf tests/test_dfu_phase161cn_owner_elf.c)
target_include_directories(test-dfu-phase161cn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cn-owner-elf>")
set_tests_properties(dfu_phase161cn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161co exact family 193 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161co-owner-elf tests/test_dfu_phase161co_owner_elf.c)
target_include_directories(test-dfu-phase161co-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161co-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161co-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161co-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161co_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161co_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161co-owner-elf>")
set_tests_properties(dfu_phase161co_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cp exact family 194 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cp-owner-elf tests/test_dfu_phase161cp_owner_elf.c)
target_include_directories(test-dfu-phase161cp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cp-owner-elf>")
set_tests_properties(dfu_phase161cp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cq exact family 195 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cq-owner-elf tests/test_dfu_phase161cq_owner_elf.c)
target_include_directories(test-dfu-phase161cq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cq-owner-elf>")
set_tests_properties(dfu_phase161cq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cr exact family 196 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cr-owner-elf tests/test_dfu_phase161cr_owner_elf.c)
target_include_directories(test-dfu-phase161cr-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cr-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cr-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cr-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cr_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cr_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cr-owner-elf>")
set_tests_properties(dfu_phase161cr_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cs exact family 197 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cs-owner-elf tests/test_dfu_phase161cs_owner_elf.c)
target_include_directories(test-dfu-phase161cs-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cs-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cs-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cs-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cs_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cs_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cs-owner-elf>")
set_tests_properties(dfu_phase161cs_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ct exact family 199 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ct-owner-elf tests/test_dfu_phase161ct_owner_elf.c)
target_include_directories(test-dfu-phase161ct-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ct-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ct-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ct-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ct_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ct_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ct-owner-elf>")
set_tests_properties(dfu_phase161ct_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cu exact family 200 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cu-owner-elf tests/test_dfu_phase161cu_owner_elf.c)
target_include_directories(test-dfu-phase161cu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cu-owner-elf>")
set_tests_properties(dfu_phase161cu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cw exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cw-owner-elf tests/test_dfu_phase161cw_owner_elf.c)
target_include_directories(test-dfu-phase161cw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cw-owner-elf>")
set_tests_properties(dfu_phase161cw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cx exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cx-owner-elf tests/test_dfu_phase161cx_owner_elf.c)
target_include_directories(test-dfu-phase161cx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cx-owner-elf>")
set_tests_properties(dfu_phase161cx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cy exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cy-owner-elf tests/test_dfu_phase161cy_owner_elf.c)
target_include_directories(test-dfu-phase161cy-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cy-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cy-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cy-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cy_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cy_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cy-owner-elf>")
set_tests_properties(dfu_phase161cy_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cz exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161cz-owner-elf tests/test_dfu_phase161cz_owner_elf.c)
target_include_directories(test-dfu-phase161cz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161cz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161cz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161cz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161cz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161cz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161cz-owner-elf>")
set_tests_properties(dfu_phase161cz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161da exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161da-owner-elf tests/test_dfu_phase161da_owner_elf.c)
target_include_directories(test-dfu-phase161da-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161da-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161da-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161da-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161da_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161da_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161da-owner-elf>")
set_tests_properties(dfu_phase161da_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161db exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161db-owner-elf tests/test_dfu_phase161db_owner_elf.c)
target_include_directories(test-dfu-phase161db-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161db-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161db-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161db-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161db_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161db_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161db-owner-elf>")
set_tests_properties(dfu_phase161db_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dc exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dc-owner-elf tests/test_dfu_phase161dc_owner_elf.c)
target_include_directories(test-dfu-phase161dc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dc-owner-elf>")
set_tests_properties(dfu_phase161dc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dd exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dd-owner-elf tests/test_dfu_phase161dd_owner_elf.c)
target_include_directories(test-dfu-phase161dd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dd-owner-elf>")
set_tests_properties(dfu_phase161dd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161de exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161de-owner-elf tests/test_dfu_phase161de_owner_elf.c)
target_include_directories(test-dfu-phase161de-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161de-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161de-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161de-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161de_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161de_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161de-owner-elf>")
set_tests_properties(dfu_phase161de_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161df exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161df-owner-elf tests/test_dfu_phase161df_owner_elf.c)
target_include_directories(test-dfu-phase161df-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161df-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161df-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161df-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161df_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161df_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161df-owner-elf>")
set_tests_properties(dfu_phase161df_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dg exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dg-owner-elf tests/test_dfu_phase161dg_owner_elf.c)
target_include_directories(test-dfu-phase161dg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dg-owner-elf>")
set_tests_properties(dfu_phase161dg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dh exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dh-owner-elf tests/test_dfu_phase161dh_owner_elf.c)
target_include_directories(test-dfu-phase161dh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dh-owner-elf>")
set_tests_properties(dfu_phase161dh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161di exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161di-owner-elf tests/test_dfu_phase161di_owner_elf.c)
target_include_directories(test-dfu-phase161di-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161di-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161di-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161di-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161di_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161di_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161di-owner-elf>")
set_tests_properties(dfu_phase161di_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dj exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dj-owner-elf tests/test_dfu_phase161dj_owner_elf.c)
target_include_directories(test-dfu-phase161dj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dj-owner-elf>")
set_tests_properties(dfu_phase161dj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dk exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dk-owner-elf tests/test_dfu_phase161dk_owner_elf.c)
target_include_directories(test-dfu-phase161dk-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dk-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dk-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dk-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dk_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dk_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dk-owner-elf>")
set_tests_properties(dfu_phase161dk_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dl exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dl-owner-elf tests/test_dfu_phase161dl_owner_elf.c)
target_include_directories(test-dfu-phase161dl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dl-owner-elf>")
set_tests_properties(dfu_phase161dl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dm exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dm-owner-elf tests/test_dfu_phase161dm_owner_elf.c)
target_include_directories(test-dfu-phase161dm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dm-owner-elf>")
set_tests_properties(dfu_phase161dm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dn exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dn-owner-elf tests/test_dfu_phase161dn_owner_elf.c)
target_include_directories(test-dfu-phase161dn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dn-owner-elf>")
set_tests_properties(dfu_phase161dn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161do exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161do-owner-elf tests/test_dfu_phase161do_owner_elf.c)
target_include_directories(test-dfu-phase161do-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161do-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161do-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161do-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161do_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161do_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161do-owner-elf>")
set_tests_properties(dfu_phase161do_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dp exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dp-owner-elf tests/test_dfu_phase161dp_owner_elf.c)
target_include_directories(test-dfu-phase161dp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dp-owner-elf>")
set_tests_properties(dfu_phase161dp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dq exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dq-owner-elf tests/test_dfu_phase161dq_owner_elf.c)
target_include_directories(test-dfu-phase161dq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dq-owner-elf>")
set_tests_properties(dfu_phase161dq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dr exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dr-owner-elf tests/test_dfu_phase161dr_owner_elf.c)
target_include_directories(test-dfu-phase161dr-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dr-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dr-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dr-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dr_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dr_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dr-owner-elf>")
set_tests_properties(dfu_phase161dr_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ds exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ds-owner-elf tests/test_dfu_phase161ds_owner_elf.c)
target_include_directories(test-dfu-phase161ds-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ds-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ds-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ds-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ds_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ds_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ds-owner-elf>")
set_tests_properties(dfu_phase161ds_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dt exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dt-owner-elf tests/test_dfu_phase161dt_owner_elf.c)
target_include_directories(test-dfu-phase161dt-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dt-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dt-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dt-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dt_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dt_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dt-owner-elf>")
set_tests_properties(dfu_phase161dt_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161du exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161du-owner-elf tests/test_dfu_phase161du_owner_elf.c)
target_include_directories(test-dfu-phase161du-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161du-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161du-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161du-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161du_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161du_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161du-owner-elf>")
set_tests_properties(dfu_phase161du_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dv exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dv-owner-elf tests/test_dfu_phase161dv_owner_elf.c)
target_include_directories(test-dfu-phase161dv-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dv-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dv-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dv-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dv_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dv_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dv-owner-elf>")
set_tests_properties(dfu_phase161dv_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dw exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dw-owner-elf tests/test_dfu_phase161dw_owner_elf.c)
target_include_directories(test-dfu-phase161dw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dw-owner-elf>")
set_tests_properties(dfu_phase161dw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dx exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dx-owner-elf tests/test_dfu_phase161dx_owner_elf.c)
target_include_directories(test-dfu-phase161dx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dx-owner-elf>")
set_tests_properties(dfu_phase161dx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dy exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dy-owner-elf tests/test_dfu_phase161dy_owner_elf.c)
target_include_directories(test-dfu-phase161dy-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dy-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dy-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dy-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dy_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dy_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dy-owner-elf>")
set_tests_properties(dfu_phase161dy_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161dz exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161dz-owner-elf tests/test_dfu_phase161dz_owner_elf.c)
target_include_directories(test-dfu-phase161dz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161dz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161dz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161dz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161dz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161dz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161dz-owner-elf>")
set_tests_properties(dfu_phase161dz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e1 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e1-owner-elf tests/test_dfu_phase161e1_owner_elf.c)
target_include_directories(test-dfu-phase161e1-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e1-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e1-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e1-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e1_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e1_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e1-owner-elf>")
set_tests_properties(dfu_phase161e1_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e2 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e2-owner-elf tests/test_dfu_phase161e2_owner_elf.c)
target_include_directories(test-dfu-phase161e2-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e2-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e2-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e2-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e2_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e2_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e2-owner-elf>")
set_tests_properties(dfu_phase161e2_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e3 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e3-owner-elf tests/test_dfu_phase161e3_owner_elf.c)
target_include_directories(test-dfu-phase161e3-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e3-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e3-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e3-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e3_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e3_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e3-owner-elf>")
set_tests_properties(dfu_phase161e3_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e4 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e4-owner-elf tests/test_dfu_phase161e4_owner_elf.c)
target_include_directories(test-dfu-phase161e4-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e4-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e4-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e4-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e4_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e4_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e4-owner-elf>")
set_tests_properties(dfu_phase161e4_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e5 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e5-owner-elf tests/test_dfu_phase161e5_owner_elf.c)
target_include_directories(test-dfu-phase161e5-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e5-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e5-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e5-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e5_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e5_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e5-owner-elf>")
set_tests_properties(dfu_phase161e5_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e6 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e6-owner-elf tests/test_dfu_phase161e6_owner_elf.c)
target_include_directories(test-dfu-phase161e6-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e6-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e6-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e6-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e6_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e6_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e6-owner-elf>")
set_tests_properties(dfu_phase161e6_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e7 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e7-owner-elf tests/test_dfu_phase161e7_owner_elf.c)
target_include_directories(test-dfu-phase161e7-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e7-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e7-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e7-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e7_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e7_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e7-owner-elf>")
set_tests_properties(dfu_phase161e7_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e8 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e8-owner-elf tests/test_dfu_phase161e8_owner_elf.c)
target_include_directories(test-dfu-phase161e8-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e8-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e8-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e8-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e8_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e8_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e8-owner-elf>")
set_tests_properties(dfu_phase161e8_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161e9 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e9-owner-elf tests/test_dfu_phase161e9_owner_elf.c)
target_include_directories(test-dfu-phase161e9-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e9-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e9-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e9-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e9_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e9_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e9-owner-elf>")
set_tests_properties(dfu_phase161e9_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ea exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ea-owner-elf tests/test_dfu_phase161ea_owner_elf.c)
target_include_directories(test-dfu-phase161ea-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ea-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ea-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ea-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ea_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ea_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ea-owner-elf>")
set_tests_properties(dfu_phase161ea_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ec exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ec-owner-elf tests/test_dfu_phase161ec_owner_elf.c)
target_include_directories(test-dfu-phase161ec-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ec-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ec-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ec-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ec_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ec_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ec-owner-elf>")
set_tests_properties(dfu_phase161ec_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ed exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ed-owner-elf tests/test_dfu_phase161ed_owner_elf.c)
target_include_directories(test-dfu-phase161ed-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ed-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ed-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ed-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ed_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ed_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ed-owner-elf>")
set_tests_properties(dfu_phase161ed_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ee exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ee-owner-elf tests/test_dfu_phase161ee_owner_elf.c)
target_include_directories(test-dfu-phase161ee-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ee-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ee-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ee-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ee_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ee_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ee-owner-elf>")
set_tests_properties(dfu_phase161ee_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ef exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ef-owner-elf tests/test_dfu_phase161ef_owner_elf.c)
target_include_directories(test-dfu-phase161ef-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ef-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ef-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ef-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ef_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ef_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ef-owner-elf>")
set_tests_properties(dfu_phase161ef_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161eg exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161eg-owner-elf tests/test_dfu_phase161eg_owner_elf.c)
target_include_directories(test-dfu-phase161eg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161eg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161eg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161eg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161eg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161eg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161eg-owner-elf>")
set_tests_properties(dfu_phase161eg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161eh exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161eh-owner-elf tests/test_dfu_phase161eh_owner_elf.c)
target_include_directories(test-dfu-phase161eh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161eh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161eh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161eh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161eh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161eh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161eh-owner-elf>")
set_tests_properties(dfu_phase161eh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ei exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ei-owner-elf tests/test_dfu_phase161ei_owner_elf.c)
target_include_directories(test-dfu-phase161ei-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ei-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ei-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ei-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ei_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ei_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ei-owner-elf>")
set_tests_properties(dfu_phase161ei_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ej exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ej-owner-elf tests/test_dfu_phase161ej_owner_elf.c)
target_include_directories(test-dfu-phase161ej-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ej-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ej-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ej-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ej_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ej_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ej-owner-elf>")
set_tests_properties(dfu_phase161ej_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ek exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ek-owner-elf tests/test_dfu_phase161ek_owner_elf.c)
target_include_directories(test-dfu-phase161ek-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ek-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ek-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ek-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ek_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ek_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ek-owner-elf>")
set_tests_properties(dfu_phase161ek_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161en exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161en-owner-elf tests/test_dfu_phase161en_owner_elf.c)
target_include_directories(test-dfu-phase161en-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161en-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161en-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161en-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161en_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161en_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161en-owner-elf>")
set_tests_properties(dfu_phase161en_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ep exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ep-owner-elf tests/test_dfu_phase161ep_owner_elf.c)
target_include_directories(test-dfu-phase161ep-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ep-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ep-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ep-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ep_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ep_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ep-owner-elf>")
set_tests_properties(dfu_phase161ep_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161eq exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161eq-owner-elf tests/test_dfu_phase161eq_owner_elf.c)
target_include_directories(test-dfu-phase161eq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161eq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161eq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161eq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161eq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161eq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161eq-owner-elf>")
set_tests_properties(dfu_phase161eq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161er exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161er-owner-elf tests/test_dfu_phase161er_owner_elf.c)
target_include_directories(test-dfu-phase161er-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161er-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161er-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161er-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161er_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161er_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161er-owner-elf>")
set_tests_properties(dfu_phase161er_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161es exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161es-owner-elf tests/test_dfu_phase161es_owner_elf.c)
target_include_directories(test-dfu-phase161es-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161es-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161es-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161es-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161es_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161es_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161es-owner-elf>")
set_tests_properties(dfu_phase161es_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161et exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161et-owner-elf tests/test_dfu_phase161et_owner_elf.c)
target_include_directories(test-dfu-phase161et-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161et-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161et-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161et-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161et_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161et_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161et-owner-elf>")
set_tests_properties(dfu_phase161et_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161eu exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161eu-owner-elf tests/test_dfu_phase161eu_owner_elf.c)
target_include_directories(test-dfu-phase161eu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161eu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161eu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161eu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161eu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161eu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161eu-owner-elf>")
set_tests_properties(dfu_phase161eu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ev exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ev-owner-elf tests/test_dfu_phase161ev_owner_elf.c)
target_include_directories(test-dfu-phase161ev-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ev-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ev-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ev-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ev_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ev_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ev-owner-elf>")
set_tests_properties(dfu_phase161ev_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ew exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ew-owner-elf tests/test_dfu_phase161ew_owner_elf.c)
target_include_directories(test-dfu-phase161ew-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ew-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ew-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ew-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ew_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ew_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ew-owner-elf>")
set_tests_properties(dfu_phase161ew_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ex exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ex-owner-elf tests/test_dfu_phase161ex_owner_elf.c)
target_include_directories(test-dfu-phase161ex-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ex-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ex-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ex-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ex_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ex_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ex-owner-elf>")
set_tests_properties(dfu_phase161ex_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ey exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ey-owner-elf tests/test_dfu_phase161ey_owner_elf.c)
target_include_directories(test-dfu-phase161ey-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ey-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ey-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ey-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ey_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ey_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ey-owner-elf>")
set_tests_properties(dfu_phase161ey_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ez exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ez-owner-elf tests/test_dfu_phase161ez_owner_elf.c)
target_include_directories(test-dfu-phase161ez-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ez-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ez-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ez-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ez_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ez_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ez-owner-elf>")
set_tests_properties(dfu_phase161ez_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fa exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fa-owner-elf tests/test_dfu_phase161fa_owner_elf.c)
target_include_directories(test-dfu-phase161fa-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fa-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fa-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fa-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fa_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fa_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fa-owner-elf>")
set_tests_properties(dfu_phase161fa_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fb exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fb-owner-elf tests/test_dfu_phase161fb_owner_elf.c)
target_include_directories(test-dfu-phase161fb-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fb-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fb-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fb-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fb_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fb_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fb-owner-elf>")
set_tests_properties(dfu_phase161fb_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fc exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fc-owner-elf tests/test_dfu_phase161fc_owner_elf.c)
target_include_directories(test-dfu-phase161fc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fc-owner-elf>")
set_tests_properties(dfu_phase161fc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fd exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fd-owner-elf tests/test_dfu_phase161fd_owner_elf.c)
target_include_directories(test-dfu-phase161fd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fd-owner-elf>")
set_tests_properties(dfu_phase161fd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fe exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fe-owner-elf tests/test_dfu_phase161fe_owner_elf.c)
target_include_directories(test-dfu-phase161fe-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fe-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fe-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fe-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fe_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fe_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fe-owner-elf>")
set_tests_properties(dfu_phase161fe_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ff exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ff-owner-elf tests/test_dfu_phase161ff_owner_elf.c)
target_include_directories(test-dfu-phase161ff-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ff-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ff-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ff-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ff_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ff_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ff-owner-elf>")
set_tests_properties(dfu_phase161ff_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fh exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fh-owner-elf tests/test_dfu_phase161fh_owner_elf.c)
target_include_directories(test-dfu-phase161fh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fh-owner-elf>")
set_tests_properties(dfu_phase161fh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fi exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fi-owner-elf tests/test_dfu_phase161fi_owner_elf.c)
target_include_directories(test-dfu-phase161fi-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fi-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fi-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fi-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fi_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fi_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fi-owner-elf>")
set_tests_properties(dfu_phase161fi_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fj exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fj-owner-elf tests/test_dfu_phase161fj_owner_elf.c)
target_include_directories(test-dfu-phase161fj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fj-owner-elf>")
set_tests_properties(dfu_phase161fj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fk exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fk-owner-elf tests/test_dfu_phase161fk_owner_elf.c)
target_include_directories(test-dfu-phase161fk-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fk-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fk-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fk-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fk_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fk_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fk-owner-elf>")
set_tests_properties(dfu_phase161fk_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fl exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fl-owner-elf tests/test_dfu_phase161fl_owner_elf.c)
target_include_directories(test-dfu-phase161fl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fl-owner-elf>")
set_tests_properties(dfu_phase161fl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fm exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fm-owner-elf tests/test_dfu_phase161fm_owner_elf.c)
target_include_directories(test-dfu-phase161fm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fm-owner-elf>")
set_tests_properties(dfu_phase161fm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fn exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fn-owner-elf tests/test_dfu_phase161fn_owner_elf.c)
target_include_directories(test-dfu-phase161fn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fn-owner-elf>")
set_tests_properties(dfu_phase161fn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fo exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fo-owner-elf tests/test_dfu_phase161fo_owner_elf.c)
target_include_directories(test-dfu-phase161fo-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fo-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fo-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fo-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fo_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fo_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fo-owner-elf>")
set_tests_properties(dfu_phase161fo_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fp exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fp-owner-elf tests/test_dfu_phase161fp_owner_elf.c)
target_include_directories(test-dfu-phase161fp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fp-owner-elf>")
set_tests_properties(dfu_phase161fp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fq exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fq-owner-elf tests/test_dfu_phase161fq_owner_elf.c)
target_include_directories(test-dfu-phase161fq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fq-owner-elf>")
set_tests_properties(dfu_phase161fq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fr exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fr-owner-elf tests/test_dfu_phase161fr_owner_elf.c)
target_include_directories(test-dfu-phase161fr-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fr-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fr-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fr-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fr_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fr_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fr-owner-elf>")
set_tests_properties(dfu_phase161fr_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fs exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fs-owner-elf tests/test_dfu_phase161fs_owner_elf.c)
target_include_directories(test-dfu-phase161fs-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fs-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fs-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fs-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fs_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fs_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fs-owner-elf>")
set_tests_properties(dfu_phase161fs_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ft exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161ft-owner-elf tests/test_dfu_phase161ft_owner_elf.c)
target_include_directories(test-dfu-phase161ft-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ft-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ft-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ft-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ft_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ft_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ft-owner-elf>")
set_tests_properties(dfu_phase161ft_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fu exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fu-owner-elf tests/test_dfu_phase161fu_owner_elf.c)
target_include_directories(test-dfu-phase161fu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fu-owner-elf>")
set_tests_properties(dfu_phase161fu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fv exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fv-owner-elf tests/test_dfu_phase161fv_owner_elf.c)
target_include_directories(test-dfu-phase161fv-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fv-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fv-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fv-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fv_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fv_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fv-owner-elf>")
set_tests_properties(dfu_phase161fv_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fw exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fw-owner-elf tests/test_dfu_phase161fw_owner_elf.c)
target_include_directories(test-dfu-phase161fw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fw-owner-elf>")
set_tests_properties(dfu_phase161fw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fx exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fx-owner-elf tests/test_dfu_phase161fx_owner_elf.c)
target_include_directories(test-dfu-phase161fx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fx-owner-elf>")
set_tests_properties(dfu_phase161fx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fy exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fy-owner-elf tests/test_dfu_phase161fy_owner_elf.c)
target_include_directories(test-dfu-phase161fy-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fy-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fy-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fy-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fy_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fy_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fy-owner-elf>")
set_tests_properties(dfu_phase161fy_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161fz exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161fz-owner-elf tests/test_dfu_phase161fz_owner_elf.c)
target_include_directories(test-dfu-phase161fz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161fz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161fz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161fz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161fz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161fz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161fz-owner-elf>")
set_tests_properties(dfu_phase161fz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g1 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161g1-owner-elf tests/test_dfu_phase161g1_owner_elf.c)
target_include_directories(test-dfu-phase161g1-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g1-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g1-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g1-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g1_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g1_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g1-owner-elf>")
set_tests_properties(dfu_phase161g1_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g2 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161g2-owner-elf tests/test_dfu_phase161g2_owner_elf.c)
target_include_directories(test-dfu-phase161g2-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g2-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g2-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g2-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g2_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g2_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g2-owner-elf>")
set_tests_properties(dfu_phase161g2_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g3 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161g3-owner-elf tests/test_dfu_phase161g3_owner_elf.c)
target_include_directories(test-dfu-phase161g3-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g3-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g3-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g3-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g3_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g3_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g3-owner-elf>")
set_tests_properties(dfu_phase161g3_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g4 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161g4-owner-elf tests/test_dfu_phase161g4_owner_elf.c)
target_include_directories(test-dfu-phase161g4-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g4-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g4-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g4-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g4_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g4_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g4-owner-elf>")
set_tests_properties(dfu_phase161g4_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g7 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161g7-owner-elf tests/test_dfu_phase161g7_owner_elf.c)
target_include_directories(test-dfu-phase161g7-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g7-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g7-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g7-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g7_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g7_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g7-owner-elf>")
set_tests_properties(dfu_phase161g7_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161g8 exact family 298: static owner contract for UI224_20261118_154306_949.
add_executable(test-dfu-phase161g8-owner-elf tests/test_dfu_phase161g8_owner_elf.c)
target_include_directories(test-dfu-phase161g8-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161g8-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161g8-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161g8-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161g8_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161g8_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161g8-owner-elf>")
set_tests_properties(dfu_phase161g8_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ga exact family 300: static owner contract for UI226_20261118_174558_429.
add_executable(test-dfu-phase161ga-owner-elf tests/test_dfu_phase161ga_owner_elf.c)
target_include_directories(test-dfu-phase161ga-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ga-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ga-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ga-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ga_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ga_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ga-owner-elf>")
set_tests_properties(dfu_phase161ga_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gb exact family 301: static owner contract for UI227_20261118_183825_278.
add_executable(test-dfu-phase161gb-owner-elf tests/test_dfu_phase161gb_owner_elf.c)
target_include_directories(test-dfu-phase161gb-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gb-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gb-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gb-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gb_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gb_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gb-owner-elf>")
set_tests_properties(dfu_phase161gb_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gc exact family 302: static owner contract for UI228_20261118_192553_122.
add_executable(test-dfu-phase161gc-owner-elf tests/test_dfu_phase161gc_owner_elf.c)
target_include_directories(test-dfu-phase161gc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gc-owner-elf>")
set_tests_properties(dfu_phase161gc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gd exact family 303: static owner contract for UI229_20261118_204543_725.
add_executable(test-dfu-phase161gd-owner-elf tests/test_dfu_phase161gd_owner_elf.c)
target_include_directories(test-dfu-phase161gd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gd-owner-elf>")
set_tests_properties(dfu_phase161gd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ge exact family 304: static owner contract for UI230_20261118_211112_104.
add_executable(test-dfu-phase161ge-owner-elf tests/test_dfu_phase161ge_owner_elf.c)
target_include_directories(test-dfu-phase161ge-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ge-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ge-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ge-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ge_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ge_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ge-owner-elf>")
set_tests_properties(dfu_phase161ge_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gf exact family 305: static owner contract for UI230_20261118_211112_104.
add_executable(test-dfu-phase161gf-owner-elf tests/test_dfu_phase161gf_owner_elf.c)
target_include_directories(test-dfu-phase161gf-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gf-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gf-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gf-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gf_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gf_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gf-owner-elf>")
set_tests_properties(dfu_phase161gf_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gg exact family 306: static owner contract for UI230_20261118_211112_104.
add_executable(test-dfu-phase161gg-owner-elf tests/test_dfu_phase161gg_owner_elf.c)
target_include_directories(test-dfu-phase161gg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gg-owner-elf>")
set_tests_properties(dfu_phase161gg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gh exact family 307: static owner contract for UI230_20261118_211112_104.
add_executable(test-dfu-phase161gh-owner-elf tests/test_dfu_phase161gh_owner_elf.c)
target_include_directories(test-dfu-phase161gh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gh-owner-elf>")
set_tests_properties(dfu_phase161gh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gj exact family 309: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gj-owner-elf tests/test_dfu_phase161gj_owner_elf.c)
target_include_directories(test-dfu-phase161gj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gj-owner-elf>")
set_tests_properties(dfu_phase161gj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gl exact family 311: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gl-owner-elf tests/test_dfu_phase161gl_owner_elf.c)
target_include_directories(test-dfu-phase161gl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gl-owner-elf>")
set_tests_properties(dfu_phase161gl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gm exact family 312: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gm-owner-elf tests/test_dfu_phase161gm_owner_elf.c)
target_include_directories(test-dfu-phase161gm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gm-owner-elf>")
set_tests_properties(dfu_phase161gm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gn exact family 313: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gn-owner-elf tests/test_dfu_phase161gn_owner_elf.c)
target_include_directories(test-dfu-phase161gn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gn-owner-elf>")
set_tests_properties(dfu_phase161gn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161go exact family 314: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161go-owner-elf tests/test_dfu_phase161go_owner_elf.c)
target_include_directories(test-dfu-phase161go-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161go-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161go-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161go-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161go_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161go_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161go-owner-elf>")
set_tests_properties(dfu_phase161go_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gp exact family 315: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gp-owner-elf tests/test_dfu_phase161gp_owner_elf.c)
target_include_directories(test-dfu-phase161gp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gp-owner-elf>")
set_tests_properties(dfu_phase161gp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gq exact family 316: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gq-owner-elf tests/test_dfu_phase161gq_owner_elf.c)
target_include_directories(test-dfu-phase161gq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gq-owner-elf>")
set_tests_properties(dfu_phase161gq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gr exact family 317: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gr-owner-elf tests/test_dfu_phase161gr_owner_elf.c)
target_include_directories(test-dfu-phase161gr-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gr-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gr-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gr-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gr_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gr_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gr-owner-elf>")
set_tests_properties(dfu_phase161gr_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gs exact family 318: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gs-owner-elf tests/test_dfu_phase161gs_owner_elf.c)
target_include_directories(test-dfu-phase161gs-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gs-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gs-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gs-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gs_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gs_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gs-owner-elf>")
set_tests_properties(dfu_phase161gs_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gt exact family 319: static owner contract for UI235_20261119_120215_380.
add_executable(test-dfu-phase161gt-owner-elf tests/test_dfu_phase161gt_owner_elf.c)
target_include_directories(test-dfu-phase161gt-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gt-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gt-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gt-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gt_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gt_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gt-owner-elf>")
set_tests_properties(dfu_phase161gt_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gu exact family 320: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161gu-owner-elf tests/test_dfu_phase161gu_owner_elf.c)
target_include_directories(test-dfu-phase161gu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gu-owner-elf>")
set_tests_properties(dfu_phase161gu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gx exact family 323: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161gx-owner-elf tests/test_dfu_phase161gx_owner_elf.c)
target_include_directories(test-dfu-phase161gx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gx-owner-elf>")
set_tests_properties(dfu_phase161gx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gy exact family 324: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161gy-owner-elf tests/test_dfu_phase161gy_owner_elf.c)
target_include_directories(test-dfu-phase161gy-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gy-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gy-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gy-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gy_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gy_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gy-owner-elf>")
set_tests_properties(dfu_phase161gy_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gz exact family 325: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161gz-owner-elf tests/test_dfu_phase161gz_owner_elf.c)
target_include_directories(test-dfu-phase161gz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gz-owner-elf>")
set_tests_properties(dfu_phase161gz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h0 exact family 326: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161h0-owner-elf tests/test_dfu_phase161h0_owner_elf.c)
target_include_directories(test-dfu-phase161h0-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h0-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h0-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h0-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h0_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h0_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h0-owner-elf>")
set_tests_properties(dfu_phase161h0_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h1 exact family 327: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161h1-owner-elf tests/test_dfu_phase161h1_owner_elf.c)
target_include_directories(test-dfu-phase161h1-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h1-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h1-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h1-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h1_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h1_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h1-owner-elf>")
set_tests_properties(dfu_phase161h1_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h2 exact family 328: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161h2-owner-elf tests/test_dfu_phase161h2_owner_elf.c)
target_include_directories(test-dfu-phase161h2-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h2-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h2-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h2-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h2_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h2_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h2-owner-elf>")
set_tests_properties(dfu_phase161h2_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h3 exact family 329: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161h3-owner-elf tests/test_dfu_phase161h3_owner_elf.c)
target_include_directories(test-dfu-phase161h3-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h3-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h3-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h3-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h3_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h3_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h3-owner-elf>")
set_tests_properties(dfu_phase161h3_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h4 exact family 330: static owner contract for UI246_20261119_191028_159.
add_executable(test-dfu-phase161h4-owner-elf tests/test_dfu_phase161h4_owner_elf.c)
target_include_directories(test-dfu-phase161h4-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h4-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h4-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h4-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h4_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h4_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h4-owner-elf>")
set_tests_properties(dfu_phase161h4_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h6 exact family 331: static owner contract for UI257_20261120_125338_241.
add_executable(test-dfu-phase161h6-owner-elf tests/test_dfu_phase161h6_owner_elf.c)
target_include_directories(test-dfu-phase161h6-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h6-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h6-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h6-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h6_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h6_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h6-owner-elf>")
set_tests_properties(dfu_phase161h6_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h7 exact family 332: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161h7-owner-elf tests/test_dfu_phase161h7_owner_elf.c)
target_include_directories(test-dfu-phase161h7-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h7-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h7-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h7-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h7_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h7_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h7-owner-elf>")
set_tests_properties(dfu_phase161h7_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h8 exact family 333: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161h8-owner-elf tests/test_dfu_phase161h8_owner_elf.c)
target_include_directories(test-dfu-phase161h8-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h8-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h8-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h8-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h8_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h8_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h8-owner-elf>")
set_tests_properties(dfu_phase161h8_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161h9 exact family 334: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161h9-owner-elf tests/test_dfu_phase161h9_owner_elf.c)
target_include_directories(test-dfu-phase161h9-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161h9-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161h9-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161h9-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161h9_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161h9_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161h9-owner-elf>")
set_tests_properties(dfu_phase161h9_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ha exact family 335: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ha-owner-elf tests/test_dfu_phase161ha_owner_elf.c)
target_include_directories(test-dfu-phase161ha-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ha-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ha-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ha-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ha_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ha_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ha-owner-elf>")
set_tests_properties(dfu_phase161ha_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hb exact family 336: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hb-owner-elf tests/test_dfu_phase161hb_owner_elf.c)
target_include_directories(test-dfu-phase161hb-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hb-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hb-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hb-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hb_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hb_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hb-owner-elf>")
set_tests_properties(dfu_phase161hb_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hc exact family 337: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hc-owner-elf tests/test_dfu_phase161hc_owner_elf.c)
target_include_directories(test-dfu-phase161hc-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hc-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hc-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hc-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hc_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hc_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hc-owner-elf>")
set_tests_properties(dfu_phase161hc_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hd exact family 338: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hd-owner-elf tests/test_dfu_phase161hd_owner_elf.c)
target_include_directories(test-dfu-phase161hd-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hd-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hd-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hd-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hd_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hd_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hd-owner-elf>")
set_tests_properties(dfu_phase161hd_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161he exact family 339: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161he-owner-elf tests/test_dfu_phase161he_owner_elf.c)
target_include_directories(test-dfu-phase161he-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161he-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161he-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161he-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161he_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161he_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161he-owner-elf>")
set_tests_properties(dfu_phase161he_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hf exact family 340: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hf-owner-elf tests/test_dfu_phase161hf_owner_elf.c)
target_include_directories(test-dfu-phase161hf-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hf-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hf-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hf-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hf_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hf_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hf-owner-elf>")
set_tests_properties(dfu_phase161hf_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hg exact family 341: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hg-owner-elf tests/test_dfu_phase161hg_owner_elf.c)
target_include_directories(test-dfu-phase161hg-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hg-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hg-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hg-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hg_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hg_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hg-owner-elf>")
set_tests_properties(dfu_phase161hg_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hh exact family 342: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hh-owner-elf tests/test_dfu_phase161hh_owner_elf.c)
target_include_directories(test-dfu-phase161hh-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hh-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hh-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hh-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hh_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hh_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hh-owner-elf>")
set_tests_properties(dfu_phase161hh_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hi exact family 343: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hi-owner-elf tests/test_dfu_phase161hi_owner_elf.c)
target_include_directories(test-dfu-phase161hi-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hi-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hi-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hi-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hi_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hi_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hi-owner-elf>")
set_tests_properties(dfu_phase161hi_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hj exact family 344: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hj-owner-elf tests/test_dfu_phase161hj_owner_elf.c)
target_include_directories(test-dfu-phase161hj-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hj-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hj-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hj-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hj_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hj_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hj-owner-elf>")
set_tests_properties(dfu_phase161hj_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hk exact family 345: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hk-owner-elf tests/test_dfu_phase161hk_owner_elf.c)
target_include_directories(test-dfu-phase161hk-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hk-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hk-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hk-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hk_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hk_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hk-owner-elf>")
set_tests_properties(dfu_phase161hk_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hl exact family 346: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hl-owner-elf tests/test_dfu_phase161hl_owner_elf.c)
target_include_directories(test-dfu-phase161hl-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hl-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hl-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hl-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hl_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hl_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hl-owner-elf>")
set_tests_properties(dfu_phase161hl_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hm exact family 347: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hm-owner-elf tests/test_dfu_phase161hm_owner_elf.c)
target_include_directories(test-dfu-phase161hm-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hm-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hm-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hm-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hm_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hm_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hm-owner-elf>")
set_tests_properties(dfu_phase161hm_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hn exact family 348: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hn-owner-elf tests/test_dfu_phase161hn_owner_elf.c)
target_include_directories(test-dfu-phase161hn-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hn-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hn-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hn-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hn_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hn_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hn-owner-elf>")
set_tests_properties(dfu_phase161hn_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ho exact family 349: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ho-owner-elf tests/test_dfu_phase161ho_owner_elf.c)
target_include_directories(test-dfu-phase161ho-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ho-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ho-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ho-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ho_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ho_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ho-owner-elf>")
set_tests_properties(dfu_phase161ho_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hp exact family 350: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hp-owner-elf tests/test_dfu_phase161hp_owner_elf.c)
target_include_directories(test-dfu-phase161hp-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hp-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hp-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hp-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hp_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hp_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hp-owner-elf>")
set_tests_properties(dfu_phase161hp_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hr exact family 352: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hr-owner-elf tests/test_dfu_phase161hr_owner_elf.c)
target_include_directories(test-dfu-phase161hr-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hr-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hr-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hr-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hr_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hr_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hr-owner-elf>")
set_tests_properties(dfu_phase161hr_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hs exact family 353: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hs-owner-elf tests/test_dfu_phase161hs_owner_elf.c)
target_include_directories(test-dfu-phase161hs-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hs-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hs-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hs-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hs_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hs_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hs-owner-elf>")
set_tests_properties(dfu_phase161hs_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ht exact family 354: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ht-owner-elf tests/test_dfu_phase161ht_owner_elf.c)
target_include_directories(test-dfu-phase161ht-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ht-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ht-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ht-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ht_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ht_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ht-owner-elf>")
set_tests_properties(dfu_phase161ht_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hu exact family 355: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hu-owner-elf tests/test_dfu_phase161hu_owner_elf.c)
target_include_directories(test-dfu-phase161hu-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hu-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hu-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hu-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hu_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hu_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hu-owner-elf>")
set_tests_properties(dfu_phase161hu_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hv exact family 356: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hv-owner-elf tests/test_dfu_phase161hv_owner_elf.c)
target_include_directories(test-dfu-phase161hv-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hv-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hv-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hv-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hv_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hv_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hv-owner-elf>")
set_tests_properties(dfu_phase161hv_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hw exact family 357: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hw-owner-elf tests/test_dfu_phase161hw_owner_elf.c)
target_include_directories(test-dfu-phase161hw-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hw-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hw-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hw-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hw_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hw_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hw-owner-elf>")
set_tests_properties(dfu_phase161hw_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hx exact family 358: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hx-owner-elf tests/test_dfu_phase161hx_owner_elf.c)
target_include_directories(test-dfu-phase161hx-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hx-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hx-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hx-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hx_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hx_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hx-owner-elf>")
set_tests_properties(dfu_phase161hx_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hy exact family 359: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hy-owner-elf tests/test_dfu_phase161hy_owner_elf.c)
target_include_directories(test-dfu-phase161hy-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hy-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hy-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hy-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hy_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hy_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hy-owner-elf>")
set_tests_properties(dfu_phase161hy_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161hz exact family 360: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hz-owner-elf tests/test_dfu_phase161hz_owner_elf.c)
target_include_directories(test-dfu-phase161hz-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hz-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hz-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hz-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hz_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hz_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hz-owner-elf>")
set_tests_properties(dfu_phase161hz_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ia exact family 361: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ia-owner-elf tests/test_dfu_phase161ia_owner_elf.c)
target_include_directories(test-dfu-phase161ia-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ia-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ia-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ia-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ia_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ia_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ia-owner-elf>")
set_tests_properties(dfu_phase161ia_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ib exact family 362: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ib-owner-elf tests/test_dfu_phase161ib_owner_elf.c)
target_include_directories(test-dfu-phase161ib-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ib-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ib-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ib-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ib_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ib_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ib-owner-elf>")
set_tests_properties(dfu_phase161ib_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ic exact family 363: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ic-owner-elf tests/test_dfu_phase161ic_owner_elf.c)
target_include_directories(test-dfu-phase161ic-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ic-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ic-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ic-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ic_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ic_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ic-owner-elf>")
set_tests_properties(dfu_phase161ic_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161id exact family 364: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161id-owner-elf tests/test_dfu_phase161id_owner_elf.c)
target_include_directories(test-dfu-phase161id-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161id-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161id-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161id-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161id_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161id_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161id-owner-elf>")
set_tests_properties(dfu_phase161id_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161ie exact family 365: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161ie-owner-elf tests/test_dfu_phase161ie_owner_elf.c)
target_include_directories(test-dfu-phase161ie-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161ie-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161ie-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161ie-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161ie_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161ie_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161ie-owner-elf>")
set_tests_properties(dfu_phase161ie_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 189 perf family 366: P187-137/246 managed build exact owner contract.
add_executable(test-dfu-phase189-perf-owner-elf tests/test_dfu_phase189_perf_owner_elf.c)
target_include_directories(test-dfu-phase189-perf-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase189-perf-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase189-perf-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase189-perf-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase189_perf_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase189_perf_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase189-perf-owner-elf>")
set_tests_properties(dfu_phase189_perf_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 190 UX family 367: wizard text scale + save-list wrap exact owner contract.
add_executable(test-dfu-phase190-ux-owner-elf tests/test_dfu_phase190_ux_owner_elf.c)
target_include_directories(test-dfu-phase190-ux-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase190-ux-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase190-ux-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase190-ux-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase190_ux_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase190_ux_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase190-ux-owner-elf>")
set_tests_properties(dfu_phase190_ux_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 191 UX family 368: advanced-settings text scale exact owner contract.
add_executable(test-dfu-phase191-ux-owner-elf tests/test_dfu_phase191_ux_owner_elf.c)
target_include_directories(test-dfu-phase191-ux-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase191-ux-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase191-ux-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase191-ux-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase191_ux_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase191_ux_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase191-ux-owner-elf>")
set_tests_properties(dfu_phase191_ux_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 193 block-batch family 369: exterior RMB draw-call batch exact owner contract.
add_executable(test-dfu-phase193-blockbatch-owner-elf tests/test_dfu_phase193_blockbatch_owner_elf.c)
target_include_directories(test-dfu-phase193-blockbatch-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase193-blockbatch-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase193-blockbatch-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase193-blockbatch-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase193_blockbatch_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase193_blockbatch_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase193-blockbatch-owner-elf>")
set_tests_properties(dfu_phase193_blockbatch_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 193b Array-aware block-batch family 370: exact owner contract.
add_executable(test-dfu-phase193b-blockbatch-owner-elf tests/test_dfu_phase193b_blockbatch_owner_elf.c)
target_include_directories(test-dfu-phase193b-blockbatch-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase193b-blockbatch-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase193b-blockbatch-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase193b-blockbatch-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase193b_blockbatch_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase193b_blockbatch_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase193b-blockbatch-owner-elf>")
set_tests_properties(dfu_phase193b_blockbatch_exact_family_qualification PROPERTIES TIMEOUT 180)
# Phase 193c block-batch family 371: tier release before Array capture.
add_executable(test-dfu-phase193c-blockbatch-owner-elf tests/test_dfu_phase193c_blockbatch_owner_elf.c)
target_include_directories(test-dfu-phase193c-blockbatch-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase193c-blockbatch-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase193c-blockbatch-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase193c-blockbatch-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase193c_blockbatch_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase193c_blockbatch_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase193c-blockbatch-owner-elf>")
set_tests_properties(dfu_phase193c_blockbatch_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 194 FAR-slider family 372: tier release before Array capture.
add_executable(test-dfu-phase194-farslider-owner-elf tests/test_dfu_phase194_farslider_owner_elf.c)
target_include_directories(test-dfu-phase194-farslider-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase194-farslider-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase194-farslider-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase194-farslider-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase194_farslider_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase194_farslider_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase194-farslider-owner-elf>")
set_tests_properties(dfu_phase194_farslider_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 195 no-chord family 373: tier release before Array capture.
add_executable(test-dfu-phase195-nomodal-owner-elf tests/test_dfu_phase195_nomodal_owner_elf.c)
target_include_directories(test-dfu-phase195-nomodal-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase195-nomodal-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase195-nomodal-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase195-nomodal-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase195_nomodal_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase195_nomodal_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase195-nomodal-owner-elf>")
set_tests_properties(dfu_phase195_nomodal_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 196 material-prune family 374: tier release before Array capture.
add_executable(test-dfu-phase196-matprune-owner-elf tests/test_dfu_phase196_matprune_owner_elf.c)
target_include_directories(test-dfu-phase196-matprune-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase196-matprune-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase196-matprune-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase196-matprune-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase196_matprune_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase196_matprune_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase196-matprune-owner-elf>")
set_tests_properties(dfu_phase196_matprune_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 197 audit-fix family 375: tier release before Array capture.
add_executable(test-dfu-phase197-auditfix1-owner-elf tests/test_dfu_phase197_auditfix1_owner_elf.c)
target_include_directories(test-dfu-phase197-auditfix1-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-auditfix1-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-auditfix1-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-auditfix1-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_auditfix1_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_auditfix1_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-auditfix1-owner-elf>")
set_tests_properties(dfu_phase197_auditfix1_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 198 audit-fix family 376: tier release before Array capture.
add_executable(test-dfu-phase198-auditfix2-owner-elf tests/test_dfu_phase198_auditfix2_owner_elf.c)
target_include_directories(test-dfu-phase198-auditfix2-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase198-auditfix2-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase198-auditfix2-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase198-auditfix2-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase198_auditfix2_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase198_auditfix2_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase198-auditfix2-owner-elf>")
set_tests_properties(dfu_phase198_auditfix2_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 199 audit-fix family 377: tier release before Array capture.
add_executable(test-dfu-phase199-auditfix3-owner-elf tests/test_dfu_phase199_auditfix3_owner_elf.c)
target_include_directories(test-dfu-phase199-auditfix3-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase199-auditfix3-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase199-auditfix3-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase199-auditfix3-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase199_auditfix3_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase199_auditfix3_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase199-auditfix3-owner-elf>")
set_tests_properties(dfu_phase199_auditfix3_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase200-audit4-owner-elf tests/test_dfu_phase200_audit4_owner_elf.c)
target_include_directories(test-dfu-phase200-audit4-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase200-audit4-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase200-audit4-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase200-audit4-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase200_audit4_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase200_audit4_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase200-audit4-owner-elf>")
set_tests_properties(dfu_phase200_audit4_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame-owner-elf tests/test_dfu_phase197_ingame_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame-owner-elf>")
set_tests_properties(dfu_phase197_ingame_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame2-owner-elf tests/test_dfu_phase197_ingame2_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame2-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame2-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame2-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame2-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame2_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame2_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame2-owner-elf>")
set_tests_properties(dfu_phase197_ingame2_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame3-owner-elf tests/test_dfu_phase197_ingame3_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame3-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame3-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame3-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame3-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame3_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame3_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame3-owner-elf>")
set_tests_properties(dfu_phase197_ingame3_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame4-owner-elf tests/test_dfu_phase197_ingame4_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame4-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame4-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame4-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame4-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame4_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame4_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame4-owner-elf>")
set_tests_properties(dfu_phase197_ingame4_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame5-owner-elf tests/test_dfu_phase197_ingame5_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame5-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame5-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame5-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame5-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame5_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame5_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame5-owner-elf>")
set_tests_properties(dfu_phase197_ingame5_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame6-owner-elf tests/test_dfu_phase197_ingame6_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame6-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame6-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame6-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame6-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame6_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame6_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame6-owner-elf>")
set_tests_properties(dfu_phase197_ingame6_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame7-owner-elf tests/test_dfu_phase197_ingame7_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame7-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame7-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame7-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame7-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame7_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame7_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame7-owner-elf>")
set_tests_properties(dfu_phase197_ingame7_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame8-owner-elf tests/test_dfu_phase197_ingame8_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame8-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame8-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame8-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame8-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame8_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame8_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame8-owner-elf>")
set_tests_properties(dfu_phase197_ingame8_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame9-owner-elf tests/test_dfu_phase197_ingame9_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame9-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame9-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame9-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame9-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame9_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame9_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame9-owner-elf>")
set_tests_properties(dfu_phase197_ingame9_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame10-owner-elf tests/test_dfu_phase197_ingame10_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame10-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame10-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame10-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame10-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame10_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame10_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame10-owner-elf>")
set_tests_properties(dfu_phase197_ingame10_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame11-owner-elf tests/test_dfu_phase197_ingame11_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame11-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame11-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame11-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame11-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame11_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame11_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame11-owner-elf>")
set_tests_properties(dfu_phase197_ingame11_exact_family_qualification PROPERTIES TIMEOUT 180)
add_executable(test-dfu-phase197-ingame12-owner-elf tests/test_dfu_phase197_ingame12_owner_elf.c)
target_include_directories(test-dfu-phase197-ingame12-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase197-ingame12-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase197-ingame12-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase197-ingame12-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase197_ingame12_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase197_ingame12_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase197_ingame12_exact_family_qualification PROPERTIES TIMEOUT 180)

add_test(NAME dfu_phase199_shed_exit_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase199_shed_exit_20261127_114616_384_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase199_shed_exit_exact_family_qualification PROPERTIES TIMEOUT 180)
add_test(NAME dfu_phase199_shed_exit_20261127_124349_956_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase199_shed_exit_20261127_124349_956_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase199_shed_exit_20261127_124349_956_exact_family_qualification PROPERTIES TIMEOUT 180)
add_test(NAME dfu_phase199_shed_exit_20261127_141416_586_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase200_run_latch_20261127_141416_586_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase199_shed_exit_20261127_141416_586_exact_family_qualification PROPERTIES TIMEOUT 180)
add_test(NAME dfu_phase199_shed_exit_20261127_151257_900_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase200_run_latch_exit_20261127_151257_900_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase199_shed_exit_20261127_151257_900_exact_family_qualification PROPERTIES TIMEOUT 180)
add_test(NAME dfu_phase201_ui320_default_astc_20261127_221734_347_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase201_ui320_default_astc_20261127_221734_347_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase201_ui320_default_astc_20261127_221734_347_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)
add_test(NAME dfu_phase203_ui321_autoenable_20261128_072951_397_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase203_ui321_autoenable_20261128_072951_397_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase203_ui321_autoenable_20261128_072951_397_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)
add_test(NAME dfu_phase204_ui322_final_20261128_082549_934_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase204_ui322_final_20261128_082549_934_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase204_ui322_final_20261128_082549_934_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase205_ui323_20261130_122042_597_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase205_ui323_20261130_122042_597_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase205_ui323_20261130_122042_597_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase206_ui324_20261130_133921_786_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase206_ui324_20261130_133921_786_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase206_ui324_20261130_133921_786_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase207_ui325_20261130_141836_360_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase207_ui325_20261130_141836_360_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase207_ui325_20261130_141836_360_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase208_ui326_20261130_153922_964_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase208_ui326_20261130_153922_964_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase208_ui326_20261130_153922_964_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase209_ui327_20261206_093943_301_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase209_ui327_20261206_093943_301_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase209_ui327_20261206_093943_301_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase210_ui328_20261206_112942_683_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase210_ui328_20261206_112942_683_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase210_ui328_20261206_112942_683_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase211_ui329_20261206_123810_137_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase211_ui329_20261206_123810_137_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase211_ui329_20261206_123810_137_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase212_ui330_20261206_135558_941_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase212_ui330_20261206_135558_941_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase212_ui330_20261206_135558_941_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase213_ui331_20261206_143335_140_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase213_ui331_20261206_143335_140_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase213_ui331_20261206_143335_140_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase214_ui332_20261206_160604_743_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase214_ui332_20261206_160604_743_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase214_ui332_20261206_160604_743_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase215_ui334_20261206_164417_542_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase215_ui334_20261206_164417_542_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase215_ui334_20261206_164417_542_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase216_ui335_20261206_173209_898_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase216_ui335_20261206_173209_898_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase216_ui335_20261206_173209_898_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_rdbbudget_20261208_143842_853_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_rdbbudget_20261208_143842_853_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_rdbbudget_20261208_143842_853_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_travelmap_20261208_161557_231_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_travelmap_20261208_161557_231_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_travelmap_20261208_161557_231_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_uifont_20261208_165437_188_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_uifont_20261208_165437_188_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_uifont_20261208_165437_188_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_fontfix_20261208_173501_447_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_fontfix_20261208_173501_447_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_fontfix_20261208_173501_447_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_buttonhints_20261210_153726_368_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_buttonhints_20261210_153726_368_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_buttonhints_20261210_153726_368_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_wizardnav_20261210_164436_119_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_wizardnav_20261210_164436_119_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_wizardnav_20261210_164436_119_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_startplay_20261210_184113_013_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_startplay_20261210_184113_013_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_startplay_20261210_184113_013_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_hintfix_20261210_202149_338_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_hintfix_20261210_202149_338_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_hintfix_20261210_202149_338_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)

add_test(NAME dfu_phase217_selecthint_20261211_093610_567_exact_family_qualification
COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase217_selecthint_20261211_093610_567_compact_family.sh"
"$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase197-ingame12-owner-elf>")
set_tests_properties(dfu_phase217_selecthint_20261211_093610_567_exact_family_qualification PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)




# Phase 161hq exact family 351: static owner contract for UI258_20261120_153321_746.
add_executable(test-dfu-phase161hq-owner-elf tests/test_dfu_phase161hq_owner_elf.c)
target_include_directories(test-dfu-phase161hq-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161hq-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161hq-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161hq-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161hq_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161hq_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161hq-owner-elf>")
set_tests_properties(dfu_phase161hq_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161gv exact family 321: static owner contract for UI247_20261119_195421_482.
add_executable(test-dfu-phase161gv-owner-elf tests/test_dfu_phase161gv_owner_elf.c)
target_include_directories(test-dfu-phase161gv-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161gv-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161gv-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161gv-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161gv_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161gv_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161gv-owner-elf>")
set_tests_properties(dfu_phase161gv_exact_family_qualification PROPERTIES TIMEOUT 180)


# Phase 161gk (UI236) was removed as a duplicate of the surviving family in the
# 2026-11-19 dedupe, so its qualification test and resolver inventory are gone
# with it. The table has UI235 followed directly by UI237.



# Phase 161e0 exact family 202 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.
add_executable(test-dfu-phase161e0-owner-elf tests/test_dfu_phase161e0_owner_elf.c)
target_include_directories(test-dfu-phase161e0-owner-elf PRIVATE src src/loader/nxloader/include)
target_compile_options(test-dfu-phase161e0-owner-elf PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(test-dfu-phase161e0-owner-elf PRIVATE dfu_adapters dfu_jni dfu_loader
    dfu_build_family dfu_unity_resolver dfu_streaming_assets nxloader)
target_link_options(test-dfu-phase161e0-owner-elf PRIVATE -pie -Wl,-z,relro,-z,now,-z,noexecstack)
add_test(NAME dfu_phase161e0_exact_family_qualification
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_dfu_phase161e0_compact_family.sh"
        "$<TARGET_FILE:test-dfu-build-family>" "$<TARGET_FILE:test-dfu-phase161e0-owner-elf>")
set_tests_properties(dfu_phase161e0_exact_family_qualification PROPERTIES TIMEOUT 180)

# Phase 161cv exact family 201 (lazy FAR mapping index and load timings, working Prepare All
# transaction, Verify PASS/FAIL, texture-variant dependency, FAR small-mesh
# floor): static owner contract.

set_tests_properties(dfu_phase160c_exact_family_qualification PROPERTIES TIMEOUT 180)

# Actual resource/error ownership; host mechanisms only, never guest execution.
if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test-dfu-gpu-query-ownership tests/test_dfu_gpu_query_ownership.c)
    target_include_directories(test-dfu-gpu-query-ownership PRIVATE src)
    target_link_libraries(test-dfu-gpu-query-ownership PRIVATE dfu_perf_observatory dfu_frame_loop dfu_loader nxloader pthread dl m)
    target_compile_options(test-dfu-gpu-query-ownership PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_options(test-dfu-gpu-query-ownership PRIVATE -Wl,--wrap=pthread_mutex_lock)
    add_test(NAME dfu_gpu_query_ownership COMMAND python3
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_gpu_query_ownership.py" "$<TARGET_FILE:test-dfu-gpu-query-ownership>")
    set_tests_properties(dfu_gpu_query_ownership PROPERTIES TIMEOUT 60)

    add_executable(test-dfu-android-resource-ownership tests/test_dfu_android_resource_ownership.c)
    target_include_directories(test-dfu-android-resource-ownership PRIVATE src)
    target_link_libraries(test-dfu-android-resource-ownership PRIVATE dfu_frame_loop pthread)
    target_compile_options(test-dfu-android-resource-ownership PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME dfu_android_resource_ownership COMMAND test-dfu-android-resource-ownership)
    set_tests_properties(dfu_android_resource_ownership PROPERTIES TIMEOUT 60)

    add_executable(test-dfu-keybinds-ownership tests/test_dfu_keybinds_ownership.c)
    target_compile_options(test-dfu-keybinds-ownership PRIVATE -Wall -Wextra -UNDEBUG)
    target_link_options(test-dfu-keybinds-ownership PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
    add_test(NAME dfu_keybinds_parser_ownership COMMAND test-dfu-keybinds-ownership)
    set_tests_properties(dfu_keybinds_parser_ownership PROPERTIES TIMEOUT 60)

    add_executable(test-dfu-preflight tests/test_dfu_preflight.c)
    target_include_directories(test-dfu-preflight PRIVATE src src/loader/nxloader/include)
    target_link_libraries(test-dfu-preflight PRIVATE dfu_runtime dl)
    target_compile_options(test-dfu-preflight PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME dfu_preflight_symbol_lookup COMMAND test-dfu-preflight)
    set_tests_properties(dfu_preflight_symbol_lookup PROPERTIES TIMEOUT 60)

    add_test(NAME dfu_launcher_portability COMMAND python3
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_launcher_portability.py")
    set_tests_properties(dfu_launcher_portability PROPERTIES TIMEOUT 60)

    add_test(NAME dfu_launcher_family_slugs COMMAND bash
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_launcher_family_slugs.sh")
    set_tests_properties(dfu_launcher_family_slugs PROPERTIES TIMEOUT 60)

    add_test(NAME dfu_family_test_registration COMMAND python3
        "${CMAKE_SOURCE_DIR}/scripts/verify_family_test_registration.py")
    set_tests_properties(dfu_family_test_registration PROPERTIES TIMEOUT 60)

    add_test(NAME dfu_family_case_duplicates COMMAND python3
        "${CMAKE_SOURCE_DIR}/scripts/verify_family_case_duplicates.py")
    set_tests_properties(dfu_family_case_duplicates PROPERTIES TIMEOUT 60)

    add_test(NAME dfu_complete_owner_data_gate COMMAND bash
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_complete_owner_data_gate.sh")
    set_tests_properties(dfu_complete_owner_data_gate PROPERTIES TIMEOUT 120)

    add_test(NAME dfu_sd_staging COMMAND bash
        "${CMAKE_SOURCE_DIR}/tests/test_dfu_sd_staging.sh")
    set_tests_properties(dfu_sd_staging PROPERTIES TIMEOUT 1800
        SKIP_RETURN_CODE 77)

    add_executable(test-dfu-runtime-failure-ownership tests/test_dfu_runtime_failure_ownership.c)
    target_include_directories(test-dfu-runtime-failure-ownership PRIVATE src src/loader/nxloader/include)
    target_link_libraries(test-dfu-runtime-failure-ownership PRIVATE dfu_runtime)
    target_compile_options(test-dfu-runtime-failure-ownership PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_options(test-dfu-runtime-failure-ownership PRIVATE -Wl,--wrap=dfu_open_module)
    add_test(NAME dfu_runtime_failure_ownership COMMAND test-dfu-runtime-failure-ownership
        "${CMAKE_SOURCE_DIR}/artifacts/phase137-candidate/qualification/owner-elf/libmain.so")
    set_tests_properties(dfu_runtime_failure_ownership PROPERTIES TIMEOUT 60)
endif()

# This dependency applies to loader-only relinks, every family and every build
# type. Cross builds execute only native host tests in an isolated subbuild;
# target binaries are never run or emulated as a qualification substitute.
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

# artifacts/ is not tracked, so the exact-family checks cannot run in a fresh
# checkout. They report exit code 77 when their qualification artifact is absent,
# and this property turns that into SKIP instead of FAIL, so a real failure is
# not buried among 250 missing-file errors. The mandatory pacing tests are
# excluded: the release gate below forbids any skip path on them.
get_property(DFU_ALL_TESTS DIRECTORY PROPERTY TESTS)
if(DFU_ALL_TESTS)
    set(DFU_SKIP_CAPABLE_TESTS ${DFU_ALL_TESTS})
    list(REMOVE_ITEM DFU_SKIP_CAPABLE_TESTS
        dfu_frame_pacing_deterministic dfu_runtime_pacing_default
        dfu_pacing_release_contract)
    if(DFU_SKIP_CAPABLE_TESTS)
        set_tests_properties(${DFU_SKIP_CAPABLE_TESTS} PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endif()
