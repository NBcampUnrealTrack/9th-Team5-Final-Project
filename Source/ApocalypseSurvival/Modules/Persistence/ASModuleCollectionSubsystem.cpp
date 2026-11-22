#include "Modules/Persistence/ASModuleCollectionSubsystem.h"

#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "GameFramework/PlayerController.h"
#include "Core/Persistence/ASPlayerProfileStorage.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleSaveGame.h"

namespace
{
TArray<FASModuleInstanceData> BuildLoadout(const TArray<FASModuleInstanceData>& Owned, const TArray<FGuid>& Equipped)
{
	TArray<FASModuleInstanceData> Result;
	Result.SetNum(Equipped.Num());
	for (int32 Slot = 0; Slot < Equipped.Num(); ++Slot)
	{
		if (!Equipped[Slot].IsValid()) continue;
		if (const FASModuleInstanceData* Found = Owned.FindByPredicate([&Equipped, Slot](const FASModuleInstanceData& Entry)
			{ return Entry.InstanceId == Equipped[Slot]; })) Result[Slot] = *Found;
	}
	return Result;
}

FASModuleInstanceData ResolveSavedStats(FASModuleInstanceData Instance)
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	Instance.ModuleId = Settings->ResolveModuleId(Instance.ModuleId);
	for (FASModuleOptionRoll& Roll : Instance.Options)
	{
		EASModuleStat Stat;
		FString Error;
		if (Settings->ResolveOptionStat(Roll, Stat, Error)) Roll.Stat = Stat;
	}
	return Instance;
}
}

void UASModuleCollectionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FString Error;
	if (!LoadProfile(Error)) UE_LOG(LogTemp, Warning, TEXT("[Modules] %s"), *Error);
}

UASModuleCollectionSubsystem* UASModuleCollectionSubsystem::Get(const APlayerController* PlayerController)
{
	const ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UASModuleCollectionSubsystem>() : nullptr;
}

FString UASModuleCollectionSubsystem::GetSaveSlotName() const
{
	return FString::Printf(TEXT("%s_%d"), *GetDefault<UASModuleSettings>()->SaveSlotPrefix, GetLocalPlayer()->GetControllerId());
}

TArray<FASModuleInstanceData> UASModuleCollectionSubsystem::GetEquippedModules() const
{
	return BuildLoadout(OwnedModules, EquippedModuleInstanceIds);
}

TArray<FASModuleInstanceData> UASModuleCollectionSubsystem::GetOwnedModules() const
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	return OwnedModules.FilterByPredicate([Settings](const FASModuleInstanceData& Entry)
		{ return !Settings->IsModuleRetired(Entry.ModuleId); });
}

bool UASModuleCollectionSubsystem::OwnsModuleInstance(FGuid InstanceId) const
{
	return InstanceId.IsValid() && OwnedModules.ContainsByPredicate([InstanceId](const FASModuleInstanceData& Entry) { return Entry.InstanceId == InstanceId; });
}

bool UASModuleCollectionSubsystem::IsModuleUnlocked(FName ModuleId) const
{
	const FName Canonical = GetDefault<UASModuleSettings>()->ResolveModuleId(ModuleId);
	return !Canonical.IsNone() && UnlockedModuleIds.Contains(Canonical);
}

