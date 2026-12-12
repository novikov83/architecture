#include "thread.hpp"

#include <iostream>

#include <message.pb.h>
#include <generated.hpp>

void CreateShipCommand::Execute()
{
    int id = _ioc.resolve<int>("NextShipId");
    auto obj = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Create", "Ship" + std::to_string(id));
    auto adapter = _ioc.resolve<std::shared_ptr<IHasLocation>>(AdapterKey<IHasLocation>(), obj);
    auto command = _ioc.resolve<std::unique_ptr<ICommand>>("SetLocationCommand", adapter, _location);
    command->Execute();
    std::cout << "SHIP with '" << id << "' created at (" << _location.getX() << ", " << _location.getY() << ")" << std::endl;
}

InterpreterCommand::InterpreterCommand(IoC& ioc, spaceship::proto::RequestMessage message):
_ioc(ioc), _message(std::move(message)) {}

void InterpreterCommand::Execute()
{
    auto operation = _ioc.resolve<std::unique_ptr<ICommand>>("Operation." + _message.operation_id(), _message);
    operation->Execute();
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
