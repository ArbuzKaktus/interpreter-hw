FROM debian:trixie-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake make g++ clang nlohmann-json3-dev libgtest-dev

WORKDIR /app
COPY CMakeLists.txt .
COPY src/ src/

COPY tests/ tests/
ARG RUN_TESTS=ON
ARG CXX=g++
ARG BUILD_TYPE=Release
ARG CXXFLAGS
ARG JOBS=3
RUN cmake -S . -B build -DBUILD_TESTING="$RUN_TESTS" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DCMAKE_EXE_LINKER_FLAGS=-static -DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=ALWAYS \
    && cmake --build build --parallel "$JOBS"

RUN case "$RUN_TESTS" in \
        ON) ctest --test-dir build --output-on-failure ;; \
        OFF) ;; \
        *) echo "RUN_TESTS must be ON or OFF" >&2; exit 1 ;; \
    esac

FROM scratch
COPY --from=build /app/build/interpreter /interpreter
