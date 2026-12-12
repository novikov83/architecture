#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <message.pb.h>
#include <google/protobuf/util/message_differencer.h>

using spaceship::proto::Position;
using spaceship::proto::Ship;

spaceship::proto::ArgumentValue& Arg(spaceship::proto::Message& message, const std::string& key)
{
    return (*message.mutable_arguments())[key];
}

// 1. Сериализация и десериализация сообщения (round-trip).
TEST(ProtobufTest, SerializeRoundTrip)
{
    Ship ship;
    ship.set_name("Falcon");
    ship.set_fuel(42);
    ship.mutable_location()->set_x(1);
    ship.mutable_location()->set_y(-3);

    std::string data;
    ASSERT_TRUE(ship.SerializeToString(&data));

    Ship parsed;
    ASSERT_TRUE(parsed.ParseFromString(data));
    EXPECT_EQ(parsed.name(), "Falcon");
    EXPECT_EQ(parsed.fuel(), 42);
    EXPECT_EQ(parsed.location().x(), 1);
    EXPECT_EQ(parsed.location().y(), -3);
    EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(ship, parsed));
}

// 2. Значения по умолчанию у пустого сообщения.
TEST(ProtobufTest, DefaultValues)
{
    Ship ship;
    EXPECT_EQ(ship.fuel(), 0);
    EXPECT_EQ(ship.name(), "");
    EXPECT_FALSE(ship.has_location());
    EXPECT_EQ(ship.status_case(), Ship::STATUS_NOT_SET);
}

// 3. Поле repeated.
TEST(ProtobufTest, RepeatedField)
{
    Ship ship;
    ship.add_crew("Alice");
    ship.add_crew("Bob");

    EXPECT_EQ(ship.crew_size(), 2);
    EXPECT_EQ(ship.crew(0), "Alice");
    EXPECT_EQ(ship.crew(1), "Bob");
}

// 4. Поле map.
TEST(ProtobufTest, MapField)
{
    Ship ship;
    (*ship.mutable_cargo())["water"] = 5;
    ship.mutable_cargo()->insert({"ore", 7});

    EXPECT_EQ(ship.cargo_size(), 2);
    EXPECT_EQ(ship.cargo().at("water"), 5);
    EXPECT_EQ(ship.cargo().at("ore"), 7);
}

// 5. Поле oneof: установка одного поля сбрасывает другое.
TEST(ProtobufTest, OneOfField)
{
    Ship ship;
    ship.set_docked_at("Station");
    EXPECT_EQ(ship.status_case(), Ship::kDockedAt);

    ship.set_orbit_altitude(400);
    EXPECT_EQ(ship.status_case(), Ship::kOrbitAltitude);
    EXPECT_EQ(ship.docked_at(), "");
}

// 6. Разбор некорректных данных завершается ошибкой.
TEST(ProtobufTest, ParseBrokenData)
{
    Ship ship;
    EXPECT_FALSE(ship.ParseFromString("\x0f"));
}

// 7. optional: наличие поля проверяется через has_.
TEST(ProtobufTest, OptionalField)
{
    Ship ship;
    EXPECT_FALSE(ship.has_callsign());
    ship.set_callsign("X1");
    EXPECT_TRUE(ship.has_callsign());
}

// 8. Message с аргументами разных типов: сериализация и разбор обратно.
TEST(ProtobufTest, MessageRoundTrip)
{
    spaceship::proto::Message message;
    message.set_game_id("game-1");
    message.set_operation_id("op-42");
    message.set_item_id("ship-7");
    // message.mutable_arguments()->insert({"g", 8});

    Arg(message, "name").set_string_value("Falcon");
    Arg(message, "fuel").set_int32_value(-15);
    Arg(message, "distance").set_int64_value(9000000000LL);
    Arg(message, "speed").set_double_value(2.5);
    Arg(message, "docked").set_bool_value(true);
    Arg(message, "payload").set_bytes_value(std::string("\x01\x02", 2));

    std::string data;
    ASSERT_TRUE(message.SerializeToString(&data));

    spaceship::proto::Message parsed;
    ASSERT_TRUE(parsed.ParseFromString(data));
    EXPECT_EQ(parsed.game_id(), "game-1");
    EXPECT_EQ(parsed.operation_id(), "op-42");
    EXPECT_EQ(parsed.item_id(), "ship-7");

    const auto& parsed_arguments = parsed.arguments();
    ASSERT_EQ(parsed_arguments.size(), 6u);
    EXPECT_EQ(parsed_arguments.at("name").string_value(), "Falcon");
    EXPECT_EQ(parsed_arguments.at("fuel").int32_value(), -15);
    EXPECT_EQ(parsed_arguments.at("distance").int64_value(), 9000000000LL);
    EXPECT_DOUBLE_EQ(parsed_arguments.at("speed").double_value(), 2.5);
    EXPECT_TRUE(parsed_arguments.at("docked").bool_value());
    EXPECT_EQ(parsed_arguments.at("payload").bytes_value(), std::string("\x01\x02", 2));
    EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(message, parsed));
}

// 9. Вложенные аргументы: list и map внутри arguments разбираются обратно.
TEST(ProtobufTest, MessageNestedArguments)
{
    spaceship::proto::Message message;
    message.set_item_id("station");

    auto* crew = Arg(message, "crew").mutable_list_value();
    crew->add_values()->set_string_value("Alice");
    crew->add_values()->set_int32_value(3);

    auto& position = *Arg(message, "position").mutable_map_value()->mutable_values();
    position["x"].set_int32_value(1);
    position["y"].set_int32_value(-3);

    std::string data;
    ASSERT_TRUE(message.SerializeToString(&data));

    spaceship::proto::Message parsed;
    ASSERT_TRUE(parsed.ParseFromString(data));
    EXPECT_EQ(parsed.item_id(), "station");

    const auto& parsed_arguments = parsed.arguments();

    ASSERT_EQ(parsed_arguments.at("crew").kind_case(), spaceship::proto::ArgumentValue::kListValue);
    const auto& values = parsed_arguments.at("crew").list_value().values();
    ASSERT_EQ(values.size(), 2);
    EXPECT_EQ(values[0].string_value(), "Alice");
    EXPECT_EQ(values[1].int32_value(), 3);

    ASSERT_EQ(parsed_arguments.at("position").kind_case(), spaceship::proto::ArgumentValue::kMapValue);
    const auto& parsed_position = parsed_arguments.at("position").map_value().values();
    EXPECT_EQ(parsed_position.at("x").int32_value(), 1);
    EXPECT_EQ(parsed_position.at("y").int32_value(), -3);

    EXPECT_TRUE(google::protobuf::util::MessageDifferencer::Equals(message, parsed));
}
