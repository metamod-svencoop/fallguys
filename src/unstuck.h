#pragma once

#include <extdll.h>
#include <osdep.h>
#include <stack>

#include "semiclip.h"

class UnstuckContext
{
    struct State
    {
        edict_t* player  = nullptr;
        int      serial  = 0;
        bool     tracing = false;
    };

    // Metamod dispatches Pre and Post separately. Keep the guard alive until Post.
    struct Scope
    {
        State& current;
        State  previous;

        Scope(State& state, State next) : current(state), previous(state) { current = next; }
        Scope(const Scope&)            = delete;
        Scope& operator=(const Scope&) = delete;
        ~Scope() { current = previous; }
    };

    State             current;
    std::stack<Scope> scopes;

public:
    UnstuckContext()                                 = default;
    UnstuckContext(const UnstuckContext&)            = delete;
    UnstuckContext& operator=(const UnstuckContext&) = delete;

    void BeginCommand(edict_t* player, const char* command)
    {
        const bool unstuck = player && command &&
            (!strcasecmp(command, "stuck") || !strcasecmp(command, "unstuck") || !strcasecmp(command, "unstick"));
        if (unstuck || !scopes.empty())
            scopes.emplace(current, unstuck ? State{player, player->serialnumber, false} : State{});
    }

    void EndCommand()
    {
        if (!scopes.empty())
            scopes.pop();
    }

    void BeginTrace(edict_t* skip, int flags, int hull, const float* end)
    {
        if (!current.player)
            return;

        // Sven Co-op TracePlayerHullAt uses a fixed endpoint even for candidate positions.
        constexpr int   humanHull = 1, headHull = 3;
        constexpr float halfWidth = 16, standingHeight = 72, duckHeight = 36;
        const bool      ducking = skip == current.player && (skip->v.flags & FL_DUCKING) != 0;
        State           next    = current;
        next.tracing            = skip == current.player && !flags && hull == (ducking ? headHull : humanHull) &&
            end && end[0] == halfWidth && end[1] == halfWidth && end[2] == (ducking ? duckHeight : standingHeight);
        scopes.emplace(current, next);
    }

    void EndTrace()
    {
        if (current.player)
            scopes.pop();
    }

    void Reset()
    {
        while (!scopes.empty())
            scopes.pop();
    }

    SemiClipMode Mode(const edict_t* touched, const edict_t* other) const
    {
        if (current.tracing && current.player == other && !other->free && current.serial == other->serialnumber &&
            touched && !touched->free && touched != other && (touched->v.flags & (FL_CLIENT | FL_FAKECLIENT)))
            return SemiClipMode::PlayerMove;
        return SemiClipMode::Collision;
    }
};

inline UnstuckContext g_unstuckContext;
