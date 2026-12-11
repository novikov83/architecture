#include <gtest/gtest.h>

#include <spaceship.hpp>
#include <point.hpp>
#include <vector.hpp>
#include <thread.hpp>
#include <store.hpp>
#include <ioc.hpp>
#include <move.hpp>
#include <has_velocity.hpp>

#include <adapter.hpp>
#include <generated.hpp>
#include <register.hpp>

class HasVelocityTest: public ::testing::Test {
protected:
    std::shared_ptr<Scope> _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    std::shared_ptr<IoC>                    _ioc = std::make_shared<IoC>(_root_scope);
    std::shared_ptr<Store<UniversalItem>>   _item_store = std::make_shared<Store<UniversalItem>>();

    void SetUp() override {
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SpaceShip", [](IoC&, const Arg& arg) {
            if (arg.size() != 0) {throw std::invalid_argument("SpaceShip expects ()");}
            return std::shared_ptr<UniversalItem>(std::make_shared<SpaceShip>());
        })->Execute();
        RegisterStore<UniversalItem>(_ioc, "UniversalItem", _item_store);
        RegisterHasVelocityCommands(*_ioc);
        RegisterMovingItemCommands(*_ioc);
        RegisterAdapters(*_ioc);
    }
};

// сгенерированный адаптер IHasVelocity читает и пишет свойство "Velocity" объекта
TEST_F(HasVelocityTest, AdapterReadsAndWritesVelocity)
{
    std::shared_ptr<UniversalItem> item = std::make_shared<SpaceShip>();

    std::shared_ptr<IHasVelocity> adapter = _ioc->resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);
    adapter->setVelocity(Vector(-7, 3));

    EXPECT_EQ(adapter->getVelocity(), Vector(-7, 3));
    EXPECT_EQ(item->getProperty<Vector>("Velocity"), Vector(-7, 3));
}

// команда устанавливает вектор скорости через адаптер IHasVelocity
TEST_F(HasVelocityTest, SetVelocityCommandSetsVelocity)
{
    std::shared_ptr<UniversalItem> item = std::make_shared<SpaceShip>();
    std::shared_ptr<IHasVelocity> adapter = _ioc->resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);

    SetVelocityCommand(adapter, Vector(-7, 3)).Execute();

    EXPECT_EQ(item->getProperty<Vector>("Velocity"), Vector(-7, 3));
}

// установка скорости, а затем движение: корабль из (12, 5) приходит в (5, 8)
TEST_F(HasVelocityTest, SetVelocityThenMoveChangesLocation)
{
    std::shared_ptr<UniversalItem> item = std::make_shared<SpaceShip>();
    item->setProperty<Point>("Location", Point(12, 5));

    std::shared_ptr<IHasVelocity> velocity_adapter = _ioc->resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);
    std::shared_ptr<IMoving> moving_adapter = _ioc->resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), item);

    SetVelocityCommand(velocity_adapter, Vector(-7, 3)).Execute();
    MoveCommand2(moving_adapter).Execute();

    EXPECT_EQ(item->getProperty<Point>("Location"), Point(5, 8));
}
