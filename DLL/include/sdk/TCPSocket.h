#pragma once

#include <cstdint>
#include <queue>
#include <string>

#include "sdk/ISocket.h"
#include "sdk/ISocketAddress.h"
#include "base/Log.h"

#include <winsock2.h>
#define _WINSOCKAPI_
#include <windows.h>
#include <ws2tcpip.h>

namespace fb
{
namespace detail
{
template<typename InterfaceT, typename ManagerT>
class TCPSocketImpl : public InterfaceT
{
protected:
    ManagerT* m_creator{ nullptr };
    SOCKET m_socket{ INVALID_SOCKET };
    int m_port{ 0 };
    bool m_blocking{ false };
    bool m_connected{ false };
    ISocketAddress m_address{};
    ISocketAddress m_peerAddress{};
    std::queue<std::string> m_receiveQueue;
    std::string m_receiveBuffer;

public:
    explicit TCPSocketImpl(ManagerT* creator) noexcept
        : m_creator(creator)
    {}

    virtual ~TCPSocketImpl()
    {
        Close();
    }

    void Close() override
    {
        if (m_socket != INVALID_SOCKET)
        {
            ::closesocket(m_socket);
            m_socket = INVALID_SOCKET;
            GG_LOG(GG::LogLevel::Info, "TCP socket closed (port %d)", m_port);
        }
        m_connected = false;
    }

    bool Send(uint8_t* buffer, int size, unsigned int flags = 0) override
    {
        if (!m_connected)
            return false;

        const int ret = ::send(m_socket, reinterpret_cast<const char*>(buffer), size, flags);

        if (ret < 0)
        {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK)
                GG_LOG(GG::LogLevel::Warning, "send failed (%d)", err);
            return false;
        }

        return true;
    }

    int ReceiveFrom(uint8_t* buffer, int bufferSize) override
    {
        if (!m_connected)
            return 0;

        const int ret = ::recv(m_socket, reinterpret_cast<char*>(buffer), bufferSize, 0);

        if (ret < 0)
        {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK)
                GG_LOG(GG::LogLevel::Debug, "recv error (%d)", err);
            return 0;
        }

        if (ret == 0)
        {
            GG_LOG(GG::LogLevel::Info, "TCP connection closed by peer");
            m_connected = false;
            return 0;
        }

        return ret;
    }

    bool SetBroadcast(uint16_t /*port*/) override
    {
        return false;
    }

    void SetPeerAddress(const ISocketAddress& addr) override
    {
        m_peerAddress = addr;
        m_connected = true;
    }

    ISocketAddress PeerAddress() const override
    {
        return m_peerAddress;
    }

    bool SetDefaultPacketInfo(typename InterfaceT::PacketInfo* info) override
    {
        if (!info)
            return false;
        info->minSize = 1;
        info->maxSize = 4096;
        info->recommendedSize = info->maxSize;
        info->overheadWhenAligned = 0;
        info->alignment = 1;
        return true;
    }

    bool BlockingMode() const override
    {
        return m_blocking;
    }

    bool SetBlockingMode(__int64 blocking) override
    {
        if (m_socket == INVALID_SOCKET)
            return false;

        u_long mode = blocking ? 0 : 1;
        if (::ioctlsocket(m_socket, FIONBIO, &mode) != 0)
            return false;

        m_blocking = blocking != 0;
        return true;
    }

