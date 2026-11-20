#include "Core/UI/ViewModels/ASHUDViewModel.h"

#include "Core/UI/ViewModels/ASPlayerStatusViewModel.h"
#include "Core/UI/ViewModels/ASSkillBarViewModel.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

void UASHUDViewModel::Initialize()
{
	if (!PlayerStatusViewModel)
	{
		UE_MVVM_SET_PROPERTY_VALUE(PlayerStatusViewModel, NewObject<UASPlayerStatusViewModel>(this));
	}

	if (!SkillBarViewModel)
	{
		UE_MVVM_SET_PROPERTY_VALUE(SkillBarViewModel, NewObject<UASSkillBarViewModel>(this));
	}

	SkillBarViewModel->InitializeSlots();
}

void UASHUDViewModel::InitializeGameFlow(UObject* WorldContextObject)
{
	DeinitializeGameFlow();
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World) return;
	GameFlowWorld = World;
	RefreshGameFlow();
	World->GetTimerManager().SetTimer(GameFlowTimer, this, &ThisClass::RefreshGameFlow, 0.2f, true);
}

void UASHUDViewModel::DeinitializeGameFlow()
{
	if (UWorld* World = GameFlowWorld.Get()) World->GetTimerManager().ClearTimer(GameFlowTimer);
	GameFlowWorld.Reset();
}

void UASHUDViewModel::BeginDestroy()
{
	DeinitializeGameFlow();
	Super::BeginDestroy();
}

void UASHUDViewModel::RefreshGameFlow()
{
	const UWorld* World = GameFlowWorld.Get();
	UpdateGameFlow(World ? World->GetGameState<AASGameState>() : nullptr);
}

void UASHUDViewModel::UpdateGameFlow(const AASGameState* State)
{
	FText NewDay;
	FText NewPhase;
	FText NewTime;
	if (State)
	{
		NewDay = FText::Format(NSLOCTEXT("ASHUD", "Day", "{0}일차"), FText::AsNumber(State->GetCurrentDay()));
		const EGamePhase Phase = State->GetCurrentPhase();
		switch (Phase)
		{
		case EGamePhase::Ready: NewPhase = NSLOCTEXT("ASHUD", "Ready", "준비 중"); break;
		case EGamePhase::Day: NewPhase = NSLOCTEXT("ASHUD", "DayPhase", "낮"); break;
		case EGamePhase::Night: NewPhase = NSLOCTEXT("ASHUD", "NightPhase", "밤"); break;
		case EGamePhase::Victory: NewPhase = NSLOCTEXT("ASHUD", "Victory", "승리"); break;
		case EGamePhase::Defeat: NewPhase = NSLOCTEXT("ASHUD", "Defeat", "패배"); break;
		}
		if ((Phase == EGamePhase::Day || Phase == EGamePhase::Night) && !State->HasPhaseTimeLimit())
		{
			NewTime = FText::FromString(TEXT("--:--"));
		}
		else
		{
			const int32 Remaining = FMath::Max(0, FMath::CeilToInt(State->GetPhaseRemainingTime()));
			NewTime = FText::FromString(FString::Printf(TEXT("%02d:%02d"), Remaining / 60, Remaining % 60));
		}
	}
	if (!DayText.EqualTo(NewDay)) UE_MVVM_SET_PROPERTY_VALUE(DayText, NewDay);
	if (!PhaseText.EqualTo(NewPhase)) UE_MVVM_SET_PROPERTY_VALUE(PhaseText, NewPhase);
	if (!TimeText.EqualTo(NewTime)) UE_MVVM_SET_PROPERTY_VALUE(TimeText, NewTime);
}
