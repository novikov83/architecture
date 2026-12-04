#pragma once

#include <memory>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <functional>

#include "command.hpp"
#include "handler.hpp"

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
            bool got = _cv.wait(lock, timeout, [this] {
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

// обработчик команд из очереди
class CommandHandler
{
    ThreadSafeQueue&    _queue;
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
    CommandHandler(ThreadSafeQueue& queue): _queue(queue) {}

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
        _queue.Push(std::make_unique<EmptyCommand>());
    }

    // мягкая остановка: выполняем все команды из очереди и только потом выходим
    void SoftStop() {
        {
            std::unique_lock lock(_mutex);
            _soft_stopped = true;
        }
        // добавляем пустую команду в очередь,
        // чтобы выйти из Pop() если очередь пуста
        _queue.Push(std::make_unique<EmptyCommand>());
    }

    void Worker() {
        while (!IsHardStopped()) {
            if (IsSoftStopped() && _queue.Empty()) {
                break;
            }

            std::unique_ptr<ICommand> command;

            command = _queue.Pop();

            // hard stop мог прийти, пока ждали Pop()
            if (IsHardStopped()) {
                break;
            }

            try {
                command->Execute();
            }
            catch (const std::exception& ex) {
                auto new_command = _exception_handler.Handle(std::move(command), ex);
                if (new_command) {
                    _queue.Push(std::move(new_command));
                }
            }
        }
    };
};

class HardStopCommand: public ICommand {
    CommandHandler& _handler;
public:
    HardStopCommand(CommandHandler& handler): _handler(handler) {}
    void Execute() override {
        _handler.HardStop();
    }
};

class SoftStopCommand: public ICommand {
    CommandHandler& _handler;
public:
    SoftStopCommand(CommandHandler& handler): _handler(handler) {}
    void Execute() override {
        _handler.SoftStop();
    }
};
