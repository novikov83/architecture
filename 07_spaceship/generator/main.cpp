#include "ast_analyzer.hpp"
#include "generator.hpp"

#include <clang/AST/ASTConsumer.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>

#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>

#include <llvm/Support/CommandLine.h>
#include <llvm/Support/raw_ostream.h>

#include <memory>
#include <string>
#include <vector>

// Опции командной строки
static llvm::cl::OptionCategory GeneratorCategory(
    "generator options"
);
// Опция задающая папку для сгенерированного кода
static llvm::cl::opt<std::string> OutputDirectory(
    "output-dir",                                   // название опции (--output-dir)
    llvm::cl::desc("Generated files directory"),    // описание
    llvm::cl::init("generated"),                    // значение по-умолчанию
    llvm::cl::cat(GeneratorCategory)                // привязка
);


class GeneratorConsumer: public clang::ASTConsumer
{
    std::vector<ClassInfo>& _all_classes;

public:
    GeneratorConsumer(std::vector<ClassInfo>& all_classes): _all_classes(all_classes) {}

    // Вызывается когда AST готов
    void HandleTranslationUnit(clang::ASTContext& context) override {
        AstAnalyzer analyzer(context);

        // запуск обхода AST
        analyzer.TraverseDecl(context.getTranslationUnitDecl());

        const auto& classes = analyzer.get_classes();
        _all_classes.insert(_all_classes.end(), classes.begin(), classes.end());
    }
};


// clang вызывает мой CreateASTConsumer() для каждого файла
class GeneratorAction: public clang::ASTFrontendAction
{
    std::vector<ClassInfo>& _all_classes;
public:
    GeneratorAction(std::vector<ClassInfo>& all_classes): _all_classes(all_classes) {}

    std::unique_ptr<clang::ASTConsumer> CreateASTConsumer(clang::CompilerInstance&, llvm::StringRef) override {
        return std::make_unique<GeneratorConsumer>(_all_classes);
    }
};

// Фабрика по созданию моего GeneratorAction
class GeneratorActionFactory: public clang::tooling::FrontendActionFactory {
    std::vector<ClassInfo>& _all_classes;

public:
    explicit GeneratorActionFactory(std::vector<ClassInfo>& all_classes): _all_classes(all_classes) {}

    std::unique_ptr<clang::FrontendAction> create() override {
        return std::make_unique<GeneratorAction>(_all_classes);
    }
};

int main(int argc, const char** argv)
{
    auto parser_result =
        clang::tooling::CommonOptionsParser::create(
            argc,
            argv,
            GeneratorCategory
        );

    if (!parser_result) {
        llvm::errs()
            << llvm::toString(parser_result.takeError())
            << "\n";

        return 1;
    }

    auto& options = parser_result.get();

    // Создание tool который и будет выполнять всю работу
    clang::tooling::ClangTool tool(
        options.getCompilations(),
        options.getSourcePathList()
    );

    // Все найденные классы из всех файлов
    std::vector<ClassInfo> all_classes;
    // Собственная фабрика
    GeneratorActionFactory factory(all_classes);

    // Проход по всем файлам и вызов моего GeneratorAction
    int result = tool.run(&factory);

    if (result != 0) {
        return result;
    }

    // Генерация выполняется только после анализа всех файлов
    Generator generator(OutputDirectory.getValue());

    generator.generate_head();

    for (const auto& class_info : all_classes) {
        llvm::outs()
            << "Generating adapter for: "
            << class_info._qualified_name
            << "\n";

        generator.generate(class_info);
    }

    generator.generate_tail();

    return 0;
}
