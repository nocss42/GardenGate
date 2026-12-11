#pragma once

#include "base/Log.h"
#include "core/Game.h"
#include "core/GameActions.h"
#include "core/HookManager.h"
#include "core/Offsets.h"
#include "core/RconServer.h"
#include "sdk/Main.h"
#include "sdk/Messages.h"
#include "sdk/Player.h"
#include "sdk/SecureReason.h"
#include "sdk/ServerSpawnInfo.h"
#include "sdk/ServerSpawnOverrides.h"
#include "sdk/Settings.h"
#include "sdk/SocketManagerFactory.h"
#include "sdk/Types.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace GG {
namespace EngineDetail {
struct FbString {
  char *chars;
};

struct EastlString {
  char *begin;
  char *end;
  char *capacity;
  uintptr_t allocator;
};

struct BfnString {
  char *str;
  int size;
  short unk1;
  uint8_t unk2;
  uint8_t unk3;
  uintptr_t allocator;
  uintptr_t reserved;
};

struct VectorRange {
  void **begin = nullptr;
  void **end = nullptr;

  size_t size() const {
    if (!begin || !end || end < begin)
      return 0;
    return static_cast<size_t>(end - begin);
  }

  void *at(size_t i) const { return begin[i]; }
};

inline std::string toLower(std::string value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

inline bool nameEquals(const std::string &lhs, const std::string &rhs) {
  return toLower(lhs) == toLower(rhs);
}

inline std::string readFixedString(const void *ptr, size_t maxLength) {
  if (!ptr)
    return {};
  const char *chars = static_cast<const char *>(ptr);
  size_t length = 0;
  while (length < maxLength && chars[length] != '\0')
    ++length;
  return std::string(chars, length);
}

inline VectorRange getVector(uintptr_t owner, size_t offset) {
  VectorRange range;
  if (!owner)
    return range;
  uintptr_t vector = owner + offset;
  range.begin = *reinterpret_cast<void ***>(vector);
  range.end = *reinterpret_cast<void ***>(vector + sizeof(void *));
  return range;
}

inline EastlString makeEastlString(char *buffer, size_t capacity,
                                   const std::string &value) {
  const size_t length =
      value.size() < capacity - 1 ? value.size() : capacity - 1;
  std::memcpy(buffer, value.c_str(), length);
  buffer[length] = '\0';
  return EastlString{buffer, buffer + length, buffer + capacity - 1, 0};
}

inline void setFbString(FbString &out, const std::string &value,
                        uintptr_t setFn, uintptr_t emptyChars) {
  out.chars = reinterpret_cast<char *>(emptyChars);
  if (value.empty())
    return;
  using SetFn = FbString *(*)(FbString *, const char *, unsigned int);
  reinterpret_cast<SetFn>(setFn)(&out, value.c_str(),
                                 static_cast<unsigned int>(value.size()));
}

inline void initBfnString(BfnString &out, const std::string &value) {
  std::memset(&out, 0, sizeof(out));
  out.unk3 = 0x0F;
  using InitFn = void (*)(BfnString *, const char *, const char *);
  const char *begin = value.c_str();
  reinterpret_cast<InitFn>(offsets::gw3::fn_BfnStringInit)(
      &out, begin, begin + value.size());
}

inline void writeBfnConnectionString(void *destination,
                                     const std::string &value) {
  constexpr size_t storageSize = 0x18;
  constexpr size_t ssoCapacity = 15;
  auto *bytes = static_cast<uint8_t *>(destination);
  std::memset(bytes, 0, storageSize);
  const size_t length = value.size() < ssoCapacity ? value.size() : ssoCapacity;
  std::memcpy(bytes, value.data(), length);
  bytes[ssoCapacity] = static_cast<uint8_t>(ssoCapacity - length);
}

inline std::string getBfnConnectionIp(const void *connection) {
  constexpr uintptr_t remoteIpOffset = 0x5C4;
  const auto *bytes = static_cast<const uint8_t *>(connection);
  return std::to_string(bytes[remoteIpOffset]) + "." +
         std::to_string(bytes[remoteIpOffset + 1]) + "." +
         std::to_string(bytes[remoteIpOffset + 2]) + "." +
         std::to_string(bytes[remoteIpOffset + 3]);
}

inline void logAction(const char *action,
                      const Actions::EngineAction &engineAction) {
  GG_LOG(
      GG::LogLevel::Info,
      "[EngineAction] %s game=%d index=%d map=%s mode=%s player=%s message=%s",
      action, static_cast<int>(engineAction.game), engineAction.index,
      engineAction.mapFileName.empty() ? "" : engineAction.mapFileName.c_str(),
      engineAction.gameMode.empty() ? "" : engineAction.gameMode.c_str(),
      engineAction.playerName.empty() ? "" : engineAction.playerName.c_str(),
      engineAction.message.empty() ? "" : engineAction.message.c_str());
}
} // namespace EngineDetail
} // namespace GG

namespace fb {
// ============================================================================
// PvZ: Garden Warfare 1
// ============================================================================
namespace gw1 {
using tGetOptionParameter = char *(*)(const char *, const char *, int *);
inline tGetOptionParameter GetOptionParameter =
    reinterpret_cast<tGetOptionParameter>(offsets::gw1::fn_GetOptionParameter);

using tSetInclusionOptions = intptr_t(__fastcall *)(LevelSetup *, const char *);
inline tSetInclusionOptions setInclusionOptions =
    reinterpret_cast<tSetInclusionOptions>(
        offsets::gw1::fn_SetInclusionOptions);

using tCreateServer = intptr_t(__fastcall *)(intptr_t, ServerSpawnInfo *);
inline tCreateServer CreateServer =
    reinterpret_cast<tCreateServer>(offsets::gw1::fn_CreateServer);

using tLevelSetupInit = intptr_t(__fastcall *)(LevelSetup *);
inline tLevelSetupInit LevelSetupInit =
    reinterpret_cast<tLevelSetupInit>(offsets::gw1::fn_LevelSetupInit);

template <typename T> T *getContainer(const char *identifier) {
  using GetContainerFn = __int64(__fastcall *)(__int64, __int64);
  auto fn = reinterpret_cast<GetContainerFn>(offsets::gw1::fn_GetContainer);
  __int64 settingsMgr =
      *reinterpret_cast<__int64 *>(offsets::gw1::g_SettingsManager);
  __int64 container = fn(settingsMgr, reinterpret_cast<__int64>(identifier));
  return reinterpret_cast<T *>(container);
}

intptr_t initSettings(intptr_t inst) {
  const auto trampoline = GG::HookManager::getManager().Call(&initSettings);
  auto ret = trampoline(inst);

  GG_LOG(GG::LogLevel::Debug, "fb::Main::initSettings(this: %p)", inst);

  auto onlineSettings = getContainer<OnlineSettings>("Online");
  auto serverSettings = getContainer<ServerSettings>("Server");
  auto syncedSettings = getContainer<SyncedBFSettings>("SyncedBFSettings");

  onlineSettings->Backend = Backend_Peer;
  onlineSettings->ServerAllowAnyReputation = true;
  serverSettings->IsRanked = false;
  syncedSettings->AllUnlocksUnlocked = true;

  return ret;
}

void initDedicatedServer(fb::Main *inst, intptr_t platformHook) {
  GG_LOG(GG::LogLevel::Debug,
         "fb::Main::initDedicatedServer(this: %p, platformHook: %p)", inst,
         platformHook);

  LevelSetup setup{0};

  LevelSetupInit(&setup);

  setup.Name = GetOptionParameter(
      "level", "_pvz/Levels/Coastal/Level_COOP_Coastal/Level_COOP_Coastal", 0);
  setInclusionOptions(&setup, GetOptionParameter("Game.DefaultLayerInclusion",
                                                 "GameMode=Coop0;TOD=Day", 0));

  ServerSpawnInfo spawnInfo(setup);
  spawnInfo.tickFrequency = 30;
  spawnInfo.isEncrypted = false;
  spawnInfo.isSinglePlayer = false;
  spawnInfo.isLocalHost = false;
  spawnInfo.isDedicated = true;
  spawnInfo.isCoop = false;
  spawnInfo.isMenu = false;
  spawnInfo.keepResources = false;

  auto server = CreateServer(reinterpret_cast<intptr_t>(inst), &spawnInfo);

  if (server) {
    GG_LOG(GG::LogLevel::Info, "[SERVER] Created server instance.");
  } else {
    GG_LOG(GG::LogLevel::Error, "[SERVER] Failed to create server instance.");
  }
}

intptr_t MainInit(fb::Main *inst, void *platformHook) {
  const auto trampoline = GG::HookManager::getManager().Call(&MainInit);

  GG_LOG(GG::LogLevel::Debug, "fb::Main::init(this: %p, platformHook: %p)",
         inst, platformHook);

  GG::HookManager::HookVTableFunction(reinterpret_cast<void *>(inst),
                                      &initDedicatedServer, 52);

  inst->m_isDedicatedServer =
      GetOptionParameter("server", nullptr, 0) != nullptr;

  return trampoline(inst, platformHook);
};

__int64 ServerStart(intptr_t inst, ServerSpawnInfo &info,
                    ServerSpawnOverrides *spawnOverrides) {
  const auto trampoline = GG::HookManager::getManager().Call(&ServerStart);

  if (!info.isLocalHost) {
    spawnOverrides->socketManager = g_game->getSocketManager();
    g_game->setHosting(true);

    static bool rconInitialized = false;
    if (!rconInitialized) {
      GG::RCON::InitializeRcon<fb::ITcpSocket, fb::SocketManager>(
          g_game->getSocketManager(), GG::RCON::GetRconPassword(), 27260,
          static_cast<GG::RCON::GameVersion>(g_game->getVersion()));
      rconInitialized = true;
    }
  } else {
    g_game->setHosting(false);
  }

  GG_LOG(GG::LogLevel::Debug,
         "ServerStart - inst:%p, info:%p, spawnOverrides:%p, socketManager:%p",
         (intptr_t *)inst, (intptr_t *)&info, (intptr_t *)spawnOverrides,
         (intptr_t *)spawnOverrides->socketManager);

  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->Name = %s",
         info.levelSetup.Name);

