#pragma once

#include <extdll.h>
#include <osdep.h>
#include <stack>

#include "semiclip.h"

class UnstuckContext
{
public:
    UnstuckContext()                                 = default;
    UnstuckContext(const UnstuckContext&)            = delete;
    UnstuckContext& operator=(const UnstuckContext&) = delete;

    void BeginCommand(edict_t* player, const char* command)
    {
        const bool unstuck = player && IsUnstuckCommand(command);
        if (unstuck || !m_scopes.empty())
            m_scopes.emplace(m_current, unstuck ? State{player, player->serialnumber, false} : State{});
    }

    void EndCommand()
    {
        if (!m_scopes.empty())
            m_scopes.pop();
    }

    void BeginTrace(edict_t* skip, int flags, int hull, const float* end)
    {
        if (!m_current.player)
            return;

        State next   = m_current;
        next.tracing = skip == m_current.player && IsUnstuckHullTrace(*skip, flags, hull, end);
        m_scopes.emplace(m_current, next);
    }

    void EndTrace()
    {
        if (m_current.player)
            m_scopes.pop();
    }

    void Reset()
    {
        while (!m_scopes.empty())
            m_scopes.pop();
    }

    bool AppliesPMSemiClip(const edict_t* touched, const edict_t* other) const
    {
        return m_current.tracing && m_current.player == other && !other->free && m_current.serial == other->serialnumber &&
            touched != other && IsPlayerEntity(touched);
    }

private:
    struct State
    {
        edict_t* player  = nullptr;
        int      serial  = 0;
        bool     tracing = false;
    };

    // Metamod dispatches Pre and Post separately. Keep the guard alive until Post.
    class Scope
    {
    public:
        Scope(State& state, State next) : m_state(state), m_previous(state) { m_state = next; }
        Scope(const Scope&)            = delete;
        Scope& operator=(const Scope&) = delete;
        ~Scope() { m_state = m_previous; }

    private:
        State& m_state;
        State  m_previous;
    };

    static bool IsUnstuckCommand(const char* command)
    {
        return command &&
            (!strcasecmp(command, "stuck") || !strcasecmp(command, "unstuck") || !strcasecmp(command, "unstick"));
    }

    // Sven Co-op TracePlayerHullAt uses a fixed endpoint even for candidate positions.
    static bool IsUnstuckHullTrace(const edict_t& player, int flags, int hull, const float* end)
    {
        constexpr int   kHumanHull      = 1;
        constexpr int   kHeadHull       = 3;
        constexpr float kHalfWidth      = 16;
        constexpr float kStandingHeight = 72;
        constexpr float kDuckHeight     = 36;

        const bool  ducking        = (player.v.flags & FL_DUCKING) != 0;
        const int   expectedHull   = ducking ? kHeadHull : kHumanHull;
        const float expectedHeight = ducking ? kDuckHeight : kStandingHeight;
        return !flags && hull == expectedHull && end && end[0] == kHalfWidth && end[1] == kHalfWidth && end[2] == expectedHeight;
    }

    State             m_current;
    std::stack<Scope> m_scopes;
};

inline UnstuckContext g_unstuckContext;
