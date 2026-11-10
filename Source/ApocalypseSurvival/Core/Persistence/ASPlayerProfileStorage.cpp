#include "Core/Persistence/ASPlayerProfileStorage.h"

#include "Kismet/GameplayStatics.h"
#include "Modules/Persistence/ASModuleSaveGame.h"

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
	if (!UGameplayStatics::SaveGameToSlot(Data, SlotName, 0))
	{
		OutError = TEXT("Could not save personal progression. No in-memory changes were committed.");
		return false;
	}
	return true;
}
