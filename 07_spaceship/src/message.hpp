#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>

// источник входящих сообщений (например, топик брокера)
class IMessageSource
{
public:
    virtual ~IMessageSource() = default;

    // ожидание сообщения не дольше timeout, nullopt если сообщения нет
    virtual std::optional<std::string> Poll(std::chrono::milliseconds timeout) = 0;
    // подтверждение последнего полученного сообщения
    virtual void Commit() = 0;
};

// источник сообщений из топика Kafka
// cppkafka спрятан за Impl: заголовки src/ разбирает генератор адаптеров без путей до сторонних библиотек
class KafkaMessageSource: public IMessageSource
{
    class Impl; // убрать реализацию через Impl после переделки генератора (когда он будет брать только нужные файлы с интерфейсом а не все)
    std::unique_ptr<Impl> _impl;

public:
    KafkaMessageSource();
    ~KafkaMessageSource() override;

    std::optional<std::string> Poll(std::chrono::milliseconds timeout) override;
    void Commit() override;
};
