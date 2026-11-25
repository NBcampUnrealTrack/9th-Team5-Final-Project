#include "Characters/Player/ASCharacterPreloadSubsystem.h"

#include "Characters/Player/ASCharacterPreloadSettings.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"

bool UASCharacterPreloadSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// 데디케이티드 서버는 외형을 그리지 않으니 미리 불러 둘 필요가 없다.
	return Super::ShouldCreateSubsystem(Outer) && !IsRunningDedicatedServer();
}

void UASCharacterPreloadSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 로스터는 캐릭터 정의와 BP 클래스뿐이라 가볍다. 무거운 외형은 Soft라 여기서 같이 로드되지 않는다.
	const UASCharacterPreloadSettings* Settings = GetDefault<UASCharacterPreloadSettings>();
	const UASCharacterRoster* Roster = Settings ? Settings->CharacterRoster.LoadSynchronous() : nullptr;
	if (!Roster)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CharacterPreload] Project Settings > Character Preload에 로스터가 지정되지 않았다."));
		bPreloadComplete = true;
		return;
	}

	TArray<FSoftObjectPath> Paths;
	for (const UASCharacterDefinition* Definition : Roster->Characters)
	{
		const AASPlayerCharacter* CharacterDefaults = (Definition && Definition->CharacterClass)
			? Definition->CharacterClass->GetDefaultObject<AASPlayerCharacter>()
			: nullptr;
		if (!CharacterDefaults)
		{
			continue;
		}
		if (!CharacterDefaults->GetVisualMeshAsset().IsNull())
		{
			Paths.AddUnique(CharacterDefaults->GetVisualMeshAsset().ToSoftObjectPath());
		}
		if (!CharacterDefaults->GetVisualAnimClass().IsNull())
		{
			Paths.AddUnique(CharacterDefaults->GetVisualAnimClass().ToSoftObjectPath());
		}
	}

	if (Paths.IsEmpty())
	{
		bPreloadComplete = true;
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[CharacterPreload] 캐릭터 외형 %d개 미리 불러오기 시작"), Paths.Num());
	PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Paths, FStreamableDelegate::CreateUObject(this, &ThisClass::OnPreloadFinished));
}

void UASCharacterPreloadSubsystem::Deinitialize()
{
	if (PreloadHandle.IsValid())
	{
		PreloadHandle->CancelHandle();
		PreloadHandle.Reset();
	}
	Super::Deinitialize();
}

void UASCharacterPreloadSubsystem::OnPreloadFinished()
{
	bPreloadComplete = true;
	UE_LOG(LogTemp, Log, TEXT("[CharacterPreload] 캐릭터 외형 미리 불러오기 완료"));
}