  for (int i = 0; i < (int)info.levelSetup.InclusionOptions.size(); ++i) {
    const auto &opt = info.levelSetup.InclusionOptions[i];
    const char *key = opt.m_criterion ? opt.m_criterion : "<null>";
    const char *value = opt.m_value ? opt.m_value : "<null>";

    GG_LOG(GG::LogLevel::Debug,
           "info->levelSetup->m_inclusionOptions[k:v] = %s:%s", key, value);
  }

  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->StartPoint = %s",
         info.levelSetup.StartPoint);
  GG_LOG(GG::LogLevel::Debug, "info->tickFrequency = %d", info.tickFrequency);
  GG_LOG(GG::LogLevel::Debug, "info->isSinglePlayer = %d",
         (int)info.isSinglePlayer);
  GG_LOG(GG::LogLevel::Debug, "info->isLocalHost = %d", (int)info.isLocalHost);
  GG_LOG(GG::LogLevel::Debug, "info->isDedicated = %d", (int)info.isDedicated);
  GG_LOG(GG::LogLevel::Debug, "info->isEncrypted = %d", (int)info.isEncrypted);
  GG_LOG(GG::LogLevel::Debug, "info->isCoop = %d", (int)info.isCoop);
  GG_LOG(GG::LogLevel::Debug, "info->isMenu = %d", (int)info.isMenu);
  GG_LOG(GG::LogLevel::Debug, "info->keepResources = %d",
         (int)info.keepResources);

  return trampoline(inst, info, spawnOverrides);
}

bool ClientInitNetwork(intptr_t inst, bool singleplayer, bool localhost,
                       bool coop, bool hosted) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientInitNetwork);

  GG_LOG(GG::LogLevel::Info,
         "fb::client::InitNetwork(singleplayer: %d, localhost: %d, coop: %d, "
         "hosted: %d)",
         (char)singleplayer, (char)localhost, (char)coop, (char)hosted);

  if (hosted || !singleplayer) {
    g_game->injectSocketManagerFactory(inst, 0xA8);

    singleplayer = false;
    localhost = false;
    coop = false;
    hosted = false;
  }

  return trampoline(inst, singleplayer, localhost, coop, hosted);
}

void ClientConnectToAddress(intptr_t inst, const char *ipAddress,
                            const char *serverPassword) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientConnectToAddress);

  ipAddress = g_game->redirectHostingAddress(ipAddress);
  serverPassword = GetOptionParameter("Server.ServerPassword", "", 0);
  g_game->logClientConnect(ipAddress, serverPassword);

  return trampoline(inst, ipAddress, serverPassword);
}

char NetworkEnginePeerInit(intptr_t inst, __int64 crypto,
                           intptr_t socketManager, const char *address,
                           int titleId, int versionId, bool debug, bool voice,
                           bool live) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&NetworkEnginePeerInit);

  GG_LOG(GG::LogLevel::Debug,
         "NetworkEnginePeerInit - inst:%p, socketManager:%p, address: %s, "
         "titleId: %d, versionId: %d",
         (intptr_t *)inst, (intptr_t *)socketManager, address, titleId,
         versionId);

  std::string_view addressView{address};
  if (const auto colon = addressView.find(':');
      colon != std::string_view::npos) {
    const auto port = addressView.substr(colon + 1);
    address = g_game->adjustPeerAddress(address, port);
  }

  return trampoline(inst, crypto, socketManager, address, titleId, versionId,
                    debug, voice, live);
}

void __fastcall ClientInactivityTimer(intptr_t, float) { return; }

char *GetPlayerName() { return GetOptionParameter("name", "Player", 0); }

// ---------------------------------------------------------------------------
// Engine actions
// ---------------------------------------------------------------------------
static void disconnectEnginePlayer(const GG::Actions::EngineAction &action,
                                   int reason) {
  using DisconnectFn =
      void (*)(void *, int, const GG::EngineDetail::EastlString &);

  uintptr_t context =
      *reinterpret_cast<uintptr_t *>(offsets::gw1::g_ServerGameContext);
  if (!context)
    return;
  uintptr_t manager = *reinterpret_cast<uintptr_t *>(context + 0x98);
  auto players = GG::EngineDetail::getVector(manager, 0x260);

  for (size_t i = 0; i < players.size(); ++i) {
    void *player = players.at(i);
    if (!player ||
        *reinterpret_cast<bool *>(static_cast<char *>(player) + 0xCB8))
      continue;

    const char *name =
        *reinterpret_cast<const char **>(static_cast<char *>(player) + 0x18);
    if (!name || !GG::EngineDetail::nameEquals(name, action.playerName))
      continue;

    char reasonBuffer[512];
    auto reasonText = GG::EngineDetail::makeEastlString(
        reasonBuffer, sizeof(reasonBuffer),
        action.reason.empty() ? "Disconnected by admin" : action.reason);
    reinterpret_cast<DisconnectFn>(offsets::gw1::fn_ServerPlayerDisconnect)(
        player, reason, reasonText);
    GG_LOG(GG::LogLevel::Info, "[EngineAction] GW1 %s %s",
           reason == 5 ? "banned" : "kicked", name);
    return;
  }

  GG_LOG(GG::LogLevel::Warning, "[EngineAction] GW1 player not found: %s",
         action.playerName.c_str());
}

static void engineSay(const GG::Actions::EngineAction &action) {
  using MessageFactory = void *(*)(intptr_t);
  using SendMessageFn = void (*)(void *, void *);
  using ConnectionForPlayerFn = void *(*)(void *, void *);

  void *msg = reinterpret_cast<MessageFactory>(
      offsets::gw1::fn_ChatMessageFactory)(offsets::gw1::g_ChatMessageArena);
  if (!msg) {
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] GW1 chat message allocation failed");
    return;
  }

  GG::EngineDetail::FbString text;
  GG::EngineDetail::setFbString(text, action.message,
                                offsets::gw1::fn_FbStringSet,
                                offsets::gw1::g_EmptyStr);
  *reinterpret_cast<GG::EngineDetail::FbString *>(static_cast<char *>(msg) +
                                                  0x48) = text;
  *reinterpret_cast<float *>(static_cast<char *>(msg) + 0x50) = 5.0f;

  const std::string scope = GG::EngineDetail::toLower(action.scope);
  if (scope == "player" && !action.target.empty()) {
    uintptr_t context =
        *reinterpret_cast<uintptr_t *>(offsets::gw1::g_ServerGameContext);
    if (!context)
      return;
    uintptr_t manager = *reinterpret_cast<uintptr_t *>(context + 0x98);
    auto players = GG::EngineDetail::getVector(manager, 0x260);
    for (size_t i = 0; i < players.size(); ++i) {
      void *player = players.at(i);
      if (!player)
        continue;
      const char *name =
          *reinterpret_cast<const char **>(static_cast<char *>(player) + 0x18);
      if (!name || !GG::EngineDetail::nameEquals(name, action.target))
        continue;

      void *peer = *reinterpret_cast<void **>(context + 0x90);
      if (!peer)
        return;
      void *connection = reinterpret_cast<ConnectionForPlayerFn>(
          offsets::gw1::fn_ServerPeerConnectionForPlayer)(peer, player);
      if (connection)
        reinterpret_cast<SendMessageFn>(
            offsets::gw1::fn_ServerConnectionSendMessage)(connection, msg);
      return;
    }
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] GW1 chat target not found: %s",
           action.target.c_str());
    return;
  }

  uintptr_t context =
      *reinterpret_cast<uintptr_t *>(offsets::gw1::g_ServerGameContext);
  if (!context)
    return;
  void *peer = *reinterpret_cast<void **>(context + 0x90);
  if (!peer)
    return;
  reinterpret_cast<SendMessageFn>(offsets::gw1::fn_ServerPeerSendMessage)(peer,
                                                                          msg);
}

static void loadLevel(const GG::Actions::EngineAction &action) {
  if (action.mapFileName.empty())
    return;

  const std::string mode = action.gameMode.empty() ? "Coop0" : action.gameMode;
  const std::string inclusion =
      "GameMode=" + mode + ";TOD=Day;HostedMode=ServerHosted";

  LevelSetup setup{};
  LevelSetupInit(&setup);
  setup.Name = const_cast<char *>(action.mapFileName.c_str());
  setInclusionOptions(&setup, inclusion.c_str());

  using PostLevelFn = void (*)(LevelSetup *, bool, bool);
  GG_LOG(GG::LogLevel::Info, "[EngineAction] GW1 loading %s (%s)", setup.Name,
         inclusion.c_str());
  reinterpret_cast<PostLevelFn>(offsets::gw1::fn_ServerLoadLevelPost)(
      &setup, true, false);
}

static void executeEngineActions() {
  GG::Actions::drainFor(GG::Actions::ActionGame::GW1,
                        [](const GG::Actions::EngineAction &action) {
                          GG::EngineDetail::logAction("execute", action);
                          switch (action.type) {
                          case GG::Actions::ActionType::Kick:
                            disconnectEnginePlayer(action, 4);
                            break;
                          case GG::Actions::ActionType::Ban:
                            disconnectEnginePlayer(action, 5);
                            break;
                          case GG::Actions::ActionType::Say:
                            engineSay(action);
                            break;
                          case GG::Actions::ActionType::LoadLevel:
                            loadLevel(action);
                            break;
                          case GG::Actions::ActionType::RestartLevel:
                            reinterpret_cast<void(__fastcall *)()>(
                                offsets::gw1::fn_RestartLevel)();
                            break;
                          }
                        });
}

