#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <functional>
#include <unordered_map>
#include <mutex>
#include <fstream>
#include <random>
#include <queue>
#include <nlohmann/json.hpp>

#include "base/Log.h"
#include "core/GameActions.h"
#include "core/MD5.h"
#include "sdk/ITcpSocket.h"
#include "sdk/ISocketManager.h"
#include "sdk/SocketManager.h"
#include "sdk/TCPSocket.h"

namespace fb
{
struct ServerPlayer;
struct ServerGameContext;
struct ServerPeer;
struct ServerConnection;
}

namespace GG
{
namespace RCON
{

enum class PacketFlags : uint32_t
{
    FROM_SERVER = 0x80000000,
    IS_RESPONSE = 0x40000000,
    SEQ_MASK    = 0x3FFFFFFF
};

struct FrostbitePacket
{
    uint32_t header = 0;
    uint32_t size = 0;
    uint32_t wordCount = 0;
    std::vector<std::string> words;
    
    bool isFromServer() const { return (header & static_cast<uint32_t>(PacketFlags::FROM_SERVER)) != 0; }
    bool isResponse() const { return (header & static_cast<uint32_t>(PacketFlags::IS_RESPONSE)) != 0; }
    uint32_t sequence() const { return header & static_cast<uint32_t>(PacketFlags::SEQ_MASK); }
    
    std::string command() const { return words.empty() ? "" : words[0]; }
    std::vector<std::string> args() const { 
        if (words.size() <= 1) return {};
        return std::vector<std::string>(words.begin() + 1, words.end());
    }
};

inline std::vector<uint8_t> encode_word(const std::string& word)
{
    std::string strWord = word + '\0';
    std::vector<uint8_t> byteWord(strWord.begin(), strWord.end());
    
    const int maxWordBytes = 0xFFFF;
    if (byteWord.size() > maxWordBytes)
    {
        byteWord.resize(maxWordBytes);
        byteWord.back() = 0;
    }
    
    std::vector<uint8_t> result(4 + byteWord.size());
    uint32_t wordLen = static_cast<uint32_t>(byteWord.size() - 1);
    *reinterpret_cast<uint32_t*>(result.data()) = wordLen;
    std::memcpy(result.data() + 4, byteWord.data(), byteWord.size());
    return result;
}

inline std::vector<uint8_t> encode_packet(uint32_t sequence, bool fromServer, bool isResponse, const std::vector<std::string>& words)
{
    uint32_t header = (sequence & 0x3FFFFFFF);
    if (fromServer) header |= 0x80000000;
    if (isResponse) header |= 0x40000000;
    
    std::vector<uint8_t> encodedWords;
    for (const auto& word : words)
    {
        auto ew = encode_word(word);
        encodedWords.insert(encodedWords.end(), ew.begin(), ew.end());
    }
    
    uint32_t packetSize = 12 + static_cast<uint32_t>(encodedWords.size());
    uint32_t wordCount = static_cast<uint32_t>(words.size());
    
    std::vector<uint8_t> packet(packetSize);
    *reinterpret_cast<uint32_t*>(packet.data()) = header;
    *reinterpret_cast<uint32_t*>(packet.data() + 4) = packetSize;
    *reinterpret_cast<uint32_t*>(packet.data() + 8) = wordCount;
    std::memcpy(packet.data() + 12, encodedWords.data(), encodedWords.size());
    
    return packet;
}

inline bool decode_packet(const uint8_t* data, size_t len, FrostbitePacket& outPacket)
{
    if (len < 12) return false;
    
    outPacket.header = *reinterpret_cast<const uint32_t*>(data);
    outPacket.size = *reinterpret_cast<const uint32_t*>(data + 4);
    outPacket.wordCount = *reinterpret_cast<const uint32_t*>(data + 8);
    
    if (outPacket.size < 12 || outPacket.size > len) return false;
    if (outPacket.size > 4096) return false;
    
    const uint8_t* wordsData = data + 12;
    size_t wordsLen = outPacket.size - 12;
    size_t offset = 0;
    
    outPacket.words.clear();
    outPacket.words.reserve(outPacket.wordCount);
    
    for (uint32_t i = 0; i < outPacket.wordCount; ++i)
    {
        if (offset + 4 > wordsLen) return false;
        
        uint32_t wordLen = *reinterpret_cast<const uint32_t*>(wordsData + offset);
        offset += 4;
        
        if (offset + wordLen + 1 > wordsLen) return false;
        
        std::string word(reinterpret_cast<const char*>(wordsData + offset), wordLen);
        outPacket.words.push_back(word);
        
        offset += wordLen + 1;
    }
    
    return true;
}

struct PlayerInfo
{
    std::string name;
    uint32_t playerId = 0;
    uint32_t teamId = 0;
    std::string team;
    std::string squad;
    std::string className;
    int kills = 0;
    int deaths = 0;
    int score = 0;
    uint64_t lastUpdate = 0;
};

struct BanEntry
{
    std::string id;
    std::vector<std::string> names;
    std::string machineId;
    std::string reason;
    std::vector<std::string> components;
};

class BanManager
{
public:
    BanManager(const std::string& filename = "bans.json") : m_filename(filename) { load(); }
    
