#include "thread.hpp"

#include <iostream>

#include <message.pb.h>

void RequestHandler::HandleMessage(const spaceship::proto::Message& message)
{
    auto operation = _operations->find(message.operation_id());
    if (operation == _operations->end()) {
        std::cerr << "Unknown operation '" << message.operation_id() << "', message skipped" << std::endl;
        return;
    }

    try {
        auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", message.item_id());
        auto command = _ioc.resolve<std::unique_ptr<ICommand>>(operation->second, item, message);
        _main_queue->Push(std::move(command));
    }
    catch (const std::exception& ex) {
        std::cerr << "Message for item '" << message.item_id() << "' skipped: " << ex.what() << std::endl;
    }
}

void RequestHandler::Worker()
{
    while (!IsHardStopped()) {
        // Kafka в приоритете: ждем сообщение, только если внутренняя очередь пуста
        auto payload = _source->Poll(_queue->Empty() ? std::chrono::milliseconds{100} : std::chrono::milliseconds{0});

        if (payload) {
            // hard stop мог прийти, пока ждали Poll()
            if (IsHardStopped()) {
                break;
            }
            _source->Commit();

            spaceship::proto::Message message;
            if (message.ParseFromString(*payload)) {
                HandleMessage(message);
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
                auto new_command = _exception_handler.Handle(std::move(command), ex);
                if (new_command) {
                    _queue->Push(std::move(new_command));
                }
            }
        }
    }
}
