#pragma once

#include "UDPSocket.h"
#include "TCPSocket.h"
#include "ITcpSocket.h"

namespace fb
{
template<typename SocketT>
class IUDPSocketCreator
{
public:
    virtual void Close(SocketT* socket) = 0;
    virtual void CloseTcp(ITcpSocket* socket) = 0;
    virtual ITcpSocket* ListenTcp(const char* name, bool blocking = false) = 0;
    virtual ITcpSocket* AcceptTcp(ITcpSocket* listener) = 0;
};

using IUDPSocketCreatorBase = IUDPSocketCreator<UDPSocket>;

namespace gw3
{
class IUDPSocketCreator : public fb::IUDPSocketCreator<gw3::UDPSocket>
{
public:
    virtual void Close(gw3::UDPSocket* socket) = 0;
    virtual void CloseTcp(ITcpSocket* socket) = 0;
    virtual ITcpSocket* ListenTcp(const char* name, bool blocking = false) = 0;
    virtual ITcpSocket* AcceptTcp(ITcpSocket* listener) = 0;
};
} // namespace gw3
} // namespace fb