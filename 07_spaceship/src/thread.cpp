#include "thread.hpp"

#include <iostream>

#include <message.pb.h>
#include <generated.hpp>
#include "move.hpp"
#include "has_velocity.hpp"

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
}

void CreateShipCommand::Execute()
{
    int id = _ioc.resolve<int>("NextShipId");
    auto obj = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Create", "Ship" + std::to_string(id));


    // auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("SpaceShip");
    auto adapter = _ioc.resolve<std::shared_ptr<IHasLocation>>(AdapterKey<IHasLocation>(), obj);
    // obj->setLocation(_location);
    auto set_lacation_command = _ioc.resolve<std::unique_ptr<ICommand>>("SetLocationCommand", adapter, _location);
    set_lacation_command->Execute();
    std::cout << "SHIP with '" << id << "' created at (" << _location.getX() << ", " << _location.getY() << ")" << std::endl;
}

InterpreterCommand::InterpreterCommand(IoC& ioc, spaceship::proto::RequestMessage message):
_ioc(ioc), _message(std::move(message)) {}

void InterpreterCommand::Execute()
{
    auto operations = _ioc.resolve<std::shared_ptr<OperationMap>>("Operations");
    auto main_queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "MainQueue");

    auto operation = operations->find(_message.operation_id());
    if (operation == operations->end()) {
        throw CommandException("Unknown operation '" + _message.operation_id() + "'");
    }

    std::unique_ptr<ICommand> command;
    if (operation->second == "MoveCommand") {
        Vector velocity(ReadIntArgument(_message, "dx"), ReadIntArgument(_message, "dy"));
        if (velocity.getDx() == 0 && velocity.getDy() == 0) {
            throw CommandException("Velocity for move must not be zero");
        }
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "GameQueue" + _message.game_id());
        // !!! item может еще быть не создан если он создавался в предыдущей команде,
        // так как создание идет в очереди игры, а мы сейчас в главной очереди
        auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", _message.item_id());
        auto velocity_adapter = _ioc.resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);
        auto move_adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), item);
        auto velocity_command = _ioc.resolve<std::unique_ptr<ICommand>>("SetVelocityCommand", velocity_adapter, velocity);
        queue->Push(std::move(velocity_command));
        auto move_command = _ioc.resolve<std::unique_ptr<ICommand>>(operation->second, move_adapter);
        queue->Push(std::move(move_command));
    }
    else if (operation->second == "CreateGameCommand") {
        std::string id = std::to_string(_ioc.resolve<int>("NextGameId"));
        command = _ioc.resolve<std::unique_ptr<ICommand>>("CreateGameCommand", id);
        // тут нельзя добавлять в конец очереди, так как в очереди уже может быть команда,
        // которая работает с этой игрой
        // так что либо тут выполнять команду, либо научиться вставлять в начало очереди
        // main_queue->Push(std::move(command));
        command->Execute();
    }
    else if (operation->second == "CreateShipCommand") {
        if (!_message.has_game_id()) {
            throw CommandException("create_ship expects game_id");
        }
        Point location(ReadIntArgument(_message, "x"), ReadIntArgument(_message, "y"));
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "GameQueue" + _message.game_id());
        // std::string id = std::to_string(_ioc.resolve<int>("NextShipId"));
        command = _ioc.resolve<std::unique_ptr<ICommand>>("CreateShipCommand", location);
        queue->Push(std::move(command));
    }
    else {
        throw CommandException("No arguments rule for '" + operation->second + "'");
    }
}

void RequestHandler::Worker()
{
    std::shared_ptr<ThreadSafeQueue> main_queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "MainQueue");
    while (!IsHardStopped()) {
        // Kafka в приоритете: ждем сообщение, только если внутренняя очередь пуста
        std::chrono::milliseconds timeout;
        if (_queue->Empty()) {
            timeout = std::chrono::milliseconds{100};
        }
        else {
            timeout = std::chrono::milliseconds{0};
        }
        auto payload = _source->Poll(timeout);

        if (payload) {
            // hard stop мог прийти, пока ждали Poll()
            if (IsHardStopped()) {
                break;
            }
            _source->Commit();

            spaceship::proto::RequestMessage message;
            if (message.ParseFromString(*payload)) {
                main_queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("InterpreterCommand", message));
            }
        }

        if (IsSoftStopped() && !payload && _queue->Empty()) {
            break;
        }

        // за итерацию выполняем одну команду из внутренней очереди
        if (auto command = _queue->TryPop(std::chrono::milliseconds{0})) {
            try {
                command->Execute();
            }
            catch (const std::exception& ex) {
                std::cout << "EXCEPTION: " << ex.what() << std::endl;
                auto new_command = _exception_handler.Handle(std::move(command), ex);
                if (new_command) {
                    _queue->Push(std::move(new_command));
                }
            }
        }
    }
}
