#include "Core/Config.h"
#include "Input/InputCommand.h"
#include "Input/Luma3DSInputAdapter.h"

#include <gtest/gtest.h>

namespace
{

    SH3DS::Core::ConsoleConfig MakeConfig(const std::string &ip = "127.0.0.1", uint16_t port = 4951)
    {
        SH3DS::Core::ConsoleConfig cfg;
        cfg.ip = ip;
        cfg.port = port;
        cfg.keepaliveIntervalMs = 99999; // disable keepalive during tests
        return cfg;
    }

} // namespace

TEST(Luma3DSInputAdapter, InitialStateNotConnected)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    EXPECT_FALSE(adapter->IsConnected());
}

TEST(Luma3DSInputAdapter, DescribeReturnsNonEmpty)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    EXPECT_FALSE(adapter->Describe().empty());
}

TEST(Luma3DSInputAdapter, ConnectLoopbackSucceeds)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    EXPECT_TRUE(adapter->Connect("127.0.0.1", 4951));
    EXPECT_TRUE(adapter->IsConnected());
}

TEST(Luma3DSInputAdapter, SendWhileConnectedSucceeds)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    ASSERT_TRUE(adapter->Connect("127.0.0.1", 4951));
    SH3DS::Input::InputCommand cmd{};
    EXPECT_TRUE(adapter->Send(cmd));
}

TEST(Luma3DSInputAdapter, SendWhileDisconnectedFails)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    SH3DS::Input::InputCommand cmd{};
    EXPECT_FALSE(adapter->Send(cmd));
}

TEST(Luma3DSInputAdapter, ReleaseAllWhileConnectedSucceeds)
{
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(MakeConfig());
    ASSERT_TRUE(adapter->Connect("127.0.0.1", 4951));
    EXPECT_TRUE(adapter->ReleaseAll());
}
