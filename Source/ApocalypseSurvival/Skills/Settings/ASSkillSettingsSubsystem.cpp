#include "Skills/Settings/ASSkillSettingsSubsystem.h"

#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Skills/Preload/ASSkillPreloadRequest.h"
#include "Skills/Settings/ASSkillSettingsSaveGame.h"

namespace ASSkillSettingsPrivate
{
	const FString SlotName = TEXT("SkillSettings");
	constexpr int32 UserIndex = 0;
}

void UASSkillSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	//저장된 값이 있으면 불러옴. 없으면 기본값(걸어가서 시전)
	if (UGameplayStatics::DoesSaveGameExist(ASSkillSettingsPrivate::SlotName, ASSkillSettingsPrivate::UserIndex))
	{
		if (const UASSkillSettingsSaveGame* SaveGame = Cast<UASSkillSettingsSaveGame>(
			UGameplayStatics::LoadGameFromSlot(ASSkillSettingsPrivate::SlotName, ASSkillSettingsPrivate::UserIndex)))
		{
			bWalkToCastWhenOutOfRange = SaveGame->bWalkToCastWhenOutOfRange;

			if (SaveGame->CastMode <= static_cast<uint8>(EASSkillCastMode::NormalCast))
			{
				CastMode = static_cast<EASSkillCastMode>(SaveGame->CastMode);
			}
		}
	}

	//스킬 프리로드: 로딩 레벨에 들어가서 OnLoadingStarted가 오면 시작 (메인메뉴 -> 로비 첫 로딩에서 처리)
	//메인메뉴에서 바로 시작하면 로딩 맵 이동이 스킬 에셋 로드 뒤로 밀려서 까만 화면이 생김
	SkillPreload = MakeShared<FASSkillPreloadRequest>();
	if (UASLoadingFlowSubsystem* LoadingFlow = GetLoadingFlow())
	{
		LoadingFlow->OnLoadingStarted.AddUniqueDynamic(this, &ThisClass::HandleLoadingStarted);
	}
}

void UASSkillSettingsSubsystem::Deinitialize()
{
	if (UASLoadingFlowSubsystem* LoadingFlow = GetLoadingFlow())
	{
		LoadingFlow->OnLoadingStarted.RemoveDynamic(this, &ThisClass::HandleLoadingStarted);
	}
	if (SkillPreload)
	{
		SkillPreload->Cancel();
		SkillPreload.Reset();
	}

	Super::Deinitialize();
}

void UASSkillSettingsSubsystem::HandleLoadingStarted()
{
	if (SkillPreload)
	{
		SkillPreload->Start(GetLoadingFlow(), this);
	}
}

UASLoadingFlowSubsystem* UASSkillSettingsSubsystem::GetLoadingFlow() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UGameInstance* GameInstance = LocalPlayer ? LocalPlayer->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
}

void UASSkillSettingsSubsystem::SetWalkToCastWhenOutOfRange(bool bEnabled)
{
	bWalkToCastWhenOutOfRange = bEnabled;
	SaveSettings();

	UE_LOG(LogTemp, Log, TEXT("[SkillSettings] 사거리 밖 시전: %s"), bEnabled ? TEXT("걸어가서 시전") : TEXT("사거리 끝에 시전"));
}

void UASSkillSettingsSubsystem::ToggleWalkToCastWhenOutOfRange()
{
	SetWalkToCastWhenOutOfRange(!bWalkToCastWhenOutOfRange);
}

void UASSkillSettingsSubsystem::SetCastMode(EASSkillCastMode NewCastMode)
{
	if (static_cast<uint8>(NewCastMode) > static_cast<uint8>(EASSkillCastMode::NormalCast)) return;
	CastMode = NewCastMode;
	SaveSettings();

	static const TCHAR* ModeNames[] = { TEXT("빠른 시전"), TEXT("범위 표시 후 빠른 시전"), TEXT("일반 시전") };
	UE_LOG(LogTemp, Log, TEXT("[SkillSettings] 시전 방식: %s"), ModeNames[static_cast<uint8>(CastMode)]);
}

void UASSkillSettingsSubsystem::CycleCastMode()
{
	const uint8 Next = (static_cast<uint8>(CastMode) + 1) % (static_cast<uint8>(EASSkillCastMode::NormalCast) + 1);
	SetCastMode(static_cast<EASSkillCastMode>(Next));
}

UASSkillSettingsSubsystem* UASSkillSettingsSubsystem::Get(const APlayerController* PlayerController)
{
	const ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UASSkillSettingsSubsystem>() : nullptr;
}

void UASSkillSettingsSubsystem::SaveSettings() const
{
	UASSkillSettingsSaveGame* SaveGame = Cast<UASSkillSettingsSaveGame>(
		UGameplayStatics::CreateSaveGameObject(UASSkillSettingsSaveGame::StaticClass()));
	if (!SaveGame)
	{
		return;
	}

	SaveGame->bWalkToCastWhenOutOfRange = bWalkToCastWhenOutOfRange;
	SaveGame->CastMode = static_cast<uint8>(CastMode);
	UGameplayStatics::SaveGameToSlot(SaveGame, ASSkillSettingsPrivate::SlotName, ASSkillSettingsPrivate::UserIndex);
}
