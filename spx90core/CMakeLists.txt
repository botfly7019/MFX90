cmake_minimum_required(VERSION 3.16)
project(spx90core CXX)
set(CMAKE_CXX_STANDARD 17)
add_library(spx90core STATIC src/Hd6303.cpp src/Ym3804.cpp src/Ym3807.cpp src/Spx90.cpp)
target_include_directories(spx90core PUBLIC src)
# tests and probes: every program takes the path of the user's ROM as first argument
foreach(t core_test boot_test keymap_probe panel_probe cpu_lockstep
          probe_keys probe_hold probe_progchange probe_frames probe_dspimage probe_partial
          probe_envregs probe_gate probe_trglevel probe_pan probe_modregs)
    add_executable(${t} tests/${t}.cpp)
    target_link_libraries(${t} spx90core)
endforeach()
