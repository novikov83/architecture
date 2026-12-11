#include "thread.hpp"

#include <iostream>

#include <message.pb.h>
#include <generated.hpp>
#include "move.hpp"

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
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "GameQueue" + _message.game_id());
        auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", _message.item_id());
        auto adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), item);
        command = _ioc.resolve<std::unique_ptr<ICommand>>(operation->second, adapter);
        queue->Push(std::move(command));
    }
    else if (operation->second == "CreateGameCommand") {
        std::string id = std::to_string(_ioc.resolve<int>("NextGameId"));
        command = _ioc.resolve<std::unique_ptr<ICommand>>("CreateGameCommand", id);
        main_queue->Push(std::move(command));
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
