cmake_minimum_required(VERSION 3.16)
project(MonkeySee C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(monkeysee
    src/main.c
    src/card.c
    src/replay.c
    src/iso.c
    src/stage.c
    src/models.c
    src/mathutil.c
    src/sim.c
    src/sim_ball.c
    src/sim_collide.c
    src/sim_stage.c
    src/sim_objects.c
    src/sim_camera.c
    src/verify.c
    src/recover.c
    src/input.c
    src/motion.c
    src/sim_ape.c
)

if(MSVC)
    target_compile_options(monkeysee PRIVATE /W4 /fp:precise)
    target_compile_definitions(monkeysee PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(monkeysee PRIVATE -Wall -Wextra -ffp-contract=off -fno-fast-math)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(i.86|x86|x86_64|AMD64|amd64)$" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
        target_compile_options(monkeysee PRIVATE -msse2 -mfpmath=sse)
    endif()
    target_link_libraries(monkeysee PRIVATE m)
endif()
