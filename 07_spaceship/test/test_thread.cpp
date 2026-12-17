#include <gtest/gtest.h>

#include <thread.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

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
