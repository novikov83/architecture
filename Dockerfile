FROM ubuntu:26.04 AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates \
        git \
        cmake \
        ninja-build \
        g++ \
        llvm-22-dev \
        clang-22 \
        libclang-22-dev \
        libclang-cpp22-dev \
        libgtest-dev \
        libgmock-dev \
        librdkafka-dev \
        libboost-dev \
        libprotobuf-dev \
        protobuf-compiler \
    && rm -rf /var/lib/apt/lists/*

RUN git clone --depth 1 --branch v0.4.1 https://github.com/mfontanini/cppkafka.git /tmp/cppkafka \
    && cmake -S /tmp/cppkafka -B /tmp/cppkafka/build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCPPKAFKA_DISABLE_TESTS=ON \
        -DCPPKAFKA_DISABLE_EXAMPLES=ON \
    && cmake --build /tmp/cppkafka/build --parallel \
    && cmake --install /tmp/cppkafka/build \
    && rm -rf /tmp/cppkafka \
    && ldconfig

WORKDIR /src
COPY . .

RUN cmake -S . -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TEST=OFF \
        -DLLVM_DIR=/usr/lib/llvm-22/lib/cmake/llvm \
        -DClang_DIR=/usr/lib/llvm-22/lib/cmake/clang \
    && cmake --build build --parallel --target server

FROM ubuntu:26.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        librdkafka1 \
        libprotobuf32t64 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=build /usr/local/lib/libcppkafka.so* /usr/local/lib/
COPY --from=build /src/build/07_spaceship/src/libspaceship.so /usr/local/lib/
COPY --from=build /src/build/07_spaceship/src/server /usr/local/bin/server
RUN ldconfig

CMD ["/usr/local/bin/server"]
