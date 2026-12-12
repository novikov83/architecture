#pragma once
#include "point.hpp"
#include "universal.hpp"
#include "adapter.hpp"

class IoC;

// интерфейс для объекта, который имеет положение в пространстве
class ADAPTER_INTERFACE IHasLocation {
public:
    virtual void    setLocation(const Point& p) = 0;
    virtual Point   getLocation() const = 0;

    virtual ~IHasLocation() = default;
};

// команда установки текущего положения
class SetLocationCommand: public ICommand {
    std::shared_ptr<IHasLocation>   _obj;
    Point                           _location;
public:
    SetLocationCommand(std::shared_ptr<IHasLocation> obj, Point location);

    void Execute() override;
    ~SetLocationCommand() override = default;
};

// регистрирует в IoC методы UniversalItem.IHasLocation.*, которые вызывает адаптер IHasLocation
void RegisterHasLocationCommands(IoC& ioc);
