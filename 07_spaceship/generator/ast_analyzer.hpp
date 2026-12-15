#pragma once

#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/AST/ASTContext.h>

#include "classinfo.hpp"

class AstAnalyzer: public clang::RecursiveASTVisitor<AstAnalyzer>
{
    clang::ASTContext&      _context;
    std::vector<ClassInfo>  _classes;

public:
    explicit AstAnalyzer(clang::ASTContext& context);

    // Метод визитора (вызывается при каждом посещении нового класса)
    bool VisitCXXRecordDecl(clang::CXXRecordDecl* declaration);
    const std::vector<ClassInfo>& get_classes() const;

private:
    std::string get_namespace(const clang::DeclContext* context) const;
    std::string get_header_path(clang::SourceLocation location) const;
    bool is_marked(const clang::CXXRecordDecl* declaration) const;
    MethodInfo parse_method(const clang::CXXMethodDecl* method) const;
};
