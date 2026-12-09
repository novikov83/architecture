add_library(spaceship SHARED 
    spaceship.hpp
    vector.cpp vector.hpp
    point.cpp point.hpp
    universal.hpp
    move.cpp move.hpp
    rotate.cpp rotate.hpp
    spaceship.hpp
    command.hpp
    exception.hpp
    handler.hpp
    fuel.hpp
    macro.hpp
    velocity.cpp velocity.hpp
    ioc.hpp
    store.hpp
    adapter.hpp
    thread.hpp
    message.proto
)

target_compile_features(spaceship PUBLIC cxx_std_20)

# Подключение сгенерированного кода
target_include_directories(spaceship PRIVATE "${GENERATED_DIR}")
add_dependencies(spaceship generate-adapters)

# Protobuf: генерация message.pb.h/.pb.cc в каталог сборки
find_package(Protobuf CONFIG QUIET)
if(NOT Protobuf_FOUND)
    find_package(Protobuf REQUIRED)
endif()
protobuf_generate(LANGUAGE cpp OUT_VAR PROTO_SRCS PROTOS message.proto)
target_sources(spaceship PRIVATE ${PROTO_SRCS})
target_include_directories(spaceship PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(spaceship PUBLIC protobuf::libprotobuf)

# Сервер игры
add_executable(server server.cpp)
target_link_libraries(server PRIVATE spaceship)
target_compile_features(server PUBLIC cxx_std_20)
