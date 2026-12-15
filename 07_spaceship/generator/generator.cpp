#include "generator.hpp"

#include <stdexcept>
#include <utility>

Generator::Generator(std::filesystem::path output_directory)
    : _output_directory(std::move(output_directory))
{
    std::filesystem::create_directories(_output_directory);
    auto file_path = _output_directory / "generated.hpp";
    _main_output.open(file_path, std::ios::app);
    if (!_main_output.is_open()) {
        throw std::runtime_error("Cannot create file '" + file_path.string() + "'");
    }

    file_path = _output_directory / "register.hpp";
    _register_output.open(file_path);
    if (!_register_output.is_open()) {
        throw std::runtime_error("Cannot create file '" + file_path.string() + "'");
    }
}

void Generator::generate_head()
{
    _register_output << "inline void RegisterAdapters(IoC& ioc)\n";
    _register_output << "{\n";
}

void Generator::generate(const ClassInfo& class_info)
{
    const std::string adapter_name = class_info._name + "Adapter";
    // имя интерфейса входит в ключ, чтобы методы с одинаковыми именами
    // из разных интерфейсов не конфликтовали
    const std::string interface_name = class_info._namespace.empty()
        ? class_info._name
        : class_info._namespace + "." + class_info._name;
    const auto file_path = _output_directory / (adapter_name + ".hpp");

    _main_output << "#include \"" << file_path.string() << "\"\n";

    std::ofstream output(file_path);
    if (!output.is_open()) {
        throw std::runtime_error("Cannot create file '" + file_path.string() + "'");
    }

    output << "#pragma once\n\n";

    output << "#include <ioc.hpp>\n";
    output << "#include \""
           << class_info._header_path
           << "\"\n\n";

    generate_namespace_open(output, class_info._namespace);

    output << "class " << adapter_name << ": public " << class_info._name << "\n{\n";
    output << "    std::shared_ptr<UniversalItem> _obj;\n";
    output << "    IoC&                           _ioc;\n\n";
    output << "public:\n";
    output << "    " << adapter_name << "(IoC& ioc, std::shared_ptr<UniversalItem> obj): _ioc(ioc), _obj(std::move(obj)) {}\n\n";

    for (const auto& method : class_info._methods) {
        generate_method(output, method, interface_name);
    }

    output << "};\n";

    generate_namespace_close(output, class_info._namespace);

    // Специализация AdapterName должна находиться в глобальном пространстве
    // имён, поэтому для классов из namespace имя класса квалифицируется
    generate_adaptername(output, class_info._name, class_info._namespace);

    // Генерация регистраторов для адаптеров
    const std::string qualified_name = class_info._namespace.empty()
        ? class_info._name
        : class_info._namespace + "::" + class_info._name;
    const std::string qualified_adapter_name = class_info._namespace.empty()
        ? adapter_name
        : class_info._namespace + "::" + adapter_name;

    _register_output << "    ioc.resolve<std::shared_ptr<ICommand>>(\n";
    _register_output << "        \"IoC.Register\",\n";
    _register_output << "        AdapterKey<" << qualified_name << ">(),\n";
    _register_output << "        [](IoC& ioc, const Arg& arg) -> IoCValue\n";
    _register_output << "        {\n";
    _register_output << "            auto obj = arg[0].Get<std::shared_ptr<UniversalItem>>();\n";
    _register_output << "\n";
    _register_output << "            return std::shared_ptr<" << qualified_name << ">(std::make_shared<" << qualified_adapter_name << ">(ioc, obj));\n";
    _register_output << "        }\n";
    _register_output << "    )->Execute();\n\n";
}

void Generator::generate_tail()
{
    _register_output << "}\n";
}

// PRIVATE:
void Generator::generate_namespace_open(std::ostream& output, const std::string& namespace_name) const
{
    if (namespace_name.empty()) {
        return;
    }

    output << "namespace " << namespace_name << " {\n\n";
}

void Generator::generate_namespace_close(std::ostream& output, const std::string& namespace_name) const
{
    if (namespace_name.empty()) {
        return;
    }

    output << "\n} // namespace " << namespace_name << "\n";
}

void Generator::generate_method(std::ostream& output, const MethodInfo& method, const std::string& interface_name) const
{
    if (method._argument.size() > 1) {
        // аргумент метода должен быть один
        throw(std::runtime_error("Max argument may be 1"));
    }

    bool return_value = method._return_type != "void" ? true : false;

    output << "    " << method._return_type << " " << method._name << "(";

    std::string argument_name;
    if (method._argument.size() > 0) {
        argument_name = method._argument[0]._name.empty() ? "arg1" : method._argument[0]._name;
        output << method._argument[0]._type << " " << argument_name;
    }

    output << ")";

    // const
    if (method._is_const) {
        output << " const";
    }

    // volatile
    if (method._is_volatile) {
        output << " volatile";
    }

    // ref qualifier
    if (!method._ref_qualifier.empty()) {
        output << " " << method._ref_qualifier;
    }

    // noexcept
    if (method._is_noexcept) {
        output << " noexcept";
    }

    output << " {\n";
    output << "        ";

    if (return_value) {
        output << "return ";
    }

    output << "_ioc.resolve";
    if (return_value) {
        output << "<" << method._return_type << ">";
    }
    else {
        output << "<std::shared_ptr<ICommand>>";
    }
    output << "(\"UniversalItem." << interface_name << "." << method._name << "\"";
    output << ", _obj";
    if (!argument_name.empty()) {
        output << ", " << argument_name;
    }
    if (return_value) {
        output << ");\n";
    }
    else {
        output << ")->Execute();\n";
    }

    output << "    }\n\n";
}

void Generator::generate_adaptername(std::ostream& output, const std::string& class_name, const std::string& namespace_name) const
{
    const std::string qualified_name = namespace_name.empty()
        ? class_name
        : namespace_name + "::" + class_name;

    output << "\n";
    output << "template<>\n";
    output << "struct AdapterName<" << qualified_name << ">\n";
    output << "{\n";
    output << "    static constexpr const char* value = \"Adapter." << class_name << "\";\n";
    output << "};\n\n";
}
