#pragma once
#include <map>
#include <memory>
#include <string>
#include <any>

#include "command.hpp"

// универсальный объект, который имеет свойства
class UniversalItem {
    std::map<std::string, std::any> _property;
public:
    template<typename T>
    T getProperty(const std::string& key) const {
        return any_cast<T>(_property.at(key));
    }

    template<typename T>
    void setProperty(const std::string& key, T value) {
        _property[key] = std::move(value);
    }
    virtual ~UniversalItem() = default;
};

// команда устанавливающая свойство объекта
template<typename ARG>
class SetPropertyCommand: public ICommand
{
    std::shared_ptr<UniversalItem>  _obj;
    std::string                     _key;
    ARG                             _arg;
public:
    SetPropertyCommand(std::shared_ptr<UniversalItem> obj, std::string key, ARG arg):
    _obj(obj), _key(std::move(key)), _arg(std::move(arg))
    {}
    void Execute() override {
        _obj->setProperty(_key, _arg);
    }
};
