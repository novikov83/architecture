#include <gtest/gtest.h>

#include <message.pb.h>
#include <thread.hpp>
#include <move.hpp>
#include <store.hpp>
#include <chrono>
#include <deque>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

class RequestHandlerTest: public ::testing::Test {
protected:
    // источник сообщений без брокера: отдает заранее заданные payload и пишет события в общий журнал
    class FakeMessageSource: public IMessageSource {
        std::vector<std::string>&   _events;
        std::deque<std::string>     _payloads;
    public:
        FakeMessageSource(std::vector<std::string>& events): _events(events) {}

        void AddPayload(const std::string& payload) {
            _payloads.push_back(payload);
        }

        std::optional<std::string> Poll(std::chrono::milliseconds timeout) override {
            if (_payloads.empty()) {
                std::this_thread::sleep_for(timeout);
                return std::nullopt;
            }
            std::string payload = _payloads.front();
            _payloads.pop_front();
            return payload;
        }

        void Commit() override {
            _events.push_back("commit");
        }
    };

    class RecordCommand: public ICommand {
        std::vector<std::string>&   _events;
        std::string                 _name;
    public:
        RecordCommand(std::vector<std::string>& events, std::string name): _events(events), _name(std::move(name)) {}
        void Execute() override {
            _events.push_back(_name);
        }
    };

    class FakeMoving: public IMoving {
    public:
        void setLocation(const Point&) override {}
        Point getLocation() const override { return {}; }
        Vector getVelocity() const override { return {}; }
    };

    static std::string ValidPayload(const std::string& item_id, const std::string& operation_id = "op-1") {
        spaceship::proto::RequestMessage message;
        message.set_game_id("game-1");
        message.set_item_id(item_id);
        message.set_operation_id(operation_id);
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    // create_ship с координатами (3, 4) в игре game-1
    static std::string ShipPayload(bool with_game_id = true, bool with_coordinates = true) {
        spaceship::proto::RequestMessage message;
        message.set_operation_id("create_ship");
        if (with_game_id) {message.set_game_id("game-1");}
        if (with_coordinates) {
            (*message.mutable_arguments())["x"].set_int32_value(3);
            (*message.mutable_arguments())["y"].set_int32_value(4);
        }
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    std::vector<std::string>                _events;
    std::shared_ptr<ThreadSafeQueue>        _queue = std::make_shared<ThreadSafeQueue>();
    std::shared_ptr<ThreadSafeQueue>        _main_queue = std::make_shared<ThreadSafeQueue>();
    std::shared_ptr<FakeMessageSource>      _source = std::make_shared<FakeMessageSource>(_events);
    std::shared_ptr<Scope>                  _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    std::shared_ptr<IoC>                    _ioc = std::make_shared<IoC>(_root_scope);
    std::shared_ptr<Store<ThreadSafeQueue>> _queue_store = std::make_shared<Store<ThreadSafeQueue>>();
    std::shared_ptr<Store<UniversalItem>>   _item_store = std::make_shared<Store<UniversalItem>>();
    std::shared_ptr<UniversalItem>          _adapted_item;
    std::unique_ptr<RequestHandler>         _handler;
    std::promise<void>                      _finished;
    std::future<void>                       _done = _finished.get_future();
    std::thread                             _thread;

    void SetUp() override {
        RegisterStore<ThreadSafeQueue>(_ioc, "ThreadSafeQueue", _queue_store);
        RegisterStore<UniversalItem>(_ioc, "UniversalItem", _item_store);
        _queue_store->Add("MainQueue", _main_queue);

        auto operations = std::make_shared<OperationMap>(OperationMap{{"op-1", "MoveCommand"}, {"create_game", "CreateGameCommand"}, {"create_ship", "CreateShipCommand"}});
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Operations", [operations](IoC&, const Arg&) {
            return operations;
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveCommand", [this](IoC&, const Arg&) {
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "operation"));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Adapter.IMoving", [this](IoC&, const Arg& arg) {
            _adapted_item = arg[0].Get<std::shared_ptr<UniversalItem>>();
            return std::shared_ptr<IMoving>(std::make_shared<FakeMoving>());
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateGameCommand", [this](IoC&, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "create " + arg[0].Get<std::string>()));
        })->Execute();
        auto next_game_id = std::make_shared<int>(0);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextGameId", [next_game_id](IoC&, const Arg&) {
            return ++(*next_game_id);
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateShipCommand", [this](IoC&, const Arg& arg) {
            Point location = arg[1].Get<Point>();
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "create ship " + arg[0].Get<std::string>()
                + " " + std::to_string(location.getX()) + " " + std::to_string(location.getY())));
        })->Execute();
        auto next_ship_id = std::make_shared<int>(0);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextShipId", [next_ship_id](IoC&, const Arg&) {
            return ++(*next_ship_id);
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "InterpreterCommand", [](IoC& ioc, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<InterpreterCommand>(ioc, arg[0].Get<spaceship::proto::RequestMessage>()));
        })->Execute();

        _handler = std::make_unique<RequestHandler>(*_ioc, _queue, _source);
    }

    // запуск обработчика в отдельном потоке
    void StartWorker() {
        _thread = std::thread([this]() {
            IoCNewThreadScopeCommand(*_ioc, _root_scope).Execute();
            _handler->Worker();
            _finished.set_value();
        });
    }
    bool WaitFinished(std::chrono::milliseconds timeout) {
        return _done.wait_for(timeout) == std::future_status::ready;
    }
    void TearDown() override {
        _handler->HardStop();
        if (_thread.joinable()) {
            _thread.join();
        }
    }
};

