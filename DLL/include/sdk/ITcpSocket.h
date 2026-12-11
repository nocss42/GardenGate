#pragma once

#include "sdk/ISocket.h"
#include "sdk/ISocketAddress.h"

namespace fb {
struct ITcpSocket : public ISocket {
  virtual bool Listen(const ISocketAddress &address, bool blocking = false) = 0;
  virtual bool Connect(const ISocketAddress &address,
                       bool blocking = false) = 0;
  virtual bool Accept(ITcpSocket *clientSocket) = 0;
  virtual void Close() = 0;
};

namespace gw3 {
using ITcpSocket = fb::ITcpSocket;
} // namespace gw3
} // namespace fb