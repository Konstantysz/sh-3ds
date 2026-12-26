#include "Core/Config.h"
#include "Input/InputCommand.h"
#include "Input/InputEncoding.h"
#include "Input/Luma3DSInputAdapter.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>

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

#ifdef _WIN32
    /// Loopback UDP socket that plays the role of the 3DS. Create it after an adapter (the adapter runs WSAStartup).
    class FakeConsole
    {
    public:
        FakeConsole() : sock(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))
        {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
            ::bind(sock, reinterpret_cast<const sockaddr *>(&addr), static_cast<int>(sizeof(addr)));
            int len = static_cast<int>(sizeof(addr));
            ::getsockname(sock, reinterpret_cast<sockaddr *>(&addr), &len);
            port = ntohs(addr.sin_port);
            const DWORD timeoutMs = 1000;
            ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeoutMs), sizeof(timeoutMs));
        }

        ~FakeConsole()
        {
            ::closesocket(sock);
        }

        FakeConsole(const FakeConsole &) = delete;
        FakeConsole &operator=(const FakeConsole &) = delete;

        /// Returns the active-low button word of the next packet, or nullopt after the timeout.
        std::optional<uint32_t> NextButtons() const
        {
            std::array<uint8_t, 20> buf{};
            const int n = ::recv(sock, reinterpret_cast<char *>(buf.data()), static_cast<int>(buf.size()), 0);
            if (n != static_cast<int>(buf.size()))
            {
                return std::nullopt;
            }
            return SH3DS::Input::ReadLe32(buf.data());
        }

        uint16_t port = 0;

    private:
        SOCKET sock;
    };
#endif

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

#ifdef _WIN32
TEST(Luma3DSInputAdapter, KeepaliveRepeatsHeldButtonsInsteadOfReleasingThem)
{
    // A keepalive that sends "all released" cuts every hold that is longer than the interval.
    auto config = MakeConfig();
    config.keepaliveIntervalMs = 10;
    auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(config);
    FakeConsole console;
    ASSERT_TRUE(adapter->Connect("127.0.0.1", console.port));

    SH3DS::Input::InputCommand cmd{};
    cmd.buttonsPressed = static_cast<uint32_t>(SH3DS::Input::Button::A);
    ASSERT_TRUE(adapter->Send(cmd));

    // Skip keepalive packets from before the press.
    std::optional<uint32_t> buttons = console.NextButtons();
    while (buttons == 0xFFFu)
    {
        buttons = console.NextButtons();
    }
    for (int i = 0; i < 5; ++i)
    {
        ASSERT_EQ(buttons, 0xFFEu) << "packet " << i << " after the press released button A";
        buttons = console.NextButtons();
    }
}

TEST(Luma3DSInputAdapter, DestructorReleasesButtons)
{
    // The 3DS keeps the last received state forever, so the last packet must be "all released".
    auto config = MakeConfig();
    auto keepWinsockAlive = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(config);
    FakeConsole console;
    {
        auto adapter = SH3DS::Input::Luma3DSInputAdapter::CreateLuma3DSInputAdapter(config);
        ASSERT_TRUE(adapter->Connect("127.0.0.1", console.port));
        SH3DS::Input::InputCommand cmd{};
        cmd.buttonsPressed = static_cast<uint32_t>(SH3DS::Input::Button::A);
        ASSERT_TRUE(adapter->Send(cmd));
    }
    EXPECT_EQ(console.NextButtons(), 0xFFEu);
    EXPECT_EQ(console.NextButtons(), 0xFFFu);
}
#endif
