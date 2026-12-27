#include <gtest/gtest.h>

#include <cppkafka/cppkafka.h>

#include <chrono>
#include <string>
#include <thread>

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

    // общий producer для всех тестов: создается при первом обращении
    cppkafka::Producer& SharedProducer()
    {
        static cppkafka::Producer producer(ProducerConfig());
        return producer;
    }

    // отправка запроса в топик для входящих сообщений
    void Send(const spaceship::proto::RequestMessage& request_message)
    {
        std::string value;
        ASSERT_TRUE(request_message.SerializeToString(&value));

        cppkafka::Producer& producer = SharedProducer();
        producer.produce(cppkafka::MessageBuilder(_topic_in).key(_key).payload(value));
        producer.flush(10s);
    }

    // проверка доступности брокера перед каждым тестом
    void SetUp() override
    {
        try {
            cppkafka::Producer& producer = SharedProducer();
            producer.set_log_level(cppkafka::LogLevel::LogEmerg);
            producer.get_metadata(true, 3s);
        }
        catch (const cppkafka::Exception& e) {
            GTEST_SKIP() << "Kafka broker is not available: " << e.what();
        }
    }
};

// отправка запроса на создание игры
TEST_F(ServerTest, CreateGame)
{
    spaceship::proto::RequestMessage request_message;
    request_message.set_operation_id("create_game");
    request_message.set_queue_id(_topic_out);

    Send(request_message);
}

// создание игры, вход игрока user-1 и корабля с координатами (12, 5)
TEST_F(ServerTest, CreateShip)
{
    spaceship::proto::RequestMessage create_game;
    create_game.set_operation_id("create_game");
    create_game.set_queue_id(_topic_out);
    Send(create_game);

    spaceship::proto::RequestMessage join_game;
    join_game.set_operation_id("join_game");
    join_game.set_game_id("1");
    join_game.set_user_id("user-1");
    join_game.set_queue_id(_topic_out);
    Send(join_game);

    spaceship::proto::RequestMessage create_ship;
    create_ship.set_operation_id("create_ship");
    create_ship.set_game_id("1");
    create_ship.set_user_id("user-1");
    create_ship.set_queue_id(_topic_out);
    (*create_ship.mutable_arguments())["x"].set_int32_value(12);
    (*create_ship.mutable_arguments())["y"].set_int32_value(5);
    Send(create_ship);
}

// создание игры, вход игрока user-1, корабля и движение со скоростью (-7, 3)
TEST_F(ServerTest, MoveShip)
{
    spaceship::proto::RequestMessage create_game;
    create_game.set_operation_id("create_game");
    create_game.set_queue_id(_topic_out);
    Send(create_game);

    spaceship::proto::RequestMessage join_game;
    join_game.set_operation_id("join_game");
    join_game.set_game_id("1");
    join_game.set_user_id("user-1");
    join_game.set_queue_id(_topic_out);
    Send(join_game);

    spaceship::proto::RequestMessage create_ship;
    create_ship.set_operation_id("create_ship");
    create_ship.set_game_id("1");
    create_ship.set_user_id("user-1");
    create_ship.set_queue_id(_topic_out);
    (*create_ship.mutable_arguments())["x"].set_int32_value(12);
    (*create_ship.mutable_arguments())["y"].set_int32_value(5);
    Send(create_ship);

    spaceship::proto::RequestMessage move;
    move.set_operation_id("move");
    move.set_game_id("1");
    move.set_user_id("user-1");
    move.set_item_id("1");
    move.set_queue_id(_topic_out);
    (*move.mutable_arguments())["dx"].set_int32_value(-7);
    (*move.mutable_arguments())["dy"].set_int32_value(3);
    Send(move);
}
