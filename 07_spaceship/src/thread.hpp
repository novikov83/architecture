#pragma once

#include <chrono>
#include <memory>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <functional>
#include <string>
#include <iostream>

#include <message.pb.h>

#include "command.hpp"
#include "handler.hpp"
#include "ioc.hpp"
#include "log_time.hpp"
#include "message.hpp"
#include "state.hpp"
#include "universal.hpp"
#include "has_location.hpp"
#include "vector.hpp"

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

// состояние MoveTo: команды не выполняются, а уходят в очередь назначения, состояние остается прежним
class MoveToState: public IState, public std::enable_shared_from_this<MoveToState> {
    std::shared_ptr<ThreadSafeQueue> _destination;
public:
    MoveToState(std::shared_ptr<ThreadSafeQueue> destination): _destination(std::move(destination)) {}

    // HardStop и RunCommand выполняются и переключают состояние, 
    // MoveToCommand и остальные уходят в очередь назначения
    std::shared_ptr<IState> Handle(std::unique_ptr<ICommand>& command) override {
        auto transition = dynamic_cast<StateCommand*>(command.get());
        if (transition && !dynamic_cast<MoveToCommand*>(command.get())) {
            command->Execute();
            return transition->NextState();
        }
        _destination->Push(std::move(command));
        return shared_from_this();
    }
};

// обработчик команд из очереди
class CommandHandler: public IHandler
{
    std::shared_ptr<IState> _state;

public:
    CommandHandler(std::shared_ptr<ThreadSafeQueue> queue):
        IHandler(std::move(queue)),
        _state(std::make_shared<NormalState>()) {}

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
                std::shared_ptr<IState> next = _state->Handle(command);
                if (!next) {
                    break;
                }
                _state = std::move(next);
            }
            catch (const std::exception& ex) {
                Log() << "EXCEPTION: " << ex.what() << std::endl;
                auto new_command = _exception_handler.Handle(std::move(command), ex);
                if (new_command) {
                    _queue->Push(std::move(new_command));
                }
            }
        }
    };
};

// интерпретатор: по operation_id из сообщения создает команду операции через IoC (ключ "Operation.<operation_id>") и выполняет ее
// сам не знает об операциях, новая операция добавляется без изменений здесь
// выполняется в главном потоке, поэтому объекты из стора достаются там же
class InterpreterCommand: public ICommand {
    IoC&                                    _ioc;
    spaceship::proto::RequestMessage        _message;
public:
    InterpreterCommand(IoC& ioc, spaceship::proto::RequestMessage message);

    void Execute() override;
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

class HardStopCommand: public StateCommand {
    IHandler& _handler;
public:
    HardStopCommand(IHandler& handler): _handler(handler) {}
    void Execute() override {
        _handler.HardStop();
    }
    std::shared_ptr<IState> NextState() override {
        return nullptr;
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

// состояние сна игры: граница, до которой надо спать
// при создании это конец текущей секунды, поэтому первый вызов спит до нее
class SleepState {
public:
    using Clock = std::chrono::system_clock;

    Clock::time_point _next_second;

    SleepState(): _next_second(std::chrono::floor<std::chrono::seconds>(Clock::now()) + std::chrono::seconds(1)) {}
};

// команда "спать до конца секунды": состояние берется из IoC в потоке игры.
// если сохраненная граница еще не наступила, спит до нее, затем сохраняет конец текущей секунды.
// если граница уже прошла, сна нет, только сохранение
class SleepCommand: public ICommand {
    IoC& _ioc;
public:
    SleepCommand(IoC& ioc): _ioc(ioc) {}

    void Execute() override {
        auto state = _ioc.resolve<std::shared_ptr<SleepState>>("SleepState");
        auto now = SleepState::Clock::now();
        if (now < state->_next_second) {
            std::this_thread::sleep_until(state->_next_second);
            now = SleepState::Clock::now();
        }
        state->_next_second = std::chrono::floor<std::chrono::seconds>(now) + std::chrono::seconds(1);
    }
    ~SleepCommand() override = default;
};

// команда создания игры: очередь игры сохраняется в стор по id,
// в ней первыми стоят создание скоупа потока и регистрация SleepState, затем сон по кругу через RequeueCommand,
// затем поток запускается через главную очередь
class CreateGameCommand: public ICommand {
    IoC&                                _ioc;
    std::shared_ptr<Scope>              _global;
    std::string                         _id;
public:
    CreateGameCommand(IoC& ioc, std::shared_ptr<Scope> global, std::string id):
    _ioc(ioc), _global(std::move(global)), _id(std::move(id)) {}

    void Execute() override {
        // std::string game_queue = "GameQueue" + _id;
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Create", "GameQueue" + _id);
        auto handler = _ioc.resolve<std::shared_ptr<CommandHandler>>("CommandHandler", queue);
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("IoCNewThreadScopeCommand"));
        // SleepState регистрируется в скоупе потока игры, поэтому у каждой игры свой state
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("SleepStateRegister"));
        std::shared_ptr<ICommand> sleep_command = _ioc.resolve<std::unique_ptr<ICommand>>("SleepCommand");
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("RequeueCommand", "GameQueue" + _id, sleep_command));
        // auto scope_command =  _ioc.resolve<std::unique_ptr<ICommand>>("IoCNewThreadScopeCommand")
        // _ioc.resolve<std::shared_ptr<ICommand>>("ThreadSafeQueue.Push", game_queue, scope_command)->Execute();

        auto main_queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", "MainQueue");
        main_queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("ThreadCommand.CommandHandler", handler));

        Log() << "GAME with '" + _id + "' created" << std::endl;
    }
    ~CreateGameCommand() override = default;
};

// команда создания корабля: объект создается через фабрику SpaceShip, координаты задаются через адаптер IHasLocation,
// объект сохраняется в сторе по id. Выполняется в потоке игры
class CreateShipCommand: public ICommand {
    // std::shared_ptr<IMoving>    _obj;
    IoC&                        _ioc;
    Point                       _location;
public:
    CreateShipCommand(IoC& ioc, Point location):
    _ioc(ioc), _location(location) {}

    void Execute() override;
    ~CreateShipCommand() override = default;
};

// команда движения: объект берется из стора по id в потоке игры,
// в очередь игры кладутся установка скорости и повторяющееся движение (RequeueCommand),
// навый StartMoveCommand останавливает предыдущее движение
class StartMoveCommand: public ICommand {
    IoC&                        _ioc;
    std::string                 _game_id;
    std::string                 _item_id;
    Vector                      _velocity;
public:
    StartMoveCommand(IoC& ioc, std::string game_id, std::string item_id, Vector velocity):
    _ioc(ioc), _game_id(std::move(game_id)), _item_id(std::move(item_id)), _velocity(velocity) {}

    void Execute() override;
    ~StartMoveCommand() override = default;
};
