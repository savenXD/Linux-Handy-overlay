# Link one standalone CPU server. A static CRT shared across separate DLL
# boundaries can corrupt allocations returned by C++ interfaces in the engine.
include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Keep llama.cpp in one executable" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "Portable CPU engine" FORCE)
set(GGML_BACKEND_DL OFF CACHE BOOL "Use the built-in CPU backend" FORCE)
set(GGML_CPU_ALL_VARIANTS OFF CACHE BOOL "Build one CPU backend" FORCE)
# Avoid generating instructions that are missing on older Windows 11 CPUs or
# older Windows on ARM x64 emulators.
foreach(flag SSE42 AVX AVX2 FMA F16C AVX512 BMI2)
    set(GGML_${flag} OFF CACHE BOOL "Use baseline x64 instructions" FORCE)
endforeach()
set(GGML_OPENMP OFF CACHE BOOL "No external OpenMP runtime" FORCE)
set(LLAMA_BUILD_COMMON ON CACHE BOOL "Server common library" FORCE)
set(LLAMA_BUILD_TOOLS ON CACHE BOOL "Server tools" FORCE)
foreach(flag LLAMA_BUILD_TESTS LLAMA_BUILD_EXAMPLES LLAMA_BUILD_APP LLAMA_BUILD_UI LLAMA_USE_PREBUILT_UI LLAMA_OPENSSL LLAMA_CONNECT LLAMA_SUBPROCESS)
    set(${flag} OFF CACHE BOOL "Not needed by the local CPU engine" FORCE)
endforeach()
set(LLAMA_BUILD_SERVER ON CACHE BOOL "Bundle inference server" FORCE)
FetchContent_Declare(cronq_llama
    URL "https://codeload.github.com/ggml-org/llama.cpp/tar.gz/refs/tags/b12631"
    URL_HASH SHA256=bea5a657605d90dc2104ec7f3134cbec90e5fdbe1a2fdd50e66782cbedaff56b)
FetchContent_GetProperties(cronq_llama)
if(NOT cronq_llama_POPULATED)
    FetchContent_Populate(cronq_llama)
endif()
add_subdirectory("${cronq_llama_SOURCE_DIR}" "${cronq_llama_BINARY_DIR}" EXCLUDE_FROM_ALL)
set_property(TARGET llama-server PROPERTY SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/lm_server_main.cpp")
target_link_libraries(llama-server PRIVATE shell32)
foreach(target cpp-httplib llama-common llama-server-impl server-context llama-server)
    target_compile_definitions(${target} PRIVATE _WIN32_WINNT=0x0A00)
endforeach()
if(NOT MSVC)
    target_link_options(llama-server PRIVATE -static)
endif()
add_custom_target(cronq_lm_runtime ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CRONQ_RUNTIME_DIR}/lm-runtime"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:llama-server>" "${CRONQ_RUNTIME_DIR}/lm-runtime/llama-server.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${cronq_llama_SOURCE_DIR}/LICENSE" "${CRONQ_RUNTIME_DIR}/lm-runtime/LICENSE-llama.cpp"
    DEPENDS llama-server)
add_dependencies(system_updater_cli cronq_lm_runtime)
add_dependencies(system_updater cronq_lm_runtime)
include("${CMAKE_CURRENT_LIST_DIR}/StageVulkan.cmake")
