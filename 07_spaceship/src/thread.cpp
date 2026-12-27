#include "thread.hpp"

#include <iostream>

#include <message.pb.h>
#include <generated.hpp>
#include "has_velocity.hpp"
#include "move.hpp"
#include "log_time.hpp"

void CreateShipCommand::Execute()
{
    int id = _ioc.resolve<int>("NextShipId");
    auto obj = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Create", "Ship" + std::to_string(id));
    _ioc.resolve<std::shared_ptr<std::atomic_int>>("Store.MoveToken.Create", "Ship" + std::to_string(id));
    auto adapter = _ioc.resolve<std::shared_ptr<IHasLocation>>(AdapterKey<IHasLocation>(), obj);
    auto command = _ioc.resolve<std::unique_ptr<ICommand>>("SetLocationCommand", adapter, _location);
    command->Execute();
    Log() << "SHIP with '" << id << "' created at (" << _location.getX() << ", " << _location.getY() << ")" << std::endl;
}

void StartMoveCommand::Execute()
{
    auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "GameQueue" + _game_id);
    auto item = _ioc.resolve<std::shared_ptr<UniversalItem>>("Store.UniversalItem.Get", "Ship" + _item_id);

    auto velocity_adapter = _ioc.resolve<std::shared_ptr<IHasVelocity>>(AdapterKey<IHasVelocity>(), item);
    auto velocity_command = _ioc.resolve<std::unique_ptr<ICommand>>("SetVelocityCommand", velocity_adapter, _velocity);
    queue->Push(std::move(velocity_command));

    // каждое новое движение увеличивает номер корабля: циклы со старым номером перестают выполняться
    auto token = _ioc.resolve<std::shared_ptr<std::atomic_int>>("Store.MoveToken.Get", "Ship" + _item_id);
    int generation = token->fetch_add(1) + 1;

    auto move_adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), item);
    std::shared_ptr<ICommand> move_command = _ioc.resolve<std::unique_ptr<ICommand>>("MoveCommand", move_adapter);
    auto condition = _ioc.resolve<std::function<bool()>>("MoveCondition", token, generation);
    queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("RequeueCommand", "GameQueue" + _game_id, move_command, condition));

    Log() << "SHIP with '" << _item_id << "' start moving with velocity (" << _velocity.getDx() << ", " << _velocity.getDy() << ")" << std::endl;
}

InterpreterCommand::InterpreterCommand(IoC& ioc, spaceship::proto::RequestMessage message):
_ioc(ioc), _message(std::move(message)) {}

// Интерпритатор уже реализован тут:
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
            Log() << "New kafka message" << std::endl;

            spaceship::proto::RequestMessage message;
            if (message.ParseFromString(*payload)) {
                main_queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("InterpreterCommand", message));
                Log() << "Pushed kafka message" << std::endl;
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
                Log() << "EXCEPTION: " << ex.what() << std::endl;
                auto new_command = _exception_handler.Handle(std::move(command), ex);
                if (new_command) {
                    _queue->Push(std::move(new_command));
                }
            }
        }
    }
}
