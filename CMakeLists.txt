cmake_minimum_required(VERSION 3.20)
project(csvsift VERSION 0.2.0 DESCRIPTION "Clean, check and cut CSV files of any size" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CSVSIFT_WERROR "Treat compiler warnings as errors" OFF)
option(CSVSIFT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (GCC and Clang)" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Everything except main() lives in a library, so the tests link the same code the tool runs.
add_library(csvsift_core STATIC
  src/csv.cpp
  src/text.cpp
  src/commands.cpp
  src/cli.cpp
)
target_include_directories(csvsift_core PUBLIC src)
target_compile_definitions(csvsift_core PRIVATE CSVSIFT_VERSION="${PROJECT_VERSION}")

if(MSVC)
  # /utf-8: the sources hold Arabic text. /permissive-: follow the standard strictly.
  target_compile_options(csvsift_core PUBLIC /W4 /utf-8 /permissive-)
  if(CSVSIFT_WERROR)
    target_compile_options(csvsift_core PUBLIC /WX)
  endif()
else()
  target_compile_options(csvsift_core PUBLIC -Wall -Wextra -Wpedantic -Wshadow)
  if(CSVSIFT_WERROR)
    target_compile_options(csvsift_core PUBLIC -Werror)
  endif()
  if(CSVSIFT_SANITIZE)
    target_compile_options(csvsift_core PUBLIC -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(csvsift_core PUBLIC -fsanitize=address,undefined)
  endif()
endif()

add_executable(csvsift src/main.cpp)
target_link_libraries(csvsift PRIVATE csvsift_core)
if(WIN32)
  target_link_libraries(csvsift PRIVATE shell32)
endif()

install(TARGETS csvsift RUNTIME DESTINATION bin)

enable_testing()

add_executable(csvsift_tests
  tests/main.cpp
  tests/test_csv.cpp
  tests/test_text.cpp
  tests/test_commands.cpp
  tests/test_cli.cpp
)
target_link_libraries(csvsift_tests PRIVATE csvsift_core)
add_test(NAME unit COMMAND csvsift_tests)

# The real program, end to end.
add_test(NAME version COMMAND csvsift --version)
set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "^csvsift ${PROJECT_VERSION}")

# The examples in the README, run on examples/sales.csv (see their output with ctest -V).
add_test(NAME example_stats COMMAND csvsift stats examples/sales.csv WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME example_dedupe COMMAND csvsift dedupe examples/sales.csv --loose WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME example_filter COMMAND csvsift filter examples/sales.csv --where "city=amman" --where "amount>500"
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME example_count COMMAND csvsift count examples/sales.csv --by city --loose
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME example_clean COMMAND csvsift clean examples/sales.csv --latin-digits WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