    void ReceivePulse() override
    {
        if (!m_connected || m_socket == INVALID_SOCKET)
            return;

        char buffer[4096];
        const int ret = ::recv(m_socket, buffer, sizeof(buffer) - 1, 0);

        if (ret > 0)
        {
            buffer[ret] = '\0';
            m_receiveBuffer.append(buffer, ret);
            
            size_t pos;
            while ((pos = m_receiveBuffer.find('\n')) != std::string::npos)
            {
                m_receiveQueue.push(m_receiveBuffer.substr(0, pos));
                m_receiveBuffer.erase(0, pos + 1);
            }
        }
        else if (ret == 0)
        {
            GG_LOG(GG::LogLevel::Info, "TCP connection closed by peer");
            m_connected = false;
        }
        else
        {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK)
                GG_LOG(GG::LogLevel::Debug, "recv error (%d)", err);
        }
    }

    void Pulse(float) override {}
    void SendPulse() override {}

    intptr_t NativeSocket() const override
    {
        return static_cast<intptr_t>(m_socket);
    }

    int Port() const override
    {
        return m_port;
    }

    // Non-virtual helper so we can query connection state without changing the
    // reverse-engineered ISocket/ITcpSocket vtable layout.
    bool IsConnected() const noexcept
    {
        return m_connected;
    }

    const ISocketAddress* Address() const override
    {
        return &m_address;
    }

    void SendProxyHandshake() override {}

    bool Connect(const ISocketAddress& address, bool blocking = false) override
    {
        Close();

        m_socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (m_socket == INVALID_SOCKET)
        {
            GG_LOG(GG::LogLevel::Error, "Failed to create TCP socket");
            return false;
        }

        SetBlockingMode(blocking);

        if (::connect(m_socket, reinterpret_cast<const sockaddr*>(address.data()), sizeof(sockaddr_in)) != 0)
        {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK)
            {
                GG_LOG(GG::LogLevel::Error, "connect failed (%d)", err);
                Close();
                return false;
            }
        }

        const auto* a = reinterpret_cast<const sockaddr_in*>(address.data());
        m_port = ::ntohs(a->sin_port);
        m_address = address;
        m_connected = true;

        GG_LOG(GG::LogLevel::Info, "TCP socket connected to port %d", m_port);
        return true;
    }

    bool Listen(const ISocketAddress& address, bool blocking = false) override
    {
        Close();

        m_socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (m_socket == INVALID_SOCKET)
        {
            GG_LOG(GG::LogLevel::Error, "Failed to create TCP socket");
            return false;
        }

        int enable = 1;
        ::setsockopt(m_socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&enable), sizeof(enable));

        if (::bind(m_socket, reinterpret_cast<const sockaddr*>(address.data()), sizeof(sockaddr_in)) != 0)
        {
            GG_LOG(GG::LogLevel::Error, "bind failed (%d)", WSAGetLastError());
            Close();
            return false;
        }

        if (::listen(m_socket, SOMAXCONN) != 0)
        {
            GG_LOG(GG::LogLevel::Error, "listen failed (%d)", WSAGetLastError());
            Close();
            return false;
        }

        SetBlockingMode(blocking);

        const auto* a = reinterpret_cast<const sockaddr_in*>(address.data());
        m_port = ::ntohs(a->sin_port);
        m_address = address;

        GG_LOG(GG::LogLevel::Info, "TCP socket listening on port %d", m_port);
        return true;
    }

    bool Create(bool blocking = false)
    {
        Close();

        m_socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (m_socket == INVALID_SOCKET)
            return false;

        return SetBlockingMode(blocking);
    }

    bool Accept(fb::ITcpSocket* clientSocket) override
    {
        auto* clientImpl = static_cast<TCPSocketImpl*>(clientSocket);
        if (m_socket == INVALID_SOCKET)
            return false;

        sockaddr_in clientAddr{};
        int clientAddrLen = sizeof(clientAddr);
        SOCKET clientSock = ::accept(m_socket, reinterpret_cast<sockaddr*>(&clientAddr), &clientAddrLen);

        if (clientSock == INVALID_SOCKET)
        {
            const int err = ::WSAGetLastError();
            if (err != WSAEWOULDBLOCK)
                GG_LOG(GG::LogLevel::Warning, "accept failed (%d)", err);
            return false;
        }

        clientImpl->m_socket = clientSock;
        clientImpl->m_connected = true;
        clientImpl->m_peerAddress.set_data(&clientAddr, sizeof(clientAddr));
        
        u_long mode = m_blocking ? 0 : 1;
        ::ioctlsocket(clientSock, FIONBIO, &mode);
        clientImpl->m_blocking = m_blocking;

        GG_LOG(GG::LogLevel::Info, "Accepted TCP connection on port %d", m_port);
        return true;
    }

    bool HasPendingData() const
    {
        return !m_receiveQueue.empty();
    }

    std::string PopLine()
    {
        if (m_receiveQueue.empty())
            return "";
        
        std::string line = m_receiveQueue.front();
        m_receiveQueue.pop();
        return line;
    }
};
} // namespace detail

class TCPSocket final : public detail::TCPSocketImpl<ITcpSocket, SocketManager>
{
public:
    explicit TCPSocket(SocketManager* creator) noexcept
        : detail::TCPSocketImpl<ITcpSocket, SocketManager>(creator)
    {}
};

namespace gw3
{
class TCPSocket final : public detail::TCPSocketImpl<gw3::ITcpSocket, gw3::SocketManager>
{
public:
    explicit TCPSocket(gw3::SocketManager* creator) noexcept
        : detail::TCPSocketImpl<gw3::ITcpSocket, gw3::SocketManager>(creator)
    {}
};
} // namespace gw3
} // namespace fb