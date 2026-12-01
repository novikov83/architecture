#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <spaceship.hpp>
#include <vector.hpp>
#include <point.hpp>
#include <move.hpp>
#include <ioc.hpp>

#include <adapter.hpp>
#include <generated.hpp>
#include <register.hpp>

template<typename ARG>
class SetPropertyCommand: public ICommand
{
    UniversalItem*      _obj;
    std::string         _key;
    ARG                 _arg;
public:
    SetPropertyCommand(UniversalItem* obj, std::string key, ARG arg): 
    _obj(obj), _key(std::move(key)), _arg(std::move(arg)) 
    {}
    void Execute() override {
        _obj->setProperty(_key, _arg);
    }
};

class MoveWithGeneratedAndIoCTest: public ::testing::Test {
protected:
    // Создание Скоупа (родителя) с Фабрикой-регистратором
    std::shared_ptr<Scope> _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> std::any {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(
            ioc, 
            std::any_cast<const std::string&>(arg[0]),
            std::any_cast<Factory>(arg[1])
        ));
    });
    // Создание IoC со Скоупом-родителем
    IoC     _ioc{_root_scope};

    // Использование сгенерированного адаптера
    SpaceShip       spaceship;
    IMovingAdapter  adapter{_ioc, spaceship};
    MoveCommand     move{adapter};
};
TEST_F(MoveWithGeneratedAndIoCTest, MoveObject)
{
    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getVelocity", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getVelocity expects (UniversalObject*)");}
        UniversalItem* obj = std::any_cast<UniversalItem*>(arg[0]);
        return obj->getProperty<Vector>("Velocity");
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getLocation", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getLocation expects (UniversalObject*)");}
        UniversalItem* obj = std::any_cast<UniversalItem*>(arg[0]);
        return obj->getProperty<Point>("Location");
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.setLocation", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IMoving.setLocation expects (UniversalItem*, Point)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<Point>>(
            std::any_cast<UniversalItem*>(arg[0]),
            "Location",
            std::any_cast<Point>(arg[1])
        ));
    })->Execute();

    // Для объекта, находящегося в точке (12, 5) и 
    // движущегося со скоростью (-7, 3) движение меняет 
    // положение объекта на (5, 8)
    spaceship.setProperty<Point>("Location", {12, 5});
    spaceship.setProperty<Vector>("Velocity", {-7, 3});
    move.Execute();
    EXPECT_EQ(spaceship.getProperty<Point>("Location"), Point(5, 8));
}

// Задание 2. Экземпляры генерируемых оберток для объекта obj можно создавать следующей строкой:
// var adapter = IoC.Resolve<IMovable>("Adapter", typeof(IMovable), obj);
class MoveWithGeneratedAdapterTest: public ::testing::Test {
protected:
    // Создание Скоупа (родителя) с Фабрикой-регистратором
    std::shared_ptr<Scope> _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> std::any {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(
            ioc, 
            std::any_cast<const std::string&>(arg[0]),
            std::any_cast<Factory>(arg[1])
        ));
    });
    // Создание IoC со Скоупом-родителем
    IoC     _ioc{_root_scope};
};
TEST_F(MoveWithGeneratedAdapterTest, GeneratedAdapter)
{
    SpaceShip       spaceship;

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getVelocity", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getVelocity expects (UniversalObject*)");}
        UniversalItem* obj = std::any_cast<UniversalItem*>(arg[0]);
        return obj->getProperty<Vector>("Velocity");
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.getLocation", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IMoving.getLocation expects (UniversalItem*)");}
        UniversalItem* obj = std::any_cast<UniversalItem*>(arg[0]);
        return obj->getProperty<Point>("Location");
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IMoving.setLocation", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IMoving.setLocation expects (UniversalItem*, Point)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<Point>>(
            std::any_cast<UniversalItem*>(arg[0]),
            "Location",
            std::any_cast<Point>(arg[1])
        ));
    })->Execute();

    RegisterAdapters(_ioc);
    UniversalItem* universal = &spaceship;
    std::shared_ptr<IMoving> adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), universal);

    MoveCommand2     move{adapter};

    spaceship.setProperty<Point>("Location", {12, 5});
    spaceship.setProperty<Vector>("Velocity", {-7, 3});
    move.Execute();
    EXPECT_EQ(spaceship.getProperty<Point>("Location"), Point(5, 8));
}

// Задание 3. Необязательная задача для размышления: если в интерфейсе 
// потребуются какие-либо методы, например, как void finish();
class FinishCommand: public ICommand
{
    UniversalItem*      _obj;
public:
    FinishCommand(UniversalItem* obj): 
    _obj(obj)
    {}
    void Execute() override {
        _obj->setProperty("Finished", true);
    }
};

TEST_F(MoveWithGeneratedAdapterTest, GeneratedSpecAdapter)
{
    SpaceShip       spaceship;

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IClass.getValue", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IClass.getValue expects (UniversalItem*)");}
        UniversalItem* obj = std::any_cast<UniversalItem*>(arg[0]);
        return obj->getProperty<int>("Value");
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IClass.setValue", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("UniversalItem.IClass.setValue expects (UniversalItem*, int)");}
        return std::shared_ptr<ICommand>(std::make_shared<SetPropertyCommand<int>>(
            std::any_cast<UniversalItem*>(arg[0]),
            "Value",
            std::any_cast<int>(arg[1])
        ));
    })->Execute();

    _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem.IClass.finish", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("UniversalItem.IClass.finish expects (UniversalItem*)");}
        return std::shared_ptr<ICommand>(std::make_shared<FinishCommand>(
            std::any_cast<UniversalItem*>(arg[0])
        ));
    })->Execute();

    RegisterAdapters(_ioc);
    UniversalItem* universal = &spaceship;
    std::shared_ptr<IClass> adapter = _ioc.resolve<std::shared_ptr<IClass>>(AdapterKey<IClass>(), universal);

    ClassA     c{adapter};

    spaceship.setProperty<int>("Value", 42);
    c.Execute();
    EXPECT_EQ(spaceship.getProperty<int>("Value"), 43);
    EXPECT_EQ(spaceship.getProperty<bool>("Finished"), true);
}
