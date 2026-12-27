#pragma once

#include <unordered_map>
#include <functional>
#include <memory>
#include <array>
#include <span>

#include <vector>
#include <string>
#include <string_view>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "command.hpp"

// Замечание к реализации:
// 1. Пришлось сделать хранилище (Скоуп) публичным, чтобы можно было
// расширять функционал новымы Командами которые будут менять
// хранилище. Алтернативный вариант - сделать публичные методы 
// доступа к хранилищу, но это ограничивает дальнейшее расширение,
// так как накладывает ограничение в использовании этих методов.
// 2. Самую первую Фабрику - Команду регистрации в IoC надо
// передавать в конструкторе Споупа. Это ограничение С++ - нет
// возможности создать объект типа по его строковому названию.

// IoCValue - значение аргумента или результата Фабрики.
// Хранит объект любого перемещаемого типа, в том числе move-only
// (например, std::unique_ptr). Копирование не поддерживается.
class IoCValue {
    template<typename T>
    static void Delete(void* value) {
        delete static_cast<T*>(value);
    }

    std::unique_ptr<void, void(*)(void*)>   _value{nullptr, nullptr};
    const std::type_info*                   _type = nullptr;

public:
    IoCValue() = default;

    template<typename T> requires (!std::is_same_v<std::decay_t<T>, IoCValue>)
    IoCValue(T&& value):
    _value(new std::decay_t<T>(std::forward<T>(value)), &Delete<std::decay_t<T>>),
    _type(&typeid(std::decay_t<T>)) {}

    IoCValue(const IoCValue&) = delete;
    IoCValue& operator=(const IoCValue&) = delete;

    IoCValue(IoCValue&& other) noexcept:
    _value(std::move(other._value)), _type(std::exchange(other._type, nullptr)) {}

    IoCValue& operator=(IoCValue&& other) noexcept {
        _value = std::move(other._value);
        _type = std::exchange(other._type, nullptr);
        return *this;
    }

    bool Holds(const std::type_info& type) const {
        return _type && *_type == type;
    }

    template<typename T>
    bool Holds() const {
        return Holds(typeid(T));
    }

    // Доступ без извлечения значения, бросает std::bad_cast при другом типе
    template<typename T>
    const T& Get() const {
        if (!Holds<T>()) {throw std::bad_cast{};}
        return *static_cast<const T*>(_value.get());
    }

    // Извлечение значения с передачей владения, бросает std::bad_cast при другом типе
    template<typename T>
    T Take() {
        if (!Holds<T>()) {throw std::bad_cast{};}
        T value = std::move(*static_cast<T*>(_value.get()));
        _value.reset();
        _type = nullptr;
        return value;
    }
};

class IoC;

// Arg - набор аргументов любого типа.
// Это просто вид на массив, который создаётся в resolve() на стеке.
using Arg = std::span<const IoCValue>;

// Factory - Фабрика создающая объекты
// может принимать любое количество аргументов,
// в том числе и не принимать аргументы совсем.
using Factory = std::function<IoCValue(IoC&, const Arg&)>;

// Прозрачный хеш: поиск по std::string_view без создания std::string
struct StringHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

// Scope - это ассоциативное хранилище "Ключ - Значение"
// где:
// Ключ - это строковый идентификатор
// Значение - это Фабрика.
// Скоупы можно выстраивать в цепочки (односвязанные списки),
// чтобы можно было общие "вещи" выносить в "общий" Скоуп, и
// не дублировать в обычных Скоупах.
class Scope {
public:
    std::shared_ptr<Scope>                                                  _parent; // указатель не Скоуп-родитель
    std::unordered_map<std::string, Factory, StringHash, std::equal_to<>>   _factory; // хранилище Фабрик

public:
    // Данный конструктор используется для создания Скоупа и 
    // привязывании его к родительсткому Скоупу, в котором уже
    // должна быть Фабрика-регистратор
    explicit Scope(std::shared_ptr<Scope> parent): _parent(parent) {};

    // Так как нет отдельного метода по добавление элемента в хранилище,
    // то этот конструктор используется для создание родительской Фабрики-регистратора
    // Фабрика-регистратор - это Команда, которая умеет добавлять элемент в хранилище
    Scope(const std::string& key, Factory factory) {
        _factory[key] = std::move(factory);
    };
};

// IoC - контейнер создающий все объекты в приложении,
// при этом скрывающий детали создания объектов:
// способ создания (new, pool ...), конкретный тип объекта,
// аргументы (зависимости) конструктора.
// Для создания IoC в приложении необходим Скоуп с уже
// добавленной Фабрикой-регистратором.
// IoC в приложении должен быть один.
// Если Фабрика должна вернуть объект, то это лямбда,
// если Фабрика не должна возвращать результат, то это Команда.
class IoC {
public:
    // В каждом новом потоке надо создать свой Скоуп,
    // который связан с первоначальным Скоупом (родителем),
    // в котором есть Фабрика-регистратор
    inline static thread_local std::shared_ptr<Scope>  _scope = nullptr; // указатель на голову списка Скоупов

public:
    IoC(std::shared_ptr<Scope> scope) {
        _scope = std::move(scope);
    };