void MessageManagerDispatchMessage(void *inst, Message *message) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&MessageManagerDispatchMessage);

  executeEngineActions();

  if (!message)
    return trampoline(inst, message);

  auto *type = message->getType();
  if (!type || !type->typeInfoData)
    return trampoline(inst, message);

  const char *name = type->getName();
  if (!name)
    return trampoline(inst, message);

  GG_LOG(GG::LogLevel::DebugPlusPlus, "[Message] %s, type: %d, category: %d",
         name, message->type, message->category);

  if (name != nullptr &&
      std::strcmp(name, "ServerBackendBattlepackRequestMessageBase") == 0) {
    return;
  }

  if (name != nullptr && std::strcmp(name, "ServerLevelLoadedMessage") == 0) {
    GG_LOG(GG::LogLevel::Info, "[SERVER] Level Loaded.");
  }

  if (name != nullptr &&
      std::strcmp(name, "ServerLevelCompletedMessage") == 0) {
    GG_LOG(GG::LogLevel::Info, "[SERVER] Level completed.");
  }

  if (name != nullptr && std::strcmp(name, "ServerPlayerCreateMessage") == 0) {
    auto msg = reinterpret_cast<ServerPlayerCreateMessage *>(message);

    if (msg->m_player != nullptr) {
      GG_LOG(GG::LogLevel::Info, "[SERVER] %s has joined.",
             msg->m_player->m_name);

      GG::RCON::PlayerInfo playerInfo;
      playerInfo.name = msg->m_player->m_name;
      playerInfo.teamId = static_cast<uint32_t>(msg->m_player->m_teamId);
      playerInfo.team = (playerInfo.teamId == 1)   ? "Plants"
                        : (playerInfo.teamId == 2) ? "Zombies"
                                                   : "Neutral";
      auto rcon = GG::RCON::GetRconServer<fb::ITcpSocket, fb::SocketManager>();
      if (rcon)
        rcon->registerPlayer(playerInfo);
    } else {
      GG_LOG(GG::LogLevel::Info, "[SERVER] Someone has joined.");
    }
  }

  if (name != nullptr && std::strcmp(name, "ServerPlayerDestroyMessage") == 0) {
    auto msg = reinterpret_cast<ServerPlayerDestroyMessage *>(message);

    if (msg->m_player != nullptr) {
      GG_LOG(GG::LogLevel::Info, "[SERVER] %s has left.",
             msg->m_player->m_name);

      auto rcon = GG::RCON::GetRconServer<fb::ITcpSocket, fb::SocketManager>();
      if (rcon)
        rcon->unregisterPlayer(msg->m_player->m_name);
    } else {
      GG_LOG(GG::LogLevel::Info, "[SERVER] Someone has left.");
    }
  }

  if (name != nullptr && std::strcmp(name, "NetworkDisconnectedMessage") == 0) {
    auto msg = reinterpret_cast<NetworkDisconnectedMessage *>(message);

    g_game->handleDisconnection(msg->m_reason);
  }

  trampoline(inst, message);
}
} // namespace gw1

// ============================================================================
// PvZ: Garden Warfare 2
// ============================================================================
namespace gw2 {
using tGetOptionParameter = char *(*)(const char *, const char *, int *);
inline tGetOptionParameter GetOptionParameter =
    reinterpret_cast<tGetOptionParameter>(offsets::gw2::fn_GetOptionParameter);

using tSetInclusionOptions = intptr_t(__fastcall *)(LevelSetup *, const char *);
inline tSetInclusionOptions setInclusionOptions =
    reinterpret_cast<tSetInclusionOptions>(
        offsets::gw2::fn_SetInclusionOptions);

using tCreateServer = intptr_t(__fastcall *)(intptr_t, ServerSpawnInfo *);
inline tCreateServer CreateServer =
    reinterpret_cast<tCreateServer>(offsets::gw2::fn_CreateServer);

template <typename T> T *getContainer(const char *identifier) {
  using GetContainerFn = __int64(__fastcall *)(__int64, __int64);
  auto fn = reinterpret_cast<GetContainerFn>(offsets::gw2::fn_GetContainer);
  __int64 settingsMgr =
      *reinterpret_cast<__int64 *>(offsets::gw2::g_SettingsManager);
  __int64 container = fn(settingsMgr, reinterpret_cast<__int64>(identifier));
  return reinterpret_cast<T *>(container);
}

void applyUnlockSettings() {
  if (auto *serverSettings = getContainer<ServerSettings>("Server"))
    serverSettings->UnlockResolver = true;
  if (auto *persistenceSettings =
          getContainer<PersistenceSettings>("Persistence"))
    persistenceSettings->CacheUnlocksAndConsumableActivation = true;
  if (auto *syncedPVZSettings =
          getContainer<SyncedPVZSettings>("SyncedPVZSettings"))
    syncedPVZSettings->AllUnlocksUnlocked = true;
  if (auto *gameModeSettings = getContainer<GameModeSettings>("GameMode")) {
    gameModeSettings->ForceHUBCustomizeUnlock = true;
    gameModeSettings->HUBUnderworldOpenAllPortals = true;
  }
}

// UnlockAll
constexpr std::uint32_t kEbxMagic = 0x0FB2D1CE;
constexpr std::uint32_t kAwardDataTree = 0x0621CA32;
constexpr std::uint32_t kCardPackAsset = 0x03056858;
constexpr std::uint64_t kAwardsGuid[2] = {0x11E1AABC544E0C0A,
                                          0xCE33AB850EE48692};
constexpr std::uint64_t kPackConfigGuid[2] = {0x11E2C9686DBA95C9,
                                              0xCC65BB4426AA33A6};

inline std::uint16_t Read16(const std::uint8_t *data, std::size_t at) {
  return static_cast<std::uint16_t>(data[at] | (data[at + 1] << 8));
}

inline std::uint32_t Read32(const std::uint8_t *data, std::size_t at) {
  return Read16(data, at) |
         (static_cast<std::uint32_t>(Read16(data, at + 2)) << 16);
}

inline bool EmptyEbxAsset(std::vector<std::uint8_t> &buffer,
                          std::uint32_t rootClass) {
  auto *data = buffer.data();
  const auto classCount = Read16(data, 22);
  const auto objectCount = Read16(data, 16);
  const auto arrayCount = Read32(data, 32);
  const auto classes = 0x40 + static_cast<std::size_t>(Read32(data, 12)) * 32 +
                       Read16(data, 26) +
                       static_cast<std::size_t>(Read16(data, 24)) * 16;
  const auto objects = classes + static_cast<std::size_t>(classCount) * 16;
  const auto arrays =
      (objects + static_cast<std::size_t>(objectCount) * 4 + 15) &
      ~static_cast<std::size_t>(15);
  if (arrays + static_cast<std::size_t>(arrayCount) * 12 > buffer.size())
    return false;

  const auto classOf = [&](std::size_t entry) {
    return Read32(data,
                  classes + static_cast<std::size_t>(Read16(data, entry)) * 16);
  };
  if (classOf(objects) != rootClass)
    return false;

  for (std::uint32_t i = 0; i < objectCount; i++) {
    const auto entry = objects + static_cast<std::size_t>(i) * 4;
    if (classOf(entry) != rootClass)
      std::memset(data + entry + 2, 0, 2);
  }

  for (std::uint32_t i = 0; i < arrayCount; i++)
    std::memset(data + arrays + static_cast<std::size_t>(i) * 12 + 4, 0, 4);

  return true;
}

std::intptr_t __fastcall EbxReadHeader(void *self, const void *data,
                                       std::uint32_t size) {
  const auto trampoline = GG::HookManager::getManager().Call(&EbxReadHeader);

  const auto *bytes = static_cast<const std::uint8_t *>(data);
  std::uint32_t rootClass = 0;
  if (bytes == nullptr || size < 0x40 || Read32(bytes, 0) != kEbxMagic)
    return trampoline(self, data, size);
  if (std::memcmp(bytes + 0x28, kAwardsGuid, sizeof(kAwardsGuid)) == 0)
    rootClass = kAwardDataTree;
  else if (std::memcmp(bytes + 0x28, kPackConfigGuid,
                       sizeof(kPackConfigGuid)) == 0)
    rootClass = kCardPackAsset;
  else
    return trampoline(self, data, size);

  static std::vector<std::vector<std::uint8_t>> trimmed;
  trimmed.emplace_back(bytes, bytes + size);
  if (!EmptyEbxAsset(trimmed.back(), rootClass))
    return trampoline(self, data, size);

  GG_LOG(GG::LogLevel::Debug, "[EBX] emptied a %u byte asset", size);

  return trampoline(self, trimmed.back().data(),
                    static_cast<std::uint32_t>(trimmed.back().size()));
}

// Coins, stars & rainbow stars
constexpr std::int32_t kCurrencyCount = 9999999;

void *__fastcall InventoryLookup(void *container, const char *name,
                                 std::uint32_t owner) {
  const auto trampoline = GG::HookManager::getManager().Call(&InventoryLookup);
  auto *result =
      static_cast<std::uint8_t *>(trampoline(container, name, owner));

  if (name == nullptr ||
      (std::strcmp(name, "Coinz") != 0 && std::strcmp(name, "Star") != 0 &&
       std::strcmp(name, "RainbowStar") != 0)) {
    return result;
  }

  // accounts with no wallet entry come back null so hand out one shared pair
  static std::uint8_t spare[16] = {};
  auto *node = result != nullptr ? result : spare;
  *reinterpret_cast<std::int32_t *>(node + 8) = kCurrencyCount;

  GG_LOG(GG::LogLevel::Debug, "[INV] %s -> %d (was %s)", name, kCurrencyCount,
         result != nullptr ? "owned" : "missing");

  return node;
}

intptr_t initSettings(intptr_t inst) {
  const auto trampoline = GG::HookManager::getManager().Call(&initSettings);
  auto ret = trampoline(inst);

  GG_LOG(GG::LogLevel::Debug, "fb::Main::initSettings(this: %p)", inst);

  auto onlineSettings = getContainer<PVZOnlineSettings>("Online");
  auto gameSettings = getContainer<GameSettings>("Game");
  auto gameModeSettings = getContainer<GameModeSettings>("GameMode");
  auto pvzServerSettings = getContainer<PVZServerSettings>("PVZServer");
  auto networkSettings = getContainer<NetworkSettings>("Network");

  gameSettings->Platform = GamePlatform_Win32;
  onlineSettings->Backend = Backend_Local;
  onlineSettings->PeerBackend = Backend_LocalNoStorage;
  onlineSettings->ClientIsPresenceEnabled = true;
  onlineSettings->ServerIsPresenceEnabled = true;
  onlineSettings->OnlineGameInteractionMasterKillSwitch = true;
  onlineSettings->OnlineGameInteractionKillSwitchList =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyArray);
  networkSettings->MaxClientCount = 64;
  pvzServerSettings->KickIdlePlayers = false;
  gameModeSettings->SkipPreroundCountdown = true;
  gameModeSettings->SkipIntroHubNIS = true;

