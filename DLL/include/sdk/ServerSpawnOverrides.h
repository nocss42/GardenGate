#pragma once

#include "ISocketManager.h"
#include "LevelSetup.h"

namespace fb {
struct ServerSpawnOverrides {
  void *levelSetup;
  ISocketManager *socketManager;
  intptr_t connectionCreator;
  intptr_t peerCreator;
};
} // namespace fb