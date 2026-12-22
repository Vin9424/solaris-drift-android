cmake_minimum_required(VERSION 3.22.1)
project(NovaEngine VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NOVA_BUILD_TESTS "Build host unit tests" ON)

set(NOVA_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(NOVA_ENGINE_DIR "${NOVA_ROOT_DIR}/Engine")
set(NOVA_SHADER_DIR "${NOVA_ROOT_DIR}/Shaders")
set(NOVA_ASSET_SHADER_DIR "${NOVA_ROOT_DIR}/AndroidApp/assets/shaders")

# Platform-agnostic core engine + Solaris Drift game simulation
set(NOVA_CORE_SOURCES
    "${NOVA_ENGINE_DIR}/Core/Log.cpp"
    "${NOVA_ENGINE_DIR}/Core/Memory.cpp"
    "${NOVA_ENGINE_DIR}/Platform/Input.cpp"
    "${NOVA_ENGINE_DIR}/Graphics/Camera.cpp"
    "${NOVA_ENGINE_DIR}/Graphics/Mesh.cpp"
    "${NOVA_ENGINE_DIR}/Renderer/HudOverlay.cpp"
    "${NOVA_ENGINE_DIR}/Profiling/Profiler.cpp"
    "${NOVA_ENGINE_DIR}/Terrain/WorldTerrain.cpp"
    "${NOVA_ENGINE_DIR}/World/OpenWorld.cpp"
    "${NOVA_ENGINE_DIR}/Weather/WeatherSystem.cpp"
    "${NOVA_ENGINE_DIR}/Vehicles/RoverVehicle.cpp"
    "${NOVA_ENGINE_DIR}/AI/TrafficSystem.cpp"
    "${NOVA_ENGINE_DIR}/Audio/AudioEngine.cpp"
    "${NOVA_ENGINE_DIR}/Game/SolarisGame.cpp"
)

add_library(nova_core STATIC ${NOVA_CORE_SOURCES})
target_include_directories(nova_core PUBLIC
    "${NOVA_ENGINE_DIR}"
    "${NOVA_ROOT_DIR}/AndroidApp/jni"
)
target_compile_options(nova_core PRIVATE
    -Wall -Wextra -Wpedantic
    -Wno-missing-field-initializers
    -fno-rtti
)

if(ANDROID)
    # Compile GLSL shaders to SPIR-V using the NDK's bundled glslc
    set(NOVA_GLSLC "${ANDROID_NDK}/shader-tools/${ANDROID_HOST_TAG}/glslc")
    if(NOT EXISTS "${NOVA_GLSLC}")
        find_program(NOVA_GLSLC glslc
            HINTS
                "${ANDROID_NDK}/shader-tools/linux-x86_64"
                "${ANDROID_NDK}/shader-tools/darwin-x86_64"
                "${ANDROID_NDK}/shader-tools/windows-x86_64"
        )
    endif()
    if(NOT NOVA_GLSLC)
        message(FATAL_ERROR "glslc not found in NDK (${ANDROID_NDK}/shader-tools) or PATH.")
    endif()

    set(NOVA_SHADER_FILES
        "sky.vert"
        "sky.frag"
        "shadow.vert"
        "pbr_basic.vert"
        "pbr_basic.frag"
        "terrain.frag"
        "water.vert"
        "water.frag"
        "hud.vert"
        "hud.frag"
    )

    file(MAKE_DIRECTORY "${NOVA_ASSET_SHADER_DIR}")
    set(NOVA_SPV_OUTPUTS "")
    foreach(SHADER_FILE ${NOVA_SHADER_FILES})
        set(SHADER_SRC "${NOVA_SHADER_DIR}/${SHADER_FILE}")
        set(SHADER_SPV "${NOVA_ASSET_SHADER_DIR}/${SHADER_FILE}.spv")
        add_custom_command(
            OUTPUT "${SHADER_SPV}"
            COMMAND "${NOVA_GLSLC}" --target-env=vulkan1.1 -O "${SHADER_SRC}" -o "${SHADER_SPV}"
            DEPENDS "${SHADER_SRC}"
            COMMENT "Compiling shader ${SHADER_FILE} -> ${SHADER_FILE}.spv"
            VERBATIM
        )
        list(APPEND NOVA_SPV_OUTPUTS "${SHADER_SPV}")
    endforeach()

    add_custom_target(nova_shaders ALL DEPENDS ${NOVA_SPV_OUTPUTS})

    # Native app glue from Android NDK
    set(NATIVE_APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
    add_library(native_app_glue STATIC "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c")
    target_include_directories(native_app_glue PUBLIC "${NATIVE_APP_GLUE_DIR}")
    target_compile_options(native_app_glue PRIVATE -Wno-unused-parameter)

    # Android/Vulkan runtime engine sources
    set(NOVA_ANDROID_SOURCES
        "${NOVA_ENGINE_DIR}/Vulkan/VulkanContext.cpp"
        "${NOVA_ENGINE_DIR}/Vulkan/VulkanBuffer.cpp"
        "${NOVA_ENGINE_DIR}/Vulkan/VulkanTexture.cpp"
        "${NOVA_ENGINE_DIR}/Vulkan/VulkanSwapchain.cpp"
        "${NOVA_ENGINE_DIR}/Vulkan/VulkanPipeline.cpp"
        "${NOVA_ENGINE_DIR}/Renderer/Renderer.cpp"
        "${NOVA_ENGINE_DIR}/Android/AndroidApp.cpp"
        "${NOVA_ENGINE_DIR}/Android/NovaEngineMain.cpp"
    )

    add_library(nova_engine SHARED ${NOVA_ANDROID_SOURCES})
    add_dependencies(nova_engine nova_shaders)

    target_include_directories(nova_engine PRIVATE
        "${NOVA_ENGINE_DIR}"
        "${NOVA_ROOT_DIR}/AndroidApp/jni"
        "${NATIVE_APP_GLUE_DIR}"
    )
    target_compile_definitions(nova_engine PRIVATE
        VK_USE_PLATFORM_ANDROID_KHR
        NOVA_PLATFORM_ANDROID=1
    )
    target_compile_options(nova_engine PRIVATE
        -Wall -Wextra
        -Wno-missing-field-initializers
        -fno-rtti
        -fvisibility=hidden
    )
    target_link_options(nova_engine PRIVATE
        -u ANativeActivity_onCreate
        -Wl,-z,max-page-size=16384
    )
    target_link_libraries(nova_engine PRIVATE
        nova_core
        native_app_glue
        android
        aaudio
        log
        vulkan
        m
    )
else()
    target_compile_definitions(nova_core PUBLIC NOVA_PLATFORM_LINUX=1)
    if(NOVA_BUILD_TESTS)
        enable_testing()
        add_executable(nova_engine_tests
            "${NOVA_ROOT_DIR}/Tests/NovaEngineTests.cpp"
        )
        target_link_libraries(nova_engine_tests PRIVATE nova_core)
        target_compile_options(nova_engine_tests PRIVATE -Wall -Wextra -Wpedantic)
        add_test(NAME NovaEngineUnitTests COMMAND nova_engine_tests)
    endif()
endif()
