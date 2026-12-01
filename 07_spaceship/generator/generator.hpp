#pragma once

#include "classinfo.hpp"

#include <fstream>
#include <filesystem>

class Generator {
private:
    // директория для генерации
    std::filesystem::path   _output_directory;
    // глобальный include-файл (generated.hpp)
    std::ofstream           _main_output;
    // глобальный include-файл для регистрации адаптеров (register.hpp)
    std::ofstream           _register_output;

public:
    explicit Generator(std::filesystem::path output_directory);

    void generate_head();
    void generate(const ClassInfo& class_info);
    void generate_tail();

private:
    void generate_method(std::ostream& output, const MethodInfo& method, const std::string& interface_name) const;
    void generate_namespace_open(std::ostream& output, const std::string& namespace_name) const;
    void generate_namespace_close(std::ostream& output, const std::string& namespace_name) const;
    void generate_adaptername(std::ostream& output, const std::string& class_name, const std::string& namespace_name) const;
};
