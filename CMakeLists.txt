cmake_minimum_required(VERSION 3.20)
project(RenewedEngine VERSION 0.4.0 LANGUAGES CXX)
add_compile_definitions(RE_VERSION="${PROJECT_VERSION}")

# GTA SA is a 32-bit game: configure with -A Win32.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "RenewedEngine must be built as 32-bit (use: cmake -A Win32)")
endif()
# static C runtime: the asi needs no redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Engine synth: the author's own physical engine model, from their driving simulator (its C++ core, the twin of the web
# version), in src/synth; only its comments were translated. The mix around it (render.cpp) is ported from the
# simulator's web audio render.
add_library(synth STATIC src/synth/engine_synth.cpp src/synth/turbo.cpp src/synth/cylinders.cpp src/synth/pipes.cpp src/synth/chambers.cpp src/synth/car_spec.cpp src/synth/json.cpp)
target_include_directories(synth PUBLIC src/synth)
set_target_properties(synth PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

add_library(RenewedEngine SHARED src/main.cpp src/catalog.cpp src/audio.cpp src/render.cpp src/gearbox.cpp src/telemetry.cpp)
target_link_libraries(RenewedEngine PRIVATE synth ole32)
set_target_properties(RenewedEngine PROPERTIES SUFFIX ".asi" PREFIX "" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

# Offline check: drives the gearbox + synth through a scripted run, writes a WAV and a CSV (no game needed).
add_executable(RenewedEngineTest tests/offline.cpp src/catalog.cpp src/render.cpp src/gearbox.cpp)
target_link_libraries(RenewedEngineTest PRIVATE synth)
set_target_properties(RenewedEngineTest PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

foreach(t synth RenewedEngine RenewedEngineTest)
  target_compile_definitions(${t} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
  if(MSVC)
    target_compile_options(${t} PRIVATE /utf-8 /fp:precise /O2 /arch:SSE2)
  endif()
endforeach()
