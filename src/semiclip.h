#pragma once

#include <extdll.h>

enum class SemiClipMode
{
    SemiClipOnly,
    IncludePMSemiClip
};

inline bool IsPlayerEntity(const edict_t* ent)
{
    return ent && !ent->free && (ent->v.flags & (FL_CLIENT | FL_FAKECLIENT));
}

template <typename TObject, typename TEntity>
bool IsSemiClipPair(const TObject* first, TEntity firstEntity, const TObject* second, TEntity secondEntity, SemiClipMode mode)
{
    const auto ignores = [mode](const TObject* object, TEntity target) {
        return object && (object->IsSemiClipToEntity(target) || (mode == SemiClipMode::IncludePMSemiClip && object->IsPMSemiClipToEntity(target)));
    };

    return ignores(first, secondEntity) || ignores(second, firstEntity);
}
