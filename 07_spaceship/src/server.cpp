#include <iostream>
#include <memory>
#include <csignal>
#include <pthread.h>

#include "ioc.hpp"
#include "thread.hpp"
#include "operation.hpp"
#include "store.hpp"
#include "message.hpp"
#include "move.hpp"
#include "has_velocity.hpp"
#include "requeue.hpp"
#include "spaceship.hpp"
#include "generated.hpp"
#include "register.hpp"

void RegisterFactories(std::shared_ptr<IoC>& ioc)
{
    // создание IoC
    std::shared_ptr<Scope> scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    ioc = std::make_shared<IoC>(scope);

    // регистрация фабрики для создания Store<ThreadSafeQueue>
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.ThreadSafeQueue", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("Store.ThreadSafeQueue expects ()");}
        return std::make_shared<Store<ThreadSafeQueue>>();
    })->Execute();
    // создание объекта Store<ThreadSafeQueue>
    std::shared_ptr<Store<ThreadSafeQueue>> queue_store = ioc->resolve<std::shared_ptr<Store<ThreadSafeQueue>>>("Store.ThreadSafeQueue");
    // регистрация методов Create/Get/Add для Store<ThreadSafeQueue>
    RegisterStore<ThreadSafeQueue>(ioc, "ThreadSafeQueue", queue_store);

    // регистрация фабрики для создания Store<UniversalItem> и хранилища объектов, с которыми работают операции из Kafka
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.UniversalItem", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("Store.UniversalItem expects ()");}
        return std::make_shared<Store<UniversalItem>>();
    })->Execute();
    std::shared_ptr<Store<UniversalItem>> item_store = ioc->resolve<std::shared_ptr<Store<UniversalItem>>>("Store.UniversalItem");
    RegisterStore<UniversalItem>(ioc, "UniversalItem", item_store);

    // регистрация фабрики для создания Store<std::atomic_int> с номером последнего движения каждого корабля
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Store.MoveToken", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("Store.MoveToken expects ()");}
        return std::make_shared<Store<std::atomic_int>>();
    })->Execute();
    std::shared_ptr<Store<std::atomic_int>> token_store = ioc->resolve<std::shared_ptr<Store<std::atomic_int>>>("Store.MoveToken");
    RegisterStore<std::atomic_int>(ioc, "MoveToken", token_store);
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveToken", [](IoC&, const Arg&) {
        return std::make_shared<std::atomic_int>(0);
    })->Execute();

    // регистрация фабрики для создания ThreadSafeQueue
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadSafeQueue", [](IoC& ioc, const Arg& arg){
        // if (arg.size() != 0) {throw std::invalid_argument("ThreadSafeQueue expects ()");}
        return std::make_shared<ThreadSafeQueue>();
    })->Execute();

    // состояние обработчика команд, ключ "State.Normal"
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "State.Normal", [](IoC&, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("State.Normal expects ()");}
        return std::shared_ptr<IState>(std::make_shared<NormalState>());
    })->Execute();

    // состояние MoveTo с очередью назначения, ключ "State.MoveTo"
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "State.MoveTo", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("State.MoveTo expects (std::shared_ptr<ThreadSafeQueue>)");}
        return std::shared_ptr<IState>(std::make_shared<MoveToState>(arg[0].Get<std::shared_ptr<ThreadSafeQueue>>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveToCommand", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("MoveToCommand expects (std::shared_ptr<ThreadSafeQueue>)");}
        return std::unique_ptr<ICommand>(std::make_unique<MoveToCommand>(ioc, arg[0].Get<std::shared_ptr<ThreadSafeQueue>>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RunCommand", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("RunCommand expects ()");}
        return std::unique_ptr<ICommand>(std::make_unique<RunCommand>(ioc));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CommandHandler", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("CommandHandler expects (std::shared_ptr<ThreadSafeQueue>>)");}
        // std::shared_ptr<ThreadSafeQueue> queue = arg[0].Get<std::shared_ptr<ThreadSafeQueue>>();
        auto queue = arg[0].Get<std::shared_ptr<ThreadSafeQueue>>();
        // auto queue = ioc.resolve<std::shared_ptr<ThreadSafeQueue>>("ThreadSafeQueue");
        return std::make_shared<CommandHandler>(queue);
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadCommand.CommandHandler", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("ThreadCommand.CommandHandler expects (std::shared_ptr<CommandHandler>)");}
        std::shared_ptr<CommandHandler> handler = arg[0].Get<std::shared_ptr<CommandHandler>>();
        return std::unique_ptr<ICommand>(std::make_unique<ThreadCommand>([handler]() {
            handler->Worker();
        }));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "KafkaMessageSource", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 0) {throw std::invalid_argument("KafkaMessageSource expects ()");}
        return std::shared_ptr<IMessageSource>(std::make_shared<KafkaMessageSource>());
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RequestHandler", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("RequestHandler expects (std::shared_ptr<ThreadSafeQueue>, std::shared_ptr<IMessageSource>)");}
        std::shared_ptr<ThreadSafeQueue> queue = arg[0].Get<std::shared_ptr<ThreadSafeQueue>>();
        std::shared_ptr<IMessageSource> source = arg[1].Get<std::shared_ptr<IMessageSource>>();
        return std::make_shared<RequestHandler>(ioc, queue, source);
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "InterpreterCommand", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("InterpreterCommand expects (spaceship::proto::RequestMessage)");}
        return std::unique_ptr<ICommand>(std::make_unique<InterpreterCommand>(ioc, arg[0].Get<spaceship::proto::RequestMessage>()));
    })->Execute();

    // операции из Kafka, ключ "Operation.<operation_id>", например "Operation.move"
    RegisterOperations(*ioc);

    // генерированные адаптеры интерфейсов, например "Adapter.IMoving"
    RegisterAdapters(*ioc);
    // методы UniversalItem.IMoving.*, которые вызывает адаптер IMoving
    RegisterMovingItemCommands(*ioc);
    // методы UniversalItem.IHasLocation.*, которые вызывает адаптер IHasLocation
    RegisterHasLocationCommands(*ioc);
    // методы UniversalItem.IHasVelocity.*, которые вызывает адаптер IHasVelocity
    RegisterHasVelocityCommands(*ioc);

    // адаптер IMoving для объекта из стора создает InterpreterCommand через IoC и передает сюда
    // используется MoveCommand2: MoveCommand хранит ссылку на адаптер, который нельзя вернуть из фабрики
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveCommand", [](IoC&, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("MoveCommand expects (std::shared_ptr<IMoving>)");}
        std::shared_ptr<IMoving> adapter = arg[0].Get<std::shared_ptr<IMoving>>();
        return std::unique_ptr<ICommand>(std::make_unique<MoveCommand2>(adapter));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SetVelocityCommand", [](IoC&, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("SetVelocityCommand expects (std::shared_ptr<IHasVelocity>, Vector)");}
        std::shared_ptr<IHasVelocity> adapter = arg[0].Get<std::shared_ptr<IHasVelocity>>();
        return std::unique_ptr<ICommand>(std::make_unique<SetVelocityCommand>(adapter, arg[1].Get<Vector>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SetLocationCommand", [](IoC&, const Arg& arg){
        if (arg.size() != 2) {throw std::invalid_argument("SetLocationCommand expects (std::shared_ptr<IHasLocation>, Point)");}
        return std::unique_ptr<ICommand>(std::make_unique<SetLocationCommand>(arg[0].Get<std::shared_ptr<IHasLocation>>(), arg[1].Get<Point>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadCommand.RequestHandler", [](IoC& ioc, const Arg& arg){
        if (arg.size() != 1) {throw std::invalid_argument("ThreadCommand.RequestHandler expects (std::shared_ptr<RequestHandler>)");}
        std::shared_ptr<RequestHandler> handler = arg[0].Get<std::shared_ptr<RequestHandler>>();
        std::shared_ptr<Scope> global = ioc._scope;
        return std::unique_ptr<ICommand>(std::make_unique<ThreadCommand>([handler, global, &ioc]() {
            IoCNewThreadScopeCommand(ioc, global).Execute();
            handler->Worker();
        }));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "IoCSetScopeCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("IoCSetScopeCommand expects ()");}
        // std::shared_ptr<CommandHandler> handler = arg[0].Get<std::shared_ptr<CommandHandler>>();
        return std::unique_ptr<ICommand>(std::make_unique<IoCSetScopeCommand>(ioc, ioc._scope));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateGameCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("CreateGameCommand expects (std::string id)");}
        std::shared_ptr<Scope> global = ioc._scope;
        return std::unique_ptr<ICommand>(std::make_unique<CreateGameCommand>(ioc, global, arg[0].Get<std::string>()));
    })->Execute();

    std::shared_ptr<int> next_game_id = std::make_shared<int>(0);
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextGameId", [next_game_id](IoC& ioc, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("CreateGameCommand expects ()");}
        return ++(*next_game_id);
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SpaceShip", [](IoC&, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("SpaceShip expects ()");}
        return std::shared_ptr<UniversalItem>(std::make_shared<SpaceShip>());
    })->Execute();

    // фабрика объекта для Store.UniversalItem.Create, аргументы (id) не нужны
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "UniversalItem", [](IoC& container, const Arg&) {
        return container.resolve<std::shared_ptr<UniversalItem>>("SpaceShip");
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateShipCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 1) {throw std::invalid_argument("CreateShipCommand expects (Point location)");}
        return std::unique_ptr<ICommand>(std::make_unique<CreateShipCommand>(ioc, arg[0].Get<Point>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "StartMoveCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 3) {throw std::invalid_argument("StartMoveCommand expects (std::string game_id, std::string item_id, Vector velocity)");}
        return std::unique_ptr<ICommand>(std::make_unique<StartMoveCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<std::string>(), arg[2].Get<Vector>()));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveCondition", [](IoC&, const Arg& arg) {
        if (arg.size() != 2) {throw std::invalid_argument("MoveCondition expects (std::shared_ptr<std::atomic_int> token, int generation)");}
        std::shared_ptr<std::atomic_int> token = arg[0].Get<std::shared_ptr<std::atomic_int>>();
        int generation = arg[1].Get<int>();
        return std::function<bool()>([token, generation] { return token->load() == generation; });
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RequeueCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 2 && arg.size() != 3) {throw std::invalid_argument("RequeueCommand expects (std::string queue_name, std::shared_ptr<ICommand> command, std::function<bool()> condition = {})");}
        std::function<bool()> condition = arg.size() == 3 ? arg[2].Get<std::function<bool()>>() : std::function<bool()>{};
        return std::unique_ptr<ICommand>(std::make_unique<RequeueCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<ICommand>>(), condition));
    })->Execute();

    std::shared_ptr<int> next_ship_id = std::make_shared<int>(0);
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextShipId", [next_ship_id](IoC&, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("NextShipId expects ()");}
        return ++(*next_ship_id);
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "IoCNewThreadScopeCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("IoCNewThreadScopeCommand expects ()");}
        std::shared_ptr<Scope> global = ioc._scope;
        return std::unique_ptr<ICommand>(std::make_unique<IoCNewThreadScopeCommand>(ioc, global));
    })->Execute();

    // фабрика команды регистрации SleepState: каждая игра выполняет ее в своем потоке и получает свой state
    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SleepStateRegister", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("SleepStateRegister expects ()");}
        std::shared_ptr<SleepState> state = std::make_shared<SleepState>();
        return std::unique_ptr<ICommand>(std::make_unique<IoCRegisterCommand>(ioc, "SleepState", [state](IoC&, const Arg&) {
            return state;
        }));
    })->Execute();

    ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SleepCommand", [](IoC& ioc, const Arg& arg) {
        if (arg.size() != 0) {throw std::invalid_argument("SleepCommand expects ()");}
        return std::unique_ptr<ICommand>(std::make_unique<SleepCommand>(ioc));
    })->Execute();
}

