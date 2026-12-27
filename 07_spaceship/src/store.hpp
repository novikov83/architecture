#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "ioc.hpp"

// Потокобезопасное хранилище объектов по строковому идентификатору.
// Объекты хранятся через shared_ptr, поэтому полученная из реестра
// ссылка остаётся валидной независимо от хранилища.
template<typename T>
class Store {
    std::map<std::string, std::shared_ptr<T>>  _items;
    std::mutex                                 _mutex;

public:
    std::shared_ptr<T> Add(std::string id, std::shared_ptr<T> item) {
        if (!item) {throw std::invalid_argument("Store: item is null");}
        std::lock_guard lock(_mutex);
        auto [it, inserted] = _items.try_emplace(std::move(id), std::move(item));
        if (!inserted) {throw std::invalid_argument("Store: id already exists");}
        return it->second;
    }

    std::shared_ptr<T> Get(const std::string& id) {
        std::lock_guard lock(_mutex);
        auto it = _items.find(id);
        if (it == _items.end()) {throw std::out_of_range("Store: item '" + id + "' not found");}
        return it->second;
    }
};

// Регистрирует в IoC фабрики "Store.<name>.Add" (std::string id, shared_ptr<T>), "Store.<name>.Get" (std::string id)
// и "Store.<name>.Create" (std::string id, параметры...). Create передаёт все свои аргументы
// в фабрику "<name>" одним значением Arg (набор аргументов), её нужно зарегистрировать
// отдельно. Фабрика "<name>" достаёт аргументы через arg[0].Get<Arg>().
template<typename T>
void RegisterStore(IoC& ioc, const std::string& name, std::shared_ptr<Store<T>> store) {
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store." + name + ".Add", [name, store](IoC&, const Arg& arg) {
        if (arg.size() != 2) {throw std::invalid_argument("Store." + name + ".Add expects (std::string id, shared_ptr<T>)");}
        return store->Add(arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<T>>());
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store." + name + ".Get", [store](IoC&, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Get expects (std::string id)");}
        return store->Get(arg[0].Get<std::string>());
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store." + name + ".Create", [name, store](IoC& container, const Arg& arg) {
        if (arg.empty()) {throw std::invalid_argument("Store." + name + ".Create expects (std::string id, params...)");}
        auto item = container.resolve<std::shared_ptr<T>>(name, arg);
        return store->Add(arg[0].Get<std::string>(), item);
    })->Execute();
}

template<typename T>
void RegisterStore(std::shared_ptr<IoC> ioc, const std::string& name, std::shared_ptr<Store<T>> store) {
    RegisterStore<T>(*ioc, name, std::move(store));
}
