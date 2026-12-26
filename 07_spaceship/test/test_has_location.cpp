#include <gtest/gtest.h>

#include <spaceship.hpp>
#include <point.hpp>
#include <thread.hpp>
#include <store.hpp>
#include <ioc.hpp>

#include <adapter.hpp>
#include <generated.hpp>
#include <register.hpp>

class HasLocationTest: public ::testing::Test {
protected:
    std::shared_ptr<Scope> _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    std::shared_ptr<IoC>                    _ioc = std::make_shared<IoC>(_root_scope);
    std::shared_ptr<Store<UniversalItem>>   _item_store = std::make_shared<Store<UniversalItem>>();
    std::shared_ptr<Store<std::atomic_int>> _token_store = std::make_shared<Store<std::atomic_int>>();

    void SetUp() override {
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SpaceShip", [](IoC&, const Arg& arg) {
            if (arg.size() != 0) {throw std::invalid_argument("SpaceShip expects ()");}
            return std::shared_ptr<UniversalItem>(std::make_shared<SpaceShip>());
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem", [](IoC& container, const Arg&) {
            return container.resolve<std::shared_ptr<UniversalItem>>("SpaceShip");
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SetLocationCommand", [](IoC&, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<SetLocationCommand>(arg[0].Get<std::shared_ptr<IHasLocation>>(), arg[1].Get<Point>()));
        })->Execute();
        RegisterStore<UniversalItem>(_ioc, "UniversalItem", _item_store);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveToken", [](IoC&, const Arg&) {
            return std::make_shared<std::atomic_int>(0);
        })->Execute();
        RegisterStore<std::atomic_int>(_ioc, "MoveToken", _token_store);
        auto next_ship_id = std::make_shared<int>(0);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextShipId", [next_ship_id](IoC&, const Arg&) {
            return ++(*next_ship_id);
        })->Execute();
        RegisterHasLocationCommands(*_ioc);
        RegisterAdapters(*_ioc);
    }
};

// команда создания кладет в стор корабль с координатами, которые заданы через адаптер IHasLocation
TEST_F(HasLocationTest, CreateShipStoresItemWithLocation)
{
    CreateShipCommand(*_ioc, Point(12, 5)).Execute();

    auto item = _item_store->Get("Ship1");
    EXPECT_EQ(item->getProperty<Point>("Location"), Point(12, 5));
}

// сгенерированный адаптер IHasLocation читает и пишет свойство "Location" объекта
TEST_F(HasLocationTest, AdapterReadsAndWritesLocation)
{
    std::shared_ptr<UniversalItem> item = std::make_shared<SpaceShip>();

    std::shared_ptr<IHasLocation> adapter = _ioc->resolve<std::shared_ptr<IHasLocation>>(AdapterKey<IHasLocation>(), item);
    adapter->setLocation(Point(1, 2));

    EXPECT_EQ(adapter->getLocation(), Point(1, 2));
    EXPECT_EQ(item->getProperty<Point>("Location"), Point(1, 2));
}

// каждый корабль получает свой id и сохраняет свои координаты
TEST_F(HasLocationTest, EachShipGetsOwnIdAndLocation)
{
    CreateShipCommand(*_ioc, Point(0, 0)).Execute();
    CreateShipCommand(*_ioc, Point(3, 3)).Execute();

    EXPECT_EQ(_item_store->Get("Ship1")->getProperty<Point>("Location"), Point(0, 0));
    EXPECT_EQ(_item_store->Get("Ship2")->getProperty<Point>("Location"), Point(3, 3));
}