    // Единственный публичный метод для получения объекта
    // В соответствии с SOLID максимально универсальный
    // По ключу и любому количеству аргументов, возвращает
    // объект запрошенного типа, например std::shared_ptr или std::unique_ptr.
    template<typename T, typename ... ARG>
    T resolve(std::string_view key, ARG&& ... a) {

        // Аргументы живут на стеке, без выделения памяти под вектор
        std::array<IoCValue, sizeof...(ARG)> values{Pack(std::forward<ARG>(a))...};
        const Arg arg{values};

        // Голова списка удерживается на время вызова Фабрики
        std::shared_ptr<Scope> head = _scope;
        const Factory* factory = FindFactory(head.get(), key);
        if (!factory) {
            throw std::runtime_error("IoC: factory with key '" + std::string(key) + "' not found");
        }

        IoCValue result = (*factory)(*this, arg);
        if (!result.Holds<T>()) {
            throw std::runtime_error(
                "IoC: factory with '" + std::string(key) + "' is registered with a different type than "
                + typeid(T).name()
                + " (return exactly the requested type from the factory)");
        }
        return result.Take<T>();
    };

private:
    static const Factory* FindFactory(const Scope* scope, std::string_view key) {
        for (; scope; scope = scope->_parent.get()) {
            auto it = scope->_factory.find(key);
            if (it != scope->_factory.end()) {
                return &it->second;
            }
        }
        return nullptr;
    }

    template <class F>
    static Factory MakeFactory(F f) {
        return [f = std::move(f)](IoC& ioc, const Arg& arg) mutable -> IoCValue {
            if constexpr (std::is_invocable_v<F&, IoC&, const Arg&>) {
                return IoCValue(f(ioc, arg));
            }
            else {
                return IoCValue(f(ioc));
            }
        };
    }

    template <class V>
    static IoCValue Pack(V&& v) {
        using D = std::decay_t<V>;
        // if constexpr (std::is_convertible_v<D, std::string>) {
        if constexpr (std::is_convertible_v<V, std::string>) {
            return std::string(std::forward<V>(v));
        }
        else if constexpr (std::is_invocable_v<D&, IoC&> ||
                             std::is_invocable_v<D&, IoC&, const Arg&>) {
            return MakeFactory(D(std::forward<V>(v)));
        }
        else {
            return IoCValue(std::forward<V>(v));
        }
    }

};

/* Шаблон для создания названий:
IoC.<имя> - системные
IoC.Register - регистрация в фабрике
<название класса> - создание нового объекта класса
<название шаблона>.<название типа> - создание нового объекта шаблонного класса
Store.<название типа>.Add - добавить уже созданный объект класса в стор
Store.<название типа>.Create - создание нового объекта класса в сторе
Store.<название типа>.Get - взять уже созданный объект класса из стора
*/

// Команда для регистрации новой Фабрики в IoC
class IoCRegisterCommand: public ICommand {
    IoC&                _ioc;
    const std::string   _key;
    Factory             _factory;
public:
    IoCRegisterCommand(IoC& ioc, const std::string& key, Factory factory): 
    _ioc(ioc), _key(key), _factory(factory) {}

    void Execute() override {
        _ioc._scope->_factory[_key] = _factory;
    };
    ~IoCRegisterCommand() override = default;
};

// !!! использование команды более накладно, нежели просто лямбды
// по сути команда создается временно и нужна ради одной строчки в Execute()

// Команда по изменению текущего списка Скоупов в IoC
class IoCSetScopeCommand: public ICommand {
    IoC&                    _ioc;
    std::shared_ptr<Scope>  _scope;
public:
    IoCSetScopeCommand(IoC& ioc, std::shared_ptr<Scope> scope): 
    _ioc(ioc), _scope(scope) {}

    void Execute() override {
        _ioc._scope = _scope;
    };
    ~IoCSetScopeCommand() override = default;
};

// Команда для создания Скоупа потока: новый Скоуп является потомком глобального
class IoCNewThreadScopeCommand: public ICommand {
    IoC&                    _ioc;
    std::shared_ptr<Scope>  _global;
public:
    IoCNewThreadScopeCommand(IoC& ioc, std::shared_ptr<Scope> global):
    _ioc(ioc), _global(global) {}

    void Execute() override {
        _ioc._scope = std::make_shared<Scope>(_global);
    };
    ~IoCNewThreadScopeCommand() override = default;
};

// Временно переключает скоуп текущего потока; в деструкторе возвращает прежний
class ScopeGuard {
    std::shared_ptr<Scope>  _previous;
public:
    explicit ScopeGuard(std::shared_ptr<Scope> scope): _previous(std::exchange(IoC::_scope, std::move(scope))) {}
    ~ScopeGuard() { IoC::_scope = std::move(_previous); }

    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;
};

