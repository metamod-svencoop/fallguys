#include <extdll.h>
#include <meta_api.h>

#include "brush_push.h"
#include "fallguys.h"
#include "semiclip.h"
#include "unstuck.h"

#include <iostream>

// Metamod globals used by engine_api.cpp.
static meta_globals_t s_metaGlobals{};
meta_globals_t*       gpMetaGlobals   = &s_metaGlobals;
mutil_funcs_t*        gpMetaUtilFuncs = nullptr;
plugin_info_t         Plugin_info{};

template <typename TEntity>
struct SemiClipObject
{
    TEntity semiClip;
    TEntity pmSemiClip;

    bool IsSemiClipToEntity(TEntity target) const { return semiClip == target; }
    bool IsPMSemiClipToEntity(TEntity target) const { return pmSemiClip == target; }
};

static bool TestSemiClipPair()
{
    using Object = SemiClipObject<int>;
    const Object  regular{2, 0};
    const Object  movement{0, 2};
    const Object  unrelated{3, 3};
    const Object* missing = nullptr;
    for (auto mode : {SemiClipMode::SemiClipOnly, SemiClipMode::IncludePMSemiClip})
    {
        const bool allowPM = mode == SemiClipMode::IncludePMSemiClip;
        if (!IsSemiClipPair(&regular, 1, missing, 2, mode) ||
            !IsSemiClipPair(missing, 2, &regular, 1, mode) ||
            !IsSemiClipPair(&unrelated, 2, &regular, 1, mode) ||
            allowPM != IsSemiClipPair(&movement, 1, missing, 2, mode) ||
            allowPM != IsSemiClipPair(missing, 2, &movement, 1, mode) ||
            IsSemiClipPair(missing, 2, &unrelated, 1, mode) ||
            IsSemiClipPair(missing, 1, missing, 2, mode))
            return false;
    }
    return true;
}

static bool TestChainPush()
{
    using Object = SemiClipObject<edict_t*>;
    edict_t           first{}, second{}, third{};
    const Object*     missing = nullptr;
    const Object      movement{nullptr, &second};
    const Object      regular{&first, nullptr};
    PushEntityContext ordinary{&first};
    if (ordinary.TryQueue(&second, missing, missing) || ordinary.count != 0)
        return false;

    PushEntityContext push{&first, true};
    if (push.TryQueue(&second, &movement, missing) || push.TryQueue(&second, missing, &regular) || push.count != 0)
        return false;

    push.entity = &second;
    if (push.TryQueue(&first, missing, &movement) || push.TryQueue(&first, &regular, missing) || push.count != 0)
        return false;

    // A different contact on the same push can still propagate, once.
    return push.TryQueue(&third, &regular, missing) && !push.TryQueue(&third, &regular, missing) &&
        push.count == 1 && push.pending[0] == &third;
}

struct BrushPushEntities
{
    edict_t train{}, door{}, rider{}, jumper{}, monster{};

    BrushPushEntities()
    {
        rider.v.flags   = FL_CLIENT | FL_ONGROUND;
        jumper.v.flags  = FL_CLIENT | FL_ONGROUND;
        monster.v.flags = FL_MONSTER;
    }

    bool RidersPassThrough() const { return g_brushPushContext.AppliesPMSemiClip(&rider, &jumper); }
};

static bool TestBrushPushPlayerPairs()
{
    BrushPushEntities entities;
    if (entities.RidersPassThrough())
        return false;

    {
        const ScopedBrushPush push(&entities.train);
        if (!entities.RidersPassThrough())
            return false;

        // Position checks also run just after a rider jumps.
        entities.jumper.v.flags &= ~FL_ONGROUND;
        if (!entities.RidersPassThrough())
            return false;

        entities.jumper.v.flags = FL_FAKECLIENT;
        if (!g_brushPushContext.AppliesPMSemiClip(&entities.jumper, &entities.rider))
            return false;
    }
    return !entities.RidersPassThrough() && !g_PusherEntity;
}

static bool TestBrushPushOtherContacts()
{
    BrushPushEntities     entities;
    const ScopedBrushPush push(&entities.train);
    return !g_brushPushContext.AppliesPMSemiClip(&entities.train, &entities.rider) &&
        !g_brushPushContext.AppliesPMSemiClip(&entities.rider, &entities.door) &&
        !g_brushPushContext.AppliesPMSemiClip(&entities.monster, &entities.rider) &&
        !g_brushPushContext.AppliesPMSemiClip(&entities.rider, &entities.rider) &&
        !g_brushPushContext.AppliesPMSemiClip(&entities.rider, nullptr);
}

static bool TestBrushPushNesting()
{
    BrushPushEntities     entities;
    const ScopedBrushPush push(&entities.train);

    // A touch callback can trace a shot, run another brush move and then resume the shot.
    g_brushPushContext.BeginGameTrace();
    g_brushPushContext.BeginGameTrace();
    g_brushPushContext.EndGameTrace();
    if (entities.RidersPassThrough())
        return false;

    {
        const ScopedBrushPush nested(&entities.door);
        if (!entities.RidersPassThrough() || g_PusherEntity != &entities.door)
            return false;
    }
    if (entities.RidersPassThrough() || g_PusherEntity != &entities.train)
        return false;

    g_brushPushContext.EndGameTrace();
    return entities.RidersPassThrough();
}

