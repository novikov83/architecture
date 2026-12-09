#include <iostream>
#include <memory>

#include "ioc.hpp"
#include "thread.hpp"

int main(int argc, char** argv)
{
    // создание IoC
    std::shared_ptr<Scope> scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(
            ioc, 
            arg[0].Get<std::string>(),
            arg[1].Get<Factory>()
        ));
    });
    IoC ioc{scope};

    // создание главной очереди команд с обработчиком
    ThreadSafeQueue     main_queue;
    CommandHandler      main_handler{main_queue};
    // std::thread         main_thread {[&main_handler]() {
    //     main_handler.Worker();
    // }};
    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadSafeQueue", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("ThreadSafeQueue expects ()");}
        return std::make_shared<ThreadSafeQueue>();
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "CommandHandler", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("CommandHandler expects ()");}
        return std::make_shared<CommandHandler>(*(ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("ThreadSafeQueue")));
    })->Execute();

    ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "Command.ThreadCommand", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("ThreadCommand expects ()");}
        std::shared_ptr<CommandHandler> handler = ioc.resolve<std::shared_ptr<CommandHandler>>("CommandHandler");
        return std::unique_ptr<ICommand>(std::make_unique<ThreadCommand>([&handler]() {
        // return std::make_unique<ThreadCommand>([&handler]() {
            handler->Worker();
        }));
    })->Execute();

    std::cout << "STEP 1" << std::endl;
    ioc.resolve<std::unique_ptr<ICommand>>("Command.ThreadCommand")->Execute();
    // main_queue.Push(ioc.resolve<std::unique_ptr<ICommand>>("Command.ThreadCommand"));
    std::cout << "STEP 2" << std::endl;
    // main_thread.join();
    std::cout << "STEP 3" << std::endl;
    return 0;
}
