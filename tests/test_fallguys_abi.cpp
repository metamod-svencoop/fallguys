#include <extdll.h>
#include <com_model.h>
#include <pm_defs.h>
#include <GoldSrcExt/server_physics_ext.h>
#include <GoldSrcExt/svencoop/server/playermove_ext.h>

#include "brush_push.h"
#include "fallguys.h"
#include "scoped_edict_field.h"
#include "semiclip.h"
#include "unstuck.h"

#include <cstddef>
#include <iostream>
#include <memory>

using goldsrcext::GoldSrcTrace;

// Verify GoldSrcTrace matches HLSDK trace_t layout identically on 32-bit and 64-bit.
static_assert(sizeof(GoldSrcTrace) == sizeof(trace_t), "GoldSrcTrace size must match HLSDK trace_t");
static_assert(offsetof(GoldSrcTrace, allsolid) == offsetof(trace_t, allsolid), "GoldSrcTrace::allsolid mismatch");
static_assert(offsetof(GoldSrcTrace, startsolid) == offsetof(trace_t, startsolid), "GoldSrcTrace::startsolid mismatch");
static_assert(offsetof(GoldSrcTrace, inopen) == offsetof(trace_t, inopen), "GoldSrcTrace::inopen mismatch");
static_assert(offsetof(GoldSrcTrace, inwater) == offsetof(trace_t, inwater), "GoldSrcTrace::inwater mismatch");
static_assert(offsetof(GoldSrcTrace, fraction) == offsetof(trace_t, fraction), "GoldSrcTrace::fraction mismatch");
static_assert(offsetof(GoldSrcTrace, endpos) == offsetof(trace_t, endpos), "GoldSrcTrace::endpos mismatch");
static_assert(offsetof(GoldSrcTrace, planeNormal) == offsetof(trace_t, plane) + offsetof(plane_t, normal), "GoldSrcTrace::planeNormal mismatch");
static_assert(offsetof(GoldSrcTrace, planeDist) == offsetof(trace_t, plane) + offsetof(plane_t, dist), "GoldSrcTrace::planeDist mismatch");
static_assert(offsetof(GoldSrcTrace, ent) == offsetof(trace_t, ent), "GoldSrcTrace::ent mismatch");
static_assert(offsetof(GoldSrcTrace, hitgroup) == offsetof(trace_t, hitgroup), "GoldSrcTrace::hitgroup mismatch");

// Verify playermove_t and playermove_10152_t prefix layout alignment.
static_assert(offsetof(playermove_t, player_index) == offsetof(playermove_10152_t, player_index), "playermove player_index mismatch");
static_assert(offsetof(playermove_t, sztexturename) == offsetof(playermove_10152_t, sztexturename), "playermove sztexturename mismatch");
static_assert(offsetof(playermove_t, physents) == offsetof(playermove_10152_t, physents), "playermove physents mismatch");

// Verify color24 plain value type layout.
static_assert(sizeof(color24) == 3, "color24 must be 3 bytes");
static_assert(offsetof(color24, r) == 0 && offsetof(color24, g) == 1 && offsetof(color24, b) == 2, "color24 RGB offsets mismatch");

// Verify texture_t width/height offsets match HLND2T gl_model.h.
static_assert(offsetof(texture_t, width) == 16, "texture_t::width offset mismatch");
static_assert(offsetof(texture_t, height) == 20, "texture_t::height offset mismatch");

static bool TestScopedEdictField()
{
    struct FrameAbort
    {};
    edict_t entity{};
    entity.v.solid          = SOLID_BSP;
    unsigned int generation = 0;

    try
    {
        const ScopedEdictField outer(entity, &entvars_t::solid, SOLID_NOT, generation);
        try
        {
            const ScopedEdictField inner(entity, &entvars_t::solid, SOLID_TRIGGER, generation);
            throw FrameAbort{};
        }
        catch (const FrameAbort&)
        {
            if (entity.v.solid != SOLID_NOT)
                return false;
        }
        throw FrameAbort{};
    }
    catch (const FrameAbort&)
    {
        if (entity.v.solid != SOLID_BSP)
            return false;
    }

    {
        const ScopedEdictField oldEntity(entity, &entvars_t::solid, SOLID_NOT, generation);
        ++entity.serialnumber;
        entity.v.solid = SOLID_TRIGGER;
    }
    if (entity.v.solid != SOLID_TRIGGER)
        return false;

    {
        const ScopedEdictField oldMap(entity, &entvars_t::solid, SOLID_NOT, generation);
        ++generation;
        entity.v.solid = SOLID_BBOX;
    }
    if (entity.v.solid != SOLID_BBOX)
        return false;

    {
        auto                   releasedEntity = std::make_unique<edict_t>();
        const ScopedEdictField oldMap(*releasedEntity, &entvars_t::solid, SOLID_NOT, generation);
        ++generation;
        releasedEntity.reset();
    }
    return true;
}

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

