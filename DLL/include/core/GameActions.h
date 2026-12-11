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
