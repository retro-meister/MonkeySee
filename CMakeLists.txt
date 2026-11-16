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
    src/lz.c
    src/stage.c
)

if(MSVC)
    target_compile_options(monkeysee PRIVATE /W4)
    target_compile_definitions(monkeysee PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(monkeysee PRIVATE -Wall -Wextra)
endif()
