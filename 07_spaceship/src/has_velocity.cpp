#include <stdexcept>
#include "has_velocity.hpp"
#include "ioc.hpp"

// SetVelocityCommand
SetVelocityCommand::SetVelocityCommand(std::shared_ptr<IHasVelocity> obj, Vector velocity): _obj{obj}, _velocity{velocity}
{};

void SetVelocityCommand::Execute()
{
    _obj->setVelocity(_velocity);
};

// RegisterHasVelocityCommands
void RegisterHasVelocityCommands(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IHasVelocity.getVelocity", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IHasVelocity.getVelocity expects (std::shared_ptr<UniversalItem>)");}
        std::shared_ptr<UniversalItem> obj = arg[0].Get<std::shared_ptr<UniversalItem>>();
        return obj->getProperty<Vector>("Velocity");
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IHasVelocity.setVelocity", [](IoC&, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IHasVelocity.setVelocity expects (std::shared_ptr<UniversalItem>, Vector)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<Vector>>(
            arg[0].Get<std::shared_ptr<UniversalItem>>(),
            "Velocity",
            arg[1].Get<Vector>()
        ));
    })->Execute();
}
