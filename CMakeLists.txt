cmake_minimum_required(VERSION 3.5)
project(tracing_unbounded)

find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Release is default so ray tracer reaches interactive rates
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Lab GLFW and GLAD ask for very old CMake, which CMake 4 refuses unless told a minimum policy level
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
add_subdirectory(external)

include_directories(
	external/glfw-3.1.2/include/
	external/glm-0.9.7.1/
	external/glad-3.3/include/
	external/tinygltf-2.9.3/
	external/miniaudio-0.11.26/
	external/
	unbounded/
)

add_executable(tracing_unbounded
	unbounded/main.cpp
	unbounded/render/shader.cpp
	unbounded/render/mesh_buffer.cpp
	unbounded/render/texture_library.cpp
	unbounded/render/frame_pipeline.cpp
	unbounded/render/text_overlay.cpp
	unbounded/render/dialogue_bubble.cpp
	unbounded/core/dialogue_director.cpp
	unbounded/world/dialogue_lines.cpp
	unbounded/world/procedural_meshes.cpp
	unbounded/world/world_definitions.cpp
	unbounded/world/static_mesh_loader.cpp
	unbounded/world/world_streamer.cpp
	unbounded/world/door_portal.cpp
	unbounded/world/trace_trail.cpp
	unbounded/character/skinned_character.cpp
	unbounded/character/idle_fidget.cpp
	unbounded/character/gltf_implementation.cpp
	unbounded/core/third_person_camera.cpp
	unbounded/raytrace/bounding_volume_hierarchy.cpp
	unbounded/raytrace/cpu_ray_tracer.cpp
	unbounded/audio/footstep_sounds.cpp
	unbounded/audio/footstep_player.cpp
	unbounded/audio/miniaudio_implementation.c
)

target_link_libraries(tracing_unbounded
	${OPENGL_LIBRARY}
	glfw
	glad
	Threads::Threads
	${CMAKE_DL_LIBS}
)
if(UNIX)
	target_link_libraries(tracing_unbounded m)
endif()

if(MSVC)
	target_compile_options(tracing_unbounded PRIVATE /O2 /fp:fast)
else()
	# Fast maths, but NaN and infinity checks stay real so tracer can drop bad samples
	target_compile_options(tracing_unbounded PRIVATE $<$<CONFIG:Release>:-O3 -ffast-math -fno-finite-math-only>)
endif()

# Unit tests: no window needed, run with ctest or ./unbounded_tests
enable_testing()
add_executable(unbounded_tests
	unbounded/tests/unit_tests.cpp
	unbounded/render/shader.cpp
	unbounded/render/mesh_buffer.cpp
	unbounded/render/texture_library.cpp
	unbounded/render/dialogue_bubble.cpp
	unbounded/core/dialogue_director.cpp
	unbounded/core/third_person_camera.cpp
	unbounded/world/dialogue_lines.cpp
	unbounded/world/procedural_meshes.cpp
	unbounded/world/world_definitions.cpp
	unbounded/world/static_mesh_loader.cpp
	unbounded/world/door_portal.cpp
	unbounded/world/trace_trail.cpp
	unbounded/raytrace/bounding_volume_hierarchy.cpp
	unbounded/raytrace/cpu_ray_tracer.cpp
	unbounded/character/gltf_implementation.cpp
	unbounded/character/idle_fidget.cpp
	unbounded/audio/footstep_sounds.cpp
	unbounded/audio/miniaudio_implementation.c
)
target_link_libraries(unbounded_tests
	${OPENGL_LIBRARY}
	glad
	glfw
	Threads::Threads
)
add_test(NAME unbounded_tests COMMAND unbounded_tests)
# Opens a window and draws every world, so it needs a display (any desktop, or xvfb-run on a headless Linux box)
add_test(NAME render_self_test COMMAND tracing_unbounded selftest WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(render_self_test PROPERTIES TIMEOUT 600)

# macOS: OpenGL is marked deprecated there but 3.3 core still works, and miniaudio needs Apple's audio frameworks
if(APPLE)
	target_compile_definitions(tracing_unbounded PRIVATE GL_SILENCE_DEPRECATION)
	target_link_libraries(tracing_unbounded "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
	target_link_libraries(unbounded_tests "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
endif()
