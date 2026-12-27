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
    #ifndef NOMINMAX
        #define NOMINMAX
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
     * A background keepalive thread wakes every keepaliveIntervalMs (using
     * condition_variable_any with stop_token) and repeats the last command. UDP can lose
     * packets, so the repeat makes sure that each press and each release arrives.
     * The destructor joins the thread, releases all buttons, and closes the socket.
     */
    class Luma3DSInputAdapter : public InputAdapter
    {
    public:
        /**
         * @brief Constructs a disconnected adapter.
         * @param configArg Console settings.
         */
        explicit Luma3DSInputAdapter(Core::ConsoleConfig configArg);

        Luma3DSInputAdapter(const Luma3DSInputAdapter &) = delete;
        Luma3DSInputAdapter &operator=(const Luma3DSInputAdapter &) = delete;

        ~Luma3DSInputAdapter() override;

        /**
         * @brief Factory. Call Connect() before sending input.
         * @param config Console settings.
         */
        static std::unique_ptr<InputAdapter> CreateLuma3DSInputAdapter(const Core::ConsoleConfig &config);

        /**
         * @brief Opens a UDP socket and sets the default send destination.
         * @param address IPv4 address of the 3DS.
         * @param port UDP port.
         */
        bool Connect(const std::string &address, uint16_t port = 4950) override;

        /**
         * @brief Encodes cmd into a 20-byte packet and sends via UDP. Thread-safe.
         * @param cmd Input state to send.
         */
        bool Send(const InputCommand &cmd) override;

        /** @brief Sends a fully-released packet (active-low: all bits = 1). */
        bool ReleaseAll() override;

        /** @brief Returns true after a successful Connect(). */
        bool IsConnected() const override;

        /** @brief Human-readable description for logging. */
        std::string Describe() const override;

    private:
        /**
         * @brief Sends cmd. Caller must hold sendMutex.
         * @param cmd Input state to send.
         */
        bool SendLocked(const InputCommand &cmd);

        /**
         * @brief Background thread: repeats lastCommand every keepaliveIntervalMs.
         * @param stopToken Ends the loop.
         */
        void KeepaliveLoop(std::stop_token stopToken);

        Core::ConsoleConfig config;   ///< Copy of config passed to factory.
        std::string connectedAddress; ///< IP address passed to Connect().
        uint16_t connectedPort = 0;   ///< Port passed to Connect().
        bool connected = false;       ///< True after a successful Connect().
        InputCommand lastCommand;     ///< Last command passed to Send(); repeated by the keepalive.
        bool lastSendFailed = false;  ///< Limits send() warnings to one per failure period.

        // keepaliveThread is joined explicitly in the destructor body (before sendMutex
        // is locked for socket cleanup), so declaration order does not affect safety.
        std::jthread keepaliveThread; ///< Explicitly joined in destructor.
        mutable std::mutex sendMutex; ///< Guards udpSocket, connected, lastCommand and lastSendFailed.

#ifdef _WIN32
        SOCKET udpSocket = INVALID_SOCKET; ///<
#else
        int udpSocket = -1; ///<
#endif
    };

} // namespace SH3DS::Input
