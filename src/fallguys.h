#pragma once

#include <iterator>
#include "semiclip.h"

//For Fall Guys Season 1 compatibility
extern bool         g_bIsFallGuysSeason1;
extern unsigned int g_mapGeneration;

//For Custom StepSound
extern bool g_bUseCustomStepSound;

//For SuperPusher Entities
void RegisterBrushSuperPusherCvar();

extern bool     g_bIsPushPhysics;
extern bool     g_bIsPushMove;
extern bool     g_bIsPushRotate;
extern edict_t* g_PusherEntity;
struct PushEntityContext
{
    edict_t* entity;
    bool     superPusher = false;
    edict_t* pending[512];
    int      count = 0;

    template <typename TObject>
    bool TryQueue(edict_t* other, const TObject* source, const TObject* target)
    {
        if (!superPusher || count >= (int)std::size(pending))
            return false;

        // A pusher can report a touch even when the pair passes through each other in PM_Move.
        if (IsSemiClipPair(source, entity, target, other, SemiClipMode::PlayerMove))
            return false;

        for (int i = 0; i < count; ++i)
        {
            if (pending[i] == other)
                return false;
        }

        pending[count++] = other;
        return true;
    }
};
extern PushEntityContext* g_pushEntityContext;

extern edict_t* g_CurrentSuperPusher;
extern vec3_t   g_CurrentSuperPusherPushingVector;

//For PlayerTouchImpact & PlayerTouchTrigger
extern bool g_bIsRunPlayerMove;
extern int  g_iRunPlayerMoveIndex;

//For GetViewEntity
extern edict_t* g_ClientViewEntity[33];

//For AngelScript Hook
extern void* g_PlayerPostThinkPostHook;
extern void* g_PlayerTouchTriggerHook;
extern void* g_PlayerTouchImpactHook;
extern void* g_PlayerTouchPlayerHook;
extern void* g_PlayerMovePlayStepSoundHook;
extern void* g_PlayerMovePlaySoundFXHook;

bool IsEntitySolidPlayer(int entindex, edict_t* ent);
bool IsEntitySolidPlayer(edict_t* ent);
bool IsEntitySolidPusher(edict_t* ent);
bool IsEntityPushee(edict_t* ent);

bool Legacy_IsEntitySuperPusher(edict_t* ent);
bool Legacy_IsEntitySuperPusherFlexible(edict_t* ent);
bool Legacy_IsEntitySuperRotator(edict_t* ent);

int      GetRunPlayerMovePlayerIndex();
edict_t* GetCurrentSuperPusher(Vector* out);
edict_t* GetClientViewEntity(int clientindex);
edict_t* GetClientViewEntity(edict_t* pClient);
bool     SetClientViewEntity(edict_t* pClient, edict_t* pViewEnt);

void EnableCustomStepSound(bool bEnabled);

void InstallServerHooks();
void UninstallServerHooks();
void InstallEngineHooks();
void UninstallEngineHooks();
void RegisterAngelScriptHooks();
void RegisterAngelScriptMethods(void);
