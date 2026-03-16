#include "Input/Luma3DSInputAdapter.h"

#include "Input/InputEncoding.h"
#include "Kappa/Logger.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <format>
#include <mutex>
#include <thread>

#ifndef _WIN32
    #include <unistd.h>

    #include <arpa/inet.h>
    #include <sys/socket.h>
#endif

namespace SH3DS::Input
{

    std::unique_ptr<InputAdapter> Luma3DSInputAdapter::CreateLuma3DSInputAdapter(const Core::ConsoleConfig &config)
    {
        return std::unique_ptr<InputAdapter>(new Luma3DSInputAdapter(config));
    }

    Luma3DSInputAdapter::Luma3DSInputAdapter(Core::ConsoleConfig configArg) : config(std::move(configArg))
    {
#ifdef _WIN32
        WSADATA wsaData{};
        if (::WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
            LOG_WARN("Luma3DSInputAdapter: WSAStartup failed");
#endif
    }

    Luma3DSInputAdapter::~Luma3DSInputAdapter()
    {
        // Signal the keepalive thread to stop, then join it before touching the socket.
        // request_stop() is safe on a never-started jthread (no-op).
        // We join explicitly here (while sendMutex is NOT held) so the thread can
        // complete any in-flight Send() that needs the mutex.
        keepaliveThread.request_stop();
        if (keepaliveThread.joinable())
            keepaliveThread.join();

        std::lock_guard lock(sendMutex);
        connected = false;
#ifdef _WIN32
        if (udpSocket != INVALID_SOCKET)
        {
            ::closesocket(udpSocket);
            udpSocket = INVALID_SOCKET;
        }
        ::WSACleanup();
#else
        if (udpSocket >= 0)
        {
            ::close(udpSocket);
            udpSocket = -1;
        }
#endif
    }

    bool Luma3DSInputAdapter::Connect(const std::string &address, uint16_t port)
    {
        {
            std::lock_guard lock(sendMutex);

            if (connected)
            {
                LOG_WARN("Luma3DSInputAdapter: already connected — ignoring");
                return true;
            }

#ifdef _WIN32
            udpSocket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (udpSocket == INVALID_SOCKET)
            {
                LOG_ERROR("Luma3DSInputAdapter: socket() failed: {}", ::WSAGetLastError());
                return false;
            }
#else
            udpSocket = ::socket(AF_INET, SOCK_DGRAM, 0);
            if (udpSocket < 0)
            {
                LOG_ERROR("Luma3DSInputAdapter: socket() failed");
                return false;
            }
#endif

            sockaddr_in dest{};
            dest.sin_family = AF_INET;
            dest.sin_port = htons(port);
            if (::inet_pton(AF_INET, address.c_str(), &dest.sin_addr) != 1)
            {
                LOG_ERROR("Luma3DSInputAdapter: invalid address '{}'", address);
#ifdef _WIN32
                ::closesocket(udpSocket);
                udpSocket = INVALID_SOCKET;
#else
                ::close(udpSocket);
                udpSocket = -1;
#endif
                return false;
            }

            if (::connect(udpSocket, reinterpret_cast<const sockaddr *>(&dest), static_cast<int>(sizeof(dest))) != 0)
            {
                LOG_ERROR("Luma3DSInputAdapter: connect() to {}:{} failed", address, port);
#ifdef _WIN32
                ::closesocket(udpSocket);
                udpSocket = INVALID_SOCKET;
#else
                ::close(udpSocket);
                udpSocket = -1;
#endif
                return false;
            }

            connectedAddress = address;
            connectedPort = port;
            connected = true;

            LOG_INFO("Luma3DSInputAdapter: connected to {}:{}", address, port);
        } // sendMutex released here

        // Start keepalive thread outside the lock so it can immediately call Send() without deadlock.
        keepaliveThread = std::jthread([this](std::stop_token st) { KeepaliveLoop(std::move(st)); });

        return true;
    }

    bool Luma3DSInputAdapter::Send(const InputCommand &cmd)
    {
        std::lock_guard lock(sendMutex);
        if (!connected)
        {
            LOG_WARN("Luma3DSInputAdapter: Send() called while not connected");
            return false;
        }
        return SendLocked(cmd);
    }

    bool Luma3DSInputAdapter::SendLocked(const InputCommand &cmd)
    {
        std::array<uint8_t, kLuma3DSPacketSize> buf{};
        EncodeLuma3DSPacket(cmd, buf.data());

#ifdef _WIN32
        const int sent = ::send(udpSocket, reinterpret_cast<const char *>(buf.data()), static_cast<int>(buf.size()), 0);
        if (sent == SOCKET_ERROR)
        {
            LOG_WARN("Luma3DSInputAdapter: send() failed: {}", ::WSAGetLastError());
            return false;
        }
#else
        const ssize_t sent = ::send(udpSocket, buf.data(), buf.size(), 0);
        if (sent < 0)
        {
            LOG_WARN("Luma3DSInputAdapter: send() failed");
            return false;
        }
#endif
        return true;
    }

    bool Luma3DSInputAdapter::ReleaseAll()
    {
        return Send(InputCommand{});
    }

    bool Luma3DSInputAdapter::PressAndRelease(uint32_t buttons,
        std::chrono::milliseconds holdDuration,
        std::chrono::milliseconds releaseDelay)
    {
        InputCommand press{};
        press.buttonsPressed = buttons;
        if (!Send(press))
            return false;

        std::this_thread::sleep_for(holdDuration);

        if (!Send(InputCommand{}))
            return false;

        std::this_thread::sleep_for(releaseDelay);
        return true;
    }

    bool Luma3DSInputAdapter::IsConnected() const
    {
        std::lock_guard lock(sendMutex);
        return connected;
    }

    std::string Luma3DSInputAdapter::Describe() const
    {
        std::lock_guard lock(sendMutex);
        if (connected)
            return std::format("Luma3DSInputAdapter({}:{})", connectedAddress, connectedPort);
        return "Luma3DSInputAdapter(disconnected)";
    }

    void Luma3DSInputAdapter::KeepaliveLoop(std::stop_token stopToken)
    {
        const auto interval = std::chrono::milliseconds(config.keepaliveIntervalMs);
        std::condition_variable_any cv;
        std::mutex cvMutex;
        std::unique_lock lock(cvMutex);
        while (!stopToken.stop_requested())
        {
            // wait_for with stop_token wakes immediately on stop_requested — no full-interval block.
            cv.wait_for(lock, stopToken, interval, [] { return false; });
            if (stopToken.stop_requested())
                break;
            ReleaseAll();
        }
    }

} // namespace SH3DS::Input
