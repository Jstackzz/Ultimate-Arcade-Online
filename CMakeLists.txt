# Ultimate Arcade Online: the emulation core (core/, FBNeo's Midway drivers, FB Neo license) and the app (app/, MIT).
cmake_minimum_required(VERSION 3.24)
project(UltimateArcadeOnline VERSION 0.3.0 LANGUAGES C CXX)

# Qt 6.12 (msvc2022_64). The MK3D project's copy is used when this one has none (docs/SETUP.md), found beside this
# checkout or, from a git worktree under .claude/worktrees, beside the main one.
if(NOT CMAKE_PREFIX_PATH)
    foreach(qt "${CMAKE_CURRENT_SOURCE_DIR}/external/qt/6.12.0/msvc2022_64"
               "${CMAKE_CURRENT_SOURCE_DIR}/../mk3d-rollback/external/qt/6.12.0/msvc2022_64"
               "${CMAKE_CURRENT_SOURCE_DIR}/../../../../mk3d-rollback/external/qt/6.12.0/msvc2022_64")
        if(EXISTS "${qt}/lib/cmake/Qt6")
            set(CMAKE_PREFIX_PATH "${qt}")
            break()
        endif()
    endforeach()
endif()

# Release keeps its debug information (the same code: /Z7 in the objects, a PDB per program from the linker, which
# still drops and folds what it would without /DEBUG): a crash note's module and offset (CrashNote.h) and crash.dmp
# are read with them. tools/package.ps1 keeps each release's in build\release-<version>
if(MSVC)
    add_compile_options($<$<CONFIG:Release>:/Z7>)
    add_link_options($<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
endif()

add_subdirectory(core)
add_subdirectory(app)
