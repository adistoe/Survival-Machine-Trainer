cmake_minimum_required(VERSION 3.25)
project(SurvivalMachineTrainer LANGUAGES CXX RC)

if(NOT MINGW)
  message(FATAL_ERROR "Only MinGW-w64 is supported")
endif()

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

add_library(SMTrainerCore SHARED src/core.cpp res/core.rc)
target_link_libraries(SMTrainerCore PRIVATE user32 gdi32)

add_library(SMTrainerLoader SHARED src/loader/loader.cpp)
target_link_libraries(SMTrainerLoader PRIVATE user32)

add_executable(SMTrainer WIN32 src/loader/injector.cpp)
target_link_options(SMTrainer PRIVATE -municode)
target_link_libraries(SMTrainer PRIVATE user32)
