#include <gtest/gtest.h>

#include <ioc.hpp>
#include <store.hpp>

#include <string>
#include <thread>

namespace {

class Ship {
    int _id;
public:
    explicit Ship(int id): _id(id) {}
    int id() const { return _id; }
};

class Planet {
    std::string _name;
public:
    explicit Planet(std::string name): _name(std::move(name)) {}
    std::string name() const { return _name; }
};

class Station {
    int         _id;
    std::string _name;
    int         _crew;
public:
    Station(int id, std::string name, int crew): _id(id), _name(std::move(name)), _crew(crew) {}
    int id() const { return _id; }
    std::string name() const { return _name; }
    int crew() const { return _crew; }
};

}

class StoreTest: public ::testing::Test {
protected:
    // Корневой скоуп с фабрикой-регистратором (как в test_ioc->cpp)
    std::shared_ptr<Scope> _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(
            ioc,
            arg[0].Get<std::string>(),
            arg[1].Get<Factory>()
        ));
    });
    std::shared_ptr<IoC> _ioc = std::make_shared<IoC>(_root_scope);
};

TEST_F(StoreTest, AddAndGetReturnsSameObject)
{
    Store<Ship> ships;
    auto ship = std::make_shared<Ship>(1);
    ships.Add("1", ship);

    auto found = ships.Get("1");
    EXPECT_EQ(found.get(), ship.get());
    // ship, копия в реестре и found
    EXPECT_EQ(found.use_count(), 3);
}

TEST_F(StoreTest, GetMissingIdThrows)
{
    Store<Ship> ships;
    EXPECT_THROW(ships.Get("2"), std::out_of_range);
}

TEST_F(StoreTest, AddDuplicateIdThrows)
{
    Store<Ship> ships;
    ships.Add("1", std::make_shared<Ship>(1));
    EXPECT_THROW(ships.Add("1", std::make_shared<Ship>(1)), std::invalid_argument);
}

TEST_F(StoreTest, AddNullThrows)
{
    Store<Ship> ships;
    EXPECT_THROW(ships.Add("1", nullptr), std::invalid_argument);
}

TEST_F(StoreTest, IoC_AddAndGetThroughFactories)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    auto added = _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Add", "7", std::make_shared<Ship>(7));
    EXPECT_EQ(added->id(), 7);

    auto found = _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get", "7");
    EXPECT_EQ(found.get(), added.get());
}

TEST_F(StoreTest, IoC_WrongArgumentsThrow)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Add", "1"), std::invalid_argument);
    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get"), std::invalid_argument);
    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get", "1"), std::out_of_range);
}

// Разные типы хранятся в своих реестрах и не пересекаются по ключам
TEST_F(StoreTest, IoC_DifferentTypesAreSeparated)
{
    auto ships = std::make_shared<Store<Ship>>();
    auto planets = std::make_shared<Store<Planet>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);
    RegisterStore<Planet>(_ioc, "Planet", planets);

    _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Add", "1", std::make_shared<Ship>(1));
    _ioc->resolve<std::shared_ptr<Planet>>("Store.Planet.Add", "1", std::make_shared<Planet>("Earth"));

    EXPECT_EQ(_ioc->resolve<std::shared_ptr<Planet>>("Store.Planet.Get", "1")->name(), "Earth");
    EXPECT_EQ(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get", "1")->id(), 1);
    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Planet>>("Store.Ship.Get", "1"), std::runtime_error);
}

TEST_F(StoreTest, IoC_CreateWithoutParams)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Ship", [](IoC&, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Ship expects (Arg params)");}
        const Arg params = arg[0].Get<Arg>();
        if (params.size() != 1) {throw std::invalid_argument("Ship expects (std::string id)");}
        return std::make_shared<Ship>(std::stoi(params[0].Get<std::string>()));
    })->Execute();

    auto created = _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create", "5");
    EXPECT_EQ(created->id(), 5);
    EXPECT_EQ(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get", "5").get(), created.get());
}

TEST_F(StoreTest, IoC_CreateWithParams)
{
    auto stations = std::make_shared<Store<Station>>();
    RegisterStore<Station>(_ioc, "Station", stations);

    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Station", [](IoC&, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Station expects (Arg params)");}
        const Arg params = arg[0].Get<Arg>();
        if (params.size() != 3) {throw std::invalid_argument("Station expects (std::string id, string name, int crew)");}
        return std::make_shared<Station>(std::stoi(params[0].Get<std::string>()), params[1].Get<std::string>(), params[2].Get<int>());
    })->Execute();

    _ioc->resolve<std::shared_ptr<Station>>("Store.Station.Create", "9", "Alpha", 40);

    auto station = _ioc->resolve<std::shared_ptr<Station>>("Store.Station.Get", "9");
    EXPECT_EQ(station->id(), 9);
    EXPECT_EQ(station->name(), "Alpha");
    EXPECT_EQ(station->crew(), 40);
}

TEST_F(StoreTest, IoC_CreateWithoutNewThrows)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create", "1"), std::runtime_error);
}

TEST_F(StoreTest, IoC_CreateWithoutArgsThrows)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create"), std::invalid_argument);
}

TEST_F(StoreTest, IoC_CreateDuplicateIdThrows)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Ship", [](IoC&, const Arg& arg) {
        const Arg params = arg[0].Get<Arg>();
        return std::make_shared<Ship>(std::stoi(params[0].Get<std::string>()));
    })->Execute();

    _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create", "5");
    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create", "5"), std::invalid_argument);
}

TEST_F(StoreTest, ConcurrentAdd)
{
    Store<Ship> ships;
    auto add_range = [&ships](int first) {
        for (int id = first; id < first + 100; ++id) {
            ships.Add(std::to_string(id), std::make_shared<Ship>(id));
        }
    };

    std::thread t1(add_range, 0);
    std::thread t2(add_range, 100);
    t1.join();
    t2.join();

    for (int id = 0; id < 200; ++id) {
        EXPECT_EQ(ships.Get(std::to_string(id))->id(), id);
    }
}

TEST_F(StoreTest, UsageShipsByNumber)
{
    auto ships = std::make_shared<Store<Ship>>();
    RegisterStore<Ship>(_ioc, "Ship", ships);

    // Фабрика создания корабля через IoC
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Ship", [](IoC&, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Ship expects (Arg params)");}
        const Arg params = arg[0].Get<Arg>();
        if (params.size() != 1) {throw std::invalid_argument("Ship expects (std::string id)");}
        return std::make_shared<Ship>(std::stoi(params[0].Get<std::string>()));
    })->Execute();

    // Корабли создаются через IoC и сохраняются под номерами
    for (int id = 1; id <= 3; ++id) {
        _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Create", std::to_string(id));
    }

    // В любой момент можно получить уже созданный корабль по номеру
    auto second = _ioc->resolve<std::shared_ptr<Ship>>("Store.Ship.Get", "2");
    EXPECT_EQ(second->id(), 2);
}
