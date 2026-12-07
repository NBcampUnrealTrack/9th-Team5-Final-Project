#include "Core/UI/ViewModels/ASDayNightTimelineViewModel.h"

#include "Core/Framework/ASGameState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

void UASDayNightTimelineViewModel::Initialize(UObject* WorldContextObject, float InWarningLeadSeconds, float InRefreshIntervalSeconds)
{
	Deinitialize();
	WarningLeadSeconds = FMath::Max(0.f, InWarningLeadSeconds);
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World) return;
	PollWorld = World;
	Refresh();
	if (InRefreshIntervalSeconds > 0.f)
	{
		World->GetTimerManager().SetTimer(PollTimer, this, &ThisClass::Refresh, InRefreshIntervalSeconds, true);
	}
}

void UASDayNightTimelineViewModel::Deinitialize()
{
	if (UWorld* World = PollWorld.Get()) World->GetTimerManager().ClearTimer(PollTimer);
	PollWorld.Reset();
}

void UASDayNightTimelineViewModel::BeginDestroy()
{
	Deinitialize();
	Super::BeginDestroy();
}

void UASDayNightTimelineViewModel::Refresh()
{
	const UWorld* World = PollWorld.Get();
	UpdateFromGameState(World ? World->GetGameState<AASGameState>() : nullptr);
}

void UASDayNightTimelineViewModel::UpdateFromGameState(const AASGameState* State)
{
	FASDayNightTimelineInput Input;
	Input.WarningLeadSeconds = WarningLeadSeconds;
	Input.PreviousPhase = LastPhase;
	Input.PreviousDay = LastDay;
	Input.PreviousElapsedRatio = ElapsedRatio;
	if (State)
	{
		Input.bHasGameState = true;
		Input.Phase = State->GetCurrentPhase();
		Input.Day = State->GetCurrentDay();
		Input.Cycle = State->GetDayNightCycle();
		Input.bTimeKnown = State->HasPhaseTimeLimit();
		Input.RemainingSeconds = State->GetPhaseRemainingTime();
	}
	ApplySnapshot(ComputeSnapshot(Input));
	LastPhase = Input.Phase;
	LastDay = Input.Day;
}

FASDayNightTimelineSnapshot UASDayNightTimelineViewModel::ComputeSnapshot(const FASDayNightTimelineInput& Input)
{
	FASDayNightTimelineSnapshot Out;
	const bool bDay = Input.Phase == EGamePhase::Day;
	const bool bNight = Input.Phase == EGamePhase::Night;
	if (!Input.bHasGameState || (!bDay && !bNight)) return Out;

	Out.Day = Input.Day;
	Out.bBossNight = Input.Cycle.bBossNight;
	Out.bTimeKnown = Input.bTimeKnown;
	const float Remaining = FMath::Max(0.f, Input.RemainingSeconds);
	Out.RemainingWholeSeconds = Input.bTimeKnown ? FMath::CeilToInt(Remaining) : 0;

	if (bDay)
	{
		const bool bWarning = Input.bTimeKnown && Input.WarningLeadSeconds > 0.f && Remaining <= Input.WarningLeadSeconds;
		Out.State = bWarning ? EASDayNightDisplayState::NightWarning : EASDayNightDisplayState::Day;
	}
	else
	{
		Out.State = Input.Cycle.bBossNight ? EASDayNightDisplayState::BossNight : EASDayNightDisplayState::Night;
	}

	const float DayDuration = FMath::Max(0.f, Input.Cycle.DayDuration);
	const float NightDuration = FMath::Max(0.f, Input.Cycle.NightDuration);
	const float Total = DayDuration + NightDuration;
	if (Total <= 0.f) return Out;

	Out.WarningSegmentRatio = FMath::Clamp(Input.WarningLeadSeconds, 0.f, DayDuration) / Total;
	Out.DaySegmentRatio = FMath::Max(0.f, DayDuration / Total - Out.WarningSegmentRatio);
	Out.NightSegmentRatio = NightDuration / Total;

	const float PhaseStartRatio = bDay ? 0.f : DayDuration / Total;
	if (Input.bTimeKnown)
	{
		const float PhaseDuration = bDay ? DayDuration : NightDuration;
		const float PhaseElapsed = PhaseDuration - FMath::Min(Remaining, PhaseDuration);
		Out.ElapsedRatio = FMath::Clamp(PhaseStartRatio + PhaseElapsed / Total, 0.f, 1.f);
	}
	else if (Input.Phase == Input.PreviousPhase && Input.Day == Input.PreviousDay)
	{
		Out.ElapsedRatio = FMath::Clamp(Input.PreviousElapsedRatio, 0.f, 1.f);
	}
	else
	{
		// 시간을 모르는 채로 단계가 바뀌면 (일시정지 중 단계 넘기기) 그 단계의 시작에 둔다.
		Out.ElapsedRatio = PhaseStartRatio;
	}
	return Out;
}