    bool isBanned(const std::string& name, const std::string& machineId = "") const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        if (!machineId.empty())
        {
            for (const auto& ban : m_entries)
            {
                if (!ban.machineId.empty() && ban.machineId == machineId)
                    return true;
            }
        }
        
        for (const auto& ban : m_entries)
        {
            if (ban.machineId.empty() && ban.components.empty())
            {
                for (const auto& n : ban.names)
                {
                    if (n == name)
                        return true;
                }
            }
        }
        
        return false;
    }

    std::string getReasonForName(const std::string& name) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& ban : m_entries)
        {
            if (!ban.machineId.empty() || !ban.components.empty()) continue;
            for (const auto& n : ban.names)
            {
                if (n == name)
                    return ban.reason.empty() ? "Banned from server" : ban.reason;
            }
        }
        return "Banned from server";
    }
    
    void addBan(const std::string& name, const std::string& machineId, const std::string& reason)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        for (auto& ban : m_entries)
        {
            bool hasName = false;
            for (const auto& n : ban.names)
                if (n == name) { hasName = true; break; }
            
            if (hasName)
            {
                if (machineId.empty() || ban.machineId.empty())
                    ban.machineId = machineId;
                return;
            }
        }
        
        BanEntry ban;
        ban.id = generateId();
        ban.names.push_back(name);
        ban.machineId = machineId;
        ban.reason = reason;
        m_entries.push_back(ban);
        save();
    }
    
    void removeBan(const std::string& name)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
        {
            for (const auto& n : it->names)
                if (n == name)
                {
                    m_entries.erase(it);
                    save();
                    return;
                }
        }
    }

    // PRoCon sends the ban id (name, IP or GUID) without the id type when
    // removing, so match every identifier we store.
    void removeBanById(const std::string& id)
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
        {
            if (it->id == id || it->machineId == id)
            {
                m_entries.erase(it);
                save();
                return;
            }
            for (const auto& n : it->names)
            {
                if (n == id)
                {
                    m_entries.erase(it);
                    save();
                    return;
                }
            }
        }
    }

    void clearBans()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_entries.empty()) return;
        m_entries.clear();
        save();
    }
    
    const std::vector<BanEntry>& getBans() const { return m_entries; }
    
private:
    std::string m_filename;
    std::vector<BanEntry> m_entries;
    mutable std::mutex m_mutex;
    
    static std::string generateId()
    {
        static std::mt19937 rng(std::random_device{}());
        static const char hex[] = "0123456789abcdef";
        std::string id;
        id.reserve(16);
        for (int i = 0; i < 16; ++i)
            id += hex[rng() % 16];
        return id;
    }
    
    void load()
    {
        std::ifstream input(m_filename);
        if (!input.is_open()) return;
        
        nlohmann::json json;
        input >> json;
        
        for (const auto& entry : json)
        {
            BanEntry ban;
            ban.id = entry.value("Id", generateId());
            ban.machineId = entry.value("MachineId", "");
            ban.reason = entry.value("BanReason", "");
            
            if (entry.contains("Names") && entry["Names"].is_array())
            {
                for (const auto& n : entry["Names"])
                    if (n.is_string())
                        ban.names.push_back(n.get<std::string>());
            }
            else if (entry.contains("Name") && entry["Name"].is_string())
            {
                std::string name = entry["Name"].get<std::string>();
                if (!name.empty())
                    ban.names.push_back(name);
            }
            
            if (entry.contains("Components") && entry["Components"].is_array())
            {
                for (const auto& c : entry["Components"])
                    if (c.is_string())
                        ban.components.push_back(c.get<std::string>());
            }
            
            m_entries.push_back(ban);
        }
    }
    
    void save() const
    {
        nlohmann::json j = nlohmann::json::array();
        for (const auto& ban : m_entries)
        {
            nlohmann::json entry;
            entry["Id"] = ban.id;
            entry["Names"] = ban.names;
            entry["MachineId"] = ban.machineId;
            entry["BanReason"] = ban.reason;
            entry["Components"] = ban.components;
            j.push_back(entry);
        }
        
        std::ofstream file(m_filename);
        if (file.is_open())
            file << j.dump(4);
    }
};

// In-memory map rotation with JSON persistence. RCON handlers update the
// rotation and engine actions drain from the game thread to actually load the
// selected level.
class MapRotationManager
{
public:
    struct Entry
    {
        std::string fileName;
        std::string gameMode;
        int rounds = 1;
    };

    struct Selection
    {
        bool found = false;
        size_t index = 0;
        Entry entry;
    };

    MapRotationManager(const std::string& filename = "maplist.json")
        : m_filename(filename) { load(); }

