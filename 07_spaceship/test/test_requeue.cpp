#include <gtest/gtest.h>

#include <thread.hpp>
#include <requeue.hpp>
#include <store.hpp>
#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <thread>

using namespace std::chrono_literals;

class RequeueTest: public ::testing::Test {
protected:
    class CountCommand: public ICommand {
        std::atomic_int& _counter;
    public:
        CountCommand(std::atomic_int& counter): _counter(counter) {}
        void Execute() override {
            ++_counter;
        }
    };
    // бросает исключение только при втором выполнении
    class ThrowOnSecondCommand: public ICommand {
        int _runs = 0;
    public:
        void Execute() override {
            if (++_runs == 2) {
                throw SendException("second run failed");
            }
        }
    };

    std::shared_ptr<Scope>                  _root_scope = std::make_shared<Scope>("IoC.Register", [](IoC& ioc, const Arg& arg) -> IoCValue {
        if (arg.size() != 2) {throw std::invalid_argument("IoC.Register expects (std::string key, factory)");}
        return std::shared_ptr<ICommand>(std::make_shared<IoCRegisterCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<Factory>()));
    });
    std::shared_ptr<IoC>                    _ioc = std::make_shared<IoC>(_root_scope);
    std::shared_ptr<Store<ThreadSafeQueue>> _queue_store = std::make_shared<Store<ThreadSafeQueue>>();
    std::shared_ptr<ThreadSafeQueue>        _queue = std::make_shared<ThreadSafeQueue>();

    void SetUp() override {
        RegisterStore<ThreadSafeQueue>(_ioc, "ThreadSafeQueue", _queue_store);
        _queue_store->Add("GameQueue1", _queue);

        _ioc->resolve<std::shared_ptr<ICommand>>("IoC.Register", "RequeueCommand", [](IoC& ioc, const Arg& arg) {
            if (arg.size() != 2 && arg.size() != 3) {throw std::invalid_argument("RequeueCommand expects (std::string queue_name, std::shared_ptr<ICommand> command, std::function<bool()> condition = {})");}
            std::function<bool()> condition = arg.size() == 3 ? arg[2].Get<std::function<bool()>>() : std::function<bool()>{};
            return std::unique_ptr<ICommand>(std::make_unique<RequeueCommand>(ioc, arg[0].Get<std::string>(), arg[1].Get<std::shared_ptr<ICommand>>(), condition));
        })->Execute();
    }

    std::unique_ptr<ICommand> MakeRequeue(std::shared_ptr<ICommand> command, std::function<bool()> condition = {}) {
        return _ioc->resolve<std::unique_ptr<ICommand>>("RequeueCommand", std::string("GameQueue1"), std::move(command), std::move(condition));
    }
};

// одно выполнение: внутренняя команда выполняется и сама команда снова стоит в очереди
TEST_F(RequeueTest, ExecuteRunsCommandAndRequeuesItself)
{
    std::atomic_int executed{0};
    auto command = MakeRequeue(std::make_shared<CountCommand>(executed));

    command->Execute();

    EXPECT_EQ(executed, 1);
    EXPECT_EQ(_queue->Size(), 1);
}

// команда выполняется снова каждый раз, когда очередь ее достает
TEST_F(RequeueTest, RepeatsEachTimeItIsPopped)
{
    std::atomic_int executed{0};
    auto command = MakeRequeue(std::make_shared<CountCommand>(executed));
    command->Execute();

    for (int i = 0; i < 3; ++i) {
        auto next = _queue->Pop();
        next->Execute();
    }

    EXPECT_EQ(executed, 4);
    EXPECT_EQ(_queue->Size(), 1);
}

// исключение внутренней команды прерывает цикл: повторной постановки нет
TEST_F(RequeueTest, ExceptionStopsRequeue)
{
    auto command = MakeRequeue(std::make_shared<ThrowOnSecondCommand>());
    command->Execute();

    auto next = _queue->Pop();
    EXPECT_THROW(next->Execute(), SendException);
    EXPECT_TRUE(_queue->Empty());
}

// условие false: внутренняя команда не выполняется и повторной постановки нет
TEST_F(RequeueTest, FalseConditionSkipsCommandAndRequeue)
{
    std::atomic_int executed{0};
    auto command = MakeRequeue(std::make_shared<CountCommand>(executed), [] { return false; });

    command->Execute();

    EXPECT_EQ(executed, 0);
    EXPECT_TRUE(_queue->Empty());
}

// условие меняется между повторами: цикл останавливается на следующей выполняемой очереди команде
TEST_F(RequeueTest, ConditionTurnedFalseStopsRepeating)
{
    std::atomic_int executed{0};
    std::atomic_bool active{true};
    auto command = MakeRequeue(std::make_shared<CountCommand>(executed), [&active] { return active.load(); });
    command->Execute();

    active = false;
    _queue->Pop()->Execute();

    EXPECT_EQ(executed, 1);
    EXPECT_TRUE(_queue->Empty());
}

// hard stop останавливает бесконечный цикл в потоке обработчика
TEST_F(RequeueTest, HardStopStopsEndlessRequeue)
{
    std::atomic_int executed{0};
    CommandHandler handler{_queue};
    _queue->Push(MakeRequeue(std::make_shared<CountCommand>(executed)));

    std::promise<void> finished;
    std::future<void> done = finished.get_future();
    std::thread worker([this, &handler, &finished]() {
        IoCNewThreadScopeCommand(*_ioc, _root_scope).Execute();
        handler.Worker();
        finished.set_value();
    });

    std::this_thread::sleep_for(10ms);
    handler.HardStop();

    EXPECT_EQ(done.wait_for(1s), std::future_status::ready);
    worker.join();
    EXPECT_GT(executed, 0);
}
