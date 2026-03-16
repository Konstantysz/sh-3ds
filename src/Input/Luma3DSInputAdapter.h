#pragma once

#include "Core/Config.h"
#include "InputAdapter.h"
#include "InputCommand.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
#endif

namespace SH3DS::Input
{

    /**
     * @brief UDP-based InputAdapter for Luma3DS InputRedirection.
     *
     * Sends 20-byte packets over UDP (default port 4950).
     * A background keepalive thread sends ReleaseAll() every keepaliveIntervalMs
     * to keep the Luma3DS InputRedirection connection alive.
     *
     * Member declaration order: keepaliveThread before sendMutex so that
     * jthread destruction (join) precedes mutex destruction, preventing deadlock.
     */
    class Luma3DSInputAdapter : public InputAdapter
    {
    public:
        /** @brief Factory. Call Connect() before sending input. */
        static std::unique_ptr<InputAdapter> CreateLuma3DSInputAdapter(const Core::ConsoleConfig &config);

        ~Luma3DSInputAdapter() override;

        Luma3DSInputAdapter(const Luma3DSInputAdapter &) = delete;
        Luma3DSInputAdapter &operator=(const Luma3DSInputAdapter &) = delete;

        /** @brief Opens a UDP socket and sets the default send destination. */
        bool Connect(const std::string &address, uint16_t port = 4950) override;

        /** @brief Encodes cmd into a 20-byte packet and sends via UDP. Thread-safe. */
        bool Send(const InputCommand &cmd) override;

        /** @brief Sends a fully-released packet (active-low: all bits = 1). */
        bool ReleaseAll() override;

        /**
         * @brief Sends press, sleeps holdDuration, sends release, sleeps releaseDelay.
         */
        bool PressAndRelease(uint32_t buttons,
            std::chrono::milliseconds holdDuration,
            std::chrono::milliseconds releaseDelay) override;

        /** @brief Returns true after a successful Connect(). */
        bool IsConnected() const override;

        /** @brief Human-readable description for logging. */
        std::string Describe() const override;

    private:
        explicit Luma3DSInputAdapter(Core::ConsoleConfig configArg);

        /** @brief Sends cmd. Caller must hold sendMutex. */
        bool SendLocked(const InputCommand &cmd);

        /** @brief Background thread: sends ReleaseAll every keepaliveIntervalMs. */
        void KeepaliveLoop(std::stop_token stopToken);

        Core::ConsoleConfig config;   ///<
        std::string connectedAddress; ///<
        uint16_t connectedPort = 0;   ///<
        bool connected = false;       ///<

        // IMPORTANT: keepaliveThread must be declared BEFORE sendMutex.
        // Destruction order is reverse-declaration; jthread joins before mutex destructs,
        // preventing deadlock.
        std::jthread keepaliveThread; ///< Auto-joins on destruction.
        mutable std::mutex sendMutex; ///< Guards udpSocket and connected.

#ifdef _WIN32
        SOCKET udpSocket = INVALID_SOCKET; ///<
#else
        int udpSocket = -1; ///<
#endif
    };

} // namespace SH3DS::Input
