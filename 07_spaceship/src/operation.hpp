#pragma once

#include <utility>

#include <message.pb.h>

#include "command.hpp"

class IoC;

// базовая операция из сообщения: хранит IoC и входящее сообщение, команды создает через IoC
class OperationCommand: public ICommand {
protected:
    IoC&                                    _ioc;
    spaceship::proto::RequestMessage        _message;
public:
    OperationCommand(IoC& ioc, spaceship::proto::RequestMessage message):
    _ioc(ioc), _message(std::move(message)) {}

    ~OperationCommand() override = default;
};

// move: скорость из аргументов dx, dy; в очередь игры кладется StartMoveCommand
class MoveOperation: public OperationCommand {
public:
    using OperationCommand::OperationCommand;

    void Execute() override;
    ~MoveOperation() override = default;
};

// create_game: id игры берется из IoC и команда выполняется сразу, без очереди
class CreateGameOperation: public OperationCommand {
public:
    using OperationCommand::OperationCommand;

    void Execute() override;
    ~CreateGameOperation() override = default;
};

// create_ship: координаты из аргументов x, y; команда создания кладется в очередь игры от имени игрока
class CreateShipOperation: public OperationCommand {
public:
    using OperationCommand::OperationCommand;

    void Execute() override;
    ~CreateShipOperation() override = default;
};

// join_game: в очередь игры кладется JoinGameCommand, который создает игрока и его скоуп
class JoinGameOperation: public OperationCommand {
public:
    using OperationCommand::OperationCommand;

    void Execute() override;
    ~JoinGameOperation() override = default;
};

// регистрирует в IoC операции под ключами "Operation.<operation_id>", например "Operation.move"
void RegisterOperations(IoC& ioc);