bool UASModuleCollectionSubsystem::LoadProfile(FString& OutError)
{
	OutError.Reset();
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	TArray<FName> LoadedUnlocked;
	TArray<FASModuleInstanceData> LoadedOwned;
	TArray<FGuid> LoadedEquipped;
	FASQuestSaveData LoadedQuests;
	LoadedEquipped.SetNum(Settings->GetSlotCount());
	const FString SaveSlotName = GetSaveSlotName();
	UASModuleSaveGame* Save = nullptr;
	if (!ASPlayerProfileStorage::Load(SaveSlotName, Save, OutError))
	{
		bProfileLoaded = false;
		return false;
	}
	if (Save)
	{
		if (Save->DataVersion == UASModuleSaveGame::CurrentVersion)
		{
			LoadedQuests = Save->QuestProgress;
		}
		for (FName Id : Save->UnlockedModuleIds)
		{
			const FName Canonical = Settings->ResolveModuleId(Id);
			if (!Canonical.IsNone()) LoadedUnlocked.AddUnique(Canonical);
		}
		TSet<FGuid> SeenInstances;
		for (const FASModuleInstanceData& Entry : Save->OwnedModules)
		{
			if (!Entry.InstanceId.IsValid() || Entry.ModuleId.IsNone() || SeenInstances.Contains(Entry.InstanceId)) continue;
			SeenInstances.Add(Entry.InstanceId);
			// Normalize retired type IDs and fill older option stats; preserve instance GUIDs and rolled values.
			LoadedOwned.Add(ResolveSavedStats(Entry));
		}
		for (int32 Slot = 0; Slot < FMath::Min(Save->EquippedModuleInstanceIds.Num(), LoadedEquipped.Num()); ++Slot)
		{
			const FGuid Id = Save->EquippedModuleInstanceIds[Slot];
			if (!Id.IsValid()) continue;
			const FASModuleInstanceData* Instance = LoadedOwned.FindByPredicate([Id](const FASModuleInstanceData& Entry) { return Entry.InstanceId == Id; });
			if (!Instance || !LoadedUnlocked.Contains(Instance->ModuleId)) continue;
			TArray<FGuid> Candidate = LoadedEquipped;
			Candidate[Slot] = Id;
			FString Error;
			if (Settings->ResolveInstanceLoadout(BuildLoadout(LoadedOwned, Candidate), Error)) LoadedEquipped[Slot] = Id;
			else UE_LOG(LogTemp, Warning, TEXT("[Modules] Could not restore module %s in slot %d: %s"),
				*Instance->ModuleId.ToString(), Slot, *Error);
		}
	}
	UnlockedModuleIds = MoveTemp(LoadedUnlocked);
	OwnedModules = MoveTemp(LoadedOwned);
	EquippedModuleInstanceIds = MoveTemp(LoadedEquipped);
	QuestProgress = MoveTemp(LoadedQuests);
	bProfileLoaded = true;
	OnCollectionChanged.Broadcast();
	return true;
}

bool UASModuleCollectionSubsystem::CommitProfile(const TArray<FName>& NewUnlocked, const TArray<FASModuleInstanceData>& NewOwned, const TArray<FGuid>& NewEquipped, FString& OutError)
{
	return CommitPlayerProfile(NewUnlocked, NewOwned, NewEquipped, QuestProgress, OutError);
}

bool UASModuleCollectionSubsystem::SaveQuestProgress(const FASQuestSaveData& Progress, FString& OutError)
{
	return CommitPlayerProfile(UnlockedModuleIds, OwnedModules, EquippedModuleInstanceIds, Progress, OutError);
}

bool UASModuleCollectionSubsystem::CommitPlayerProfile(const TArray<FName>& NewUnlocked,
	const TArray<FASModuleInstanceData>& NewOwned, const TArray<FGuid>& NewEquipped,
	const FASQuestSaveData& NewQuests, FString& OutError)
{
	OutError.Reset();
	if (!bProfileLoaded) { OutError = TEXT("Load a valid module profile before modifying progression."); return false; }
	if (!NewQuests.Validate(OutError)) return false;
	const bool bModulesChanged = UnlockedModuleIds != NewUnlocked || OwnedModules != NewOwned || EquippedModuleInstanceIds != NewEquipped;
	if (!bModulesChanged && QuestProgress.IsEquivalentTo(NewQuests)) return true;
	UASModuleSaveGame* Save = NewObject<UASModuleSaveGame>();
	if (!Save) { OutError = TEXT("Could not create module save data."); return false; }
	Save->OptionBalanceVersion = GetDefault<UASModuleSettings>()->OptionBalanceVersion;
	Save->UnlockedModuleIds = NewUnlocked;
	Save->OwnedModules = NewOwned;
	Save->EquippedModuleInstanceIds = NewEquipped;
	Save->QuestProgress = NewQuests;
	if (!ASPlayerProfileStorage::Save(GetSaveSlotName(), Save, OutError)) return false;
	UnlockedModuleIds = NewUnlocked;
	OwnedModules = NewOwned;
	EquippedModuleInstanceIds = NewEquipped;
	QuestProgress = NewQuests;
	if (bModulesChanged) OnCollectionChanged.Broadcast();
	return true;
}

bool UASModuleCollectionSubsystem::UnlockModule(FName ModuleId, FString& OutError)
{
	OutError.Reset();
	if (!bProfileLoaded) { OutError = TEXT("The module profile is not loaded."); return false; }
	if (!GetDefault<UASModuleSettings>()->FindModule(ModuleId, OutError)) return false;
	ModuleId = GetDefault<UASModuleSettings>()->ResolveModuleId(ModuleId);
	if (IsModuleUnlocked(ModuleId)) return true;
	TArray<FName> NewUnlocked = UnlockedModuleIds;
	NewUnlocked.Add(ModuleId);
	return CommitProfile(NewUnlocked, OwnedModules, EquippedModuleInstanceIds, OutError);
}

