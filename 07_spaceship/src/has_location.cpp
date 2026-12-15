#include <stdexcept>
#include "has_location.hpp"
#include "ioc.hpp"

// SetLocationCommand
SetLocationCommand::SetLocationCommand(std::shared_ptr<IHasLocation> obj, Point location): _obj{obj}, _location{location}
{};

void SetLocationCommand::Execute()
{
    _obj->setLocation(_location);
};

// RegisterHasLocationCommands
void RegisterHasLocationCommands(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IHasLocation.getLocation", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IHasLocation.getLocation expects (std::shared_ptr<UniversalItem>)");}
        std::shared_ptr<UniversalItem> obj = arg[0].Get<std::shared_ptr<UniversalItem>>();
        return obj->getProperty<Point>("Location");
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IHasLocation.setLocation", [](IoC&, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IHasLocation.setLocation expects (std::shared_ptr<UniversalItem>, Point)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<Point>>(
            arg[0].Get<std::shared_ptr<UniversalItem>>(),
            "Location",
            arg[1].Get<Point>()
        ));
    })->Execute();
}
