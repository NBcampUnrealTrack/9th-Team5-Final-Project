#include "Core/Persistence/ASPlayerProfileStorage.h"

#include "Kismet/GameplayStatics.h"
#include "Modules/ASModuleOptionValues.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleSaveGame.h"
#if PLATFORM_WINDOWS
#include "Misc/Paths.h"
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
bool PersistBalanceUpgrade(const FString& SlotName, UASModuleSaveGame* Save, FString& OutError)
{
#if PLATFORM_WINDOWS
	// The desktop save backend writes directly to its slot. Stage on the same volume before replacing it.
	const FString StagedSlot = SlotName + TEXT("_BalanceUpgrade_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (ASPlayerProfileStorage::Save(StagedSlot, Save, OutError))
	{
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SaveGames"));
		FString Target = Directory / (SlotName + TEXT(".sav"));
		FString Staged = Directory / (StagedSlot + TEXT(".sav"));
		FPaths::MakePlatformFilename(Target);
		FPaths::MakePlatformFilename(Staged);
		if (MoveFileExW(*Staged, *Target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
		OutError = TEXT("Could not replace the original profile with the upgraded module options.");
	}
	UGameplayStatics::DeleteGameInSlot(StagedSlot, 0);
	return false;
#else
	return ASPlayerProfileStorage::Save(SlotName, Save, OutError);
#endif
}
}

bool ASPlayerProfileStorage::Load(const FString& SlotName, UASModuleSaveGame*& OutSave, FString& OutError)
{
	OutError.Reset();
	OutSave = nullptr;
	if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0)) return true;
	UASModuleSaveGame* Save = Cast<UASModuleSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!Save || (Save->DataVersion != UASModuleSaveGame::LegacyModuleVersion && Save->DataVersion != UASModuleSaveGame::CurrentVersion))
	{
		OutError = TEXT("Profile save is unreadable or has an unsupported version. Existing data was preserved.");
		return false;
	}
	if (Save->DataVersion == UASModuleSaveGame::CurrentVersion && !Save->QuestProgress.Validate(OutError)) return false;

	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	const int32 BalanceVersion = Settings->OptionBalanceVersion;
	if (BalanceVersion < 1 || Save->OptionBalanceVersion < 0 || Save->OptionBalanceVersion > BalanceVersion)
	{
		OutError = TEXT("The module option balance version is unsupported.");
		return false;
	}
	if (Save->OptionBalanceVersion < BalanceVersion)
	{
		for (FASModuleInstanceData& Module : Save->OwnedModules)
		{
			for (FASModuleOptionRoll& Roll : Module.Options)
			{
				if (!ASModuleOptionValues::RebalanceSavedRoll(Roll, *Settings, OutError))
				{
					OutError = FString::Printf(TEXT("Could not upgrade options for module %s: %s"), *Module.ModuleId.ToString(), *OutError);
					return false;
				}
			}
		}
		if (Save->DataVersion == UASModuleSaveGame::LegacyModuleVersion) Save->QuestProgress = FASQuestSaveData();
		Save->DataVersion = UASModuleSaveGame::CurrentVersion;
		Save->OptionBalanceVersion = BalanceVersion;
		if (!PersistBalanceUpgrade(SlotName, Save, OutError)) return false;
	}
	OutSave = Save;
	return true;
}

bool ASPlayerProfileStorage::Save(const FString& SlotName, UASModuleSaveGame* Data, FString& OutError)
{
	OutError.Reset();
	if (!Data || Data->DataVersion != UASModuleSaveGame::CurrentVersion || !Data->QuestProgress.Validate(OutError))
	{
		if (OutError.IsEmpty()) OutError = TEXT("Cannot save an invalid personal profile.");
		return false;
	}
	const int32 BalanceVersion = GetDefault<UASModuleSettings>()->OptionBalanceVersion;
	if (BalanceVersion < 1 || Data->OptionBalanceVersion != BalanceVersion)
	{
		OutError = TEXT("Cannot save a profile without the current option balance version.");
		return false;
	}
	if (!UGameplayStatics::SaveGameToSlot(Data, SlotName, 0))
	{
		OutError = TEXT("Could not save personal progression. No in-memory changes were committed.");
		return false;
	}
	return true;
}
