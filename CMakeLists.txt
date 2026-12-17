cmake_minimum_required(VERSION 4.1.2)
project(Scheme_Pro LANGUAGES CXX)

# Subtask 0: configure C++23, libraries, include paths and the executable.

# Target: UTILITY, SCHEME_LIB, SCHEME_INT, code 

# 设置C++版本 
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# UTILITY库
add_library(UTILITY STATIC
    src/Exception.cpp
    src/Frame.cpp
    src/Datum.cpp)
target_include_directories(UTILITY PUBLIC include)

# SCHEME_LIB库
add_library(SCHEME_LIB STATIC
    src/Reader.cpp
    src/Analyzer.cpp
    src/Evaluator.cpp
    src/Expander.cpp)
target_include_directories(SCHEME_LIB PUBLIC include)
target_link_libraries(SCHEME_LIB PUBLIC UTILITY) # 链接UTILITY库

# SCHEME_INT 
add_executable(SCHEME_INT src/main.cpp)
target_link_libraries(SCHEME_INT PRIVATE SCHEME_LIB)

# code
add_executable(code src/oj_main.cpp) 
target_link_libraries(code PRIVATE SCHEME_LIB)

set_target_properties(code PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