int main(int argc, char** argv)
{
    // сигналы блокируются до создания потоков: они наследуют маску, и сигнал достается только через sigwait
    sigset_t stop_signals;
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &stop_signals, nullptr);

    std::shared_ptr<IoC> ioc;

    RegisterFactories(ioc);

    // создание главного обработчика
    auto main_queue = ioc->resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Create", "MainQueue");
    auto main_handler = ioc->resolve<std::shared_ptr<CommandHandler>>("CommandHandler", main_queue);
    ioc->resolve<std::unique_ptr<ICommand>>("ThreadCommand.CommandHandler", main_handler)->Execute();
    main_queue->Push(ioc->resolve<std::unique_ptr<ICommand>>("IoCSetScopeCommand"));

    // создание обработчика входящих запросов (Kafka) с отдельной очередью
    auto request_queue = ioc->resolve<std::shared_ptr<ThreadSafeQueue>>("Store.ThreadSafeQueue.Create", "RequestQueue");
    auto request_source = ioc->resolve<std::shared_ptr<IMessageSource>>("KafkaMessageSource");
    auto request_handler = ioc->resolve<std::shared_ptr<RequestHandler>>("RequestHandler", request_queue, request_source);
    main_queue->Push(ioc->resolve<std::unique_ptr<ICommand>>("ThreadCommand.RequestHandler", request_handler));

    // потоки отсоединены, поэтому main ждет сигнала остановки (Ctrl+C или docker stop)
    int signal = 0;
    sigwait(&stop_signals, &signal);
    Log() << "SERVER stopped by signal " << signal << std::endl;
    return 0;
}
