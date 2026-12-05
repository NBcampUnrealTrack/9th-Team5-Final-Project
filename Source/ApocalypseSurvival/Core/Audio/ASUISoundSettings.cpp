#include "Core/Audio/ASUISoundSettings.h"

#include "Sound/SoundBase.h"

namespace
{
	TSoftObjectPtr<USoundBase> HudSound(const TCHAR* Name)
	{
		return TSoftObjectPtr<USoundBase>(FSoftObjectPath(
			FString::Printf(TEXT("/Game/ApocalypseSurvival/Core/Audio/HUD/%s.%s"), Name, Name)));
	}
}

UASUISoundSettings::UASUISoundSettings()
{
	InventoryOpen.Sounds = { HudSound(TEXT("BackpackOpen")), HudSound(TEXT("BackpackOpen2")) };
	InventoryClose.Sounds = { HudSound(TEXT("Backpack_Close")) };
	CraftingOpen.Sounds = { HudSound(TEXT("MakingOpen")), HudSound(TEXT("MakingOpen2")) };
	CraftingClose.Sounds = { HudSound(TEXT("MakingClose")), HudSound(TEXT("MakingClose2")) };
	CraftingSuccess.Sounds = { HudSound(TEXT("Making_1")) };
}