FText UASDayNightTimelineViewModel::MakeDayText(const FASDayNightTimelineSnapshot& Snapshot)
{
	if (Snapshot.State == EASDayNightDisplayState::Hidden) return FText::GetEmpty();
	return FText::Format(NSLOCTEXT("ASDayNightTimeline", "Day", "{0}일차"), FText::AsNumber(Snapshot.Day));
}

FText UASDayNightTimelineViewModel::MakePhaseText(EASDayNightDisplayState State)
{
	switch (State)
	{
	case EASDayNightDisplayState::Day: return NSLOCTEXT("ASDayNightTimeline", "DayPhase", "낮");
	case EASDayNightDisplayState::NightWarning: return NSLOCTEXT("ASDayNightTimeline", "Dusk", "해질녘");
	case EASDayNightDisplayState::Night: return NSLOCTEXT("ASDayNightTimeline", "NightPhase", "밤");
	case EASDayNightDisplayState::BossNight: return NSLOCTEXT("ASDayNightTimeline", "BossNight", "보스의 밤");
	default: return FText::GetEmpty();
	}
}

FText UASDayNightTimelineViewModel::MakeTimeText(const FASDayNightTimelineSnapshot& Snapshot)
{
	if (Snapshot.State == EASDayNightDisplayState::Hidden) return FText::GetEmpty();
	if (!Snapshot.bTimeKnown) return FText::FromString(TEXT("--:--"));
	const int32 Seconds = FMath::Max(0, Snapshot.RemainingWholeSeconds);
	return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Seconds / 60, Seconds % 60));
}

void UASDayNightTimelineViewModel::ApplySnapshot(const FASDayNightTimelineSnapshot& Snapshot)
{
	const FText NewDay = MakeDayText(Snapshot);
	const FText NewPhase = MakePhaseText(Snapshot.State);
	const FText NewTime = MakeTimeText(Snapshot);
	if (!DayText.EqualTo(NewDay)) UE_MVVM_SET_PROPERTY_VALUE(DayText, NewDay);
	if (!PhaseText.EqualTo(NewPhase)) UE_MVVM_SET_PROPERTY_VALUE(PhaseText, NewPhase);
	if (!TimeText.EqualTo(NewTime)) UE_MVVM_SET_PROPERTY_VALUE(TimeText, NewTime);
	UE_MVVM_SET_PROPERTY_VALUE(DaySegmentRatio, Snapshot.DaySegmentRatio);
	UE_MVVM_SET_PROPERTY_VALUE(WarningSegmentRatio, Snapshot.WarningSegmentRatio);
	UE_MVVM_SET_PROPERTY_VALUE(NightSegmentRatio, Snapshot.NightSegmentRatio);
	UE_MVVM_SET_PROPERTY_VALUE(ElapsedRatio, Snapshot.ElapsedRatio);
	UE_MVVM_SET_PROPERTY_VALUE(bBossNight, Snapshot.bBossNight);
	// 상태는 마지막에 바꿔서, 위젯이 상태 변경을 받을 때 다른 값이 이미 최신이게 한다.
	UE_MVVM_SET_PROPERTY_VALUE(DisplayState, Snapshot.State);
}