  applyUnlockSettings();

  return ret;
}

void ServerLoadLevelMessagePost(LevelSetup *levelSetup, bool fadeOut,
                                bool forceReloadResources) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ServerLoadLevelMessagePost);

  GG_LOG(GG::LogLevel::Debug, "[SERVER] Loading level: %s", levelSetup->Name);

  applyUnlockSettings();

  return trampoline(levelSetup, fadeOut, forceReloadResources);
}

char initDedicatedServer(fb::Main *inst, intptr_t platformHook) {
  GG_LOG(GG::LogLevel::Debug,
         "fb::Main::initDedicatedServer(this: %p, platformHook: %p)", inst,
         platformHook);

  LevelSetup setup{0};
  setup.InclusionOptions.set(
      reinterpret_cast<LevelSetupOption *>(offsets::gw2::g_EmptyArray));
  setup.Name =
      GetOptionParameter("level", "Levels/Level_FE_Hub/Level_FE_Hub", 0);
  setup.StartPoint = reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.DifficultyIndex = 0;
  setup.ForceReloadResources = false;
  setup.IsSaveGame = false;
  setup.Playlist = reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_GameMode =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelDescription =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelAsset =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelName =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);

  setInclusionOptions(&setup,
                      GetOptionParameter("Game.DefaultLayerInclusion",
                                         "GameMode=FreeRoam;TOD=Day", 0));

  ServerSpawnInfo spawnInfo(setup);
  spawnInfo.tickFrequency = 30;
  spawnInfo.isSinglePlayer = false;
  spawnInfo.isLocalHost = false;
  spawnInfo.isDedicated = true;
  spawnInfo.isCoop = false;
  spawnInfo.isMenu = false;
  spawnInfo.keepResources = true;
  spawnInfo.validLocalPlayersMask = 0x1;
  spawnInfo.saveData.init(0);

  auto server = CreateServer(reinterpret_cast<intptr_t>(inst), &spawnInfo);

  if (server) {
    GG_LOG(GG::LogLevel::Debug, "Created server instance.");
  } else {
    GG_LOG(GG::LogLevel::Error, "Failed to create server instance.");
  }

  return 1;
}

intptr_t MainInit(fb::Main *inst, void *platformHook) {
  const auto trampoline = GG::HookManager::getManager().Call(&MainInit);

  GG_LOG(GG::LogLevel::Debug, "fb::Main::init(this: %p, platformHook: %p)",
         inst, platformHook);

  GG::HookManager::HookVTableFunction(reinterpret_cast<void *>(inst),
                                      &initDedicatedServer, 57);

  inst->m_isDedicatedServer =
      GetOptionParameter("server", nullptr, 0) != nullptr;

  return trampoline(inst, platformHook);
};

intptr_t ServerStart(intptr_t inst, ServerSpawnInfo &info,
                     ServerSpawnOverrides *spawnOverrides) {
  const auto trampoline = GG::HookManager::getManager().Call(&ServerStart);

  spawnOverrides->socketManager = g_game->getSocketManager();

  g_game->setHosting(true);

  static bool rconInitialized = false;
  if (!rconInitialized) {
    GG::RCON::InitializeRcon<fb::ITcpSocket, fb::SocketManager>(
        g_game->getSocketManager(), GG::RCON::GetRconPassword(), 27260,
        static_cast<GG::RCON::GameVersion>(g_game->getVersion()));
    rconInitialized = true;
  }

  GG_LOG(GG::LogLevel::Debug,
         "ServerStart - inst:%p, info:%p, spawnOverrides:%p, socketManager:%p",
         (intptr_t *)inst, (intptr_t *)&info, (intptr_t *)spawnOverrides,
         (intptr_t *)spawnOverrides->socketManager);

  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->Name = %s",
         info.levelSetup.Name);

  for (int i = 0; i < (int)info.levelSetup.InclusionOptions.size(); ++i) {
    const auto &opt = info.levelSetup.InclusionOptions[i];
    const char *key = opt.m_criterion ? opt.m_criterion : "<null>";
    const char *value = opt.m_value ? opt.m_value : "<null>";

    GG_LOG(GG::LogLevel::Debug,
           "info->levelSetup->m_inclusionOptions[k:v] = %s:%s", key, value);
  }

  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->StartPoint = %s",
         info.levelSetup.StartPoint);
  GG_LOG(GG::LogLevel::Debug, "info->tickFrequency = %d", info.tickFrequency);
  GG_LOG(GG::LogLevel::Debug, "info->isSinglePlayer = %d",
         (int)info.isSinglePlayer);
  GG_LOG(GG::LogLevel::Debug, "info->isLocalHost = %d", (int)info.isLocalHost);
  GG_LOG(GG::LogLevel::Debug, "info->isDedicated = %d", (int)info.isDedicated);
  GG_LOG(GG::LogLevel::Debug, "info->isEncrypted = %d", (int)info.isEncrypted);
  GG_LOG(GG::LogLevel::Debug, "info->isCoop = %d", (int)info.isCoop);
  GG_LOG(GG::LogLevel::Debug, "info->isMenu = %d", (int)info.isMenu);
  GG_LOG(GG::LogLevel::Debug, "info->keepResources = %d",
         (int)info.keepResources);

  return trampoline(inst, info, spawnOverrides);
}

bool ClientInitNetwork(intptr_t inst, char idk, bool localhost, bool coop,
                       bool hosted, bool singleplayer) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientInitNetwork);

  GG_LOG(GG::LogLevel::Info,
         "fb::client::InitNetwork(idk: %d, singleplayer: %d, localhost: %d, "
         "coop: %d, hosted: %d)",
         (char)idk, (char)singleplayer, (char)localhost, (char)coop,
         (char)hosted);

  g_game->injectSocketManagerFactory(inst, 0xB8);

  localhost = false;
  singleplayer = false;
  coop = false;
  hosted = true;

  return trampoline(inst, idk, localhost, coop, hosted, singleplayer);
}

void ClientConnectToAddress(intptr_t inst, const char *ipAddress,
                            const char *serverPassword) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientConnectToAddress);

  ipAddress = g_game->redirectHostingAddress(ipAddress);
  serverPassword = GetOptionParameter("Server.ServerPassword", "", 0);
  g_game->logClientConnect(ipAddress, serverPassword);

  return trampoline(inst, ipAddress, serverPassword);
}

char NetworkEnginePeerInit(intptr_t inst, __int64 crypto,
                           intptr_t socketManager, const char *address,
                           int titleId, int versionId) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&NetworkEnginePeerInit);

  GG_LOG(GG::LogLevel::Debug,
         "NetworkEnginePeerInit - inst:%p, socketManager:%p, address: %s, "
         "titleId: %d, versionId: %d",
         (intptr_t *)inst, (intptr_t *)socketManager, address, titleId,
         versionId);

  std::string_view addressView{address};
  if (const auto colon = addressView.find(':');
      colon != std::string_view::npos) {
    const auto port = addressView.substr(colon + 1);
    address = g_game->adjustPeerAddress(address, port);
  }

  return trampoline(inst, crypto, socketManager, address, titleId, versionId);
}

char *GetPlayerName() { return GetOptionParameter("name", "Player", 0); }

// ---------------------------------------------------------------------------
// Engine actions (executed on the game thread)
// ---------------------------------------------------------------------------
static void disconnectEnginePlayer(const GG::Actions::EngineAction &action,
                                   int reason) {
  using DisconnectFn =
      void (*)(void *, int, const GG::EngineDetail::EastlString &);

  uintptr_t context =
      *reinterpret_cast<uintptr_t *>(offsets::gw2::g_ServerGameContext);
  if (!context)
    return;
  uintptr_t manager = *reinterpret_cast<uintptr_t *>(context + 0xA0);
  auto players = GG::EngineDetail::getVector(manager, 0x268);

  for (size_t i = 0; i < players.size(); ++i) {
    void *player = players.at(i);
    if (!player)
      continue;
    if (*reinterpret_cast<int64_t *>(static_cast<char *>(player) + 0x1398) & 1)
      continue;

    const char *name =
        *reinterpret_cast<const char **>(static_cast<char *>(player) + 0x18);
    if (!name || !GG::EngineDetail::nameEquals(name, action.playerName))
      continue;

    char reasonBuffer[512];
    auto reasonText = GG::EngineDetail::makeEastlString(
        reasonBuffer, sizeof(reasonBuffer),
        action.reason.empty() ? "Disconnected by admin" : action.reason);
    reinterpret_cast<DisconnectFn>(offsets::gw2::fn_ServerPlayerDisconnect)(
        player, reason, reasonText);
    GG_LOG(GG::LogLevel::Info, "[EngineAction] GW2 %s %s",
           reason == 5 ? "banned" : "kicked", name);
    return;
  }

  GG_LOG(GG::LogLevel::Warning, "[EngineAction] GW2 player not found: %s",
         action.playerName.c_str());
}