    std::vector<Entry> getEntries() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_entries;
    }

    int getCurrentIndex() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_currentIndex;
    }

    // Returns the entry selected by "run next round" and advances the cursor.
    Selection consumeNext()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Selection selection;
        if (m_entries.empty()) return selection;

        if (m_nextIndex < 0 || static_cast<size_t>(m_nextIndex) >= m_entries.size())
            m_nextIndex = 0;

        selection.found = true;
        selection.index = static_cast<size_t>(m_nextIndex);
        selection.entry = m_entries[selection.index];
        m_currentIndex = m_nextIndex;
        m_nextIndex = static_cast<int>((selection.index + 1) % m_entries.size());
        save();
        return selection;
    }

    void append(const std::string& fileName, const std::string& gameMode, int rounds)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_entries.push_back({ fileName, gameMode, rounds > 0 ? rounds : 1 });
        save();
    }

    bool insert(size_t index, const std::string& fileName, const std::string& gameMode, int rounds)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index > m_entries.size()) return false;
        m_entries.insert(m_entries.begin() + static_cast<std::ptrdiff_t>(index),
                         { fileName, gameMode, rounds > 0 ? rounds : 1 });
        save();
        return true;
    }

    bool removeAt(size_t index)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index >= m_entries.size()) return false;
        m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
        save();
        return true;
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_entries.clear();
        save();
    }

    int getNextIndex() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_nextIndex;
    }

    void setNextIndex(int index)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_nextIndex = index;
        save();
    }

    void save() const
    {
        nlohmann::json j = nlohmann::json::array();
        for (const auto& e : m_entries)
        {
            nlohmann::json entry;
            entry["FileName"] = e.fileName;
            entry["GameMode"] = e.gameMode;
            entry["Rounds"] = e.rounds;
            j.push_back(entry);
        }

        nlohmann::json root;
        root["Entries"] = j;
        root["CurrentIndex"] = m_currentIndex;
        root["NextIndex"] = m_nextIndex;

        std::ofstream file(m_filename);
        if (file.is_open())
            file << root.dump(4);
    }

    void load()
    {
        std::ifstream input(m_filename);
        if (!input.is_open()) return;

        try
        {
            nlohmann::json root;
            input >> root;
            m_entries.clear();

            // Accept both the wrapped object and a bare array (older files).
            const auto& j = root.is_array() ? root : root.value("Entries", nlohmann::json::array());
            for (const auto& e : j)
            {
                Entry entry;
                entry.fileName = e.value("FileName", "");
                entry.gameMode = e.value("GameMode", "");
                entry.rounds = e.value("Rounds", 1);
                if (!entry.fileName.empty())
                    m_entries.push_back(entry);
            }

            if (!root.is_array())
            {
                m_currentIndex = root.value("CurrentIndex", 0);
                m_nextIndex = root.value("NextIndex", 0);
            }
        }
        catch (...)
        {
            // Ignore malformed rotation files and start empty.
        }
    }

private:
    std::string m_filename;
    mutable std::mutex m_mutex;
    std::vector<Entry> m_entries;
    int m_currentIndex = 0;
    int m_nextIndex = 0;
};

struct ClientState
{
    bool authenticated = false;
    std::string password;
    std::string pendingSalt;
    uint32_t nextSequence = 1;
    std::unordered_map<uint32_t, std::string> pendingRequests;
    std::queue<std::vector<uint8_t>> sendQueue;
};

using CommandHandler = std::function<std::vector<std::string>(const std::vector<std::string>& args, ClientState& state)>;

enum class GameVersion
{
    GW1,
    GW2,
    GW3
};

template<typename TcpSocketT, typename SocketManagerT>
class RconServer
{
public:
    RconServer(const std::string& password, int port = 4711, GameVersion gameVersion = GameVersion::GW1)
        : m_password(password)
        , m_port(port)
        , m_gameVersion(gameVersion)
        , m_running(false)
        , m_banManager("bans.json")
        , m_mapRotationManager("maplist.json")
        , m_globalSequence(1)
    {}
    
    void setGameVersion(GameVersion version) { m_gameVersion = version; }
    GameVersion getGameVersion() const { return m_gameVersion; }

    Actions::ActionGame getActionGame() const
    {
        switch (m_gameVersion)
        {
        case GameVersion::GW2: return Actions::ActionGame::GW2;
        case GameVersion::GW3: return Actions::ActionGame::BFN;
        case GameVersion::GW1:
        default: return Actions::ActionGame::GW1;
        }
    }

