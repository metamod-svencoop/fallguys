#pragma once

#include "semiclip.h"

// SV_PushMove and SV_PushRotate also test positions outside SV_PushEntity.
class BrushPushContext
{
public:
    BrushPushContext() = default;
    explicit BrushPushContext(bool active) : m_active(active) {}

    bool IsActive() const { return m_active; }

    // Game DLL traces issued by Touch or Blocked must still hit players.
    void BeginGameTrace()
    {
        if (m_active)
            ++m_gameTraceDepth;
    }

    void EndGameTrace()
    {
        if (m_gameTraceDepth)
            --m_gameTraceDepth;
    }

    bool AppliesPMSemiClip(const edict_t* touched, const edict_t* other) const
    {
        return m_active && !m_gameTraceDepth && touched != other && IsPlayerEntity(touched) && IsPlayerEntity(other);
    }

private:
    bool         m_active         = false;
    unsigned int m_gameTraceDepth = 0;
};

inline BrushPushContext g_brushPushContext;
inline edict_t*         g_PusherEntity = nullptr;

// Starts a brush push and restores the outer one on exit or unwind.
class ScopedBrushPush
{
public:
    explicit ScopedBrushPush(edict_t* pusher) : m_previousContext(g_brushPushContext), m_previousPusher(g_PusherEntity)
    {
        g_brushPushContext = BrushPushContext(true);
        g_PusherEntity     = pusher;
    }

    ScopedBrushPush(const ScopedBrushPush&)            = delete;
    ScopedBrushPush& operator=(const ScopedBrushPush&) = delete;

    ~ScopedBrushPush()
    {
        g_brushPushContext = m_previousContext;
        g_PusherEntity     = m_previousPusher;
    }

private:
    BrushPushContext m_previousContext;
    edict_t*         m_previousPusher;
};
