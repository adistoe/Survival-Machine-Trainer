#!/bin/sh
# Builds the trainer with MinGW-w64.
cd "$(dirname "$0")" || exit 1
CXX="${CXX:-x86_64-w64-mingw32-g++}"
F="-O2 -std=c++17 -static"
WINDRES="${WINDRES:-x86_64-w64-mingw32-windres}"
$WINDRES core.rc -O coff -o core_res.o &&
$CXX $F -shared -o SMTrainerCore.dll core.cpp core_res.o -luser32 -lgdi32 &&
$CXX $F -shared -o SMTrainerLoader.dll loader.cpp -luser32 &&
$CXX $F -municode -mwindows -o SMTrainer.exe injector.cpp