    void register_command(const std::string& name, CommandHandler handler, const std::string& help = "")
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        m_commands[name] = { handler, help };
    }
    
    void registerPlayer(const PlayerInfo& player)
    {
        std::lock_guard<std::mutex> lock(m_playerMutex);
        m_players[player.name] = player;
        
        broadcastEvent("player.onJoin", { player.name, std::to_string(player.teamId), std::to_string(player.playerId) });
    }
    
    void unregisterPlayer(const std::string& name)
    {
        std::lock_guard<std::mutex> lock(m_playerMutex);
        m_players.erase(name);
        
        broadcastEvent("player.onLeave", { name });
    }
    
    void updatePlayer(const PlayerInfo& player)
    {
        std::lock_guard<std::mutex> lock(m_playerMutex);
        auto it = m_players.find(player.name);
        if (it != m_players.end())
            it->second = player;
    }
    
    void broadcastChat(const std::string& speaker, const std::string& message, int teamId = -1)
    {
        std::vector<std::string> args = { speaker, message };
        if (teamId >= 0) args.push_back(std::to_string(teamId));
        broadcastEvent("player.onChat", args);
    }
    
    std::vector<PlayerInfo> getPlayers() const
    {
        std::lock_guard<std::mutex> lock(m_playerMutex);
        std::vector<PlayerInfo> result;
        result.reserve(m_players.size());
        for (const auto& [name, info] : m_players)
            result.push_back(info);
        return result;
    }
    
    BanManager& getBanManager() { return m_banManager; }
    const BanManager& getBanManager() const { return m_banManager; }

    MapRotationManager& getMapRotationManager() { return m_mapRotationManager; }
    const MapRotationManager& getMapRotationManager() const { return m_mapRotationManager; }
    
    bool start(SocketManagerT* socketManager)
    {
        if (m_running) return true;

        m_socketManager = socketManager;
        m_listener = m_socketManager->ListenTcp(("0.0.0.0:" + std::to_string(m_port)).c_str(), false);
        
        if (!m_listener)
        {
            GG_LOG(GG::LogLevel::Error, "RCON: Failed to start server on port %d", m_port);
            return false;
        }

        m_running = true;
        registerDefaultCommands();
        GG_LOG(GG::LogLevel::Info, "RCON: Frostbite server started on port %d", m_port);
        return true;
    }
    
    void stop()
    {
        if (!m_running) return;

        m_running = false;
        if (m_listener)
        {
            m_listener->Close();
            m_listener = nullptr;
        }
        
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        for (auto& [socket, state] : m_clients)
        {
            socket->Close();
        }
        m_clients.clear();
        
        GG_LOG(GG::LogLevel::Info, "RCON: Server stopped");
    }
    
    void pulse()
    {
        if (!m_running || !m_listener) return;

        TcpSocketT* client = m_socketManager->AcceptTcp(m_listener);
        if (client)
        {
            GG_LOG(GG::LogLevel::Info, "RCON: New client connected");
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            m_clients[client] = ClientState{};
        }

        std::vector<TcpSocketT*> clientsToRemove;
        {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            for (auto& [socket, state] : m_clients)
            {
                // NOTE: Do not call ReceivePulse() here. It reads the same bytes
                // as ReceiveFrom() into a newline-delimited text buffer, consuming
                // the binary Frostbite packets before they can be decoded below.
                std::vector<uint8_t> buffer(4096);
                int received = socket->ReceiveFrom(buffer.data(), static_cast<int>(buffer.size()));
                if (received > 0)
                {
                    buffer.resize(received);
                    processReceivedData(socket, state, buffer);
                }
                
                while (!state.sendQueue.empty())
                {
                    auto& packet = state.sendQueue.front();
                    socket->Send(packet.data(), static_cast<int>(packet.size()));
                    state.sendQueue.pop();
                }

                // Accepted sockets always have Port() == 0 because Accept() does not
                // set the client port, so the old check dropped every client on the
                // first pulse. Use the actual connection state instead.
                auto* impl = static_cast<fb::detail::TCPSocketImpl<TcpSocketT, SocketManagerT>*>(socket);
                if (!impl->IsConnected())
                {
                    clientsToRemove.push_back(socket);
                }
            }

            for (auto* socket : clientsToRemove)
            {
                auto it = m_clients.find(socket);
                if (it != m_clients.end())
                {
                    m_clients.erase(it);
                    GG_LOG(GG::LogLevel::Info, "RCON: Client disconnected");
                }
            }
        }
    }

