#pragma once

#include <memory>
#include <string>
#include <utility>

#include "command.hpp"
#include "ioc.hpp"
#include "thread.hpp"

// команда "по кругу": выполняет внутреннюю команду и ставит себя обратно в очередь игры через IoC
// работает бесконечно, пока не остановит HardStop или исключение внутренней команды (тогда постановки не будет)
// SoftStop не завершится, так как очередь никогда не опустеет
class RequeueCommand: public ICommand {
    IoC&                        _ioc;
    std::string                 _queue_name;
    std::shared_ptr<ICommand>   _command;
public:
    RequeueCommand(IoC& ioc, std::string queue_name, std::shared_ptr<ICommand> command):
    _ioc(ioc), _queue_name(std::move(queue_name)), _command(std::move(command)) {}

    void Execute() override {
        auto queue = _ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Get", _queue_name);
        _command->Execute();
        queue->Push(_ioc.resolve<std::unique_ptr<ICommand>>("RequeueCommand", _queue_name, _command));
    }
    ~RequeueCommand() override = default;
};
