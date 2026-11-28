#pragma once

#include <string>
#include <vector>

struct ArgumentInfo
{
    std::string _name;
    std::string _type;
};

struct MethodInfo
{
    std::string _name;
    std::string _return_type;

    std::vector<ArgumentInfo> _argument;

    bool _is_const = false;
    bool _is_volatile = false;
    bool _is_noexcept = false;

    std::string _ref_qualifier;
};

struct ClassInfo
{
    std::string _name;
    std::string _namespace;
    std::string _qualified_name;
    std::string _header_path;

    std::vector<MethodInfo> _methods;
};
