#include <gtest/gtest.h>

#include <cppkafka/cppkafka.h>

#include <message.hpp>

#include <chrono>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono_literals;

// Интеграционные тесты: нужен запущенный брокер Kafka на localhost:9092
// Без брокера тесты пропускаются.
class BrokerTest: public ::testing::Test
{
protected:
    const std::string _broker = "localhost:9092";
    // уникальные имена, чтобы запуски не мешали друг другу
    const std::string _suffix = std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    const std::string _topic = "test_topic_" + _suffix;
    const std::string _group = "test_group_" + _suffix;

    cppkafka::Configuration ProducerConfig() const
    {
        return {
            { "metadata.broker.list", _broker },
            { "acks", "all" },
            { "enable.idempotence", "true" },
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

    cppkafka::Configuration ConsumerConfig(const std::string& group) const
    {
        return {
            { "metadata.broker.list", _broker },
            { "group.id", group },
            { "enable.auto.commit", "false" },
            { "auto.offset.reset", "earliest" },
        };
    }

    // читает сообщения, пока не наберётся count или не выйдет таймаут
    std::vector<cppkafka::Message> ConsumeMessages(cppkafka::Consumer& consumer, size_t count, std::chrono::seconds timeout)
    {
        std::vector<cppkafka::Message> messages;
        std::vector<std::string> errors;
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (messages.size() < count && std::chrono::steady_clock::now() < deadline) {
            cppkafka::Message msg = consumer.poll();
            if (!msg || msg.is_eof()) {
                continue;
            }
            if (msg.get_error()) {
                errors.push_back(msg.get_error().to_string());
                continue;
            }
            messages.push_back(std::move(msg));
        }
        if (messages.size() < count) {
            for (const auto& e : errors) {
                ADD_FAILURE() << "consumer error: " << e;
            }
        }
        return messages;
    }
};

// producer отправляет сообщения, consumer получает их с теми же ключами и значениями,
// а сообщения одного ключа приходят в том же порядке, в котором были отправлены
TEST_F(BrokerTest, ProduceAndConsume)
{
    cppkafka::Producer producer(ProducerConfig());
    // ключ нужен для распределения по партициям
    // сообщения с одним ключем гарантированно обрабатываются в том же порядке
    std::string key = "Commands";
    for (int i = 0; i < 10; ++i) {
        std::string value = "Text of message " + std::to_string(i);
        producer.produce(cppkafka::MessageBuilder(_topic).key(key).payload(value));
    }
    producer.flush(10s);

    cppkafka::Consumer consumer(ConsumerConfig(_group));
    consumer.subscribe({_topic});
    SCOPED_TRACE("Чтение 10 сообщений");
    auto messages = ConsumeMessages(consumer, 10, 15s);
    ASSERT_EQ(messages.size(), 10);

    int i = 0;
    for (const auto& msg : messages) {
        EXPECT_EQ(msg.get_payload(), "Text of message " + std::to_string(i));
        ++i;
    }
}

// после commit новый consumer той же группы получает только непрочитанные сообщения,
// а consumer другой группы читает топик с начала
TEST_F(BrokerTest, CommittedOffset)
{
    cppkafka::Producer producer(ProducerConfig());
    std::string key = "Commands";
    for (int i = 0; i < 3; ++i) {
        std::string value = "New text of message " + std::to_string(i);
        producer.produce(cppkafka::MessageBuilder(_topic).key(key).payload(value));
    }
    producer.flush(10s);

    {
        cppkafka::Consumer consumer(ConsumerConfig(_group));
        consumer.subscribe({_topic});
        SCOPED_TRACE("Первое чтение группы, 3 сообщения");
        auto messages = ConsumeMessages(consumer, 3, 15s);
        ASSERT_EQ(messages.size(), 3);
        for (const auto& msg : messages) {
            consumer.commit(msg);
        }
    }

    std::string next_value = "New text message 3";
    producer.produce(cppkafka::MessageBuilder(_topic).key(key).payload(next_value));
    producer.flush(10s);

    cppkafka::Consumer same_group(ConsumerConfig(_group));
    same_group.subscribe({_topic});
    {
        SCOPED_TRACE("Второе чтение группы, 1 сообщение");
        auto next = ConsumeMessages(same_group, 1, 15s);
        ASSERT_EQ(next.size(), 1);
        EXPECT_EQ(std::string(next[0].get_payload()), "New text message 3");
    }

    cppkafka::Consumer other_group(ConsumerConfig(_group + "_other"));
    other_group.subscribe({_topic});
    {
        SCOPED_TRACE("Чтение другой группы, 4 сообщения");
        EXPECT_EQ(ConsumeMessages(other_group, 4, 15s).size(), 4);
    }
}

// KafkaMessageSource читает сообщения из топика spaceship_in (группа spaceship) и коммитит их
class KafkaSourceTest: public BrokerTest
{
protected:
    // читает сообщения, пока не придет ожидаемое или не выйдет таймаут; каждое полученное сообщение коммитится
    bool PollUntil(KafkaMessageSource& source, const std::string& expected, std::chrono::seconds timeout)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            auto payload = source.Poll(200ms);
            if (!payload) {
                continue;
            }
            source.Commit();
            if (*payload == expected) {
                return true;
            }
        }
        return false;
    }
};

TEST_F(KafkaSourceTest, PollReturnsProducedMessage)
{
    const std::string text = "source message " + _suffix;
    cppkafka::Producer producer(ProducerConfig());
    producer.produce(cppkafka::MessageBuilder("spaceship_in").key("Commands").payload(text));
    producer.flush(10s);

    KafkaMessageSource source;
    EXPECT_TRUE(PollUntil(source, text, 15s));
}

TEST_F(KafkaSourceTest, CommitWithoutMessageDoesNothing)
{
    KafkaMessageSource source;
    EXPECT_NO_THROW(source.Commit());
}

// брокер недоступен: Poll() не падает и возвращает nullopt
TEST_F(KafkaSourceTest, UnreachableBrokerPollsNothing)
{
    const char* env = std::getenv("KAFKA_BROKERS");
    std::optional<std::string> previous;
    if (env) {
        previous = env;
    }

    setenv("KAFKA_BROKERS", "localhost:1", 1);
    {
        KafkaMessageSource source;
        for (int i = 0; i < 5; ++i) {
            EXPECT_FALSE(source.Poll(100ms));
        }
    }

    if (previous) {
        setenv("KAFKA_BROKERS", previous->c_str(), 1);
    } else {
        unsetenv("KAFKA_BROKERS");
    }
}
