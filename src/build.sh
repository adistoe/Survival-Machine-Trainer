#!/bin/sh
# Builds the trainer with MinGW-w64.
cd "$(dirname "$0")" || exit 1
CXX="${CXX:-x86_64-w64-mingw32-g++}"
F="-O2 -std=c++17 -static"
$CXX $F -shared -o SMTrainerCore.dll core.cpp -lcomctl32 -luser32 -lgdi32 &&
$CXX $F -shared -o SMTrainerLoader.dll loader.cpp -luser32 &&
$CXX $F -municode -mwindows -o SMTrainer.exe injector.cpp
