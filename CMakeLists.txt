cmake_minimum_required(VERSION 4.2)
project(mimos C)

set(CMAKE_C_STANDARD 11)

add_executable(mimos main.c
        kernel.c
        mimint.h
        mimstring.h
        main.c)
