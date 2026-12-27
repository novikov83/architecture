#include <gtest/gtest.h>

#include <ioc.hpp>
#include <player.hpp>
#include <universal.hpp>

#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>

class PlayerTest: public ::testing::Test {
protected:
    std::shared_ptr<Scope>  _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    std::shared_ptr<IoC>    _ioc = std::make_shared<IoC>(_root_scope);

    void SetUp() override {
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "IoC.NewScope", [](IoC&, const Arg& arg) {
            return std::make_shared<Scope>(arg[0].Get<std::shared_ptr<Scope>>());
        })->Execute();
        RegisterPlayerFactories(*_ioc);
    }

    // выполняет тело в потоке игры: у потока свой скоуп игры с регистрацией стора игроков
    void RunGame(std::function<void()> body) {
        std::thread game([this, &body] {
            IoCNewThreadScopeCommand(*_ioc, _root_scope).Execute();
            _ioc->resolve<std::unique_ptr<ICommand>>("PlayerStoreRegister")->Execute();
            body();
        });
        game.join();
    }
};

// добавляет корабль в стор объектов текущего скоупа
class AddShipCommand: public ICommand {
    IoC&        _ioc;
    std::string _id;
public:
    AddShipCommand(IoC& ioc, std::string id): _ioc(ioc), _id(std::move(id)) {}

    void Execute() override {
        _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Add", _id, std::make_shared<UniversalItem>());
    }
};

// достает корабль из стора объектов текущего скоупа
class GetShipCommand: public ICommand {
    IoC&        _ioc;
    std::string _id;
public:
    GetShipCommand(IoC& ioc, std::string id): _ioc(ioc), _id(std::move(id)) {}

    void Execute() override {
        _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", _id);
    }
};

// игрок видит только свои объекты: корабль user-1 не доступен user-2 в той же игре
TEST_F(PlayerTest, PlayerSeesOnlyOwnItems)
{
    RunGame([this] {
        std::shared_ptr<Scope> game_scope = IoC::_scope;

        _ioc->resolve<std::unique_ptr<ICommand>>("JoinGameCommand", "user-1")->Execute();
        _ioc->resolve<std::unique_ptr<ICommand>>("JoinGameCommand", "user-2")->Execute();

        std::shared_ptr<ICommand> add = std::make_shared<AddShipCommand>(*_ioc, "Ship1");
        std::shared_ptr<ICommand> get = std::make_shared<GetShipCommand>(*_ioc, "Ship1");

        EXPECT_NO_THROW(_ioc->resolve<std::unique_ptr<ICommand>>("PlayerCommand", "user-1", add)->Execute());
        EXPECT_NO_THROW(_ioc->resolve<std::unique_ptr<ICommand>>("PlayerCommand", "user-1", get)->Execute());
        EXPECT_THROW(_ioc->resolve<std::unique_ptr<ICommand>>("PlayerCommand", "user-2", get)->Execute(), std::out_of_range);

        // после выполнения команды игрока скоуп потока возвращается к скоупу игры
        EXPECT_EQ(IoC::_scope, game_scope);
    });
}

// повторный вход того же игрока в игру отклоняется
TEST_F(PlayerTest, JoinSameUserTwiceFails)
{
    RunGame([this] {
        _ioc->resolve<std::unique_ptr<ICommand>>("JoinGameCommand", "user-1")->Execute();

        EXPECT_THROW(_ioc->resolve<std::unique_ptr<ICommand>>("JoinGameCommand", "user-1")->Execute(), std::invalid_argument);
    });
}

// команда от имени игрока, который не вошел в игру, не выполняется
TEST_F(PlayerTest, PlayerCommandForUnknownPlayerFails)
{
    RunGame([this] {
        std::shared_ptr<ICommand> add = std::make_shared<AddShipCommand>(*_ioc, "Ship1");

        EXPECT_THROW(_ioc->resolve<std::unique_ptr<ICommand>>("PlayerCommand", "user-3", add)->Execute(), std::out_of_range);
    });
}

// стор игроков есть только в скоупе игры, а не в глобальном скоупе
TEST_F(PlayerTest, PlayerStoreIsNotInGlobalScope)
{
    EXPECT_THROW(_ioc->resolve<std::shared_ptr<Player>>("Store.Player.Get", "user-1"), std::runtime_error);
}