static bool TestBrushPushFrameAbort()
{
    struct FrameAbort
    {};
    BrushPushEntities entities;

    try
    {
        const ScopedBrushPush push(&entities.train);
        try
        {
            const ScopedBrushPush nested(&entities.door);
            g_brushPushContext.BeginGameTrace();
            throw FrameAbort{}; // The aborted trace has no matching Post hook.
        }
        catch (const FrameAbort&)
        {
            if (!entities.RidersPassThrough() || g_PusherEntity != &entities.train)
                return false;
        }
        g_brushPushContext.BeginGameTrace();
        throw FrameAbort{};
    }
    catch (const FrameAbort&)
    {
        if (g_brushPushContext.IsActive() || g_PusherEntity)
            return false;
    }

    const ScopedBrushPush push(&entities.train);
    return entities.RidersPassThrough();
}

template <typename TResult, typename... TArgs>
static bool SuspendsBrushPushRule(TResult (*pre)(TArgs...), TResult (*post)(TArgs...))
{
    if (!pre || !post)
        return false;

    BrushPushEntities     entities;
    const ScopedBrushPush push(&entities.train);
    pre(TArgs{}...);
    if (entities.RidersPassThrough() || gpMetaGlobals->mres != MRES_IGNORED)
        return false;
    post(TArgs{}...);
    return entities.RidersPassThrough() && gpMetaGlobals->mres == MRES_IGNORED;
}

static bool TestGameTraceHooks()
{
    enginefuncs_t pre{}, post{};
    int           version = ENGINE_INTERFACE_VERSION;
    return GetEngineFunctions(&pre, &version) && GetEngineFunctions_Post(&post, &version) &&
        SuspendsBrushPushRule(pre.pfnTraceLine, post.pfnTraceLine) &&
        SuspendsBrushPushRule(pre.pfnTraceToss, post.pfnTraceToss) &&
        SuspendsBrushPushRule(pre.pfnTraceMonsterHull, post.pfnTraceMonsterHull) &&
        SuspendsBrushPushRule(pre.pfnTraceHull, post.pfnTraceHull) &&
        SuspendsBrushPushRule(pre.pfnTraceSphere, post.pfnTraceSphere) &&
        SuspendsBrushPushRule(pre.pfnGetAimVector, post.pfnGetAimVector);
}

static bool TestUnstuck()
{
    UnstuckContext context;
    edict_t        player{}, bot{}, door{};
    player.v.flags         = FL_CLIENT;
    bot.v.flags            = FL_FAKECLIENT;
    const float standing[] = {16, 16, 72};
    const float crouched[] = {16, 16, 36};
    const float other[]    = {0, 0, 0};
    auto        filtered   = [&] {
        return context.AppliesPMSemiClip(&bot, &player);
    };

    for (const char* command : {"unstuck", "STUCK", "UnStick"})
    {
        context.BeginCommand(&player, command);
        if (filtered())
            return false;
        context.BeginTrace(&player, 0, 1, standing);
        if (!filtered() || context.AppliesPMSemiClip(&door, &player) ||
            context.AppliesPMSemiClip(&player, &bot))
            return false;

        context.BeginTrace(&player, 0, 1, other);
        if (filtered())
            return false;
        context.EndTrace();
        context.BeginCommand(&player, "say");
        if (filtered())
            return false;
        context.EndCommand();
        context.BeginCommand(&bot, "stuck");
        context.BeginTrace(&bot, 0, 1, standing);
        if (filtered() || !context.AppliesPMSemiClip(&player, &bot))
            return false;
        context.EndTrace();
        context.EndCommand();
        if (!filtered())
            return false;
        context.EndTrace();
        if (filtered())
            return false;
        context.EndCommand();
    }

    for (const char* command : {"say", "unstuck_test", "unstuck "})
    {
        context.BeginCommand(&player, command);
        context.BeginTrace(&player, 0, 1, standing);
        if (filtered())
            return false;
        context.EndTrace();
        context.EndCommand();
    }

    player.v.flags |= FL_DUCKING;
    context.BeginCommand(&player, "unstuck");
    auto checkTrace = [&](edict_t* skip, int flags, int hull, const float* end) {
        context.BeginTrace(skip, flags, hull, end);
        const bool result = filtered();
        context.EndTrace();
        return result;
    };
    if (checkTrace(&bot, 0, 3, crouched) || checkTrace(&player, 1, 3, crouched) ||
        checkTrace(&player, 0, 1, crouched) || checkTrace(&player, 0, 3, other) ||
        !checkTrace(&player, 0, 3, crouched))
        return false;

    context.BeginTrace(&player, 0, 3, crouched);
    ++player.serialnumber;
    if (filtered())
        return false;
    context.EndTrace();
    context.EndCommand();

    // An aborted frame can skip both Post hooks.
    context.BeginCommand(&player, "unstuck");
    context.BeginTrace(&player, 0, 3, crouched);
    context.Reset();
    if (filtered() || checkTrace(&player, 0, 3, crouched))
        return false;
    context.EndTrace();
    context.EndCommand();
    return !checkTrace(&player, 0, 3, crouched);
}

int main()
{
    struct TestCase
    {
        bool (*run)();
        const char* failure;
    };
    const TestCase tests[] = {
        {TestSemiClipPair, "SemiClip pair filtering failed for a missing object or collision mode."},
        {TestChainPush, "Unexpected propagation of a chain push."},
        {TestBrushPushPlayerPairs, "Unexpected player collision during a brush push."},
        {TestBrushPushOtherContacts, "A brush push filtered a contact that is not between two players."},
        {TestBrushPushNesting, "Unexpected collision rule across nested traces and brush pushes."},
        {TestBrushPushFrameAbort, "An aborted frame did not restore the brush push state."},
        {TestGameTraceHooks, "A game DLL trace hook did not suspend and resume the brush push rule."},
        {TestUnstuck, "Unexpected collision mode during unstuck command or hull trace."},
    };

    for (const TestCase& test : tests)
    {
        if (!test.run())
        {
            std::cerr << test.failure << "\n";
            return 1;
        }
    }

    std::cout << "SemiClip checks passed.\n";
    return 0;
}
