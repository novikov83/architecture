#include "operation.hpp"

#include <stdexcept>

#include "has_velocity.hpp"
#include "move.hpp"
#include "thread.hpp"
#include <generated.hpp>

namespace {
// целочисленный аргумент операции из сообщения
int ReadIntArgument(const spaceship::proto::RequestMessage& message, const std::string& name)
{
    auto it = message.arguments().find(name);
    if (it == message.arguments().end() || it->second.kind_case() != spaceship::proto::ArgumentValue::kInt32Value) {
        throw CommandException("Argument '" + name + "' must be int32");
    }
    return it->second.int32_value();
}

// очередь игры, в которую попадают команды операции
std::shared_ptr<ThreadSafeQueue> GameQueue(IoC& ioc, const spaceship::proto::RequestMessage& message)
{
    return ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "GameQueue" + message.game_id());
}
}

void MoveOperation::Execute()
{
    Vector velocity(ReadIntArgument(_message, "dx"), ReadIntArgument(_message, "dy"));
    if (velocity.getDx() == 0 && velocity.getDy() == 0) {
        throw CommandException("Velocity for move must not be zero");
    }
    auto queue = GameQueue(_ioc, _message);
    // !!! item может еще быть не создан если он создавался в предыдущей команде,
    // так как создание идет в очереди игры, а мы сейчас в главной очереди
    auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", _message.item_id());

    auto velocity_adapter = _ioc.resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);
    auto velocity_command = _ioc.resolve<std::unique_ptr<ICommand>>("SetVelocityCommand", velocity_adapter, velocity);
    queue->Push(std::move(velocity_command));

    auto move_adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), item);
    auto move_command = _ioc.resolve<std::unique_ptr<ICommand>>("MoveCommand", move_adapter);
    queue->Push(std::move(move_command));
}

void CreateGameOperation::Execute()
{
    std::string id = std::to_string(_ioc.resolve<int>("NextGameId"));
    auto command = _ioc.resolve<std::unique_ptr<ICommand>>("CreateGameCommand", id);
    // тут нельзя добавлять в конец очереди, так как в очереди уже может быть команда,
    // которая работает с этой игрой
    // так что либо тут выполнять команду, либо научиться вставлять в начало очереди
    // main_queue->Push(std::move(command));
    command->Execute();
}

void CreateShipOperation::Execute()
{
    if (!_message.has_game_id()) {
        throw CommandException("create_ship expects game_id");
    }
    Point location(ReadIntArgument(_message, "x"), ReadIntArgument(_message, "y"));
    auto queue = GameQueue(_ioc, _message);
    auto command = _ioc.resolve<std::unique_ptr<ICommand>>("CreateShipCommand", location);
    queue->Push(std::move(command));
}

// RegisterOperations
void RegisterOperations(IoC& ioc)
{
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Operation.move", [](IoC& container, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Operation.move expects (spaceship::proto::RequestMessage)");}
        return std::unique_ptr<ICommand>(std::make_unique<MoveOperation>(container, arg[0].Get<spaceship::proto::RequestMessage>()));
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Operation.create_game", [](IoC& container, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Operation.create_game expects (spaceship::proto::RequestMessage)");}
        return std::unique_ptr<ICommand>(std::make_unique<CreateGameOperation>(container, arg[0].Get<spaceship::proto::RequestMessage>()));
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Operation.create_ship", [](IoC& container, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("Operation.create_ship expects (spaceship::proto::RequestMessage)");}
        return std::unique_ptr<ICommand>(std::make_unique<CreateShipOperation>(container, arg[0].Get<spaceship::proto::RequestMessage>()));
    })->Execute();
}
