#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "generator.hpp"

class GeneratorTest : public ::testing::Test {
protected:
    std::filesystem::path test_dir;

    void SetUp() override {
        test_dir = std::filesystem::temp_directory_path() / "GeneratorTests";

        std::filesystem::remove_all(test_dir);
        std::filesystem::create_directories(test_dir);
    }

    void TearDown() override {
        std::filesystem::remove_all(test_dir);
    }

    std::string read_file(const std::string& filename) {
        std::ifstream file(test_dir / filename);

        std::stringstream buffer;
        buffer << file.rdbuf();

        return buffer.str();
    }
};

TEST_F(GeneratorTest, CreatesOutputFiles)
{
    {
        Generator generator(test_dir);
    }

    EXPECT_TRUE(std::filesystem::exists(test_dir / "generated.hpp"));
    EXPECT_TRUE(std::filesystem::exists(test_dir / "register.hpp"));
}

TEST_F(GeneratorTest, GeneratesRegisterHeader)
{
    {
        Generator generator(test_dir);

        generator.generate_head();
        generator.generate_tail();
    }

    const std::string content = read_file("register.hpp");
    const std::string expect = R"(inline void RegisterAdapters(IoC& ioc)
{
}
)";

    EXPECT_EQ(content, expect);
}

// Задание 1. Необходимо по нему сгенерировать следующий класс
TEST_F(GeneratorTest, GenerateAdapter)
{
    ClassInfo info;
    info._name = "IClass";
    info._namespace = "MyNameSpace";
    info._header_path = "iclass.hpp";

    MethodInfo setter;
    setter._name = "setValue";
    setter._return_type = "void";
    ArgumentInfo arg;
    arg._name = "newValue";
    arg._type = "int";

    setter._argument.push_back(arg);

    MethodInfo getter;
    getter._name = "getValue";
    getter._return_type = "int";
    getter._is_const = true;

    info._methods.push_back(setter);
    info._methods.push_back(getter);

    {
        Generator generator(test_dir);
        generator.generate(info);
    }

    const std::string actual = read_file("IClassAdapter.hpp");

    const std::string expected = R"(#pragma once

#include <ioc.hpp>
#include "iclass.hpp"

namespace MyNameSpace {

class IClassAdapter: public IClass
{
    UniversalItem&   _obj;
    IoC&             _ioc;

public:
    IClassAdapter(IoC& ioc, UniversalItem& obj): _ioc(ioc), _obj(obj) {}

    void setValue(int newValue) {
        _ioc.resolve<std::shared_ptr<ICommand>>("UniversalItem.setValue", &_obj, newValue)->Execute();
    }

    int getValue() const {
        return _ioc.resolve<int>("UniversalItem.getValue", &_obj);
    }

};

} // namespace MyNameSpace

template<>
struct AdapterName<MyNameSpace::IClass>
{
    static constexpr const char* value = "Adapter.IClass";
};

)";

    EXPECT_EQ(actual, expected);
}

// Сгенерированный регистратор для интерфейса из namespace должен
// использовать квалифицированные имена классов
TEST_F(GeneratorTest, GeneratesRegisterForNamespace)
{
    ClassInfo info;
    info._name = "IClass";
    info._namespace = "MyNameSpace";
    info._header_path = "iclass.hpp";

    MethodInfo getter;
    getter._name = "getValue";
    getter._return_type = "int";
    getter._is_const = true;

    info._methods.push_back(getter);

    {
        Generator generator(test_dir);
        generator.generate_head();
        generator.generate(info);
        generator.generate_tail();
    }

    const std::string actual = read_file("register.hpp");
    const std::string expected = R"(inline void RegisterAdapters(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>(
        "IoC.Register",
        AdapterKey<MyNameSpace::IClass>(),
        [](IoC& ioc, const Arg& arg) -> std::any
        {
            auto* obj = std::any_cast<UniversalItem*>(arg[0]);

            return std::shared_ptr<MyNameSpace::IClass>(std::make_shared<MyNameSpace::IClassAdapter>(ioc, *obj));
        }
    )->Execute();

}
)";

    EXPECT_EQ(actual, expected);
}