static bool TestBrushPushSemiClip()
{
    using Object = SemiClipObject<edict_t*>;
    edict_t train{}, door{}, rider{}, jumper{}, monster{};
    rider.v.flags         = FL_CLIENT | FL_ONGROUND;
    rider.v.groundentity  = &train;
    jumper.v.flags        = FL_CLIENT | FL_ONGROUND;
    jumper.v.groundentity = &train;
    monster.v.flags       = FL_MONSTER;
    const Object riderClip{nullptr, &jumper};
    const Object jumperClip{nullptr, &rider};
    const Object regular{&jumper, nullptr};
    const Object unfiltered{};
    const auto   ignores = [&](const Object& first, const Object& second) {
        const bool includePMSemiClip = g_brushPushContext.AppliesPMSemiClip(&rider, &jumper);
        const auto mode              = includePMSemiClip ? SemiClipMode::IncludePMSemiClip : SemiClipMode::SemiClipOnly;
        return IsSemiClipPair(&first, &rider, &second, &jumper, mode);
    };

    if (ignores(riderClip, jumperClip))
        return false;

    {
        const ScopedBrushPush push(&train);
        // Position checks also run outside SV_PushEntity, including just after a rider jumps.
        if (!ignores(riderClip, jumperClip) || ignores(unfiltered, unfiltered))
            return false;
        jumper.v.flags &= ~FL_ONGROUND;
        if (!ignores(riderClip, jumperClip) || !ignores(riderClip, unfiltered) || !ignores(unfiltered, jumperClip))
            return false;
        jumper.v.flags = FL_FAKECLIENT;
        if (!g_brushPushContext.AppliesPMSemiClip(&jumper, &rider))
            return false;
        if (g_brushPushContext.AppliesPMSemiClip(&train, &rider) ||
            g_brushPushContext.AppliesPMSemiClip(&rider, &door) ||
            g_brushPushContext.AppliesPMSemiClip(&monster, &rider) ||
            g_brushPushContext.AppliesPMSemiClip(&rider, &rider) ||
            g_brushPushContext.AppliesPMSemiClip(&rider, nullptr))
            return false;

        // A touch callback can trace a shot, run another brush move and then resume the shot.
        g_brushPushContext.BeginGameTrace();
        g_brushPushContext.BeginGameTrace();
        g_brushPushContext.EndGameTrace();
        if (ignores(riderClip, jumperClip) || !ignores(regular, unfiltered))
            return false;
        struct FrameAbort
        {};
        try
        {
            const ScopedBrushPush nested(&door);
            if (!ignores(riderClip, jumperClip) || g_PusherEntity != &door)
                return false;
            g_brushPushContext.BeginGameTrace();
            throw FrameAbort{}; // The aborted trace has no matching Post hook.
        }
        catch (const FrameAbort&)
        {
            if (ignores(riderClip, jumperClip) || g_PusherEntity != &train)
                return false;
        }
        g_brushPushContext.EndGameTrace();
        if (!ignores(riderClip, jumperClip))
            return false;
    }
    return !ignores(riderClip, jumperClip) && !g_PusherEntity;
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
    if (!TestBrushPushSemiClip())
    {
        std::cerr << "Unexpected player collision during a brush push or nested trace.\n";
        return 1;
    }

    if (!TestChainPush())
    {
        std::cerr << "Unexpected propagation of a chain push.\n";
        return 1;
    }

    if (!TestUnstuck())
    {
        std::cerr << "Unexpected collision mode during unstuck command or hull trace.\n";
        return 1;
    }

    if (!TestSemiClipPair())
    {
        std::cerr << "SemiClip pair filtering failed for a missing object or collision mode.\n";
        return 1;
    }

    if (!TestScopedEdictField())
    {
        std::cerr << "ScopedEdictField failed to preserve entity state across unwinding or reuse.\n";
        return 1;
    }

    std::cout << "FallGuys ABI checks passed (sizeof(void*)=" << sizeof(void*)
              << ", sizeof(trace_t)=" << sizeof(trace_t)
              << ", sizeof(playermove_10152_t)=" << sizeof(playermove_10152_t)
              << ", sizeof(model_t)=" << sizeof(model_t) << ").\n";
    return 0;
}
