# Keep the optional Vulkan engine and its dynamic CRT isolated from the CPU build.
set(CRONQ_VULKAN_REDIST_DIR "" CACHE PATH "Directory containing the x64 Microsoft VC runtime DLLs")
option(CRONQ_LM_VULKAN "Bundle the optional x64 Vulkan engine" ${MSVC})
if(NOT CRONQ_LM_VULKAN)
    return()
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
    message(FATAL_ERROR "The bundled Vulkan engine targets Windows x64")
endif()
if(MSVC AND NOT CRONQ_VULKAN_REDIST_DIR)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    include(InstallRequiredSystemLibraries)
    foreach(runtime IN LISTS CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        if(runtime MATCHES "[/\\\\]msvcp140\\.dll$")
            get_filename_component(CRONQ_VULKAN_REDIST_DIR "${runtime}" DIRECTORY)
            break()
        endif()
    endforeach()
endif()
set(cronq_vulkan_runtime)
foreach(dll msvcp140.dll vcruntime140.dll vcruntime140_1.dll)
    if(NOT EXISTS "${CRONQ_VULKAN_REDIST_DIR}/${dll}")
        message(FATAL_ERROR "Missing ${dll}. Set CRONQ_VULKAN_REDIST_DIR to the redistributable x64 Microsoft.VC143.CRT directory.")
    endif()
    list(APPEND cronq_vulkan_runtime "${CRONQ_VULKAN_REDIST_DIR}/${dll}")
endforeach()
FetchContent_Declare(cronq_vulkan
    URL "https://github.com/ggml-org/llama.cpp/releases/download/b12631/llama-b12631-bin-win-vulkan-x64.zip"
    URL_HASH SHA256=f54121061f29cfcd59a3e3ca17870c41957f4a226146185ab6c5297258203fc4)
FetchContent_MakeAvailable(cronq_vulkan)
file(GLOB cronq_vulkan_cpu_backends "${cronq_vulkan_SOURCE_DIR}/ggml-cpu-*.dll")
foreach(name llama-server-impl.dll llama-common.dll llama.dll mtmd.dll
        ggml.dll ggml-base.dll ggml-vulkan.dll libomp.dll LICENSE-LLVM-OpenMP)
    list(APPEND cronq_vulkan_runtime "${cronq_vulkan_SOURCE_DIR}/${name}")
endforeach()
set(cronq_vulkan_dir "${CRONQ_RUNTIME_DIR}/lm-runtime/vulkan")
add_executable(cronq_vulkan_server src/lm_server_main.cpp)
target_compile_definitions(cronq_vulkan_server PRIVATE CRONQ_VULKAN_SERVER)
target_link_libraries(cronq_vulkan_server PRIVATE shell32)
if(NOT MSVC)
    target_link_options(cronq_vulkan_server PRIVATE -static)
endif()
add_custom_target(cronq_lm_vulkan
    COMMAND ${CMAKE_COMMAND} -E make_directory "${cronq_vulkan_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${cronq_vulkan_runtime}
        ${cronq_vulkan_cpu_backends} "${cronq_vulkan_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:cronq_vulkan_server>"
        "${cronq_vulkan_dir}/llama-server.exe"
    DEPENDS cronq_vulkan_server
    VERBATIM)
add_dependencies(cronq_lm_runtime cronq_lm_vulkan)
