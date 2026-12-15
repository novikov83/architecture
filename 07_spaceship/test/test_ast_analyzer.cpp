#include <gtest/gtest.h>

#include "ast_analyzer.hpp"

#include <clang/AST/ASTContext.h>

#include <clang/Tooling/Tooling.h>

#include <memory>
#include <string>
#include <vector>

// Вспомогательная функция для анализа кода
std::vector<ClassInfo> analyze_code(const std::string& code)
{
    auto ast = clang::tooling::buildASTFromCode(code);

    if (!ast) {
        throw std::runtime_error("Failed to build AST");
    }

    AstAnalyzer analyzer(ast->getASTContext());

    analyzer.TraverseDecl(ast->getASTContext().getTranslationUnitDecl());

    return analyzer.get_classes();
}

TEST(AstAnalyzerTest, FindsOneClass)
{
    // Проверка с одним интерфейсом
    auto classes = analyze_code(R"(
        class __attribute__((annotate("adapter"))) IClass {
        public:
            virtual void setValue(int newValue) = 0;
            virtual int getValue() const = 0;
        };
    )");

    EXPECT_EQ(classes.size(), 1);
    EXPECT_EQ(classes[0]._name, "IClass");
    EXPECT_EQ(classes[0]._qualified_name, "IClass");

    EXPECT_EQ(classes[0]._methods.size(), 2);
    EXPECT_EQ(classes[0]._methods[0]._name, "setValue");
    EXPECT_EQ(classes[0]._methods[1]._name, "getValue");

    // setValue:
    EXPECT_FALSE(classes[0]._methods[0]._is_const);
    EXPECT_FALSE(classes[0]._methods[0]._is_noexcept);
    EXPECT_FALSE(classes[0]._methods[0]._is_volatile);
    EXPECT_EQ(classes[0]._methods[0]._ref_qualifier, "");
    EXPECT_EQ(classes[0]._methods[0]._return_type, "void");
    EXPECT_EQ(classes[0]._methods[0]._argument[0]._name, "newValue");
    EXPECT_EQ(classes[0]._methods[0]._argument[0]._type, "int");
    // getValue:
    EXPECT_TRUE(classes[0]._methods[1]._is_const);
    EXPECT_FALSE(classes[0]._methods[1]._is_noexcept);
    EXPECT_FALSE(classes[0]._methods[1]._is_volatile);
    EXPECT_EQ(classes[0]._methods[1]._ref_qualifier, "");
    EXPECT_EQ(classes[0]._methods[1]._return_type, "int");
    EXPECT_TRUE(classes[0]._methods[1]._argument.empty());
}
TEST(AstAnalyzerTest, FindNoVirtual)
{
    // Проверка, что обычный класс не попадает
    auto classes = analyze_code(R"(
        class Class {
        public:
            void virtual setValue(int newValue);
        };
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, FindsMultipleClasses)
{
    // Проверка с несколькими интерфейсами
    auto classes = analyze_code(R"(
        class __attribute__((annotate("adapter"))) IClassA {
        public:
            virtual void setValue(int newValue) = 0;
        };
        class __attribute__((annotate("adapter"))) IClassB {
        public:
            virtual void setValue(int newValue) = 0;
        };
        class __attribute__((annotate("adapter"))) IClassC {
        public:
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_EQ(classes.size(), 3);

    EXPECT_EQ(classes[0]._qualified_name, "IClassA");
    EXPECT_EQ(classes[1]._qualified_name, "IClassB");
    EXPECT_EQ(classes[2]._qualified_name, "IClassC");
}

TEST(AstAnalyzerTest, FindsOnlyMarkedClasses)
{
    // Проверка, что непомеченный интерфейс пропускается
    auto classes = analyze_code(R"(
        class __attribute__((annotate("adapter"))) IClassA {
        public:
            virtual void setValue(int newValue) = 0;
        };
        class IClassB {
        public:
            virtual void setValue(int newValue) = 0;
        };
        class __attribute__((annotate("adapter"))) IClassC {
        public:
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_EQ(classes.size(), 2);

    EXPECT_EQ(classes[0]._qualified_name, "IClassA");
    EXPECT_EQ(classes[1]._qualified_name, "IClassC");
}

TEST(AstAnalyzerTest, SkipsUnmarkedClass)
{
    // Проверка пропускания абстрактного класса без метки
    auto classes = analyze_code(R"(
        class IClass {
        public:
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, SkipsClassWithOtherAnnotation)
{
    // Проверка пропускания класса с чужой аннотацией
    auto classes = analyze_code(R"(
        class __attribute__((annotate("other"))) IClass {
        public:
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, FindsQualifiedClassNames)
{
    // Проверка namespace
    auto classes = analyze_code(R"(
        namespace MyNamespace {
            class __attribute__((annotate("adapter"))) IClass {
            public:
                virtual void setValue(int newValue) = 0;
            };
        }
    )");

    EXPECT_EQ(classes.size(), 1);

    EXPECT_EQ(classes[0]._qualified_name, "MyNamespace::IClass");
}

TEST(AstAnalyzerTest, FindsNoClasses)
{
    // Проверка пропускания функций
    auto classes = analyze_code(R"(
        int func() {
            return 42;
        }
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, FindsLambda)
{
    // Проверка пропускания лямбд
    auto classes = analyze_code(R"(
        auto lambda = ()[] {
            return 42;
        }
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, FindsForward)
{
    // Проверка forward declaration
    auto classes = analyze_code(R"(
        class IClass;
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, SkipsClassWithoutDefaultConstructor)
{
    // Проверка пропускания абстрактного класса без конструктора по умолчанию
    auto classes = analyze_code(R"(
        class __attribute__((annotate("adapter"))) IClass {
        public:
            IClass(int value);
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_TRUE(classes.empty());
}

TEST(AstAnalyzerTest, FindsClassWithDefaultConstructor)
{
    // Проверка абстрактного класса с конструктором по умолчанию
    auto classes = analyze_code(R"(
        class __attribute__((annotate("adapter"))) IClass {
        public:
            IClass() = default;
            virtual void setValue(int newValue) = 0;
        };
    )");

    EXPECT_EQ(classes.size(), 1);
    EXPECT_EQ(classes[0]._qualified_name, "IClass");
}