static void engineSay(const GG::Actions::EngineAction &action) {
  using MessageFactory = void *(*)(intptr_t, int);
  using SendMessageFn = void (*)(void *, void *);
  using ConnectionForPlayerFn = void *(*)(void *, void *);

  void *msg = reinterpret_cast<MessageFactory>(
      offsets::gw2::fn_ChatMessageFactory)(offsets::gw2::g_ChatMessageArena, 0);
  if (!msg) {
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] GW2 chat message allocation failed");
    return;
  }

  GG::EngineDetail::FbString text;
  GG::EngineDetail::setFbString(text, action.message,
                                offsets::gw2::fn_FbStringSet,
                                offsets::gw2::g_EmptyStr);
  *reinterpret_cast<GG::EngineDetail::FbString *>(static_cast<char *>(msg) +
                                                  0x48) = text;
  *reinterpret_cast<float *>(static_cast<char *>(msg) + 0x50) = 5.0f;

  const std::string scope = GG::EngineDetail::toLower(action.scope);
  if (scope == "player" && !action.target.empty()) {
    uintptr_t context =
        *reinterpret_cast<uintptr_t *>(offsets::gw2::g_ServerGameContext);
    if (!context)
      return;
    uintptr_t manager = *reinterpret_cast<uintptr_t *>(context + 0xA0);
    auto players = GG::EngineDetail::getVector(manager, 0x268);
    for (size_t i = 0; i < players.size(); ++i) {
      void *player = players.at(i);
      if (!player)
        continue;
      const char *name =
          *reinterpret_cast<const char **>(static_cast<char *>(player) + 0x18);
      if (!name || !GG::EngineDetail::nameEquals(name, action.target))
        continue;

      void *peer = *reinterpret_cast<void **>(context + 0x98);
      if (!peer)
        return;
      void *connection = reinterpret_cast<ConnectionForPlayerFn>(
          offsets::gw2::fn_ServerPeerConnectionForPlayer)(peer, player);
      if (connection)
        reinterpret_cast<SendMessageFn>(
            offsets::gw2::fn_ServerConnectionSendMessage)(connection, msg);
      return;
    }
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] GW2 chat target not found: %s",
           action.target.c_str());
    return;
  }

  uintptr_t context =
      *reinterpret_cast<uintptr_t *>(offsets::gw2::g_ServerGameContext);
  if (!context)
    return;
  void *peer = *reinterpret_cast<void **>(context + 0x98);
  if (!peer)
    return;
  using PeerSendFn = void (*)(void *, void *, void *);
  reinterpret_cast<PeerSendFn>(offsets::gw2::fn_ServerPeerSendMessage)(
      peer, msg, nullptr);
}

static void loadLevel(const GG::Actions::EngineAction &action) {
  if (action.mapFileName.empty())
    return;

  const std::string mode =
      action.gameMode.empty() ? "FreeRoam" : action.gameMode;
  const std::string inclusion =
      "GameMode=" + mode + ";TOD=Day;HostedMode=ServerHosted";

  LevelSetup setup{};
  setup.InclusionOptions.set(
      reinterpret_cast<LevelSetupOption *>(offsets::gw2::g_EmptyArray));
  setup.Name = const_cast<char *>(action.mapFileName.c_str());
  setup.StartPoint = reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.DifficultyIndex = 0;
  setup.ForceReloadResources = false;
  setup.IsSaveGame = false;
  setup.HasPersistentSave = false;
  setup.Playlist = reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_GameMode =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelName =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelDescription =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setup.LoadScreen_LevelAsset =
      reinterpret_cast<char *>(offsets::gw2::g_EmptyStr);
  setInclusionOptions(&setup, inclusion.c_str());

  using PostLevelFn = void (*)(LevelSetup *, bool, bool);
  GG_LOG(GG::LogLevel::Info, "[EngineAction] GW2 loading %s (%s)", setup.Name,
         inclusion.c_str());
  reinterpret_cast<PostLevelFn>(offsets::gw2::fn_ServerLoadLevelMessagePost)(
      &setup, true, false);
}

static void executeEngineActions() {
  GG::Actions::drainFor(GG::Actions::ActionGame::GW2,
                        [](const GG::Actions::EngineAction &action) {
                          GG::EngineDetail::logAction("execute", action);
                          switch (action.type) {
                          case GG::Actions::ActionType::Kick:
                            disconnectEnginePlayer(action, 4);
                            break;
                          case GG::Actions::ActionType::Ban:
                            disconnectEnginePlayer(action, 5);
                            break;
                          case GG::Actions::ActionType::Say:
                            engineSay(action);
                            break;
                          case GG::Actions::ActionType::LoadLevel:
                            loadLevel(action);
                            break;
                          case GG::Actions::ActionType::RestartLevel:
                            reinterpret_cast<void(__fastcall *)()>(
                                offsets::gw2::fn_RestartLevel)();
                            break;
                          }
                        });
}

void MessageManagerExecuteMessage(void *inst, Message *message) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&MessageManagerExecuteMessage);

  executeEngineActions();

  if (!message)
    return trampoline(inst, message);

  auto *type = message->getType();
  if (!type || !type->typeInfoData)
    return trampoline(inst, message);

  const char *name = type->getName();
  if (!name)
    return trampoline(inst, message);

  GG_LOG(GG::LogLevel::DebugPlusPlus,
         "[Message] %s, type: %d, category: %d, playerId: %d", name,
         message->type, message->category, message->LocalPlayerId);

  if (name != nullptr && std::strcmp(name, "ServerLevelLoadedMessage") == 0) {
    GG_LOG(GG::LogLevel::Info, "[SERVER] Level Loaded.");
  }

  if (name != nullptr && std::strcmp(name, "NetworkCreatePlayerMessage") == 0) {
    auto msg = reinterpret_cast<NetworkCreatePlayerMessage *>(message);

    if (msg->m_name != nullptr) {
      GG_LOG(GG::LogLevel::Info, "[SERVER] %s has joined.", msg->m_name);

      GG::RCON::PlayerInfo playerInfo;
      playerInfo.name = msg->m_name;
      auto rcon = GG::RCON::GetRconServer<fb::ITcpSocket, fb::SocketManager>();
      if (rcon) {
        rcon->registerPlayer(playerInfo);

        if (rcon->getBanManager().isBanned(playerInfo.name)) {
          GG::Actions::EngineAction action;
          action.game = GG::Actions::ActionGame::GW1;
          action.type = GG::Actions::ActionType::Ban;
          action.playerName = playerInfo.name;
          action.reason = "Banned from server";
          GG::Actions::enqueue(std::move(action));
          GG_LOG(GG::LogLevel::Info,
                 "[EngineAction] GW1 rejected banned player %s on join",
                 playerInfo.name.c_str());
        }
      }
    } else {
      GG_LOG(GG::LogLevel::Info, "[SERVER] Someone has joined.");
    }
  }

  if (name != nullptr && std::strcmp(name, "ServerPlayerDestroyMessage") == 0) {
    auto msg = reinterpret_cast<ServerPlayerDestroyMessage *>(message);

    if (msg->m_player != nullptr) {
      GG_LOG(GG::LogLevel::Info, "[SERVER] %s has left.",
             msg->m_player->m_name);

      auto rcon = GG::RCON::GetRconServer<fb::ITcpSocket, fb::SocketManager>();
      if (rcon)
        rcon->unregisterPlayer(msg->m_player->m_name);
    } else {
      GG_LOG(GG::LogLevel::Info, "[SERVER] Someone has left.");
    }
  }

  if (name != nullptr && std::strcmp(name, "NetworkDisconnectedMessage") == 0) {
    auto msg = reinterpret_cast<NetworkDisconnectedMessage *>(message);

    g_game->handleDisconnection(msg->m_reason);
  }

  trampoline(inst, message);
}

int getPlatformDataType(char *) { return 1; }

int getBackendType(ServerSpawnInfo *) { return Backend_Local; }
} // namespace gw2

