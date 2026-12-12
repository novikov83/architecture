#include <stdexcept>
#include <iostream>

#include "move.hpp"
#include "ioc.hpp"
#include "log_time.hpp"

// MovingAdapter
MovingAdapter::MovingAdapter(UniversalItem& obj): _obj(obj)
{};

void MovingAdapter::setLocation(const Point& newLocation)
{
    _obj.setProperty("Location", newLocation);
};

Point MovingAdapter::getLocation() const
{
    return _obj.getProperty<Point>("Location");
};

Vector MovingAdapter::getVelocity() const
{
    return _obj.getProperty<Vector>("Velocity");
};

MovingAdapter::~MovingAdapter()
{};

// MoveCommand
MoveCommand::MoveCommand(IMoving& obj): _obj{obj}
{};

void MoveCommand::Execute()
{
    Vector v = _obj.getVelocity();
    if (v.getDx() == 0 && v.getDy() == 0) {
        throw(std::logic_error(""));
    }
    _obj.setLocation(_obj.getLocation() + v);
};

// MoveCommand2
MoveCommand2::MoveCommand2(std::shared_ptr<IMoving> obj): _obj{obj}
{};

void MoveCommand2::Execute()
{
    Vector v = _obj->getVelocity();
    if (v.getDx() == 0 && v.getDy() == 0) {
        throw(std::logic_error(""));
    }
    _obj->setLocation(_obj->getLocation() + v);

    Log() << "MOVE with velocity (" << v.getDx() << ", " << v.getDy() << ")" << std::endl;
};

// RegisterMovingItemCommands
void RegisterMovingItemCommands(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getVelocity", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getVelocity expects (std::shared_ptr<UniversalItem>)");}
        std::shared_ptr<UniversalItem> obj = arg[0].Get<std::shared_ptr<UniversalItem>>();
        return obj->getProperty<Vector>("Velocity");
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getLocation", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getLocation expects (std::shared_ptr<UniversalItem>)");}
        std::shared_ptr<UniversalItem> obj = arg[0].Get<std::shared_ptr<UniversalItem>>();
        return obj->getProperty<Point>("Location");
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.setLocation", [](IoC&, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IMoving.setLocation expects (std::shared_ptr<UniversalItem>, Point)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<Point>>(
            arg[0].Get<std::shared_ptr<UniversalItem>>(),
            "Location",
            arg[1].Get<Point>()
        ));
    })->Execute();
}
