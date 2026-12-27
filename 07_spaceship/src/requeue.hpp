#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "command.hpp"
#include "ioc.hpp"
#include "thread.hpp"

// команда "по кругу": выполняет внутреннюю команду и ставит себя обратно в очередь игры через IoC
// необязательное условие проверяется перед каждым выполнением: если оно вернуло false, команда не выполняется и не ставится обратно
// работает бесконечно, пока не остановит HardStop, условие или исключение внутренней команды (тогда постановки не будет)
// SoftStop не завершится, так как очередь никогда не опустеет
class RequeueCommand: public ICommand {
    IoC&                        _ioc;
    std::string                 _queue_name;
    std::shared_ptr<ICommand>   _command;
    std::function<bool()>       _condition;
public:
    RequeueCommand(IoC& ioc, std::string queue_name, std::shared_ptr<ICommand> command, std::function<bool()> condition = {}):
    _ioc(ioc), _queue_name(std::move(queue_name)), _command(std::move(command)), _condition(std::move(condition)) {}

    void Execute() override {
        if (_condition && !_condition()) {
            return;
        }
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", _queue_name);
        _command->Execute();
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("RequeueCommand", _queue_name, _command, _condition));
    }
    ~RequeueCommand() override = default;
};
