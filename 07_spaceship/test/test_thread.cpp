#include <gtest/gtest.h>

#include <thread.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class ThreadSafeQueueTest: public ::testing::Test {
protected:
    class TestCommand: public ICommand {
        std::string _id;
    public:
        TestCommand(const std::string& id): _id(id) {}
        void Execute() override {}
        std::string get_id() {
            return _id;
        }
    };
    std::string get_id(ICommand* command) {
        return static_cast<TestCommand*>(command)->get_id();
    }
    ThreadSafeQueue _queue;
};
TEST_F(ThreadSafeQueueTest, OneMessage)
{
    std::unique_ptr<ICommand> command_out = std::make_unique<TestCommand>("Command_1");
    EXPECT_NO_THROW(_queue.Push(std::move(command_out)));
    auto command_in = _queue.Pop();
    EXPECT_EQ(get_id(command_in.get()), "Command_1");
}

// после остановки очереди Pop() на пустой очереди не ждет и возвращает nullptr
TEST_F(ThreadSafeQueueTest, PopReturnsNullAfterStop)
{
    _queue.Stop();
    EXPECT_EQ(_queue.Pop(), nullptr);
}

using namespace std::chrono_literals;

class ThreadTest: public ::testing::Test {
protected:
    std::shared_ptr<ThreadSafeQueue> _main_queue = std::make_shared<ThreadSafeQueue>();
    CommandHandler      _main_handler{_main_queue};
    std::thread         _thread;

    // метод вызываемый перед тестом
    void SetUp() override {
        _thread = std::thread([this]() {
            _main_handler.Worker();
        });
    }
    // метод вызываемый после теста
    void TearDown() override {
        _main_handler.SoftStop();
        _thread.join();
    };
};

// Проверка обычной работы по созданию объектов
TEST_F(ThreadTest, CommandHandler)
{
    auto            queue = std::make_shared<ThreadSafeQueue>();
    CommandHandler  handler(queue);
    // ThreadCommand   thread_command{[&handler](){
    //     handler.Worker();
    // }};
    _main_queue->Push(std::make_unique<ThreadCommand>([&handler](){
        handler.Worker();
    }));
    // thread_command.Execute();
    // EXPECT_EQ(service_b->name(), "This is ServiceB");

    // дадим время поработать
    std::this_thread::sleep_for(1ms);

    handler.SoftStop();

    // чтобы поток успел остановиться
    std::this_thread::sleep_for(1ms);
}

// событие для синхронизации потоков в тестах
class TestEvent {
    std::mutex                  _mutex;
    std::condition_variable     _cv;
    bool                        _set = false;
public:
    void Set() {
        {
            std::unique_lock lock(_mutex);
            _set = true;
        }
        _cv.notify_all();
    }
    void Wait() {
        std::unique_lock lock(_mutex);
        _cv.wait(lock, [this] { return _set; });
    }
    template <typename Rep, typename Period>
    bool WaitFor(std::chrono::duration<Rep, Period> timeout) {
        std::unique_lock lock(_mutex);
        return _cv.wait_for(lock, timeout, [this] { return _set; });
    }
};

class StopTest: public ::testing::Test {
protected:
    class CountCommand: public ICommand {
        std::atomic_int& _counter;
    public:
        CountCommand(std::atomic_int& counter): _counter(counter) {}
        void Execute() override {
            ++_counter;
        }
    };
    class WaitCommand: public ICommand {
        TestEvent& _gate;
    public:
        WaitCommand(TestEvent& gate): _gate(gate) {}
        void Execute() override {
            _gate.Wait();
        }
    };
    // записывает свой id в журнал: по журналу видно порядок выполнения
    class RecordCommand: public ICommand {
        int                 _id;
        std::vector<int>&   _log;
    public:
        RecordCommand(int id, std::vector<int>& log): _id(id), _log(log) {}
        void Execute() override {
            _log.push_back(_id);
        }
    };
    // бросает исключение только при первом выполнении
    class ThrowOnceCommand: public ICommand {
        std::atomic_int& _counter;
        bool _thrown = false;
    public:
        ThrowOnceCommand(std::atomic_int& counter): _counter(counter) {}
        void Execute() override {
            if (!_thrown) {
                _thrown = true;
                throw SendException("first run failed");
            }
            ++_counter;
        }
    };

    std::shared_ptr<ThreadSafeQueue> _queue = std::make_shared<ThreadSafeQueue>();
    CommandHandler  _handler{_queue};
    TestEvent       _finished;
    std::thread     _thread;

    // запуск обработчика в отдельном потоке
    void StartWorker() {
        _thread = std::thread([this]() {
            _handler.Worker();
            _finished.Set();
        });
    }
    void TearDown() override {
        _handler.HardStop();
        if (_thread.joinable()) {
            _thread.join();
        }
    }
};