private:
    struct Command
    {
        CommandHandler handler;
        std::string help;
    };
    
    std::string m_password;
    int m_port;
    GameVersion m_gameVersion;
    bool m_running;
    SocketManagerT* m_socketManager = nullptr;
    TcpSocketT* m_listener = nullptr;
    std::unordered_map<TcpSocketT*, ClientState> m_clients;
    std::unordered_map<std::string, Command> m_commands;
    std::unordered_map<std::string, PlayerInfo> m_players;
    BanManager m_banManager;
    MapRotationManager m_mapRotationManager;
    // Command handlers call broadcastEvent()/broadcastChat() and pulse() holds this
    // lock while dispatching, so the lock must allow re-entry from the same thread.
    mutable std::recursive_mutex m_mutex;
    mutable std::mutex m_playerMutex;
    uint32_t m_globalSequence;

    void registerDefaultCommands()
    {
        register_command("login.plainText", [this](const std::vector<std::string>& args, ClientState& state) -> std::vector<std::string> {
            if (args.empty()) return {"login.plainText", "failed", "missing password"};
            
            if (args[0] == m_password)
            {
                state.authenticated = true;
                state.password = args[0];
                GG_LOG(GG::LogLevel::Info, "RCON: Client authenticated (plain text)");
                return {"login.plainText", "ok"};
            }
            else
            {
                GG_LOG(GG::LogLevel::Warning, "RCON: Failed plain text auth attempt");
                return {"login.plainText", "failed", "invalid password"};
            }
        }, "Authenticate with plain text password");
        
        register_command("login.hashed", [this](const std::vector<std::string>& args, ClientState& state) -> std::vector<std::string> {
            // Frostbite handshake: the first request carries no arguments and
            // asks the server for a salt; the client then sends MD5(salt || password).
            static const std::string saltHex = "0123456789abcdef0123456789abcdef";
            if (args.empty())
            {
                state.pendingSalt = saltHex;
                return {"login.hashed", saltHex};
            }

            // PRoCon sends only the hash in its second request; the salt comes
            // from the reply to the first request. Accept salt+hash as well for
            // clients that follow that variant of the handshake.
            const std::string& providedSalt = args.size() >= 2 ? args[0] : state.pendingSalt;
            const std::string& providedHash = args.size() >= 2 ? args[1] : args[0];
            if (providedSalt.empty()) return {"login.hashed", "failed", "missing salt"};

            std::string salt;
            for (size_t i = 0; i + 1 < providedSalt.size(); i += 2)
            {
                salt.push_back(static_cast<char>(std::stoul(providedSalt.substr(i, 2), nullptr, 16)));
            }

            std::string computedHash = md5Hash(salt + m_password);
            if (computedHash == providedHash)
            {
                state.authenticated = true;
                state.password = m_password;
                GG_LOG(GG::LogLevel::Info, "RCON: Client authenticated (hashed)");
                return {"login.hashed", "ok"};
            }
            else
            {
                GG_LOG(GG::LogLevel::Warning, "RCON: Failed hashed auth attempt");
                return {"login.hashed", "failed", "invalid password"};
            }
        }, "Authenticate with MD5 hashed password");
        
        register_command("logout", [this](const std::vector<std::string>&, ClientState& state) -> std::vector<std::string> {
            state.authenticated = false;
            return {"logout", "ok"};
        }, "Logout");
        
        register_command("procon.login.username", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            // Tell PRoCon this is a direct game connection, not a PRoCon layer,
            // so it continues with the normal Frostbite hashed login.
            return {"procon.login.username", "UnknownCommand"};
        }, "Not a PRoCon layer connection");

        register_command("version", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            std::string gameType = "GW1";
            switch (static_cast<int>(m_gameVersion))
            {
                case static_cast<int>(GameVersion::GW1): gameType = "GW1"; break;
                case static_cast<int>(GameVersion::GW2): gameType = "GW2"; break;
                case static_cast<int>(GameVersion::GW3): gameType = "BFN"; break;
            }
            return {"version", gameType, "1.0", "Frostbite"};
        }, "Get server version");
        
        register_command("help", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            std::vector<std::string> result = {"help"};
            std::lock_guard<std::recursive_mutex> lock(this->m_mutex);
            for (const auto& [name, cmd] : this->m_commands)
            {
                result.push_back(name);
            }
            return result;
        }, "List commands");

        register_command("admin.help", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            std::vector<std::string> result = {"admin.help"};
            std::lock_guard<std::recursive_mutex> lock(this->m_mutex);
            for (const auto& [name, cmd] : this->m_commands)
            {
                result.push_back(name);
            }
            return result;
        }, "List commands (PRoCon alias)");
        
        register_command("serverInfo", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            auto players = this->getPlayers();
            return {"serverInfo", "GardenGate Server", std::to_string(players.size()), "64", "Unknown", "0", "0"};
        }, "Get server info");
        
        register_command("admin.listPlayers", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            auto players = this->getPlayers();
            std::vector<std::string> result = {"admin.listPlayers"};
            
            for (const auto& p : players)
            {
                result.push_back(p.name);
                result.push_back(std::to_string(p.teamId));
                result.push_back(std::to_string(p.squad.empty() ? 0 : std::stoi(p.squad)));
                result.push_back(std::to_string(p.kills));
                result.push_back(std::to_string(p.deaths));
                result.push_back(std::to_string(p.score));
                result.push_back("0"); // ping
            }
            return result;
        }, "List players");
        
        register_command("admin.kickPlayer", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.empty()) return {"admin.kickPlayer", "failed", "missing player name"};
            
            std::string playerName = args[0];
            std::string reason = args.size() > 1 ? args[1] : "Kicked by admin";
            
            // Find and kick player (requires game hook)
            auto players = this->getPlayers();
            bool found = false;
            for (const auto& p : players)
            {
                if (p.name == playerName) { found = true; break; }
            }
            
            if (found)
            {
                Actions::EngineAction action;
                action.game = this->getActionGame();
                action.type = Actions::ActionType::Kick;
                action.playerName = playerName;
                action.reason = reason;
                Actions::enqueue(std::move(action));

                this->broadcastEvent("player.onKicked", { playerName, reason, "admin" });
                return {"admin.kickPlayer", "ok"};
            }
            return {"admin.kickPlayer", "failed", "player not found"};
        }, "Kick a player");
        
        register_command("admin.say", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.size() < 2) return {"admin.say", "failed", "usage: admin.say <message> [all|team|squad|player] [target]"};
            
            std::string message = args[0];
            std::string scope = args.size() > 1 ? args[1] : "all";
            std::string target = args.size() > 2 ? args[2] : "";

            Actions::EngineAction action;
            action.game = this->getActionGame();
            action.type = Actions::ActionType::Say;
            action.message = message;
            action.scope = scope;
            action.target = target;
            Actions::enqueue(std::move(action));

            // Keep the RCON chat event for PRoCon's chat log; the engine action
            // additionally shows the message to connected game clients.
            if (scope == "all")
            {
                this->broadcastChat("[SERVER]", message);
            }

            return {"admin.say", "ok"};
        }, "Send admin message");
        
        register_command("banList.add", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.size() < 2) return {"banList.add", "failed", "usage: banList.add <idType> <id> <perm|rounds|seconds> [length] [reason]"};

            // Frostbite: banList.add <idType> <id> <banType> [length] [reason]
            // Legacy GardenGate: banList.add <name> <reason> [machineId]
            std::string name, machineId, reason;
            const bool standard = args.size() >= 3 &&
                (args[2] == "perm" || args[2] == "rounds" || args[2] == "seconds" ||
                 args[2] == "round" || args[2] == "temporary");

            if (standard)
            {
                const std::string& idType = args[0];
                const std::string& id = args[1];
                if (idType == "name" || idType == "persona") name = id;
                else machineId = id; // ip / guid

                size_t reasonStart = (args[2] == "rounds" || args[2] == "round" ||
                                      args[2] == "seconds" || args[2] == "temporary") ? 4 : 3;
                for (size_t i = reasonStart; i < args.size(); ++i)
                {
                    if (i > reasonStart) reason += " ";
                    reason += args[i];
                }
            }
            else
            {
                name = args[0];
                reason = args[1];
                machineId = args.size() > 2 ? args[2] : "";
            }

            this->getBanManager().addBan(name, machineId, reason);

            // Also kick if online
            if (!name.empty())
            {
                auto players = this->getPlayers();
                for (const auto& p : players)
                {
                    if (p.name == name)
                    {
                        Actions::EngineAction action;
                        action.game = this->getActionGame();
                        action.type = Actions::ActionType::Ban;
                        action.playerName = name;
                        action.reason = reason.empty() ? "Banned by admin" : reason;
                        Actions::enqueue(std::move(action));

                        this->broadcastEvent("player.onKicked", { name, reason + " (banned)", "admin" });
                        break;
                    }
                }
            }

            return {"banList.add", "ok"};
        }, "Ban a player");
        
        register_command("banList.remove", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.empty()) return {"banList.remove", "failed", "missing ban id"};

            // Frostbite: banList.remove <idType> <id>; legacy: <name>
            const std::string& id = args.size() >= 2 ? args[1] : args[0];
            this->getBanManager().removeBanById(id);
            return {"banList.remove", "ok"};
        }, "Remove a ban");

        register_command("banList.clear", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            this->getBanManager().clearBans();
            return {"banList.clear", "ok"};
        }, "Clear the ban list");
        
        register_command("banList.list", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            size_t start = 0;
            if (!args.empty())
            {
                try { start = static_cast<size_t>(std::stoul(args[0])); }
                catch (...) { start = 0; }
            }

            const auto& bans = this->getBanManager().getBans();
            std::vector<std::string> result = {"banList.list"};

            // PRoCon pages in blocks of 100 until an empty reply arrives. Only
            // send the requested page, otherwise it loops forever once a ban exists.
            for (size_t i = start; i < bans.size() && i < start + 100; ++i)
            {
                const auto& ban = bans[i];
                result.push_back(std::to_string(i));
                result.push_back(ban.names.empty() ? "" : ban.names.front());
                result.push_back(ban.machineId);
                result.push_back(ban.reason);
            }
            return result;
        }, "List bans");
        
        register_command("banList.save", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            // BanManager auto-saves
            return {"banList.save", "ok"};
        }, "Save ban list");
        
        // PRoCon parses mapList.list as groups of five words:
        //   index, mapFileName, gameMode, rounds, totalRounds
        register_command("mapList.list", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            std::vector<std::string> result = {"mapList.list"};
            const auto entries = this->getMapRotationManager().getEntries();

            // Keep replies below the 4096-byte packet limit used by decode_packet().
            size_t start = 0;
            if (entries.size() > 80) start = entries.size() - 80;
            for (size_t i = start; i < entries.size(); ++i)
            {
                const auto& entry = entries[i];
                result.push_back(std::to_string(i));
                result.push_back(entry.fileName);
                result.push_back(entry.gameMode.empty() ? "default" : entry.gameMode);
                result.push_back(std::to_string(entry.rounds));
                result.push_back(std::to_string(entry.rounds)); // totalRounds
            }
            return result;
        }, "List map rotation");

        // Frostbite: mapList.append <mapFileName> <rounds>
        // PRoCon's GardenGate client sends <mapFileName> <gameMode> <rounds> so
        // the StartPoint survives the round trip; accept both shapes.
        auto appendMap = [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.empty()) return {"mapList.append", "failed", "missing map file name"};

            std::string fileName = args[0];
            std::string gameMode;
            int rounds = 1;

            if (args.size() >= 3)
            {
                gameMode = args[1];
                try { rounds = std::stoi(args[2]); } catch (...) { rounds = 1; }
            }
            else if (args.size() >= 2)
            {
                try { rounds = std::stoi(args[1]); } catch (...) { rounds = 1; }
            }

            this->getMapRotationManager().append(fileName, gameMode, rounds);
            return {"mapList.append", "ok"};
        };
        register_command("mapList.append", appendMap, "Append a map to the rotation");
        register_command("mapList.add", appendMap, "Append a map to the rotation");

        register_command("mapList.insert", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.size() < 2) return {"mapList.insert", "failed", "usage: mapList.insert <index> <mapFileName> [gameMode] <rounds>"};

            size_t index = 0;
            try { index = static_cast<size_t>(std::stoul(args[0])); } catch (...) { index = 0; }

            std::string fileName = args[1];
            std::string gameMode;
            int rounds = 1;
            if (args.size() >= 4)
            {
                gameMode = args[2];
                try { rounds = std::stoi(args[3]); } catch (...) { rounds = 1; }
            }
            else if (args.size() >= 3)
            {
                try { rounds = std::stoi(args[2]); } catch (...) { rounds = 1; }
            }

            if (!this->getMapRotationManager().insert(index, fileName, gameMode, rounds))
                return {"mapList.insert", "failed", "index out of range"};
            return {"mapList.insert", "ok"};
        }, "Insert a map into the rotation");

        register_command("mapList.remove", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.empty()) return {"mapList.remove", "failed", "missing index"};
            size_t index = 0;
            try { index = static_cast<size_t>(std::stoul(args[0])); } catch (...) { return {"mapList.remove", "failed", "invalid index"}; }
            if (!this->getMapRotationManager().removeAt(index))
                return {"mapList.remove", "failed", "index out of range"};
            return {"mapList.remove", "ok"};
        }, "Remove a map from the rotation");

        register_command("mapList.clear", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            this->getMapRotationManager().clear();
            return {"mapList.clear", "ok"};
        }, "Clear the map rotation");

        register_command("mapList.save", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            this->getMapRotationManager().save();
            return {"mapList.save", "ok"};
        }, "Save the map rotation");

        register_command("mapList.load", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            this->getMapRotationManager().load();
            return {"mapList.load", "ok"};
        }, "Reload the map rotation from disk");

        register_command("mapList.nextLevelIndex", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            if (args.empty()) return {"mapList.nextLevelIndex", "failed", "missing index"};
            int index = 0;
            try { index = std::stoi(args[0]); } catch (...) { index = 0; }
            this->getMapRotationManager().setNextIndex(index);
            return {"mapList.nextLevelIndex", "ok"};
        }, "Set the next map index");

        register_command("mapList.getMapIndices", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            // No "ok" marker: queueResponse preserves trailing fields when the
            // second word is data rather than a status word. PRoCon reads
            // Words[1]=current index and Words[2]=next index.
            const auto& mgr = this->getMapRotationManager();
            return {"mapList.getMapIndices", std::to_string(mgr.getCurrentIndex()), std::to_string(mgr.getNextIndex())};
        }, "Get current and next map indices");
        

        register_command("eventsEnabled", [this](const std::vector<std::string>& args, ClientState&) -> std::vector<std::string> {
            // Events are always enabled in our implementation
            return {"eventsEnabled", "true"};
        }, "Enable/disable events");
        
        auto runNextRound = [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            auto selection = this->getMapRotationManager().consumeNext();
            if (selection.found)
            {
                Actions::EngineAction action;
                action.game = this->getActionGame();
                action.type = Actions::ActionType::LoadLevel;
                action.mapFileName = selection.entry.fileName;
                action.gameMode = selection.entry.gameMode;
                action.index = static_cast<int>(selection.index);
                Actions::enqueue(std::move(action));
            }
            return {"admin.runNextRound", "ok"};
        };
        register_command("admin.runNextRound", runNextRound, "Run next round");

        register_command("admin.restartRound", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            Actions::EngineAction action;
            action.game = this->getActionGame();
            action.type = Actions::ActionType::RestartLevel;
            Actions::enqueue(std::move(action));
            return {"admin.restartRound", "ok"};
        }, "Restart current round");

        // The UI uses this as an alias for "run the next map".
        register_command("admin.endRound", runNextRound, "End current round");
        
        register_command("admin.shutDown", [this](const std::vector<std::string>&, ClientState&) -> std::vector<std::string> {
            return {"admin.shutDown", "ok"};
        }, "Shutdown server");
    }
    
    static std::string md5Hash(const std::string& input)
    {
        // Frostbite clients (including PRoCon) send the hash as uppercase hex.
        return GG::MD5::HashHex(input, true);
    }
    
    uint32_t nextSequence()
    {
        return m_globalSequence++;
    }
    
    void queueResponse(TcpSocketT* socket, ClientState& state, uint32_t requestSeq, const std::vector<std::string>& responseWords)
    {
        // Command handlers return [ command, "ok" | "failed", ...fields... ].
        // Frostbite/PRoCon expects [ "OK", ...fields... ] for success and a
        // recognised error word for failures. Translate here so every handler
        // follows the same wire contract.
        std::vector<std::string> words;
        if (responseWords.size() >= 2 && responseWords[1] == "ok")
        {
            words = { "OK" };
        }
        else if (responseWords.size() >= 2 && responseWords[1] == "failed")
        {
            const bool authCommand = responseWords[0] == "login.plainText" ||
                                     responseWords[0] == "login.hashed";
            words = { authCommand ? "InvalidPassword" : "InvalidArguments" };
        }
        else if (responseWords.size() >= 2 && responseWords[1] == "UnknownCommand")
        {
            words = { "UnknownCommand" };
        }
        else if (!responseWords.empty())
        {
            words.assign(responseWords.begin() + 1, responseWords.end());
            words.insert(words.begin(), "OK");
        }

        // Frostbite replies carry IS_RESPONSE but not FROM_SERVER. PRoCon only
        // matches a reply to a pending request when OriginatedFromServer is false.
        auto packet = encode_packet(requestSeq, false, true, words);
        state.sendQueue.push(std::move(packet));
    }
    
    void broadcastEvent(const std::string& eventName, const std::vector<std::string>& args)
    {
        std::vector<std::string> words = { eventName };
        words.insert(words.end(), args.begin(), args.end());
        
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        for (auto& [socket, state] : m_clients)
        {
            if (state.authenticated)
            {
                uint32_t seq = nextSequence();
                auto packet = encode_packet(seq, true, false, words);
                state.sendQueue.push(std::move(packet));
            }
        }
    }
    
    void processReceivedData(TcpSocketT* socket, ClientState& state, const std::vector<uint8_t>& data)
    {
        static std::unordered_map<TcpSocketT*, std::vector<uint8_t>> buffers;
        
        auto& buffer = buffers[socket];
        buffer.insert(buffer.end(), data.begin(), data.end());
        
        while (buffer.size() >= 12)
        {
            uint32_t packetSize = *reinterpret_cast<const uint32_t*>(buffer.data() + 4);
            
            if (packetSize < 12 || packetSize > buffer.size())
                break;
            
            FrostbitePacket packet;
            if (!decode_packet(buffer.data(), packetSize, packet))
            {
                GG_LOG(GG::LogLevel::Warning, "RCON: Failed to decode packet");
                buffer.erase(buffer.begin(), buffer.begin() + 1);
                continue;
            }
            
            handlePacket(socket, state, packet);
            
            buffer.erase(buffer.begin(), buffer.begin() + packetSize);
        }
        
        if (buffer.empty())
            buffers.erase(socket);
    }
    
    void handlePacket(TcpSocketT* socket, ClientState& state, const FrostbitePacket& packet)
    {
        if (packet.words.empty()) return;
        
        std::string cmd = packet.command();
        auto args = packet.args();
        uint32_t seq = packet.sequence();
        
        GG_LOG(GG::LogLevel::Debug, "RCON: Received command: %s (seq=%u, fromServer=%d, isResponse=%d)", 
               cmd.c_str(), seq, packet.isFromServer(), packet.isResponse());
        
        // serverInfo/version/help are public in the Frostbite protocol; PRoCon
        // queries serverInfo during discovery, before it logs in.
        if (cmd != "login.plainText" && cmd != "login.hashed" && cmd != "version" &&
            cmd != "help" && cmd != "serverInfo" && cmd != "procon.login.username")
        {
            if (!state.authenticated)
            {
                queueResponse(socket, state, seq, {cmd, "failed", "not authenticated"});
                return;
            }
        }
        
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        auto it = m_commands.find(cmd);
        if (it != m_commands.end())
        {
            try
            {
                auto response = it->second.handler(args, state);
                queueResponse(socket, state, seq, response);
            }
            catch (const std::exception& e)
            {
                queueResponse(socket, state, seq, {cmd, "error", e.what()});
            }
        }
        else
        {
            queueResponse(socket, state, seq, {cmd, "failed", "unknown command"});
        }
    }
};

