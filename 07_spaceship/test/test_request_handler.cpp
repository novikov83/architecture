#include <gtest/gtest.h>

#include <message.pb.h>
#include <thread.hpp>
#include <requeue.hpp>
#include <move.hpp>
#include <has_velocity.hpp>
#include <operation.hpp>
#include <player.hpp>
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

    class FakeVelocity: public IHasVelocity {
    public:
        void setVelocity(const Vector&) override {}
        Vector getVelocity() const override { return {}; }
    };

    // команда бросает исключение только при первом выполнении и пишет события в общий журнал
    class ThrowOnceCommand: public ICommand {
        std::vector<std::string>&   _events;
        bool                        _thrown = false;
    public:
        ThrowOnceCommand(std::vector<std::string>& events): _events(events) {}
        void Execute() override {
            if (!_thrown) {
                _thrown = true;
                _events.push_back("fail");
                throw SendException("first run failed");
            }
            _events.push_back("retry");
        }
    };

    // источник, который в Poll() вызывает хук, затем отдает сообщение
    class HookPollSource: public IMessageSource {
        std::vector<std::string>&   _events;
    public:
        std::function<void()>       OnPoll;

        HookPollSource(std::vector<std::string>& events): _events(events) {}

        std::optional<std::string> Poll(std::chrono::milliseconds) override {
            if (OnPoll) {OnPoll();}
            return ValidPayload("ship-1");
        }

        void Commit() override {
            _events.push_back("commit");
        }
    };

    static std::string ValidPayload(const std::string& item_id, const std::string& operation_id = "move") {
        spaceship::proto::RequestMessage message;
        message.set_game_id("game-1");
        message.set_user_id("user-1");
        message.set_item_id(item_id);
        message.set_operation_id(operation_id);
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    // move со скоростью (dx, dy) в игре game-1 от игрока user-1
    static std::string MovePayload(const std::string& item_id, int dx, int dy, bool with_user_id = true) {
        spaceship::proto::RequestMessage message;
        message.set_game_id("game-1");
        if (with_user_id) {message.set_user_id("user-1");}
        message.set_item_id(item_id);
        message.set_operation_id("move");
        (*message.mutable_arguments())["dx"].set_int32_value(dx);
        (*message.mutable_arguments())["dy"].set_int32_value(dy);
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    // join_game игрока user-1 в игру game-1
    static std::string JoinPayload() {
        spaceship::proto::RequestMessage message;
        message.set_game_id("game-1");
        message.set_user_id("user-1");
        message.set_operation_id("join_game");
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    // create_ship с координатами (3, 4) в игре game-1 от игрока user-1
    static std::string ShipPayload(bool with_game_id = true, bool with_coordinates = true) {
        spaceship::proto::RequestMessage message;
        message.set_operation_id("create_ship");
        message.set_user_id("user-1");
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
    std::shared_ptr<Store<std::atomic_int>> _token_store = std::make_shared<Store<std::atomic_int>>();
    std::shared_ptr<Store<Player>>          _player_store = std::make_shared<Store<Player>>();
    std::shared_ptr<UniversalItem>          _adapted_item;
    std::unique_ptr<RequestHandler>         _handler;
    std::promise<void>                      _finished;
    std::future<void>                       _done = _finished.get_future();
    std::thread                             _thread;

    void SetUp() override {
        RegisterStore<ThreadSafeQueue>(_ioc, "ThreadSafeQueue", _queue_store);
        RegisterStore<UniversalItem>(_ioc, "UniversalItem", _item_store);
        _queue_store->Add("MainQueue", _main_queue);

        RegisterOperations(*_ioc);
        RegisterPlayerFactories(*_ioc);
        RegisterStore<Player>(_ioc, "Player", _player_store);
        // игрок user-1 находится в скоупе, родительском для корневого: объекты берутся из общих сторов
        _player_store->Add("user-1", std::make_shared<Player>("user-1", std::make_shared<Scope>(_root_scope)));
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveCommand", [this](IoC&, const Arg&) {
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "operation"));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Adapter.IMoving", [this](IoC&, const Arg& arg) {
            _adapted_item = arg[0].Get<std::shared_ptr<UniversalItem>>();
            return std::shared_ptr<IMoving>(std::make_shared<FakeMoving>());
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "Adapter.IHasVelocity", [](IoC&, const Arg&) {
            return std::shared_ptr<IHasVelocity>(std::make_shared<FakeVelocity>());
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SetVelocityCommand", [this](IoC&, const Arg& arg) {
            Vector velocity = arg[1].Get<Vector>();
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "set velocity "
                + std::to_string(velocity.getDx()) + " " + std::to_string(velocity.getDy())));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateGameCommand", [this](IoC&, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "create " + arg[0].Get<std::string>()));
        })->Execute();
        auto next_game_id = std::make_shared<int>(0);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "NextGameId", [next_game_id](IoC&, const Arg&) {
            return ++(*next_game_id);
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CreateShipCommand", [this](IoC&, const Arg& arg) {
            Point location = arg[0].Get<Point>();
            return std::unique_ptr<ICommand>(std::make_unique<RecordCommand>(_events, "create ship "
                + std::to_string(location.getX()) + " " + std::to_string(location.getY())));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "StartMoveCommand", [](IoC& ioc, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<StartMoveCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<std::string>(), arg[2].Get<Vector>()));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "InterpreterCommand", [](IoC& ioc, const Arg& arg) {
            return std::unique_ptr<ICommand>(std::make_unique<InterpreterCommand>(ioc, arg[0].Get<spaceship::proto::RequestMessage>()));
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveToken", [](IoC&, const Arg&) {
            return std::make_shared<std::atomic_int>(0);
        })->Execute();
        RegisterStore<std::atomic_int>(_ioc, "MoveToken", _token_store);
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "MoveCondition", [](IoC&, const Arg& arg) {
            std::shared_ptr<std::atomic_int> token = arg[0].Get<std::shared_ptr<std::atomic_int>>();
            int generation = arg[1].Get<int>();
            return std::function<bool()>([token, generation] { return token->load() == generation; });
        })->Execute();
        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RequeueCommand", [](IoC& ioc, const Arg& arg) {
            std::function<bool()> condition = arg.size() == 3 ? arg[2].Get<std::function<bool()>>() : std::function<bool()>{};
            return std::unique_ptr<ICommand>(std::make_unique<RequeueCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<ICommand>>(), condition));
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

