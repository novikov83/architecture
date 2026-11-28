#pragma once

#include <string>

template<typename T>
struct AdapterName;

// Генерируются специализации вида:
/*
template<>
struct AdapterName<IMoving>
{
    static constexpr const char* value = "Adapter.IMoving";
};
*/

template<typename T>
std::string AdapterKey()
{
    return AdapterName<T>::value;
}
