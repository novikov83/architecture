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
    adapter.hpp
    thread.hpp
)

target_compile_features(spaceship PUBLIC cxx_std_20)

# Подключение сгенерированного кода
target_include_directories(spaceship PRIVATE "${GENERATED_DIR}")
add_dependencies(spaceship generate-adapters)