// ============================================================================
// PvZ:Battle for Neighborville
// ============================================================================
namespace gw3 {
static bool splash = false;
static uintptr_t s_bfnServer = 0;

using tGetOptionParameter = char *(*)(const char *, const char *, int *);
inline tGetOptionParameter GetOptionParameter =
    reinterpret_cast<tGetOptionParameter>(offsets::gw3::fn_GetOptionParameter);

using tGetSettings = intptr_t (*)(intptr_t, intptr_t);
template <typename T>
inline T *GetSettings(intptr_t settingsManager, intptr_t settingsInstance) {
  auto fn = reinterpret_cast<tGetSettings>(offsets::gw3::fn_GetSettings);

  intptr_t mgr = *reinterpret_cast<intptr_t *>(settingsManager);
  intptr_t ret = fn(mgr, settingsInstance);
  return reinterpret_cast<T *>(ret);
}

using tLevelSetupInit = intptr_t(__fastcall *)(LevelSetup *);
inline tLevelSetupInit LevelSetupInit =
    reinterpret_cast<tLevelSetupInit>(offsets::gw3::fn_LevelSetupInit);

using tSetInclusionOptions = intptr_t(__fastcall *)(LevelSetup *, const char *);
inline tSetInclusionOptions SetInclusionOptions =
    reinterpret_cast<tSetInclusionOptions>(
        offsets::gw3::fn_SetInclusionOptions);

using tfbString = void (*)(intptr_t, const char *, unsigned int);
inline tfbString fbString =
    reinterpret_cast<tfbString>(offsets::gw3::fn_fbString);

using tUserAdded = void (*)(void *, void **, unsigned int);
inline tUserAdded UserAdded =
    reinterpret_cast<tUserAdded>(offsets::gw3::fn_UserAdded);

using tSpawnServer = intptr_t(__fastcall *)(intptr_t, ServerSpawnInfo *);
inline tSpawnServer SpawnServer =
    reinterpret_cast<tSpawnServer>(offsets::gw3::fn_SpawnServer);

void initSettings() {
  auto netObjectSettings = GetSettings<NetObjectSystemSettings>(
      offsets::gw3::g_SettingsManager, offsets::gw3::g_NetObjectSettings);
  netObjectSettings->MaxServerConnectionCount = 64;

  auto serverSettings = GetSettings<PVZServerSettings>(
      offsets::gw3::g_SettingsManager, offsets::gw3::g_PVZServerSettings);
  serverSettings->KickIdlePlayers = false;

  auto pvzOnlineSettings = GetSettings<PVZOnlineSettings>(
      offsets::gw3::g_SettingsManager, offsets::gw3::g_PVZOnlineSettings);
  pvzOnlineSettings->ShouldControlBlaze = false;
  pvzOnlineSettings->ClientIsPresenceEnabled = false;
  pvzOnlineSettings->ServerIsPresenceEnabled = false;
  pvzOnlineSettings->ServerAllowAnyReputation = true;

  auto gameModeSettings = GetSettings<GameModeSettings>(
      offsets::gw3::g_SettingsManager, offsets::gw3::g_GameModeSettings);
  gameModeSettings->ShouldSkipHUBTutorial = true;
  gameModeSettings->SocialHUBSkipStationTutorials = true;
  gameModeSettings->SocialHUBSkipLandingPage = true;
  auto hubSeason = GetOptionParameter("GameModeSettings.ForceHUBSeason", "", 0);
  if (hubSeason[0] != '\0')
    gameModeSettings->ForceHUBSeason = atoi(hubSeason);
}

intptr_t ServerStart(intptr_t inst, ServerSpawnInfo &info,
                     ServerSpawnOverrides *spawnOverrides,
                     fb::ISocketManager *socketManager) {
  const auto trampoline = GG::HookManager::getManager().Call(&ServerStart);

  initSettings();

  GG_LOG(GG::LogLevel::Debug,
         "fb::Server::start(inst:%p, info:%p, spawnOverrides:%p, "
         "socketManager:%p)",
         (intptr_t *)inst, (intptr_t *)&info, (intptr_t *)spawnOverrides,
         (intptr_t *)socketManager);

  fb::gw3::LevelSetup *levelSetup =
      reinterpret_cast<fb::gw3::LevelSetup *>(&info.levelSetup);

  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->Name = %s", levelSetup->Name);
  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->StartPoint = %s",
         levelSetup->StartPoint);
  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->LevelManagerInitialLevel = %s",
         levelSetup->LevelManagerInitialLevel);
  GG_LOG(GG::LogLevel::Debug, "info->levelSetup->LevelManagerStartPoint = %s",
         levelSetup->LevelManagerStartPoint);

  for (int i = 0; i < (int)levelSetup->InclusionOptions.size(); ++i) {
    const auto &opt = levelSetup->InclusionOptions[i];
    const char *key = opt.m_criterion ? opt.m_criterion : "<null>";
    const char *value = opt.m_value ? opt.m_value : "<null>";

    GG_LOG(GG::LogLevel::Debug,
           "info->levelSetup->m_inclusionOptions[k:v] = %s:%s", key, value);
  }

  GG_LOG(GG::LogLevel::Debug, "info->tickFrequency = %d", info.tickFrequency);
  GG_LOG(GG::LogLevel::Debug, "info->isSinglePlayer = %d",
         (int)info.isSinglePlayer);
  GG_LOG(GG::LogLevel::Debug, "info->isLocalHost = %d", (int)info.isLocalHost);
  GG_LOG(GG::LogLevel::Debug, "info->isDedicated = %d", (int)info.isDedicated);
  GG_LOG(GG::LogLevel::Debug, "info->isEncrypted = %d", (int)info.isEncrypted);
  GG_LOG(GG::LogLevel::Debug, "info->isCoop = %d", (int)info.isCoop);
  GG_LOG(GG::LogLevel::Debug, "info->isMenu = %d", (int)info.isMenu);
  GG_LOG(GG::LogLevel::Debug, "info->keepResources = %d",
         (int)info.keepResources);

  std::string_view levelName(levelSetup->Name);

  if (!levelName.starts_with(
          "Levels/Level_Picnic_Splash/Level_Picnic_Splash")) {
    s_bfnServer = static_cast<uintptr_t>(inst);

    GG_LOG(GG::LogLevel::Debug, "Forcing non-localhost");
    g_game->setHosting(true);

    info.isLocalHost = false;

    spawnOverrides->socketManager = g_game->getSocketManager();

    static bool rconInitialized = false;
    if (!rconInitialized) {
      GG::RCON::InitializeRcon<fb::gw3::ITcpSocket, fb::gw3::SocketManager>(
          g_game->getSocketManager(), GG::RCON::GetRconPassword(), 27260,
          static_cast<GG::RCON::GameVersion>(g_game->getVersion()));
      rconInitialized = true;
    }
  } else {
    splash = true;
  }

  return trampoline(inst, info, spawnOverrides, socketManager);
}

bool ClientInitNetwork(intptr_t inst, bool singleplayer, bool localhost,
                       bool coop, bool hosted) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientInitNetwork);

  // g_game->logClientInitNetwork(singleplayer, localhost, coop, hosted);

  if (splash) {
    g_game->injectSocketManagerFactory(inst, 0x168);

    GG_LOG(GG::LogLevel::Debug, "Injected socketmanager.");
  }

  return trampoline(inst, singleplayer, localhost, coop, hosted);
}

void ClientConnectToAddress(intptr_t inst, const char *ipAddress,
                            const char *serverPassword) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ClientConnectToAddress);

  ipAddress = g_game->redirectHostingAddress(ipAddress);
  serverPassword = GetOptionParameter("Server.ServerPassword", "", 0);

  if (g_game->isJoining()) {
    ipAddress = GetOptionParameter("Client.ServerIp", "", 0);
  }

  g_game->logClientConnect(ipAddress, serverPassword);

  return trampoline(inst, ipAddress, serverPassword);
}

char NetworkEnginePeerInit(intptr_t inst, intptr_t socketManager,
                           const char *address, int titleId, int versionId) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&NetworkEnginePeerInit);

  GG_LOG(GG::LogLevel::Debug,
         "NetworkEnginePeerInit - inst:%p, socketManager:%p, address: %s, "
         "titleId: %p, versionId: %p",
         (intptr_t *)inst, (intptr_t *)socketManager, address, titleId,
         versionId);

  std::string_view addressView{address};
  if (const auto colon = addressView.find(':');
      colon != std::string_view::npos) {
    const auto port = addressView.substr(colon + 1);
    address = g_game->adjustPeerAddress(address, port);
  }

  socketManager = (intptr_t)g_game->getSocketManager();

  return trampoline(inst, socketManager, address, titleId, versionId);
}

intptr_t onEvent(intptr_t m_client, intptr_t event) {
  const auto trampoline = GG::HookManager::getManager().Call(&onEvent);
  auto *e = reinterpret_cast<std::uint32_t *>(event + 12);

  switch (*e) {
  case 0xBF585A6D: {
    if (GetOptionParameter("Client.ServerIp", "", 0)[0] != '\0') {
      *e = 0x4551EDBA;
      g_game->setJoining(true);
    }

    initSettings();

    void *user = reinterpret_cast<void *>(g_game->getPrimaryUser());
    UserAdded(nullptr, &user, 0);

    break;
  }

  case 0x1e86c1d6: {
    if (!splash) {
      auto gameSettings = GetSettings<GameSettings>(
          offsets::gw3::g_SettingsManager, offsets::gw3::g_GameSettings);
      auto level = "Levels/Level_Picnic_Root/Level_Picnic_Root";
      auto dsub = "Levels/DSub_SocialSpace/DSub_SocialSpace";
      auto start = "StartPoint_SocialSpace";
      auto inclusion = "GameMode=Mode_SocialSpace;HostedMode=PeerHosted";

      fbString(reinterpret_cast<intptr_t>(&gameSettings->Level), level,
               (int)strlen(level));
      fbString(reinterpret_cast<intptr_t>(&gameSettings->InitialDSubLevel),
               dsub, (int)strlen(dsub));
      fbString(reinterpret_cast<intptr_t>(&gameSettings->StartPoint), start,
               (int)strlen(start));
      fbString(reinterpret_cast<intptr_t>(&gameSettings->DefaultLayerInclusion),
               inclusion, (int)strlen(inclusion));
    }

    break;
  }

  default:
    break;
  }

  return trampoline(m_client, event);
}

intptr_t GetPlayerName(intptr_t name) {
  *reinterpret_cast<char **>(name) = GetOptionParameter("name", "Player", 0);

  return name;
}

intptr_t CreateUser(intptr_t inst, int type, intptr_t handle, intptr_t alloc) {
  const auto trampoline = GG::HookManager::getManager().Call(&CreateUser);
  auto ret = trampoline(inst, type, handle, alloc);

  g_game->setPrimaryUser(ret);

  return ret;
}

