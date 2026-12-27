
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(GTest REQUIRED)

set(TESTS
    test_point
    test_vector
    test_move
    test_rotate
    test_command
    test_fuel
    test_velocity
    test_ioc
    test_ioc_value
    test_store
    test_adapter
    test_has_location
    test_has_velocity
    test_thread
    test_request_handler
    test_requeue
    test_protobuf
    test_player
)

include(CTest)
include(GoogleTest)

foreach(TEST ${TESTS})
    add_executable(${TEST} ${TEST}.cpp)

    target_include_directories(${TEST} PRIVATE ../src)
    target_link_libraries(${TEST} PRIVATE spaceship GTest::gmock_main)
    target_compile_features(${TEST} PUBLIC cxx_std_20)

    gtest_discover_tests(${TEST})
endforeach()

message(STATUS "CURRENT_BINARY_DIR: ${CMAKE_CURRENT_BINARY_DIR}")
message(STATUS "BINARY_DIR: ${CMAKE_BINARY_DIR}")
message(STATUS "GENERATED_DIR: ${GENERATED_DIR}")

target_include_directories(test_adapter PRIVATE "${GENERATED_DIR}")
add_dependencies(test_adapter generate-adapters)

target_include_directories(test_has_location PRIVATE "${GENERATED_DIR}")
add_dependencies(test_has_location generate-adapters)

target_include_directories(test_has_velocity PRIVATE "${GENERATED_DIR}")
add_dependencies(test_has_velocity generate-adapters)

# Тесты генератора
find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)
message(STATUS "LLVM version: ${LLVM_PACKAGE_VERSION}")
message(STATUS "LLVM include dirs: ${LLVM_INCLUDE_DIRS}")
message(STATUS "Clang include dirs: ${CLANG_INCLUDE_DIRS}")
add_executable(test_ast_analyzer test_ast_analyzer.cpp ../generator/ast_analyzer.cpp)
target_include_directories(test_ast_analyzer PRIVATE ../generator ${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})
target_compile_definitions(test_ast_analyzer PRIVATE ${LLVM_DEFINITIONS})

target_link_libraries(test_ast_analyzer PRIVATE
    GTest::gtest_main
    clangTooling
    # clangFrontend
    # clangAST
    # clangBasic
)
gtest_discover_tests(test_ast_analyzer)

add_executable(test_generator test_generator.cpp ../generator/generator.cpp)
target_include_directories(test_generator PRIVATE ../generator)
target_link_libraries(test_generator PRIVATE GTest::gtest_main)
gtest_discover_tests(test_generator)

# Интеграционный тест брокера Kafka (нужен cppkafka)
if(CppKafka_FOUND)
    add_executable(test_broker test_broker.cpp)
    target_include_directories(test_broker PRIVATE ../src)
    target_link_libraries(test_broker PRIVATE spaceship CppKafka::cppkafka GTest::gmock_main)
    target_compile_features(test_broker PUBLIC cxx_std_20)

    # librdkafka тянет ssl/crypto голыми именами; на macOS (Homebrew) их каталога
    # нет в путях линкера, поэтому добавляем каталог самой librdkafka
    get_target_property(RDKAFKA_LOCATION RdKafka::rdkafka IMPORTED_LOCATION)
    if(RDKAFKA_LOCATION)
        get_filename_component(RDKAFKA_LIB_DIR "${RDKAFKA_LOCATION}" DIRECTORY)
        target_link_directories(test_broker PRIVATE "${RDKAFKA_LIB_DIR}")
    endif()
    gtest_discover_tests(test_broker)

    # TEST_SERVER
    add_executable(test_server test_server.cpp)
    target_include_directories(test_server PRIVATE ../src)
    target_link_libraries(test_server PRIVATE spaceship CppKafka::cppkafka GTest::gmock_main)
    target_compile_features(test_server PUBLIC cxx_std_20)

    if(RDKAFKA_LOCATION)
        get_filename_component(RDKAFKA_LIB_DIR "${RDKAFKA_LOCATION}" DIRECTORY)
        target_link_directories(test_server PRIVATE "${RDKAFKA_LIB_DIR}")
    endif()
else()
    message(STATUS "CppKafka not found: test_broker is disabled")
endif()
