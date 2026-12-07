#include <iostream>
#include <memory>

#include "ioc.hpp"
#include "thread.hpp"

int main(int argc, char** argv)
{
    // создание IoC
    std::shared_ptr<Scope> scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> std::any {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(
            ioc, 
            std::any_cast<const std::string&>(arg[0]),
            std::any_cast<Factory>(arg[1])
        ));
    });
    IoC ioc{scope};

    // создание главной очереди команд с обработчиком
    ThreadSafeQueue     main_queue;
    CommandHandler      main_handler{main_queue};
    std::thread         main_thread {[&main_handler]() {
        main_handler.Worker();
    }};

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Command.ThreadCommand", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("ThreadCommand expects (CommandHandler)");}
        CommandHandler* handler = std::any_cast<CommandHandler*>(arg[0]);
        return std::shared_ptr<ICommand>(std::make_unique<ThreadCommand>([handler]() {
            handler->Worker();
        }));
    })->Execute();
    // ioc.resolve<std::shared_ptr<ICommand>>("Command.ThreadCommand", &main_handler)->Execute();

    // main_queue.Push(ioc.resolve<std::shared_ptr<ICommand>>("Command.ThreadCommand", &main_handler));
    main_thread.join();
    return 0;
}
