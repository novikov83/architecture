#include <gtest/gtest.h>

#include <message.pb.h>
#include <thread.hpp>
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

    static std::string ValidPayload(const std::string& item_id) {
        spaceship::proto::Message message;
        message.set_game_id("game-1");
        message.set_item_id(item_id);
        message.set_operation_id("op-1");
        std::string data;
        EXPECT_TRUE(message.SerializeToString(&data));
        return data;
    }

    std::vector<std::string>                _events;
    std::shared_ptr<ThreadSafeQueue>        _queue = std::make_shared<ThreadSafeQueue>();
    std::shared_ptr<FakeMessageSource>      _source = std::make_shared<FakeMessageSource>(_events);
    RequestHandler                          _handler{_queue, _source};
    std::promise<void>                      _finished;
    std::future<void>                       _done = _finished.get_future();
    std::thread                             _thread;

    // запуск обработчика в отдельном потоке
    void StartWorker() {
        _thread = std::thread([this]() {
            _handler.Worker();
            _finished.set_value();
        });
    }
    bool WaitFinished(std::chrono::milliseconds timeout) {
        return _done.wait_for(timeout) == std::future_status::ready;
    }
    void TearDown() override {
        _handler.HardStop();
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
    _handler.SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1", "commit", "cmd 2"}));
}

// сообщение, которое не разбирается protobuf, коммитится и пропускается, команды продолжают выполняться
TEST_F(RequestHandlerTest, BrokenMessageIsCommittedAndSkipped)
{
    _source->AddPayload(std::string("\x0f", 1));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));
    _handler.SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1"}));
}

// soft stop: читаются все сообщения и команды, поток завершается только когда обе очереди пусты
TEST_F(RequestHandlerTest, SoftStopDrainsKafkaAndQueue)
{
    _source->AddPayload(ValidPayload("ship-1"));
    _source->AddPayload(ValidPayload("ship-2"));
    _source->AddPayload(ValidPayload("ship-3"));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));
    _handler.SoftStop();

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit", "cmd 1", "commit", "commit"}));
}

// hard stop из команды: оставшиеся команды не выполняются
TEST_F(RequestHandlerTest, HardStopSkipsQueuedCommands)
{
    _source->AddPayload(ValidPayload("ship-1"));
    _queue->Push(std::make_unique<HardStopCommand>(_handler));
    _queue->Push(std::make_unique<RecordCommand>(_events, "cmd 1"));

    StartWorker();

    EXPECT_TRUE(WaitFinished(1s));
    EXPECT_EQ(_events, (std::vector<std::string>{"commit"}));
}

// hard stop из другого потока будит ожидающий Poll() и завершает поток
TEST_F(RequestHandlerTest, HardStopWakesIdleWorker)
{
    StartWorker();

    _handler.HardStop();

    EXPECT_TRUE(WaitFinished(1s));
}

// soft stop из другого потока завершает поток, когда обе очереди пусты
TEST_F(RequestHandlerTest, SoftStopWakesIdleWorker)
{
    StartWorker();

    _handler.SoftStop();

    EXPECT_TRUE(WaitFinished(1s));
}