template<typename TcpSocketT, typename SocketManagerT>
inline std::unique_ptr<RconServer<TcpSocketT, SocketManagerT>> g_rconServer = nullptr;

template<typename TcpSocketT, typename SocketManagerT>
inline void InitializeRcon(fb::ISocketManager* socketManager, const std::string& password = "gardengate", int port = 4711, GameVersion gameVersion = GameVersion::GW1)
{
    if (g_rconServer<TcpSocketT, SocketManagerT>)
        return;

    g_rconServer<TcpSocketT, SocketManagerT> = std::make_unique<RconServer<TcpSocketT, SocketManagerT>>(password, port, gameVersion);
    g_rconServer<TcpSocketT, SocketManagerT>->start(static_cast<SocketManagerT*>(socketManager));
}

template<typename TcpSocketT, typename SocketManagerT>
inline void ShutdownRcon()
{
    if (g_rconServer<TcpSocketT, SocketManagerT>)
    {
        g_rconServer<TcpSocketT, SocketManagerT>->stop();
        g_rconServer<TcpSocketT, SocketManagerT>.reset();
    }
}

template<typename TcpSocketT, typename SocketManagerT>
inline void PulseRcon()
{
    if (g_rconServer<TcpSocketT, SocketManagerT>)
    {
        g_rconServer<TcpSocketT, SocketManagerT>->pulse();
    }
}

template<typename TcpSocketT, typename SocketManagerT>
inline RconServer<TcpSocketT, SocketManagerT>* GetRconServer()
{
    return g_rconServer<TcpSocketT, SocketManagerT>.get();
}

} // namespace RCON
} // namespace GG