#pragma once
#include "point.hpp"
#include "vector.hpp"
#include "universal.hpp"
#include "command.hpp"
#include "adapter.hpp"

class IoC;

// интерфейс для объекта, который в данный момент движется прямолинейно
class ADAPTER_INTERFACE IMoving {
public:
    virtual void    setLocation(const Point& p) = 0;
    virtual Point   getLocation() const = 0;
    virtual Vector  getVelocity() const = 0;

    virtual ~IMoving() = default;
};

// адаптер
class MovingAdapter: public IMoving {
    UniversalItem& _obj;
public:
    MovingAdapter(UniversalItem& obj);

    void    setLocation(const Point& newLocation) override;
    Point   getLocation() const override;
    Vector  getVelocity() const override;

    ~MovingAdapter() override;
};

// класс выполняющий перемещение
class MoveCommand: public ICommand {
    IMoving& _obj;
public:
    MoveCommand(IMoving& obj);

    void Execute() override;
    ~MoveCommand() override = default;
};

// Версия 2
// Вместо ссылки надо использовать shared_ptr<>
// Это позволит избежать весячих ссылок 
// и упростит работу std::any (не умеет хорошо работать со ссылками)
class MoveCommand2: public ICommand {
    std::shared_ptr<IMoving> _obj;
public:
    MoveCommand2(std::shared_ptr<IMoving> obj);

    void Execute() override;
    ~MoveCommand2() override = default;
};

// регистрирует в IoC методы UniversalItem.IMoving.*, которые вызывает адаптер IMoving
void RegisterMovingItemCommands(IoC& ioc);

// Тестовый интерфейс и тестовая реализация для генератора
class ADAPTER_INTERFACE IClass {
public:
    virtual void    setValue(int newValue) = 0;
    virtual int     getValue() const = 0;

    virtual void    finish() = 0;

    virtual ~IClass() = default;
};
class ClassA: public ICommand {
    std::shared_ptr<IClass> _obj;
public:
    ClassA(std::shared_ptr<IClass> obj): _obj(obj) {}

    void Execute() override
    {
        int value = _obj->getValue();
        _obj->setValue(value + 1);
        _obj->finish();
    }

    ~ClassA() override = default;
};
