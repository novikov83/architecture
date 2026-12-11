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
    std::shared_ptr<UniversalItem> _obj;
    IoC&                           _ioc;

public:
    IClassAdapter(IoC& ioc, std::shared_ptr<UniversalItem> obj): _ioc(ioc), _obj(std::move(obj)) {}

    void setValue(int newValue) {
        _ioc.resolve<std::shared_ptr<ICommand>>("UniversalItem.MyNameSpace.IClass.setValue", _obj, newValue)->Execute();
    }

    int getValue() const {
        return _ioc.resolve<int>("UniversalItem.MyNameSpace.IClass.getValue", _obj);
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

// Ключ IoC должен содержать имя интерфейса, иначе одинаковые методы
// из разных интерфейсов регистрируются под одним ключом
TEST_F(GeneratorTest, GeneratesUniqueKeysForDifferentInterfaces)
{
    ClassInfo first_info;
    first_info._name = "IClass";
    first_info._namespace = "MyNameSpace";
    first_info._header_path = "iclass.hpp";

    MethodInfo first_getter;
    first_getter._name = "getValue";
    first_getter._return_type = "int";
    first_getter._is_const = true;

    first_info._methods.push_back(first_getter);

    ClassInfo second_info;
    second_info._name = "IOther";
    second_info._namespace = "MyNameSpace";
    second_info._header_path = "iother.hpp";

    MethodInfo second_getter;
    second_getter._name = "getValue";
    second_getter._return_type = "int";
    second_getter._is_const = true;

    second_info._methods.push_back(second_getter);

    {
        Generator generator(test_dir);
        generator.generate(first_info);
        generator.generate(second_info);
    }

    const std::string first_actual = read_file("IClassAdapter.hpp");
    const std::string first_expected = R"(#pragma once

#include <ioc.hpp>
#include "iclass.hpp"

namespace MyNameSpace {

class IClassAdapter: public IClass
{
    std::shared_ptr<UniversalItem> _obj;
    IoC&                           _ioc;

public:
    IClassAdapter(IoC& ioc, std::shared_ptr<UniversalItem> obj): _ioc(ioc), _obj(std::move(obj)) {}

    int getValue() const {
        return _ioc.resolve<int>("UniversalItem.MyNameSpace.IClass.getValue", _obj);
    }

};

} // namespace MyNameSpace

template<>
struct AdapterName<MyNameSpace::IClass>
{
    static constexpr const char* value = "Adapter.IClass";
};

)";

    EXPECT_EQ(first_actual, first_expected);

    const std::string second_actual = read_file("IOtherAdapter.hpp");
    const std::string second_expected = R"(#pragma once

#include <ioc.hpp>
#include "iother.hpp"

namespace MyNameSpace {

class IOtherAdapter: public IOther
{
    std::shared_ptr<UniversalItem> _obj;
    IoC&                           _ioc;

public:
    IOtherAdapter(IoC& ioc, std::shared_ptr<UniversalItem> obj): _ioc(ioc), _obj(std::move(obj)) {}

    int getValue() const {
        return _ioc.resolve<int>("UniversalItem.MyNameSpace.IOther.getValue", _obj);
    }

};

} // namespace MyNameSpace

template<>
struct AdapterName<MyNameSpace::IOther>
{
    static constexpr const char* value = "Adapter.IOther";
};

)";

    EXPECT_EQ(second_actual, second_expected);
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
        [](IoC& ioc, const Arg& arg) -> IoCValue
        {
            auto obj = arg[0].Get<std::shared_ptr<UniversalItem>>();

            return std::shared_ptr<MyNameSpace::IClass>(std::make_shared<MyNameSpace::IClassAdapter>(ioc, obj));
        }
    )->Execute();

}
)";

    EXPECT_EQ(actual, expected);
}