// интерпретатор кладется в главную очередь, там он создает StartMoveCommand и кладет ее в очередь игры;
// StartMoveCommand в потоке игры кладет установку скорости и движение по кругу
TEST_F(RequestHandlerTest, OperationCommandGoesToGameQueue)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    auto item = std::make_shared<UniversalItem>();
    _item_store->Add("Ship1", item);
    _token_store->Add("Ship1", std::make_shared<std::atomic_int>(0));
    _source->AddPayload(MovePayload("1", -7, 3));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    ASSERT_EQ(game_queue->Size(), 1u);
    EXPECT_EQ(_main_queue->Size(), 0u);
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));

    game_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_adapted_item, item);
    ASSERT_EQ(game_queue->Size(), 2u);
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));

    game_queue->TryPop(0ms)->Execute();
    game_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "set velocity -7 3", "operation"}));
}

// новое движение того же корабля гасит предыдущий цикл: остается только цикл последнего движения
TEST_F(RequestHandlerTest, NewMoveStopsPreviousMoveLoop)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    _item_store->Add("Ship1", std::make_shared<UniversalItem>());
    _token_store->Add("Ship1", std::make_shared<std::atomic_int>(0));

    StartMoveCommand(*_ioc, "game-1", "1", Vector(-7, 3)).Execute();
    StartMoveCommand(*_ioc, "game-1", "1", Vector(-7, 3)).Execute();
    ASSERT_EQ(game_queue->Size(), 4u);

    for (int i = 0; i < 4; ++i) {
        game_queue->TryPop(0ms)->Execute();
    }
    EXPECT_EQ(_events, (std::vector<std::string>{"set velocity -7 3", "set velocity -7 3", "operation"}));
    ASSERT_EQ(game_queue->Size(), 1u);

    game_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_events.back(), "operation");
    EXPECT_EQ(game_queue->Size(), 1u);
}

// move с нулевой скоростью: интерпретатор в главной очереди бросает исключение, команды не создаются
TEST_F(RequestHandlerTest, ZeroVelocityMoveIsSkipped)
{
    _item_store->Add("ship-1", std::make_shared<UniversalItem>());
    _source->AddPayload(MovePayload("ship-1", 0, 0));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), CommandException);
    EXPECT_EQ(_main_queue->Size(), 0u);
}

// неизвестная операция: сообщение коммитится, интерпретатор в главной очереди не находит фабрику "Operation.unknown" в IoC
TEST_F(RequestHandlerTest, UnknownOperationIsSkipped)
{
    _item_store->Add("ship-1", std::make_shared<UniversalItem>());
    _source->AddPayload(ValidPayload("ship-1", "unknown"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), std::runtime_error);
}

