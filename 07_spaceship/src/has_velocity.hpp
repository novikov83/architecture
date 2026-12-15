#pragma once
#include <memory>

#include "vector.hpp"
#include "universal.hpp"
#include "command.hpp"
#include "adapter.hpp"

class IoC;

// интерфейс для объекта, который имеет вектор мгновенной скорости
class ADAPTER_INTERFACE IHasVelocity {
public:
    virtual void    setVelocity(const Vector& v) = 0;
    virtual Vector  getVelocity() const = 0;

    virtual ~IHasVelocity() = default;
};

// команда установки вектора мгновенной скорости
// shared_ptr, как у MoveCommand2: IoC возвращает команду из фабрики
class SetVelocityCommand: public ICommand {
    std::shared_ptr<IHasVelocity>   _obj;
    Vector                          _velocity;
public:
    SetVelocityCommand(std::shared_ptr<IHasVelocity> obj, Vector velocity);

    void Execute() override;
    ~SetVelocityCommand() override = default;
};

// регистрирует в IoC методы UniversalItem.IHasVelocity.*, которые вызывает адаптер IHasVelocity
void RegisterHasVelocityCommands(IoC& ioc);
