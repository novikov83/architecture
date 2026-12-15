#pragma once

#include <string>

// Метка для генератора адаптеров: генерируются только помеченные интерфейсы.
// GCC не знает атрибут annotate, поэтому под ним макрос пустой
#if defined(__clang__)
#define ADAPTER_INTERFACE __attribute__((annotate("adapter")))
#else
#define ADAPTER_INTERFACE
#endif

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
