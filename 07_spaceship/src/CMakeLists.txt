add_library(spaceship SHARED 
    spaceship.hpp
    vector.cpp vector.hpp
    point.cpp point.hpp
    universal.hpp
    move.cpp move.hpp
    has_location.cpp has_location.hpp
    has_velocity.cpp has_velocity.hpp
    rotate.cpp rotate.hpp
    spaceship.hpp
    command.hpp
    exception.hpp
    handler.hpp
    fuel.hpp
    macro.hpp
    requeue.hpp
    velocity.cpp velocity.hpp
    ioc.hpp
    log_time.hpp
    store.hpp
    adapter.hpp
    thread.hpp thread.cpp
    operation.hpp operation.cpp
    player.hpp player.cpp
    message.hpp message.cpp
    message.proto
)

target_compile_features(spaceship PUBLIC cxx_std_20)

# Подключение сгенерированного кода
target_include_directories(spaceship PRIVATE "${GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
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

# Kafka: источник входящих сообщений для RequestHandler
target_link_libraries(spaceship PRIVATE CppKafka::cppkafka)

# librdkafka тянет ssl/crypto голыми именами; на macOS (Homebrew) их каталога
# нет в путях линкера, поэтому добавляем каталог самой librdkafka
get_target_property(RDKAFKA_LOCATION RdKafka::rdkafka IMPORTED_LOCATION)
if(RDKAFKA_LOCATION)
    get_filename_component(RDKAFKA_LIB_DIR "${RDKAFKA_LOCATION}" DIRECTORY)
    target_link_directories(spaceship PRIVATE "${RDKAFKA_LIB_DIR}")
endif()

# Сервер игры
add_executable(server server.cpp)
target_link_libraries(server PRIVATE spaceship)
target_include_directories(server PRIVATE "${GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
add_dependencies(server generate-adapters)
target_compile_features(server PUBLIC cxx_std_20)