char initDedicatedServer(intptr_t inst) {
  GG_LOG(GG::LogLevel::Debug,
         "fb::GameSimulation::initDedicatedServer(this: %p)", inst);

  LevelSetup setup{};
  LevelSetupInit(&setup);

  setup.Name = GetOptionParameter(
      "level", "Levels/Level_Picnic_Root/Level_Picnic_Root", 0);
  setup.LevelManagerInitialLevel =
      GetOptionParameter("GameSettings.InitialDSubLevel",
                         "Levels/DSub_SocialSpace/DSub_SocialSpace", 0);
  setup.LevelManagerStartPoint = GetOptionParameter(
      "GameSettings.StartPoint", "StartPoint_SocialSpace", 0);
  auto inclusion =
      GetOptionParameter("GameSettings.DefaultLayerInclusion",
                         "GameMode=Mode_SocialSpace;HostedMode=PeerHosted", 0);

  SetInclusionOptions(&setup, inclusion);

  for (int i = 0; i < (int)setup.InclusionOptions.size(); ++i) {
    const auto &opt = setup.InclusionOptions[i];
    const char *key = opt.m_criterion ? opt.m_criterion : "<null>";
    const char *value = opt.m_value ? opt.m_value : "<null>";

    GG_LOG(GG::LogLevel::Debug,
           "info->levelSetup->m_inclusionOptions[k:v] = %s:%s", key, value);
  }

  ServerSpawnInfo spawnInfo(setup);
  spawnInfo.isSinglePlayer = false;
  spawnInfo.isLocalHost = false;
  spawnInfo.isDedicated = true;
  spawnInfo.isCoop = false;
  spawnInfo.saveData.init(0);

  SpawnServer(inst + 0x08, &spawnInfo);

  return 1;
}

char initDataPlatform(fb::Main *inst) {
  const auto trampoline = GG::HookManager::getManager().Call(&initDataPlatform);

  inst->m_isDedicatedServer =
      GetOptionParameter("server", nullptr, 0) != nullptr;

  return trampoline(inst);
}

intptr_t CreateGameWindow() {
  const auto trampoline = GG::HookManager::getManager().Call(&CreateGameWindow);

  if (GetOptionParameter("server", nullptr, 0) != nullptr) {
    ApplyPatch(offsets::gw3::patch_NoWindow);
  }

  return trampoline();
}

char gameSimInit(fb::Main *inst, intptr_t info) {
  const auto trampoline = GG::HookManager::getManager().Call(&gameSimInit);

  GG_LOG(GG::LogLevel::Debug, "[GameSim] Initializing Game Simulation");
  GG_LOG(GG::LogLevel::Debug, "gameSimInit(%p, %p)", inst, info);

  GG::HookManager::HookVTableFunction(reinterpret_cast<void *>(inst),
                                      &initDedicatedServer, 8);

  return trampoline(inst, info);
}

// ---------------------------------------------------------------------------
// Engine actions (executed on the game thread)
// ---------------------------------------------------------------------------
static uintptr_t getBfnServer() {
  if (s_bfnServer)
    return s_bfnServer;
  return *reinterpret_cast<uintptr_t *>(offsets::gw3::g_ServerGameContext);
}

static uintptr_t getBfnContext() {
  return *reinterpret_cast<uintptr_t *>(offsets::gw3::g_ServerGameContext);
}

static std::string gameModeFromStartPoint(const std::string &startPoint) {
  const std::string point = GG::EngineDetail::toLower(startPoint);
  if (point.find("socialspace") != std::string::npos)
    return "Mode_SocialSpace";
  if (point.find("freeroam") != std::string::npos)
    return "FreeRoam";
  if (point.find("teamelimination") != std::string::npos)
    return "Mode_Competitive_8";
  if (point.find("coop_ops_garden") != std::string::npos)
    return "Mode_Coop_SoloPlant";
  if (point.find("coop_ops_graveyard") != std::string::npos)
    return "Mode_Coop_SoloZombie";
  if (point.find("coop_explore_plants") != std::string::npos ||
      point.find("coop_boss_plants") != std::string::npos)
    return "Mode_Coop_Plant";
  if (point.find("coop_explore_zombies") != std::string::npos ||
      point.find("coop_boss_zombies") != std::string::npos)
    return "Mode_Coop_Zombie";
  if (point.find("cuops_graveops") != std::string::npos)
    return "Mode_Coop_SoloZombie";
  return "Mode_Competitive_24";
}

static void disconnectEnginePlayer(const GG::Actions::EngineAction &action,
                                   int32_t reason) {
  using DisconnectFn = void (*)(void *, int32_t, GG::EngineDetail::BfnString *);

  uintptr_t context = getBfnContext();
  if (!context) {
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] BFN ServerGameContext unavailable");
    return;
  }
  uintptr_t manager = *reinterpret_cast<uintptr_t *>(context + 0xB0);
  auto players = GG::EngineDetail::getVector(manager, 0x70);

  GG_LOG(
      GG::LogLevel::Info,
      "[EngineAction] BFN lookup context=%p manager=%p players=%zu wanted=%s",
      reinterpret_cast<void *>(context), reinterpret_cast<void *>(manager),
      players.size(), action.playerName.c_str());

  for (size_t i = 0; i < players.size(); ++i) {
    void *player = players.at(i);
    if (!player)
      continue;
    const bool ai =
        *reinterpret_cast<bool *>(static_cast<char *>(player) + 0x48);

    std::string name = GG::EngineDetail::readFixedString(
        static_cast<char *>(player) + 0xF0, 17);
    GG_LOG(GG::LogLevel::Info,
           "[EngineAction] BFN candidate[%zu] ptr=%p ai=%d name=%s", i, player,
           ai ? 1 : 0, name.c_str());
    if (ai || name.empty() ||
        !GG::EngineDetail::nameEquals(name, action.playerName))
      continue;

    GG::EngineDetail::BfnString reasonText;
    GG::EngineDetail::initBfnString(reasonText, action.reason.empty()
                                                    ? "Disconnected by admin"
                                                    : action.reason);
    reinterpret_cast<DisconnectFn>(offsets::gw3::fn_ServerPlayerDisconnect)(
        player, reason, &reasonText);
    GG_LOG(GG::LogLevel::Info, "[EngineAction] BFN %s %s",
           reason == -919204789 ? "banned" : "kicked", name.c_str());
    return;
  }

  GG_LOG(GG::LogLevel::Warning, "[EngineAction] BFN player not found: %s",
         action.playerName.c_str());
}

static void loadLevel(const GG::Actions::EngineAction &action) {
  if (action.mapFileName.empty())
    return;
  if (!getBfnServer()) {
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] BFN server instance unavailable");
    return;
  }

  static const char *rootLevel = "Levels/Level_Picnic_Root/Level_Picnic_Root";
  const std::string &startPoint = action.gameMode.empty()
                                      ? std::string("StartPoint_FreeRoam")
                                      : action.gameMode;
  const std::string inclusion =
      "GameMode=" + gameModeFromStartPoint(startPoint) +
      ";HostedMode=PeerHosted";

  LevelSetup setup{};
  LevelSetupInit(&setup);
  setup.Name = const_cast<char *>(rootLevel);
  setup.LevelManagerInitialLevel =
      const_cast<char *>(action.mapFileName.c_str());
  setup.LevelManagerStartPoint = const_cast<char *>(startPoint.c_str());
  SetInclusionOptions(&setup, inclusion.c_str());

  using PostLevelFn = void (*)(LevelSetup *, bool, bool);
  GG_LOG(GG::LogLevel::Info, "[EngineAction] BFN loading %s / %s (%s)",
         setup.LevelManagerInitialLevel, setup.LevelManagerStartPoint,
         inclusion.c_str());
  reinterpret_cast<PostLevelFn>(offsets::gw3::fn_ServerLoadLevelPost)(
      &setup, true, false);
}

static void restartLevel() {
  uintptr_t server = getBfnServer();
  if (!server)
    return;
  uintptr_t currentLevel = *reinterpret_cast<uintptr_t *>(server + 0xC8);
  if (!currentLevel) {
    GG_LOG(GG::LogLevel::Warning,
           "[EngineAction] BFN current level unavailable");
    return;
  }

  auto *setup = reinterpret_cast<LevelSetup *>(currentLevel + 0x118);
  using PostLevelFn = void (*)(LevelSetup *, bool, bool);
  GG_LOG(GG::LogLevel::Info, "[EngineAction] BFN restarting %s",
         setup->Name ? setup->Name : "<unknown>");
  reinterpret_cast<PostLevelFn>(offsets::gw3::fn_ServerLoadLevelPost)(
      setup, true, false);
}

void *ServerConnectionOnCreatePlayerMsg(void *connection, void *message) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ServerConnectionOnCreatePlayerMsg);

  const auto *playerName =
      reinterpret_cast<const char *>(static_cast<char *>(message) + 0x6C);
  if (playerName != nullptr) {
    const size_t nameLength = ::strnlen(playerName, 64);
    if (nameLength > 0 && nameLength < 64) {
      const std::string name(playerName, nameLength);
      const std::string ip = GG::EngineDetail::getBfnConnectionIp(connection);
      auto rcon = GG::RCON::GetRconServer<fb::gw3::ITcpSocket,
                                          fb::gw3::SocketManager>();
      if (rcon && rcon->getBanManager().isBanned(name, ip)) {
        auto *bytes = static_cast<uint8_t *>(connection);
        *reinterpret_cast<bool *>(bytes + 0xA3D) = true;
        *reinterpret_cast<int32_t *>(bytes + 0xA40) =
            -919204789; // SecureReason_Banned
        GG::EngineDetail::writeBfnConnectionString(bytes + 0xA48, "Banned");
        GG_LOG(GG::LogLevel::Info,
               "[EngineAction] BFN connection rejected banned player %s (%s) "
               "on join",
               name.c_str(), ip.c_str());
      }
    }
  }

  return trampoline(connection, message);
}

