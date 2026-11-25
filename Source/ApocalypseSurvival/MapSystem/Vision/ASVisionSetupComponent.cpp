#include "MapSystem/Vision/ASVisionSetupComponent.h"

#include "ApocalypseSurvival.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"
#include "TimerManager.h"

UASVisionSetupComponent::UASVisionSetupComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
	FogOfWarManagerClass = AASFogOfWarManager::StaticClass();
}

void UASVisionSetupComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld(); World && GetOwner() && GetOwner()->HasAuthority())
	{
		if (World->GetBegunPlay())
		{
			SetupVision();
		}
		else
		{
			// 레벨에 배치된 안개 매니저가 BeginPlay에서 등록된 뒤에 조회한다.
			World->OnWorldBeginPlay.AddUObject(this, &UASVisionSetupComponent::SetupVision);
		}
	}
}

void UASVisionSetupComponent::SetupVision()
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !Owner->HasAuthority() || !World)
	{
		return;
	}

	if (!UASMapFunctionLibrary::LevelHasMapZones(this))
	{
		return;
	}

	// 시야 설정은 구역 매니저와 별도로 연결한다. 구역 액터가 없는 레벨에서는 위에서 이미 반환했다.
	const UASMapGameFlowComponent* MapFlow = Owner->FindComponentByClass<UASMapGameFlowComponent>();
	const UASMapDefinition* MapDefinition = MapFlow ? MapFlow->GetMapDefinition() : nullptr;
	UASVisionDefinition* VisionDefinition = MapDefinition ? MapDefinition->VisionDefinition.Get() : nullptr;
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	AASFogOfWarManager* FogManager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
	if (!FogManager && !VisionDefinition)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Vision disabled: the map definition has no VisionDefinition."));
		return;
	}
	if (!FogManager && FogOfWarManagerClass)
	{
		// BeginPlay 전에 정의를 지정해 스폰 중의 빈 설정 오류를 피한다.
		FogManager = World->SpawnActorDeferred<AASFogOfWarManager>(
			FogOfWarManagerClass, FTransform::Identity, Owner, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (FogManager)
		{
			FogManager->ServerSetVisionDefinition(VisionDefinition);
			FogManager->FinishSpawning(FTransform::Identity);
		}
	}
	else if (FogManager && !FogManager->GetVisionDefinition())
	{
		FogManager->ServerSetVisionDefinition(VisionDefinition);
	}
	else if (FogManager && FogManager->GetVisionDefinition() != VisionDefinition)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Level fog manager '%s' has VisionDefinition '%s', different from setup VisionDefinition '%s'; using the level's definition."),
			*FogManager->GetPathName(), *FogManager->GetVisionDefinition()->GetPathName(), *GetPathNameSafe(VisionDefinition));
	}

	FogOfWarManager = FogManager;
	if (FogManager)
	{
		GameState = World->GetGameState<AASGameState>();
		if (AASGameState* GS = GameState.Get())
		{
			GS->OnPhaseChanged.AddDynamic(this, &UASVisionSetupComponent::HandlePhaseChanged);
			// 시작 단계가 밤이면 낮에서 전환하지 않고 바로 밤 반경을 적용한다.
			ApplyPhase(GS->GetCurrentPhase(), true);
			World->GetTimerManager().SetTimer(DayNightBlendLeadTimer, this,
				&UASVisionSetupComponent::CheckDayNightBlendLead, 0.25f, true);
		}
	}
}

void UASVisionSetupComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->OnWorldBeginPlay.RemoveAll(this);
		World->GetTimerManager().ClearTimer(DayNightBlendLeadTimer);
	}
	if (AASGameState* GS = GameState.Get())
	{
		GS->OnPhaseChanged.RemoveDynamic(this, &UASVisionSetupComponent::HandlePhaseChanged);
	}
	GameState.Reset();
	FogOfWarManager.Reset();

	Super::EndPlay(EndPlayReason);
}

void UASVisionSetupComponent::HandlePhaseChanged(EGamePhase NewPhase)
{
	bStartedLeadBlend = false;
	ApplyPhase(NewPhase, false);
}

void UASVisionSetupComponent::CheckDayNightBlendLead()
{
	const AASGameState* GS = GameState.Get();
	if (bStartedLeadBlend || !GS || !GS->HasPhaseTimeLimit())
	{
		return;
	}

	const EGamePhase Phase = GS->GetCurrentPhase();
	if (Phase != EGamePhase::Day && Phase != EGamePhase::Night)
	{
		return;
	}

	AASFogOfWarManager* Manager = FogOfWarManager.Get();
	const UASVisionDefinition* Definition = Manager ? Manager->GetVisionDefinition() : nullptr;
	if (!Definition)
	{
		return;
	}

	const FASVisionSettings& Settings = Definition->Settings;
	const float LeadSeconds = Settings.DayNightBlendSeconds * Settings.DayNightBlendLeadRatio;
	if (LeadSeconds <= 0.0f || GS->GetPhaseRemainingTime() > LeadSeconds)
	{
		return;
	}

	// 보스 밤은 승리나 패배로 끝날 수 있어 실제로 낮이 시작될 때까지 기다린다.
	const AASGameMode* GameMode = Cast<AASGameMode>(GetOwner());
	if (Phase == EGamePhase::Night && GameMode && GameMode->IsBossDay(GS->GetCurrentDay()))
	{
		return;
	}

	bStartedLeadBlend = true;
	Manager->SetNight(Phase == EGamePhase::Day, false, Settings.DayNightBlendSeconds);
}

void UASVisionSetupComponent::ApplyPhase(EGamePhase NewPhase, bool bImmediate)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (AASFogOfWarManager* Manager = FogOfWarManager.Get())
	{
		const UASVisionDefinition* Definition = Manager->GetVisionDefinition();
		const float BlendSeconds = Definition
			? Definition->Settings.DayNightBlendSeconds * Definition->Settings.DayNightUnplannedBlendRatio
			: 0.0f;
		// 선행 보간이 같은 목표를 향하고 있으면 매니저가 기존 보간을 유지한다.
		switch (NewPhase)
		{
		case EGamePhase::Night:
			Manager->SetNight(true, bImmediate, BlendSeconds);
			break;
		case EGamePhase::Day:
		case EGamePhase::Ready:
			Manager->SetNight(false, bImmediate, BlendSeconds);
			break;
		case EGamePhase::Victory:
		case EGamePhase::Defeat:
			break;
		}
	}
}

AASFogOfWarManager* UASVisionSetupComponent::GetFogOfWarManager() const
{
	return FogOfWarManager.Get();
}

void UASVisionSetupComponent::ResetExploredForAllPlayers()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (AASFogOfWarManager* Manager = FogOfWarManager.Get())
	{
		Manager->ResetExploredForAllPlayers();
	}
}
