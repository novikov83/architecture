#include "player.hpp"

#include <atomic>
#include <stdexcept>

#include "universal.hpp"

namespace {
// сторы объектов игрока регистрируются в его скоупе, поэтому другие игроки их не видят
void RegisterPlayerStores(IoC& ioc)
{
    RegisterStore<UniversalItem>(ioc, "UniversalItem", ioc.resolve<std::shared_ptr<Store<UniversalItem>>>("Store.UniversalItem"));
    RegisterStore<std::atomic_int>(ioc, "MoveToken", ioc.resolve<std::shared_ptr<Store<std::atomic_int>>>("Store.MoveToken"));
}
}

void PlayerStoreRegisterCommand::Execute()
{
    RegisterStore<Player>(_ioc, "Player", _ioc.resolve<std::shared_ptr<Store<Player>>>("Store.Player"));
}

void JoinGameCommand::Execute()
{
    std::shared_ptr<Scope> player_scope = _ioc.resolve<std::shared_ptr<Scope>>("IoC.NewScope", IoC::_scope);
    {
        ScopeGuard guard(player_scope);
        RegisterPlayerStores(_ioc);
    }
    std::shared_ptr<Player> player = _ioc.resolve<std::shared_ptr<Player>>("Player", _user_id, player_scope);
    _ioc.resolve<std::shared_ptr<Player>>("Store.Player.Add", _user_id, player);
}

void RegisterPlayerFactories(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.UniversalItem", [](IoC&, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("Store.UniversalItem expects ()");}
        return std::make_shared<Store<UniversalItem>>();
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.MoveToken", [](IoC&, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("Store.MoveToken expects ()");}
        return std::make_shared<Store<std::atomic_int>>();
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.Player", [](IoC&, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("Store.Player expects ()");}
        return std::make_shared<Store<Player>>();
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "PlayerStoreRegister", [](IoC& container, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("PlayerStoreRegister expects ()");}
        return std::unique_ptr<ICommand>(std::make_unique<PlayerStoreRegisterCommand>(container));
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Player", [](IoC&, const Arg& arg) {
        if (arg.size() != 2) {throw std::invalid_argument("Player expects (std::string user_id, std::shared_ptr<Scope> scope)");}
        return std::make_shared<Player>(arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<Scope>>());
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "JoinGameCommand", [](IoC& container, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("JoinGameCommand expects (std::string user_id)");}
        return std::unique_ptr<ICommand>(std::make_unique<JoinGameCommand>(container, arg[0].Get<std::string>()));
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "PlayerCommand", [](IoC& container, const Arg& arg) {
        if (arg.size() != 2) {throw std::invalid_argument("PlayerCommand expects (std::string user_id, std::shared_ptr<ICommand> command)");}
        return std::unique_ptr<ICommand>(std::make_unique<PlayerCommand>(container, arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<ICommand>>()));
    })->Execute();
}
