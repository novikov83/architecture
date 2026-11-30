#include <gtest/gtest.h>

#include <thread.hpp>
#include <string>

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

using namespace std::chrono_literals;

class ThreadTest: public ::testing::Test {
protected:
    ThreadSafeQueue     _main_queue;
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
    ThreadSafeQueue queue;
    CommandHandler  handler(queue);
    // ThreadCommand   thread_command{[&handler](){
    //     handler.Worker();
    // }};
    _main_queue.Push(std::make_unique<ThreadCommand>([&handler](){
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
