#!/bin/sh
set -eu

# Override SAGE_SDK_ZIP for another locally obtained, published SDK pack.
SAGE_SDK_ZIP=${SAGE_SDK_ZIP:-"$(pwd)/sdk/sage-sdk-0.14.0-arm64-apple-darwin.zip"}
cmake -S . -B build -G Ninja \
    -DCMAKE_PREFIX_PATH="$(brew --prefix libarchive);$(brew --prefix openssl);$(brew --prefix json-c)" \
    -DSAGELAB_TEST_SAGE_SDK_ZIP="$SAGE_SDK_ZIP" \
    -DSAGELAB_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
