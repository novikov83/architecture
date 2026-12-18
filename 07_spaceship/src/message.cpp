#include "message.hpp"

#include <cstdlib>
#include <iostream>

#include <cppkafka/cppkafka.h>

// адрес брокера из переменной окружения KAFKA_BROKERS, по умолчанию локальный брокер
static std::string KafkaBrokers()
{
    const char* brokers = std::getenv("KAFKA_BROKERS");
    return brokers ? brokers : "localhost:9092";
}
class KafkaMessageSource::Impl
{
    cppkafka::Consumer                  _consumer;
    std::optional<cppkafka::Message>    _last;

public:
    Impl():
        _consumer(cppkafka::Configuration{
            { "metadata.broker.list", KafkaBrokers() },
            { "group.id", "spaceship" },
            { "enable.auto.commit", "false" },
            { "auto.offset.reset", "earliest" },
        })
    {
        _consumer.subscribe({"spaceship_in"});
    }

    std::optional<std::string> Poll(std::chrono::milliseconds timeout)
    {
        cppkafka::Message msg = _consumer.poll(timeout);
        if (!msg || msg.is_eof()) {
            return std::nullopt;
        }
        if (msg.get_error()) {
            std::cerr << "Kafka error: " << msg.get_error().to_string() << std::endl;
            return std::nullopt;
        }
        _last = std::move(msg);
        return std::string(_last->get_payload());
    }

    void Commit()
    {
        if (_last) {
            _consumer.commit(*_last);
            _last.reset();
        }
    }
};

KafkaMessageSource::KafkaMessageSource(): _impl(std::make_unique<Impl>()) {}

KafkaMessageSource::~KafkaMessageSource() = default;

std::optional<std::string> KafkaMessageSource::Poll(std::chrono::milliseconds timeout)
{
    return _impl->Poll(timeout);
}

void KafkaMessageSource::Commit()
{
    _impl->Commit();
}
