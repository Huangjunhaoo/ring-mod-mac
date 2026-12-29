#!/bin/bash
# Build and test under an isolated library. No installation or DAW required.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake="${CMAKE:-cmake}"
mkdir -p build-au/vendor au/evidence/align016
echo "caedd89574fa3e661a80a6489581ae7bdb1d6c7a9c554f5fe3369fbe90d893f2  JUCE-8.0.6-build.tar.xz" | shasum -a 256 -c -
tar -xJf JUCE-8.0.6-build.tar.xz -C build-au/vendor
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-5}"
"$cmake" -S au -B build-au -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 "$@"
"$cmake" --build build-au --target RingMod_AU RingModChecks
bundle="build-au/RingMod_artefacts/Release/AU/Ring Mod.component"
codesign --verify --deep --strict "$bundle"
lipo -archs "$bundle/Contents/MacOS/Ring Mod"
build-au/RingModChecks
clang++ -std=c++20 -arch arm64 -mmacosx-version-min=12.0 -O2 -fobjc-arc au/tests/Host.mm -framework Cocoa -framework AudioToolbox -o build-au/host
echo "Component built at $bundle"
echo "Use the factory library for the six-preset reference comparison."
