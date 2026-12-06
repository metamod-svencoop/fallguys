#pragma once

#include "ehandle.h"

template <typename T>
class ScopedEdictField
{
public:
    ScopedEdictField(edict_t& entity, T entvars_t::* field, const T& value, const unsigned int& mapGeneration) :
        m_entity(&entity),
        m_field(field),
        m_previousValue(entity.v.*field),
        m_mapGeneration(mapGeneration),
        m_generation(mapGeneration)
    {
        entity.v.*field = value;
    }

    ScopedEdictField(const ScopedEdictField&)            = delete;
    ScopedEdictField& operator=(const ScopedEdictField&) = delete;

    ~ScopedEdictField()
    {
        // Server deactivation can release the edict array before the stack unwinds.
        if (m_generation != m_mapGeneration)
            return;

        if (auto* entity = m_entity.Get(); entity && !entity->free)
            entity->v.*m_field = m_previousValue;
    }

private:
    EHANDLE m_entity;
    T entvars_t::*      m_field;
    T                   m_previousValue;
    const unsigned int& m_mapGeneration;
    unsigned int        m_generation;
};