static void executeEngineActions() {
  GG::Actions::drainFor(GG::Actions::ActionGame::BFN,
                        [](const GG::Actions::EngineAction &action) {
                          GG::EngineDetail::logAction("execute", action);
                          switch (action.type) {
                          case GG::Actions::ActionType::Kick:
                            disconnectEnginePlayer(action, 588146540);
                            break;
                          case GG::Actions::ActionType::Ban:
                            disconnectEnginePlayer(action, -919204789);
                            break;
                          case GG::Actions::ActionType::Say:
                            GG_LOG(GG::LogLevel::Warning,
                                   "[EngineAction] RCON event only");
                            break;
                          case GG::Actions::ActionType::LoadLevel:
                            loadLevel(action);
                            break;
                          case GG::Actions::ActionType::RestartLevel:
                            restartLevel();
                            break;
                          }
                        });
}

void MessageManagerDispatchMessage(void *inst, Message *message) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&MessageManagerDispatchMessage);

  if (message == nullptr) {
    trampoline(inst, message);
    executeEngineActions();
    return;
  }

  TypeInfo *type = message->getType();
  if (type == nullptr || type->typeInfoData == nullptr) {
    trampoline(inst, message);
    executeEngineActions();
    return;
  }

  auto name = type->getName();

  GG_LOG(GG::LogLevel::Debug,
         "[Message] %s, type: %d, category: %d, playerId: %d", name,
         message->type, message->category, message->LocalPlayerId);

  // Temporary capture for finding a safe BFN chat message path. A controlled
  // client chat will log the message layout once per chat message type.
  static std::unordered_set<std::string> capturedChatTypes;
  if (name != nullptr && std::strstr(name, "Chat") != nullptr &&
      capturedChatTypes.insert(name).second) {
    GG_LOG(GG::LogLevel::Info, "[ChatCapture] %s message=%p", name, message);
    const auto *bytes = reinterpret_cast<const uint8_t *>(message);
    char line[192];
    for (size_t offset = 0; offset < 0x80; offset += 8) {
      const auto value = *reinterpret_cast<const uintptr_t *>(bytes + offset);
      std::snprintf(line, sizeof(line), "[ChatCapture] +0x%02zX = 0x%016llX",
                    offset, static_cast<unsigned long long>(value));
      GG_LOG(GG::LogLevel::Info, "%s", line);
    }
  }

  if (name != nullptr && std::strcmp(name, "ServerLevelLoadedMessage") == 0) {
    GG_LOG(GG::LogLevel::Info, "[SERVER] Level Loaded.");
  }

  if (name != nullptr && std::strcmp(name, "NetworkCreatePlayerMessage") == 0) {
    auto msg = reinterpret_cast<NetworkCreatePlayerMessage *>(message);

    GG_LOG(GG::LogLevel::Info, "[SERVER] %s has joined.", msg->m_name);

    GG::RCON::PlayerInfo playerInfo;
    playerInfo.name = msg->m_name;
    auto rcon =
        GG::RCON::GetRconServer<fb::gw3::ITcpSocket, fb::gw3::SocketManager>();
    if (rcon)
      rcon->registerPlayer(playerInfo);
  }

  if (name != nullptr &&
      std::strcmp(name, "ServerPlayerDisconnectMessage") == 0) {
    auto msg = reinterpret_cast<ServerPlayerDisconnectMessage *>(message);

    if (msg->m_player != nullptr) {
      GG_LOG(GG::LogLevel::Info, "[SERVER] %s has left.",
             msg->m_player->m_name);

      auto rcon = GG::RCON::GetRconServer<fb::gw3::ITcpSocket,
                                          fb::gw3::SocketManager>();
      if (rcon)
        rcon->unregisterPlayer(msg->m_player->m_name);
    } else {
      GG_LOG(GG::LogLevel::Info, "[SERVER] Someone has left.");
    }
  }

  trampoline(inst, message);
  executeEngineActions();
}

void ServerLoadLevelMessagePost(LevelSetup *levelSetup, bool fadeOut,
                                bool forceReloadResources) {
  const auto trampoline =
      GG::HookManager::getManager().Call(&ServerLoadLevelMessagePost);

  GG_LOG(GG::LogLevel::Debug,
         "[ServerLoadLevelMessagePost] levelSetup->Name: %s", levelSetup->Name);
  GG_LOG(GG::LogLevel::Debug,
         "[ServerLoadLevelMessagePost] levelSetup->Startpoint: %s",
         levelSetup->StartPoint);
  GG_LOG(
      GG::LogLevel::Debug,
      "[ServerLoadLevelMessagePost] levelSetup->LevelManagerInitialLevel: %s",
      levelSetup->LevelManagerInitialLevel);
  GG_LOG(GG::LogLevel::Debug,
         "[ServerLoadLevelMessagePost] levelSetup->LevelManagerStartPoint: %s",
         levelSetup->LevelManagerStartPoint);

  trampoline(levelSetup, fadeOut, forceReloadResources);
}
} // namespace gw3
} // namespace fb

static GG::HookTemplate g_PvZGW1_Hooks[] = {
    {offsets::gw1::fn_InitSettings,
     reinterpret_cast<void *>(fb::gw1::initSettings), true},
    {offsets::gw1::fn_ServerStart,
     reinterpret_cast<void *>(fb::gw1::ServerStart), true},
    {offsets::gw1::fn_ClientInitNetwork,
     reinterpret_cast<void *>(fb::gw1::ClientInitNetwork), true},
    {offsets::gw1::fn_ClientConnectToAddress,
     reinterpret_cast<void *>(fb::gw1::ClientConnectToAddress), true},
    {offsets::gw1::fn_NetworkEnginePeerInit,
     reinterpret_cast<void *>(fb::gw1::NetworkEnginePeerInit), true},
    {offsets::gw1::fn_ClientInactivityTimer,
     reinterpret_cast<void *>(fb::gw1::ClientInactivityTimer), true},
    {offsets::gw1::fn_GetPlayerName,
     reinterpret_cast<void *>(fb::gw1::GetPlayerName), true},
    {offsets::gw1::fn_MainInit, reinterpret_cast<void *>(fb::gw1::MainInit),
     true},
    {offsets::gw1::fn_MessageManagerDispatchMessage,
     reinterpret_cast<void *>(fb::gw1::MessageManagerDispatchMessage), true},
};

static GG::HookTemplate g_PvZGW2_Hooks[] = {
    {offsets::gw2::fn_InitSettings,
     reinterpret_cast<void *>(fb::gw2::initSettings), true},
    {offsets::gw2::fn_ServerStart,
     reinterpret_cast<void *>(fb::gw2::ServerStart), true},
    {offsets::gw2::fn_ClientInitNetwork,
     reinterpret_cast<void *>(fb::gw2::ClientInitNetwork), true},
    {offsets::gw2::fn_ClientConnectToAddress,
     reinterpret_cast<void *>(fb::gw2::ClientConnectToAddress), true},
    {offsets::gw2::fn_NetworkEnginePeerInit,
     reinterpret_cast<void *>(fb::gw2::NetworkEnginePeerInit), true},
    {offsets::gw2::fn_GetPlayerName,
     reinterpret_cast<void *>(fb::gw2::GetPlayerName), true},
    {offsets::gw2::fn_MainInit, reinterpret_cast<void *>(fb::gw2::MainInit),
     true},
    {offsets::gw2::fn_MessageManagerExecuteMessage,
     reinterpret_cast<void *>(fb::gw2::MessageManagerExecuteMessage), true},
    {offsets::gw2::fn_ServerLoadLevelMessagePost,
     reinterpret_cast<void *>(fb::gw2::ServerLoadLevelMessagePost), true},
    {offsets::gw2::fn_getPlatformDataType,
     reinterpret_cast<void *>(fb::gw2::getPlatformDataType), true},
    {offsets::gw2::fn_getBackendType,
     reinterpret_cast<void *>(fb::gw2::getBackendType), true},
    {offsets::gw2::fn_EbxReadHeader,
     reinterpret_cast<void *>(fb::gw2::EbxReadHeader), true},
    {offsets::gw2::fn_InventoryLookup,
     reinterpret_cast<void *>(fb::gw2::InventoryLookup), true},
};

static GG::HookTemplate g_PvZGW3_Hooks[] = {
    {offsets::gw3::fn_ServerStart,
     reinterpret_cast<void *>(fb::gw3::ServerStart), true},
    {offsets::gw3::fn_ClientInitNetwork,
     reinterpret_cast<void *>(fb::gw3::ClientInitNetwork), true},
    {offsets::gw3::fn_ClientConnectToAddress,
     reinterpret_cast<void *>(fb::gw3::ClientConnectToAddress), true},
    {offsets::gw3::fn_NetworkEnginePeerInit,
     reinterpret_cast<void *>(fb::gw3::NetworkEnginePeerInit), true},
    {offsets::gw3::fn_OnEvent, reinterpret_cast<void *>(fb::gw3::onEvent),
     true},
    {offsets::gw3::fn_GetPlayerName,
     reinterpret_cast<void *>(fb::gw3::GetPlayerName), true},
    {offsets::gw3::fn_CreateUser, reinterpret_cast<void *>(fb::gw3::CreateUser),
     true},
    {offsets::gw3::fn_GameSimulationInit,
     reinterpret_cast<void *>(fb::gw3::gameSimInit), true},
    {offsets::gw3::fn_InitDataPlatform,
     reinterpret_cast<void *>(fb::gw3::initDataPlatform), true},
    {offsets::gw3::fn_CreateGameWindow,
     reinterpret_cast<void *>(fb::gw3::CreateGameWindow), true},
    {offsets::gw3::fn_MessageManagerDispatchMessage,
     reinterpret_cast<void *>(fb::gw3::MessageManagerDispatchMessage), true},
    {offsets::gw3::fn_ServerLoadLevelPost,
     reinterpret_cast<void *>(fb::gw3::ServerLoadLevelMessagePost), true},
    {offsets::gw3::fn_ServerConnectionOnCreatePlayerMsg,
     reinterpret_cast<void *>(fb::gw3::ServerConnectionOnCreatePlayerMsg),
     true},
};