bool UASModuleCollectionSubsystem::GrantModuleInstance(const FASModuleInstanceData& Instance, FString& OutError)
{
	return GrantModuleInstances({Instance}, OutError);
}

bool UASModuleCollectionSubsystem::GrantModuleInstances(const TArray<FASModuleInstanceData>& Instances, FString& OutError)
{
	OutError.Reset();
	if (!bProfileLoaded) { OutError = TEXT("The module profile is not loaded."); return false; }
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	TArray<FASModuleInstanceData> NewOwned = OwnedModules;
	TArray<FName> NewUnlocked = UnlockedModuleIds;
	for (const auto& Instance : Instances)
	{
		if (Instance.IsEmpty()) { OutError = TEXT("An empty module cannot be granted."); return false; }
		const FASModuleInstanceData Reward = ResolveSavedStats(Instance);
		if (!Settings->ResolveInstanceLoadout({Reward}, OutError)) return false;
		if (const auto* Existing = NewOwned.FindByPredicate([&Reward](const auto& Entry) { return Entry.InstanceId == Reward.InstanceId; }))
		{
			if (ResolveSavedStats(*Existing) == Reward) continue;
			OutError = TEXT("A different module reward already uses this instance ID."); return false;
		}
		NewOwned.Add(Reward);
		NewUnlocked.AddUnique(Reward.ModuleId);
	}
	return CommitProfile(NewUnlocked, NewOwned, EquippedModuleInstanceIds, OutError);
}

bool UASModuleCollectionSubsystem::ValidateEquipModule(int32 SlotIndex, FGuid InstanceId, FString& OutError) const
{
	OutError.Reset();
	const AASLobbyGameState* Lobby = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	if (!Lobby || Lobby->LobbyPhase != EASLobbyPhase::Waiting || Lobby->bGameStarting)
	{
		OutError = TEXT("모듈은 게임 시작 전 로비에서만 변경할 수 있습니다.");
		return false;
	}
	if (!bProfileLoaded) { OutError = TEXT("The module profile is not loaded."); return false; }
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	if (SlotIndex < 0 || SlotIndex >= Settings->GetSlotCount()) { OutError = TEXT("Invalid module slot."); return false; }
	if (InstanceId.IsValid() && !OwnsModuleInstance(InstanceId)) { OutError = TEXT("Only owned module instances can be equipped."); return false; }
	TArray<FGuid> NewEquipped = EquippedModuleInstanceIds;
	NewEquipped.SetNum(Settings->GetSlotCount());
	NewEquipped[SlotIndex] = InstanceId;
	if (!Settings->ResolveInstanceLoadout(BuildLoadout(OwnedModules, NewEquipped), OutError)) return false;
	return true;
}

bool UASModuleCollectionSubsystem::EquipModule(int32 SlotIndex, FGuid InstanceId, FString& OutError)
{
	if (!ValidateEquipModule(SlotIndex, InstanceId, OutError)) return false;
	TArray<FGuid> NewEquipped = EquippedModuleInstanceIds;
	NewEquipped.SetNum(GetDefault<UASModuleSettings>()->GetSlotCount());
	NewEquipped[SlotIndex] = InstanceId;
	return CommitProfile(UnlockedModuleIds, OwnedModules, NewEquipped, OutError);
}

bool UASModuleCollectionSubsystem::ReconcileEquippedModules(const TArray<FASModuleInstanceData>& Confirmed, FString& OutError)
{
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	if (!Settings->ResolveInstanceLoadout(Confirmed, OutError)) return false;
	TArray<FGuid> Ids;
	Ids.SetNum(Settings->GetSlotCount());
	for (int32 Slot = 0; Slot < Confirmed.Num(); ++Slot)
	{
		if (Confirmed[Slot].IsEmpty()) continue;
		if (!OwnsModuleInstance(Confirmed[Slot].InstanceId))
		{
			OutError = TEXT("서버의 장착 모듈을 개인 소유 목록에서 찾지 못했습니다.");
			return false;
		}
		Ids[Slot] = Confirmed[Slot].InstanceId;
	}
	return CommitProfile(UnlockedModuleIds, OwnedModules, Ids, OutError);
}