// объект не найден в сторе: интерпретатор в главной очереди создает StartMoveCommand,
// а в очереди игры она бросает исключение, команды скорости и движения не создаются
TEST_F(RequestHandlerTest, MissingItemIsSkipped)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    _source->AddPayload(MovePayload("ship-404", -7, 3));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    _main_queue->TryPop(0ms)->Execute();
    ASSERT_EQ(game_queue->Size(), 1u);

    EXPECT_THROW(game_queue->TryPop(0ms)->Execute(), std::out_of_range);
    EXPECT_EQ(game_queue->Size(), 0u);
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
}

// create_game не требует объекта в сторе: интерпретатор сразу выполняет CreateGameCommand с id из NextGameId, очередь не используется
TEST_F(RequestHandlerTest, CreateGameExecutedByInterpreter)
{
    _source->AddPayload(ValidPayload("", "create_game"));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(_main_queue->Size(), 0u);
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
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "create ship 3 4"}));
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

// hard stop пришел во время Poll(): полученное сообщение не коммитится и не обрабатывается
TEST_F(RequestHandlerTest, HardStopDuringPollSkipsMessage)
{
    auto source = std::make_shared<HookPollSource>(_events);
    RequestHandler handler(*_ioc, _queue, source);
    source->OnPoll = [&handler] { handler.HardStop(); };

    handler.Worker();

    EXPECT_TRUE(_events.empty());
    EXPECT_EQ(_main_queue->Size(), 0u);
}

// исключение в команде из внутренней очереди: обработчик ставит в очередь повторитель, и команда выполняется повторно
TEST_F(RequestHandlerTest, ExceptionRunsRepeatCommand)
{
    _handler->AddException<ThrowOnceCommand, SendException, FirstRepeatCommand>();
    _queue->Push(std::make_unique<ThrowOnceCommand>(_events));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"fail", "retry"}));
}

// CreateGameCommand создает очередь игры в сторе, ставит в нее создание скоупа потока,
// регистрацию SleepState, регистрацию стора игроков и сон по кругу, и кладет в главную очередь команду запуска обработчика игры
TEST_F(RequestHandlerTest, CreateGameCommandRegistersGameQueue)
{
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadSafeQueue", [](IoC&, const Arg&) {
        return std::make_shared<ThreadSafeQueue>();
    })->Execute();
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "CommandHandler", [](IoC&, const Arg& arg) {
        return std::make_shared<CommandHandler>(arg[0].Get<std::shared_ptr<ThreadSafeQueue>>());
    })->Execute();
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "ThreadCommand.CommandHandler", [](IoC&, const Arg& arg) {
        auto handler = arg[0].Get<std::shared_ptr<CommandHandler>>();
        return std::unique_ptr<ICommand>(std::make_unique<ThreadCommand>([handler]() {
            handler->Worker();
        }));
    })->Execute();
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "IoCNewThreadScopeCommand", [this](IoC& ioc, const Arg&) {
        return std::unique_ptr<ICommand>(std::make_unique<IoCNewThreadScopeCommand>(ioc, _root_scope));
    })->Execute();

    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SleepStateRegister", [](IoC&, const Arg&) {
        return std::unique_ptr<ICommand>(std::make_unique<EmptyCommand>());
    })->Execute();
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "SleepCommand", [](IoC&, const Arg&) {
        return std::unique_ptr<ICommand>(std::make_unique<EmptyCommand>());
    })->Execute();
    _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RequeueCommand", [](IoC&, const Arg&) {
        return std::unique_ptr<ICommand>(std::make_unique<EmptyCommand>());
    })->Execute();

    CreateGameCommand(*_ioc, _root_scope, "1").Execute();

    auto game_queue = _queue_store->Get("GameQueue1");
    EXPECT_EQ(game_queue->Size(), 4u);
    EXPECT_EQ(_main_queue->Size(), 1u);
}

// join_game идет в очередь игры: команда входа игрока выполняется в потоке игры
TEST_F(RequestHandlerTest, JoinGameGoesToGameQueue)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    _source->AddPayload(JoinPayload());
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);

    _main_queue->TryPop(0ms)->Execute();
    EXPECT_EQ(game_queue->Size(), 1u);
}

// move без user_id: интерпретатор в главной очереди бросает исключение, команда в очередь игры не попадает
TEST_F(RequestHandlerTest, MoveWithoutUserIdIsSkipped)
{
    auto game_queue = std::make_shared<ThreadSafeQueue>();
    _queue_store->Add("GameQueuegame-1", game_queue);
    _source->AddPayload(MovePayload("1", -7, 3, false));
    _handler->SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
    ASSERT_EQ(_main_queue->Size(), 1u);
    EXPECT_THROW(_main_queue->TryPop(0ms)->Execute(), CommandException);
    EXPECT_EQ(game_queue->Size(), 0u);
}
