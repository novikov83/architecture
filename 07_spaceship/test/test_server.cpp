#include <gtest/gtest.h>

#include <cppkafka/cppkafka.h>

#include <chrono>
#include <string>

#include <message.pb.h>

using namespace std::chrono_literals;

class ServerTest: public ::testing::Test
{
protected:
    const std::string _broker = "localhost:9092";

    // топик для входящих сообщений для server
    const std::string _topic_in = "spaceship_in";

    // топик для исходящих сообщений из server
    const std::string _topic_out = "spaceship_out";

    const std::string _group = "spaceship_group";

    const std::string _key = "spaceship";

    cppkafka::Configuration ProducerConfig() const
    {
        return {
            { "metadata.broker.list", _broker },
            { "acks", "all" },
            { "enable.idempotence", "true" },
        };
    }
    cppkafka::Configuration ConsumerConfig() const
    {
        return {
            { "metadata.broker.list", _broker },
            { "group.id", _group },
            { "enable.auto.commit", "false" },
            { "auto.offset.reset", "earliest" },
        };
    }

    // проверка доступности брокера перед каждым тестом
    void SetUp() override
    {
        try {
            cppkafka::Producer producer(ProducerConfig());
            producer.set_log_level(cppkafka::LogLevel::LogEmerg);
            producer.get_metadata(true, 3s);
        }
        catch (const cppkafka::Exception& e) {
            GTEST_SKIP() << "Kafka broker is not available: " << e.what();
        }
    }
};

// отправка запроса на создание игры
// в ответ должен прийти номер игры
TEST_F(ServerTest, CreateGame)
{
    spaceship::proto::RequestMessage request_message;
    request_message.set_operation_id("create_game");
    request_message.set_queue_id(_topic_out);
    std::string value;
    ASSERT_TRUE(request_message.SerializeToString(&value));

    cppkafka::Producer producer(ProducerConfig());

    producer.produce(cppkafka::MessageBuilder(_topic_in).key(_key).payload(value));
    producer.flush(10s);

}