// hard stop: поток завершается, оставшиеся команды не выполняются
TEST_F(StopTest, HardStopSkipsQueuedCommands)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<HardStopCommand>(_handler));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 0);
}

// hard stop из другого потока будит ожидающий Pop() и завершает поток
TEST_F(StopTest, HardStopWakesIdleWorker)
{
    StartWorker();
    // даем потоку дойти до ожидания в Pop(), иначе он выйдет по проверке в начале цикла
    std::this_thread::sleep_for(10ms);

    _handler.HardStop();

    EXPECT_TRUE(_finished.WaitFor(1s));
}

// исключение в команде: обработчик ставит в очередь повторитель, и команда выполняется повторно
TEST_F(StopTest, ExceptionRunsRepeatCommand)
{
    std::atomic_int executed{0};
    _handler.AddException<ThrowOnceCommand, SendException, FirstRepeatCommand>();
    _queue->Push(std::make_unique<ThrowOnceCommand>(executed));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 1);
}

// soft stop: поток завершается, когда очередь пуста, и все команды выполнены
TEST_F(StopTest, SoftStopRunsAllQueuedCommands)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 3);
}

// обычное состояние: команды выполняются в порядке очереди
TEST_F(StopTest, NormalRunsCommandsInQueueOrder)
{
    std::vector<int> log;
    _queue->Push(std::make_unique<RecordCommand>(1, log));
    _queue->Push(std::make_unique<RecordCommand>(2, log));
    _queue->Push(std::make_unique<RecordCommand>(3, log));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(log, (std::vector<int>{1, 2, 3}));
}

// soft stop не прерывает выполняющуюся команду и не завершает поток, пока она не закончилась
TEST_F(StopTest, SoftStopWaitsForRunningCommand)
{
    TestEvent       gate;
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<WaitCommand>(gate));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_FALSE(_finished.WaitFor(10ms));
    gate.Set();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 1);
}

// soft stop из другого потока будит ожидающий Pop() и завершает поток
TEST_F(StopTest, SoftStopWakesIdleWorker)
{
    StartWorker();

    _handler.SoftStop();

    EXPECT_TRUE(_finished.WaitFor(1s));
}

// hard stop в Обычном состоянии: команды до него выполняются, после него поток завершается без выполнения
TEST_F(StopTest, HardStopInNormalAfterCommands)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<HardStopCommand>(_handler));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 1);
}

// состояние MoveTo создается через IoC с очередью назначения, поэтому фикстура регистрирует его в тестовом скоупе
// обработчик получает скоуп потока первой командой, как игровые потоки
class MoveToTest: public StopTest {
protected:
    // команда переключения, которая всегда бросает исключение и считает свои запуски
    class ThrowingMoveToCommand: public MoveToCommand {
        std::atomic_int& _attempts;
    public:
        ThrowingMoveToCommand(IoC& ioc, std::shared_ptr<ThreadSafeQueue> destination, std::atomic_int& attempts):
            MoveToCommand(ioc, std::move(destination)), _attempts(attempts) {}
        void Execute() override {
            ++_attempts;
            throw SendException("move failed");
        }
    };
    // команда возврата в Обычное состояние, которая всегда бросает исключение и считает свои запуски
    class ThrowingRunCommand: public RunCommand {
        std::atomic_int& _attempts;
    public:
        ThrowingRunCommand(IoC& ioc, std::atomic_int& attempts):
            RunCommand(ioc), _attempts(attempts) {}
        void Execute() override {
            ++_attempts;
            throw SendException("run failed");
        }
    };

    std::shared_ptr<Scope>              _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    IoC                                 _ioc{_root_scope};
    std::shared_ptr<ThreadSafeQueue>    _destination = std::make_shared<ThreadSafeQueue>();
    std::shared_ptr<ThreadSafeQueue>    _other = std::make_shared<ThreadSafeQueue>();

    void SetUp() override {
        _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "State.MoveTo", [](IoC&, const Arg& arg) {
            return std::shared_ptr<IState>(std::make_shared<MoveToState>(arg[0].Get<std::shared_ptr<ThreadSafeQueue>>()));
        })->Execute();
        _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "State.Normal", [](IoC&, const Arg&) {
            return std::shared_ptr<IState>(std::make_shared<NormalState>());
        })->Execute();
        _queue->Push(std::make_unique<IoCNewThreadScopeCommand>(_ioc, _root_scope));
    }
};

// после MoveToCommand команды уходят в очередь назначения и не выполняются на этом обработчике
TEST_F(MoveToTest, CommandsGoToDestinationQueueAfterMoveTo)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_NE(_destination->TryPop(1s), nullptr);
    EXPECT_NE(_destination->TryPop(1s), nullptr);
    EXPECT_EQ(executed, 0);
}

