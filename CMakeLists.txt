cmake_minimum_required(VERSION 3.16)
project(nurikabe_generator LANGUAGES CXX)

add_executable(nurikabe
  src/main.cpp
  src/solver.cpp
  src/generator.cpp
)
target_compile_features(nurikabe PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(nurikabe PRIVATE -O3 -Wall -Wextra -Wpedantic)
endif()
