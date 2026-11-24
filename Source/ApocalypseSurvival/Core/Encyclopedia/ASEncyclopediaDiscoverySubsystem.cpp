#include "Core/Encyclopedia/ASEncyclopediaDiscoverySubsystem.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

UASEncyclopediaSaveGame* UASEncyclopediaSaveGame::LoadLegacy(const TArray<uint8>& Data)
{
	if (Data.Num() < 2 * sizeof(int32)) return nullptr;
	FMemoryReader Reader = UGameplayStatics::StripSaveGameHeader(Data);
	if (Reader.IsError() || Reader.AtEnd()) return nullptr;

	// The class path is the last field in Unreal's save header. Check the old type before importing its payload.
	TArray<uint8> LegacyClass;
	FMemoryWriter Writer(LegacyClass, true);
	FString LegacyClassPath(TEXT("/Script/ApocalypseSurvival.ASCodexSaveGame"));
	Writer << LegacyClassPath;
	const int64 ClassOffset = Reader.Tell() - LegacyClass.Num();
	if (ClassOffset < 0 || FMemory::Memcmp(Data.GetData() + ClassOffset, LegacyClass.GetData(), LegacyClass.Num()) != 0)
		return nullptr;

	auto* Save = NewObject<UASEncyclopediaSaveGame>();
	FObjectAndNameAsStringProxyArchive Archive(Reader, true);
	Save->Serialize(Archive);
	return Archive.IsError() || Reader.IsError() ? nullptr : Save;
}

void UASEncyclopediaDiscoverySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const int32 ControllerId = GetLocalPlayer()->GetControllerId();
	SaveSlotName = FString::Printf(TEXT("Encyclopedia_%d"), ControllerId);
	const bool bHasCurrentSave = UGameplayStatics::DoesSaveGameExist(SaveSlotName, 0);
	const FString SourceSlot = bHasCurrentSave ? SaveSlotName : FString::Printf(TEXT("Codex_%d"), ControllerId);
	if (!bHasCurrentSave && !UGameplayStatics::DoesSaveGameExist(SourceSlot, 0)) return;

	const UASEncyclopediaSaveGame* Save = nullptr;
	if (bHasCurrentSave)
	{
		Save = Cast<UASEncyclopediaSaveGame>(UGameplayStatics::LoadGameFromSlot(SourceSlot, 0));
	}
	else
	{
		TArray<uint8> Data;
		if (UGameplayStatics::LoadDataFromSlot(Data, SourceSlot, 0))
			Save = UASEncyclopediaSaveGame::LoadLegacy(Data);
	}
	bCanSave = Save != nullptr;
	if (!Save)
	{
		UE_LOG(LogTemp, Warning, TEXT("Could not load encyclopedia discoveries from %s."), *SourceSlot);
		return;
	}
	EncounteredMonsters = Save->EncounteredMonsters;
	bSaveDirty = !bHasCurrentSave;
	SaveEncounters();
}

void UASEncyclopediaDiscoverySubsystem::Deinitialize()
{
	SaveEncounters();
	Super::Deinitialize();
}

void UASEncyclopediaDiscoverySubsystem::UpdateEncounters(const APawn& Pawn, float DeltaSeconds)
{
	TimeUntilScan -= DeltaSeconds;
	TimeUntilSave -= DeltaSeconds;
	if (TimeUntilScan > 0.0f) return;
	TimeUntilScan = 0.5f;

	constexpr float EncounterRadius = 2000.0f;
	const FVector Origin = Pawn.GetActorLocation();
	const UWorld* World = Pawn.GetWorld();
	const int32 PreviousCount = EncounteredMonsters.Num();
	auto Record = [this](const UDataAsset& Definition)
	{
		EncounteredMonsters.Add(FSoftObjectPath(&Definition));
	};

	for (TActorIterator<AASMonsterCharacter> It(World); It; ++It)
	{
		const AASMonsterCharacter& Monster = **It;
		const UASMonsterDefinition* Definition = Monster.GetMonsterDefinition();
		if (Definition && !Monster.IsDead() && !Monster.IsHidden()
			&& FVector::DistSquared(Origin, Monster.GetActorLocation()) <= FMath::Square(EncounterRadius)
			&& UASVisionFunctionLibrary::IsActorVisibleToLocalTeam(&Monster))
		{
			Record(*Definition);
		}
	}
	if (const auto* Mass = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>())
	{
		Mass->ForEachVisibleMonsterTypeInRange(Origin, EncounterRadius, Record);
	}

	if (EncounteredMonsters.Num() != PreviousCount)
	{
		bSaveDirty = true;
		OnDiscoveriesChanged.Broadcast();
	}
	if (TimeUntilSave <= 0.0f) SaveEncounters();
}

void UASEncyclopediaDiscoverySubsystem::SaveEncounters()
{
	if (!bSaveDirty || !bCanSave) return;
	TimeUntilSave = 5.0f;
	UASEncyclopediaSaveGame* Save = NewObject<UASEncyclopediaSaveGame>();
	Save->EncounteredMonsters = EncounteredMonsters;
	bSaveDirty = !UGameplayStatics::SaveGameToSlot(Save, SaveSlotName, 0);
	if (bSaveDirty) UE_LOG(LogTemp, Warning, TEXT("Could not save encyclopedia discoveries to %s."), *SaveSlotName);
}
