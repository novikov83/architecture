#pragma once

#include <memory>

#include "command.hpp"
#include "ioc.hpp"

class ThreadSafeQueue;

// интерфейс состояния обработчика команд: выполняет или перенаправляет команду
// и возвращает следующее состояние. nullptr означает завершение потока
// команда передается по ссылке, чтобы при исключении ее забрал обработчик исключений
class IState {
public:
    virtual std::shared_ptr<IState> Handle(std::unique_ptr<ICommand>& command) = 0;
    virtual ~IState() = default;
};

// команда, которая меняет состояние обработчика: Execute() выполняется до перехода,
// затем NextState() возвращает следующее состояние. nullptr означает завершение потока
class StateCommand: public ICommand {
public:
    virtual std::shared_ptr<IState> NextState() = 0;
};

// команда переключения в состояние MoveTo: несет очередь назначения.
// Execute() выполняется до перехода, само состояние создается через IoC в потоке обработчика
class MoveToCommand: public StateCommand {
    IoC&                             _ioc;
    std::shared_ptr<ThreadSafeQueue> _queue;
public:
    MoveToCommand(IoC& ioc, std::shared_ptr<ThreadSafeQueue> queue): _ioc(ioc), _queue(std::move(queue)) {}

    void Execute() override {}

    std::shared_ptr<IState> NextState() override {
        return _ioc.resolve<std::shared_ptr<IState>>("State.MoveTo", _queue);
    }
    ~MoveToCommand() override = default;
};

// команда переключения в обычное состояние: состояние создается через IoC в потоке обработчика
class RunCommand: public StateCommand {
    IoC& _ioc;
public:
    RunCommand(IoC& ioc): _ioc(ioc) {}

    void Execute() override {}

    std::shared_ptr<IState> NextState() override {
        return _ioc.resolve<std::shared_ptr<IState>>("State.Normal");
    }
    ~RunCommand() override = default;
};

// обычное состояние: команда выполняется, команда меняющая состояние возвращает следующее состояние
class NormalState: public IState, public std::enable_shared_from_this<NormalState> {
public:
    std::shared_ptr<IState> Handle(std::unique_ptr<ICommand>& command) override {
        command->Execute();
        if (auto transition = dynamic_cast<StateCommand*>(command.get())) {
            return transition->NextState();
        }
        return shared_from_this();
    }
};
