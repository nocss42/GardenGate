#pragma once

#include <functional>
#include <mutex>
#include <queue>
#include <string>

namespace GG
{
namespace RCON
{
enum class GameVersion;
}

namespace Actions
{

// RCON handlers run on the socket thread. Engine calls must run on the game
// thread, so handlers only enqueue work here and the game hooks drain it.
enum class ActionGame
{
    GW1,
    GW2,
    BFN
};

enum class ActionType
{
    Kick,
    Ban,
    Say,
    LoadLevel,
    RestartLevel
};

struct EngineAction
{
    ActionGame game = ActionGame::GW1;
    ActionType type = ActionType::RestartLevel;
    std::string playerName;
    std::string reason;
    std::string message;
    std::string scope;
    std::string target;
    std::string mapFileName;
    std::string gameMode;
    int index = -1;
};

namespace detail
{
inline std::mutex& mutex()
{
    static std::mutex instance;
    return instance;
}

inline std::queue<EngineAction>& queue()
{
    static std::queue<EngineAction> instance;
    return instance;
}
} // namespace detail

inline void enqueue(EngineAction action)
{
    std::lock_guard<std::mutex> lock(detail::mutex());
    detail::queue().push(std::move(action));
}

// Swap the queue out under the lock; engine calls are then made without
// holding it, which avoids deadlocking if an engine callback emits RCON data.
inline void drainFor(ActionGame game, const std::function<void(const EngineAction&)>& execute)
{
    std::queue<EngineAction> pending;
    {
        std::lock_guard<std::mutex> lock(detail::mutex());
        pending.swap(detail::queue());
    }

    while (!pending.empty())
    {
        EngineAction action = std::move(pending.front());
        pending.pop();
        if (action.game == game)
            execute(action);
    }
}

} // namespace Actions
} // namespace GG