// MoveToCommand в состоянии MoveTo тоже уходит в очередь назначения и не меняет ее
TEST_F(MoveToTest, MoveToCommandInMoveToIsRedirected)
{
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _other));

    StartWorker();

    auto redirected = _destination->TryPop(1s);
    ASSERT_NE(redirected, nullptr);
    EXPECT_NE(dynamic_cast<MoveToCommand*>(redirected.get()), nullptr);
    EXPECT_TRUE(_other->Empty());
}

// SoftStopCommand в состоянии MoveTo уходит в очередь назначения и не завершает поток
TEST_F(MoveToTest, SoftStopInMoveToDoesNotFinishWorker)
{
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    ASSERT_NE(_destination->TryPop(1s), nullptr);
    EXPECT_FALSE(_finished.WaitFor(10ms));
}

// исключение в MoveToCommand: переход не происходит, команда снова ставится через обработчик исключений
TEST_F(MoveToTest, ExceptionInMoveToCommandKeepsState)
{
    std::atomic_int attempts{0};
    std::atomic_int executed{0};
    _handler.AddException<ThrowingMoveToCommand, SendException, FirstRepeatCommand>();
    _queue->Push(std::make_unique<ThrowingMoveToCommand>(_ioc, _destination, attempts));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(attempts, 2);
    EXPECT_EQ(executed, 1);
    EXPECT_TRUE(_destination->Empty());
}

// HardStop в состоянии MoveTo выполняется и завершает поток, оставшиеся команды не выполняются
TEST_F(MoveToTest, HardStopInMoveToFinishesWorker)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<HardStopCommand>(_handler));
    _queue->Push(std::make_unique<CountCommand>(executed));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 0);
}

// RunCommand возвращает Обычное состояние: следующие команды снова выполняются на этом обработчике
TEST_F(MoveToTest, RunCommandReturnsToNormal)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<RunCommand>(_ioc));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 1);
    EXPECT_NE(_destination->TryPop(1s), nullptr);
    EXPECT_TRUE(_destination->Empty());
}

// RunCommand в Обычном состоянии не меняет его: команды до и после нее выполняются на этом обработчике
TEST_F(MoveToTest, RunCommandInNormalKeepsNormal)
{
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<RunCommand>(_ioc));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<SoftStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(executed, 2);
}

// исключение в RunCommand: переход не происходит, команды после нее продолжают уходить в очередь назначения
TEST_F(MoveToTest, ExceptionInRunCommandKeepsMoveTo)
{
    std::atomic_int attempts{0};
    std::atomic_int executed{0};
    _queue->Push(std::make_unique<MoveToCommand>(_ioc, _destination));
    _queue->Push(std::make_unique<ThrowingRunCommand>(_ioc, attempts));
    _queue->Push(std::make_unique<CountCommand>(executed));
    _queue->Push(std::make_unique<HardStopCommand>(_handler));

    StartWorker();

    EXPECT_TRUE(_finished.WaitFor(1s));
    EXPECT_EQ(attempts, 1);
    EXPECT_EQ(executed, 0);
    EXPECT_NE(_destination->TryPop(1s), nullptr);
    EXPECT_TRUE(_destination->Empty());
}

// SleepCommand берет SleepState из IoC, поэтому фикстура регистрирует его в тестовом скоупе
class SleepCommandTest: public ::testing::Test {
protected:
    std::shared_ptr<Scope>      _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    IoC                         _ioc{_root_scope};
    std::shared_ptr<SleepState> _state = std::make_shared<SleepState>();

    void SetUp() override {
        _ioc.resolve<std::shared_ptr<ICommand>>("IoC.Register", "SleepState", [this](IoC&, const Arg&) {
            return _state;
        })->Execute();
    }
};

// SleepCommand спит до сохраненной границы и сохраняет конец следующей секунды
TEST_F(SleepCommandTest, SleepsUntilSavedBoundary)
{
    auto start = SleepState::Clock::now();
    _state->_next_second = start + 300ms;
    SleepCommand command(_ioc);

    command.Execute();

    EXPECT_GE(SleepState::Clock::now() - start, 300ms);
    EXPECT_GT(_state->_next_second, start + 300ms);
    EXPECT_TRUE(_state->_next_second == std::chrono::floor<std::chrono::seconds>(_state->_next_second));
}

// граница уже прошла: сна нет, сохраняется конец текущей секунды
TEST_F(SleepCommandTest, NoSleepWhenBoundaryAlreadyPassed)
{
    auto start = SleepState::Clock::now();
    _state->_next_second = start - 5s;
    SleepCommand command(_ioc);

    command.Execute();

    EXPECT_LT(SleepState::Clock::now() - start, 100ms);
    EXPECT_GT(_state->_next_second, start);
    EXPECT_LE(_state->_next_second, start + 2s);
    EXPECT_TRUE(_state->_next_second == std::chrono::floor<std::chrono::seconds>(_state->_next_second));
}
