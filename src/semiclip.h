#pragma once

enum class SemiClipMode
{
    Collision,
    PlayerMove
};

template <typename TObject, typename TEntity>
bool IsSemiClipPair(const TObject* first, TEntity firstEntity, const TObject* second, TEntity secondEntity, SemiClipMode mode)
{
    const auto ignores = [mode](const TObject* object, TEntity target) {
        return object && (object->IsSemiClipToEntity(target) || (mode == SemiClipMode::PlayerMove && object->IsPMSemiClipToEntity(target)));
    };

    return ignores(first, secondEntity) || ignores(second, firstEntity);
}