// Kafka в приоритете: перед каждой командой из очереди читается сообщение, коммит идет до обработки
TEST_F(RequestHandlerTest, KafkaFirstThenOneCommandPerCycle)
{
    _source->AddPayload(ValidPayload("ship-1"));
    _source->AddPayload(ValidPayload("ship-2"));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 2"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1", "commit", "cmd 2"}));
}

// сообщение, которое не разбирается protobuf, коммитится и пропускается, команды продолжают выполняться
TEST_F(RequestHandlerTest, BrokenMessageIsCommittedAndSkipped)
{
    _source->AddPayload(std::string("\x0f", 1));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1"}));
}

// интерпретатор кладется в главную очередь, там он создает команду операции с аргументами и кладет ее в очередь игры
TEST_F(RequestHandlerTest, OperationCommandGoesToGameQueue)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    auto item = std::make_shared<UniversalItem>();
    _item_store->Add("ship-1", item);
    _source->AddPayload(ValidPayload("ship-1"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_adapted_item, item);
    ASSERT_EQ(game_queue->Size(), 1u);
    EXPECT_EQ(_main_queue->Size(), 0u);
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));

    game_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "operation"}));
}

// неизвестная операция: сообщение коммитится, интерпретатор в главной очереди бросает исключение, команда не создается
TEST_F(RequestHandlerTest, UnknownOperationIsSkipped)
{
    _item_store->Add("ship-1", std::make_shared<UniversalItem>());
    _source->AddPayload(ValidPayload("ship-1", "unknown"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), CommandException);
}

// объект не найден в сторе: интерпретатор в главной очереди бросает исключение, команда не создается
TEST_F(RequestHandlerTest, MissingItemIsSkipped)
{
    _source->AddPayload(ValidPayload("ship-404"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), std::out_of_range);
    EXPECT_EQ(_main_queue->Size(), 0u);
}

// create_game не требует объекта в сторе: интерпретатор берет id игры из NextGameId и передает его в CreateGameCommand
TEST_F(RequestHandlerTest, CreateGameGoesToMainQueue)
{
    _source->AddPayload(ValidPayload("", "create_game"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "create 1"}));
}

// soft stop: читаются все сообщения и команды, поток завершается только когда обе очереди пусты
TEST_F(RequestHandlerTest, SoftStopDrainsKafkaAndQueue)
{
    _source->AddPayload(ValidPayload("ship-1"));
    _source->AddPayload(ValidPayload("ship-2"));
    _source->AddPayload(ValidPayload("ship-3"));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1", "commit", "commit"}));
}

// hard stop из команды: оставшиеся команды не выполняются
TEST_F(RequestHandlerTest, HardStopSkipsQueuedCommands)
{
    _source->AddPayload(ValidPayload("ship-1"));
    _queue->Push(std::make_unique<HardStopCommand>(*_handler));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
}

// hard stop из другого потока будит ожидающий Poll() и завершает поток
TEST_F(RequestHandlerTest, HardStopWakesIdleWorker)
{
    StartWorker();

    _handler->HardStop();

    EXPECT_TRUE(WaitFinished(1s));
}

// soft stop из другого потока завершает поток, когда обе очереди пусты
TEST_F(RequestHandlerTest, SoftStopWakesIdleWorker)
{
    StartWorker();

    _handler->SoftStop();

    EXPECT_TRUE(WaitFinished(1s));
}

// create_ship идет в очередь игры, а не в главную: команда создания выполняется в потоке игры
TEST_F(RequestHandlerTest, CreateShipGoesToGameQueue)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    _source->AddPayload(ShipPayload());
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    ASSERT_EQ(game_queue->Size(), 1u);
    EXPECT_EQ(_main_queue->Size(), 0u);

    game_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "create ship 1 3 4"}));
}

// create_ship без game_id: интерпретатор в главной очереди бросает исключение, команда не создается
TEST_F(RequestHandlerTest, CreateShipWithoutGameIdIsSkipped)
{
    _source->AddPayload(ShipPayload(false));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), CommandException);
    EXPECT_EQ(_main_queue->Size(), 0u);
}

// create_ship без координат: интерпретатор в главной очереди бросает исключение, команда не создается
TEST_F(RequestHandlerTest, CreateShipWithoutCoordinatesIsSkipped)
{
    _source->AddPayload(ShipPayload(true, false));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), CommandException);
    EXPECT_EQ(_main_queue->Size(), 0u);
}
