#pragma once

#include "CoreMinimal.h"

class UASModuleSaveGame;

/** Disk boundary for the existing personal-profile format. Domain components own their runtime state. */
namespace ASPlayerProfileStorage
{
	APOCALYPSESURVIVAL_API bool Load(const FString& SlotName, UASModuleSaveGame*& OutSave, FString& OutError);
	APOCALYPSESURVIVAL_API bool Save(const FString& SlotName, UASModuleSaveGame* Data, FString& OutError);
}
