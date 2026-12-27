#pragma once

#include <memory>
#include <string>
#include <utility>

#include "command.hpp"
#include "ioc.hpp"
#include "store.hpp"

// игрок в игре: владеет своим скоупом, в котором лежат его объекты
class Player {
    std::string                 _user_id;
    std::shared_ptr<Scope>      _scope;
public:
    Player(std::string user_id, std::shared_ptr<Scope> scope):
    _user_id(std::move(user_id)), _scope(std::move(scope)) {}

    const std::string& getUserId() const { return _user_id; }
    std::shared_ptr<Scope> getScope() const { return _scope; }
};

// регистрирует стор игроков в скоупе игры
// выполняется в потоке игры
class PlayerStoreRegisterCommand: public ICommand {
    IoC& _ioc;
public:
    PlayerStoreRegisterCommand(IoC& ioc): _ioc(ioc) {}

    void Execute() override;
    ~PlayerStoreRegisterCommand() override = default;
};

// подключение игрока к игре
// создает скоуп игрока внутри скоупа игры,
// регистрирует в нем сторы объектов и добавляет игрока в стор игроков
class JoinGameCommand: public ICommand {
    IoC&            _ioc;
    std::string     _user_id;
public:
    JoinGameCommand(IoC& ioc, std::string user_id): _ioc(ioc), _user_id(std::move(user_id)) {}

    void Execute() override;
    ~JoinGameCommand() override = default;
};

// все команды игрока оборачиваются в эту команду
// на время выполнения переключает скоуп потока на скоуп игрока
// выполняется в потоке игры, поэтому объекты игрока доступны только ему
class PlayerCommand: public ICommand {
    IoC&                        _ioc;
    std::string                 _user_id;
    std::shared_ptr<ICommand>   _command;
public:
    PlayerCommand(IoC& ioc, std::string user_id, std::shared_ptr<ICommand> command):
    _ioc(ioc), _user_id(std::move(user_id)), _command(std::move(command)) {}

    void Execute() override {
        auto player = _ioc.resolve<std::shared_ptr<Player>>("Store.Player.Get", _user_id);
        ScopeGuard guard(player->getScope());
        _command->Execute();
    }
    ~PlayerCommand() override = default;
};

// регистрирует фабрики "Player", "PlayerStoreRegister", "JoinGameCommand" и "PlayerCommand"
void RegisterPlayerFactories(IoC& ioc);
