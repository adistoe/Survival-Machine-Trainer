cmake_minimum_required(VERSION 3.25)
project(SurvivalMachineTrainer LANGUAGES CXX RC)

if(NOT MINGW)
  message(FATAL_ERROR "Only MinGW-w64 is supported")
endif()

option(SMT_BUILD_DEMO "Build the screenshot demo" OFF)
option(SMT_BUILD_TESTS "Build the unit tests" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_SHARED_LIBRARY_PREFIX_CXX "")

include_directories(src)
add_compile_definitions(UNICODE _UNICODE)
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-unused-parameter>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-missing-field-initializers>
                    $<$<COMPILE_LANGUAGE:CXX>:-Wno-cast-function-type>)

# Players only get the EXE and the two DLLs, so the runtime is linked statically.
add_link_options(-static)

set(CORE_SOURCES
  src/core/app.cpp
  src/core/main.cpp
  src/core/settings.cpp
  src/core/text.cpp
  src/game/blueprints.cpp
  src/game/diagnostics.cpp
  src/game/durability.cpp
  src/game/inventories.cpp
  src/game/item_collections.cpp
  src/game/item_names.cpp
  src/game/localization.cpp
  src/game/machine.cpp
  src/game/options.cpp
  src/game/player.cpp
  src/game/player_options.cpp
  src/game/potions.cpp
  src/game/time_of_day.cpp
  src/game/tweaks.cpp
  src/game/weapons.cpp
  src/game/weather.cpp
  src/game/zombies.cpp
  src/lang/lang.cpp
  src/ui/actions.cpp
  src/ui/commands.cpp
  src/ui/connection.cpp
  src/ui/controls.cpp
  src/ui/create_controls.cpp
  src/ui/drawing.cpp
  src/ui/host.cpp
  src/ui/inventory_tables.cpp
  src/ui/language.cpp
  src/ui/layout.cpp
  src/ui/options.cpp
  src/ui/panel.cpp
  src/ui/refresh.cpp
  src/ui/table.cpp
  src/ui/theme.cpp
  src/ui/window.cpp
  src/unity/il2cpp.cpp
  src/unity/il2cpp_api.cpp
  src/unity/scene.cpp
  res/core.rc)

add_library(SMTrainerCore SHARED ${CORE_SOURCES})
target_link_libraries(SMTrainerCore PRIVATE user32 gdi32)

add_library(SMTrainerLoader SHARED src/loader/loader.cpp)
target_link_libraries(SMTrainerLoader PRIVATE user32)

add_executable(SMTrainer WIN32 src/loader/injector.cpp)
target_compile_definitions(SMTrainer PRIVATE _WIN32_WINNT=0x0A00)
target_link_options(SMTrainer PRIVATE -municode)
target_link_libraries(SMTrainer PRIVATE user32)

if(SMT_BUILD_DEMO)
  # The real window with invented inventories instead of the ones from the game
  add_executable(SMTrainerDemo demo/demo.cpp ${CORE_SOURCES})
  target_compile_options(SMTrainerDemo PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_SOURCE_DIR}/demo/offscreen.h>)
  target_link_options(SMTrainerDemo PRIVATE -municode)
  target_link_libraries(SMTrainerDemo PRIVATE user32 gdi32)
endif()

if(SMT_BUILD_TESTS)
  enable_testing()
  set(TEST_SOURCES
    tests/main.cpp
    tests/fields_test.cpp
    tests/lang_test.cpp
    tests/names_test.cpp
    tests/options_test.cpp
    tests/settings_test.cpp
    tests/tables_test.cpp
    tests/text_test.cpp
    tests/unity_test.cpp)
  add_executable(SMTrainerTests ${TEST_SOURCES} $<TARGET_OBJECTS:SMTrainerCore>)
  target_link_libraries(SMTrainerTests PRIVATE user32 gdi32)
  foreach(group fields lang names options settings tables text unity)
    add_test(NAME ${group} COMMAND SMTrainerTests ${group})
  endforeach()
endif()

# Target "tidy": static analysis with clang-tidy. Clang needs the headers of MinGW.
find_program(CLANG_TIDY clang-tidy HINTS "$ENV{ProgramFiles}/LLVM/bin")
if(CLANG_TIDY)
  cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH MINGW_DIR)
  cmake_path(GET MINGW_DIR PARENT_PATH MINGW_DIR)
  set(TIDY_SOURCES ${CORE_SOURCES} src/loader/loader.cpp src/loader/injector.cpp)
  list(REMOVE_ITEM TIDY_SOURCES res/core.rc)
  if(SMT_BUILD_DEMO)
    list(APPEND TIDY_SOURCES demo/demo.cpp)
  endif()
  if(SMT_BUILD_TESTS)
    list(APPEND TIDY_SOURCES ${TEST_SOURCES})
  endif()
  set(TIDY_RUNS)
  foreach(source ${TIDY_SOURCES})
    # The output is never created, so each run checks every file.
    add_custom_command(OUTPUT tidy/${source}
      COMMAND ${CLANG_TIDY} -p ${CMAKE_BINARY_DIR} --quiet --extra-arg=--target=x86_64-w64-mingw32
              --extra-arg=--sysroot=${MINGW_DIR} ${CMAKE_SOURCE_DIR}/${source}
      COMMENT "Checking ${source}")
    set_source_files_properties(${CMAKE_BINARY_DIR}/tidy/${source} PROPERTIES SYMBOLIC TRUE)
    list(APPEND TIDY_RUNS tidy/${source})
  endforeach()
  add_custom_target(tidy DEPENDS ${TIDY_RUNS})
endif()
