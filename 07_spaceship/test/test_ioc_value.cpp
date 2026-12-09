#include <gtest/gtest.h>

#include <ioc.hpp>

#include <memory>
#include <string>
#include <typeinfo>

namespace {

struct Tracker {
    int* destroyed;
    explicit Tracker(int* d): destroyed(d) {}
    Tracker(Tracker&& other) noexcept: destroyed(other.destroyed) { other.destroyed = nullptr; }
    ~Tracker() { if (destroyed) {++*destroyed;} }
};

}

TEST(IoCValueTest, EmptyValueHoldsNothing)
{
    IoCValue value;
    EXPECT_FALSE(value.Holds<int>());
    EXPECT_THROW(value.Get<int>(), std::bad_cast);
}

TEST(IoCValueTest, MoveOnlyUniquePtr)
{
    IoCValue value(std::make_unique<int>(7));
    EXPECT_TRUE(value.Holds<std::unique_ptr<int>>());

    auto ptr = value.Take<std::unique_ptr<int>>();
    EXPECT_EQ(*ptr, 7);
    EXPECT_FALSE(value.Holds<std::unique_ptr<int>>());
}

TEST(IoCValueTest, StoresValues)
{
    IoCValue number(42);
    IoCValue text(std::string("text"));

    EXPECT_EQ(number.Get<int>(), 42);
    EXPECT_EQ(text.Get<std::string>(), "text");
}

TEST(IoCValueTest, TypeMismatchThrowsAndKeepsValue)
{
    IoCValue value(std::string("text"));
    EXPECT_FALSE(value.Holds<int>());
    EXPECT_THROW(value.Get<int>(), std::bad_cast);
    EXPECT_THROW(value.Take<int>(), std::bad_cast);
    EXPECT_EQ(value.Get<std::string>(), "text");
}

TEST(IoCValueTest, DestroysValueOnce)
{
    int destroyed = 0;
    {
        IoCValue a{Tracker(&destroyed)};
        IoCValue b(std::move(a));
        EXPECT_FALSE(a.Holds<Tracker>());
    }
    EXPECT_EQ(destroyed, 1);
}

TEST(IoCValueTest, MoveAssignReleasesPreviousValue)
{
    int destroyed = 0;
    IoCValue value{Tracker(&destroyed)};
    value = IoCValue(std::string("text"));

    EXPECT_EQ(destroyed, 1);
    EXPECT_EQ(value.Get<std::string>(), "text");
}

TEST(IoCValueTest, TakeDestroysSourceObject)
{
    int destroyed = 0;
    IoCValue value{Tracker(&destroyed)};
    {
        auto taken = value.Take<Tracker>();
        EXPECT_EQ(destroyed, 0);
    }
    EXPECT_EQ(destroyed, 1);
    EXPECT_FALSE(value.Holds<Tracker>());
}
