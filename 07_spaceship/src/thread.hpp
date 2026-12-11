#pragma once

#include <chrono>
#include <memory>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <map>
#include <string>
#include <iostream>

#include <message.pb.h>

#include "command.hpp"
#include "handler.hpp"
#include "ioc.hpp"
#include "message.hpp"
#include "universal.hpp"

namespace spaceship::proto {
    class RequestMessage;
}

// потокобезопасная очередь комманд
// SPSC - Single Producer Single Consumer
class ThreadSafeQueue
{
    std::queue<std::unique_ptr<ICommand>>   _queue;
    std::mutex                              _mutex;
    std::condition_variable                 _cv;
    std::atomic_bool                        _stopped{false};

public:
    // добавление команды в очередь
    void Push(std::unique_ptr<ICommand> command)
    {
        {
            std::unique_lock lock(_mutex);
            _queue.push(std::move(command));
        }
        _cv.notify_one();
    };

    // доставание команды из очереди
    // блокируется если очередь пустая
    std::unique_ptr<ICommand> Pop()
    {
        std::unique_lock lock(_mutex);

        if (_queue.empty()) {
            _cv.wait(lock, [this] {
                return (!_queue.empty() || _stopped);
            });
            if (_queue.empty()) {
                return nullptr;
            }
        }
        auto command = std::move(_queue.front());
        _queue.pop();

        return command;
    }
    // неблокирующая версия с таймаутом
    template <typename Rep, typename Period>
    std::unique_ptr<ICommand> TryPop(std::chrono::duration<Rep, Period> timeout)
    {
        std::unique_lock lock(_mutex);
        if (_queue.empty()) {
            _cv.wait_for(lock, timeout, [this] {
                return (!_queue.empty() || _stopped);
            });
            if (_queue.empty()) {
                return nullptr;
            }
        }

        auto command = std::move(_queue.front());
        _queue.pop();
        return command;
    }

    // остановка очереди
    void Stop()
    {
        {
            std::unique_lock lock(_mutex);
            _stopped = true;
        }
        _cv.notify_all();
    }

    // количество сообщений в очереди
    size_t Size()
    {
        std::unique_lock lock(_mutex);
        return _queue.size();
    }

    bool Empty()
    {
        std::unique_lock lock(_mutex);
        return _queue.empty();
    }
};

// базовый обработчик команд из очереди
class IHandler
{
protected:
    std::shared_ptr<ThreadSafeQueue> _queue;
    ExceptionHandler    _exception_handler;
    std::mutex          _mutex;
    bool                _hard_stopped{false};
    bool                _soft_stopped{false};

    bool IsHardStopped() {
        std::unique_lock lock(_mutex);
        return _hard_stopped;
    }
    bool IsSoftStopped() {
        std::unique_lock lock(_mutex);
        return _soft_stopped;
    }

public:
    IHandler(std::shared_ptr<ThreadSafeQueue> queue): _queue(std::move(queue)) {}
    virtual ~IHandler() = default;

    // добавление обработчика для сочетания "тип команды" + "тип исключения"
    template<typename COMMAND, typename EXCEPTION, typename NEW_COMMAND>
    void AddException() {
        _exception_handler.Add<COMMAND, EXCEPTION, NEW_COMMAND>();
    }

    // жёсткая остановка: не выполняем оставшиеся команды
    void HardStop() {
        {
            std::unique_lock lock(_mutex);
            _hard_stopped = true;
        }
        // добавляем пустую команду в очередь,
        // чтобы выйти из Pop() если очередь пуста
        _queue->Push(std::make_unique<EmptyCommand>());
    }

    // мягкая остановка: выполняем все команды из очереди и только потом выходим
    void SoftStop() {
        {
            std::unique_lock lock(_mutex);
            _soft_stopped = true;
        }
        // добавляем пустую команду в очередь,
        // чтобы выйти из Pop() если очередь пуста
        _queue->Push(std::make_unique<EmptyCommand>());
    }

    // цикл обработки команд из очереди
    virtual void Worker() = 0;
};

// обработчик команд из очереди
class CommandHandler: public IHandler
{
public:
    using IHandler::IHandler;

    void Worker() override {
        while (!IsHardStopped()) {
            if (IsSoftStopped() && _queue->Empty()) {
                break;
            }

            std::unique_ptr<ICommand> command;

            command = _queue->Pop();

            // hard stop мог прийти, пока ждали Pop()
            if (IsHardStopped()) {
                break;
            }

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
    };
};

// короткое имя операции из сообщения -> ключ фабрики команды в IoC
using OperationMap = std::map<std::string, std::string>;

// интерпретатор: по операции из сообщения собирает аргументы и создает команду, которая кладется в очередь игры (move) или в главную очередь (create_game)
// выполняется в главном потоке, поэтому объекты из стора достаются там же
class InterpreterCommand: public ICommand {
    IoC&                                    _ioc;
    spaceship::proto::RequestMessage        _message;
public:
    InterpreterCommand(IoC& ioc, spaceship::proto::RequestMessage message):
    _ioc(ioc), _message(std::move(message)) {}

    void Execute() override {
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
    // UniversalItem* universal = &spaceship;
    // std::shared_ptr<IMoving> adapter = _ioc.resolve<std::shared_ptr<IMoving>>(AdapterKey<IMoving>(), universal);
    //         auto adapter = 
            command = _ioc.resolve<std::unique_ptr<ICommand>>(operation->second, item, _message);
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
    ~InterpreterCommand() override = default;
};

// обработчик внешних запросов (входящая очередь Kafka)
class RequestHandler: public IHandler
{
    IoC&                                    _ioc;
    std::shared_ptr<IMessageSource>         _source;

public:
    RequestHandler(IoC& ioc, std::shared_ptr<ThreadSafeQueue> queue, std::shared_ptr<IMessageSource> source):
        IHandler(std::move(queue)),
        _ioc(ioc),
        _source(std::move(source)) {}

    void Worker() override;
};

class HardStopCommand: public ICommand {
    IHandler& _handler;
public:
    HardStopCommand(IHandler& handler): _handler(handler) {}
    void Execute() override {
        _handler.HardStop();
    }
};

class SoftStopCommand: public ICommand {
    IHandler& _handler;
public:
    SoftStopCommand(IHandler& handler): _handler(handler) {}
    void Execute() override {
        _handler.SoftStop();
    }
};

// команда создания игры: очередь игры сохраняется в стор по id,
// в ней первой стоит создание скоупа потока, затем поток запускается через главную очередь
class CreateGameCommand: public ICommand {
    IoC&                                _ioc;
    std::shared_ptr<Scope>              _global;
    std::string                         _id;
public:
    CreateGameCommand(IoC& ioc, std::shared_ptr<Scope> global, std::string id):
    _ioc(ioc), _global(std::move(global)), _id(std::move(id)) {}

    void Execute() override {
        auto main_queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "MainQueue");
        std::string game_queue = "GameQueue" + _id;
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Create", game_queue);
        auto handler = _ioc.resolve<std::shared_ptr<CommandHandler>>("CommandHandler", queue);
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("IoCNewThreadScopeCommand"));
        // auto scope_command =  _ioc.resolve<std::unique_ptr<ICommand>>("IoCNewThreadScopeCommand")
        // _ioc.resolve<std::shared_ptr<ICommand>>("ThreadSafeQueue.Push", game_queue, scope_command)->Execute();
        main_queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("ThreadCommand.CommandHandler", handler));

        std::cout << "GAME with '" + _id + "' created" << std::endl;
    }
    ~CreateGameCommand() override = default;
};
