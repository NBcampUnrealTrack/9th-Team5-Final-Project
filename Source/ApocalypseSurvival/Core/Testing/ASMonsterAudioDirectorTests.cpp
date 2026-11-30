#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	UASMonsterAudioSettings* MakeTestSettings()
	{
		return DuplicateObject(GetDefault<UASMonsterAudioSettings>(), GetTransientPackage());
	}

	UASMassMonsterAudioProfile* MakeProfile(const EASMonsterAudioTier Tier)
	{
		UASMassMonsterAudioProfile* Profile = NewObject<UASMassMonsterAudioProfile>(GetTransientPackage());
		USoundWave* Wave = NewObject<USoundWave>(GetTransientPackage());
		Profile->Tier = Tier;
		Profile->HitSound = Wave;
		Profile->DeathSound = Wave;
		Profile->AttackSound = Wave;
		Profile->SuicideWarningSound = Wave;
		return Profile;
	}

	FASMonsterAudioRequest MakeRequest(const UASMassMonsterAudioProfile* Profile, const EASMassMonsterAudioEvent Event,
		const FVector& Location)
	{
		FASMonsterAudioRequest Request;
		Request.Profile = Profile;
		Request.Event = Event;
		Request.Location = Location;
		return Request;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioDirectorMergeTest,
	"ApocalypseSurvival.Audio.MonsterDirector.MergeCloseSwarmRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioDirectorMergeTest::RunTest(const FString& Parameters)
{
	UASMonsterAudioSettings* Settings = MakeTestSettings();
	const UASMassMonsterAudioProfile* Swarm = MakeProfile(EASMonsterAudioTier::Swarm);
	constexpr int32 CloseRequestCount = 10;
	const double CloseSpan = FMath::Min(Settings->MergeRadius, Settings->CullDistance) * 0.5;
	TArray<FASMonsterAudioRequest> Requests;
	for (int32 Index = 0; Index < CloseRequestCount; ++Index)
	{
		const double Distance = CloseSpan * Index / (CloseRequestCount - 1);
		Requests.Add(MakeRequest(Swarm, EASMassMonsterAudioEvent::Hit, FVector(Distance, 0.0, 0.0)));
	}
	FASMonsterAudioBudgetState State;
	FASMonsterAudioFrameStats Stats;
	const TArray<FVector> Listeners = {FVector::ZeroVector};
	const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(Requests, Listeners, *Settings, State, 1.0, &Stats);
	if (!TestEqual(TEXT("Nearby swarm hits become one voice"), Plans.Num(), 1)) return false;
	const float ExpectedGain = FMath::Min(Settings->MergeGainMaxDb,
		Settings->MergeGainPerDoublingDb * static_cast<float>(FMath::Log2(static_cast<double>(CloseRequestCount))));
	TestEqual(TEXT("Merged count"), Plans[0].MergedCount, CloseRequestCount);
	TestEqual(TEXT("Merge gain respects the configured cap"), Plans[0].MergeGainDb, ExpectedGain);
	TestEqual(TEXT("Voice sits at the centroid"), Plans[0].Location.X, CloseSpan * 0.5, 0.01);
	TestEqual(TEXT("Remaining requests were merged"), Stats.Merged, CloseRequestCount - 1);

	// Allow both requests to pass the interval gate so this checks merging alone.
	Settings->DeathRule.MinInterval = 0.0f;
	const UASMassMonsterAudioProfile* Elite = MakeProfile(EASMonsterAudioTier::Elite);
	const TArray<FASMonsterAudioRequest> EliteRequests = {
		MakeRequest(Elite, EASMassMonsterAudioEvent::Death, FVector::ZeroVector),
		MakeRequest(Elite, EASMassMonsterAudioEvent::Death, FVector(CloseSpan, 0.0, 0.0))};
	FASMonsterAudioBudgetState EliteState;
	TestEqual(TEXT("Elites are never merged"),
		ASMonsterAudio::SelectPlans(EliteRequests, Listeners, *Settings, EliteState, 1.0).Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioDirectorBudgetTest,
	"ApocalypseSurvival.Audio.MonsterDirector.BudgetAndEliteReserve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioDirectorBudgetTest::RunTest(const FString& Parameters)
{
	UASMonsterAudioSettings* Settings = MakeTestSettings();
	const UASMassMonsterAudioProfile* Swarm = MakeProfile(EASMonsterAudioTier::Swarm);
	const TArray<FVector> Listeners = {FVector::ZeroVector};

	// Isolate the per-event cap and submit farther requests first to exercise sorting.
	Settings->HitRule.MinInterval = 0.0f;
	Settings->HitRule.bAllowMerge = false;
	const int32 HitCap = Settings->HitRule.MaxActive;
	TArray<FASMonsterAudioRequest> Requests;
	for (int32 Index = HitCap; Index >= 0; --Index)
	{
		const double Distance = Settings->CullDistance * 0.5 * Index / FMath::Max(1, HitCap);
		Requests.Add(MakeRequest(Swarm, EASMassMonsterAudioEvent::Hit, FVector(Distance, 0.0, 0.0)));
	}
	FASMonsterAudioBudgetState State;
	const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(Requests, Listeners, *Settings, State, 1.0);
	TestEqual(TEXT("Hit limit"), Plans.Num(), HitCap);
	if (Plans.Num() > 0)
	{
		TestTrue(TEXT("Nearest wins"), Plans[0].Location.IsNearlyZero());
	}

	// Use the configured total and reserve ceilings without a per-event cap or interval masking either one.
	Settings->DeathRule.MaxActive = Settings->MaxActiveVoices + 1;
	Settings->DeathRule.MinInterval = 0.0f;
	Settings->DeathRule.bAllowMerge = false;
	const int32 SwarmCap = Settings->MaxActiveVoices - Settings->EliteReservedVoices;
	TArray<FASMonsterAudioRequest> Deaths;
	for (int32 Index = 0; Index <= Settings->MaxActiveVoices; ++Index)
	{
		Deaths.Add(MakeRequest(Swarm, EASMassMonsterAudioEvent::Death, FVector::ZeroVector));
	}
	FASMonsterAudioBudgetState ReserveState;
	TestEqual(TEXT("Swarm stops at budget minus reserve"),
		ASMonsterAudio::SelectPlans(Deaths, Listeners, *Settings, ReserveState, 1.0).Num(), SwarmCap);
	const UASMassMonsterAudioProfile* Elite = MakeProfile(EASMonsterAudioTier::Elite);
	TArray<FASMonsterAudioRequest> EliteDeaths;
	for (int32 Index = 0; Index <= Settings->EliteReservedVoices; ++Index)
	{
		EliteDeaths.Add(MakeRequest(Elite, EASMassMonsterAudioEvent::Death, FVector::ZeroVector));
	}
	TestEqual(TEXT("Elite fills reserved voices up to the total limit"),
		ASMonsterAudio::SelectPlans(EliteDeaths, Listeners, *Settings, ReserveState, 1.0).Num(), Settings->EliteReservedVoices);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioDirectorWarningBudgetTest,
	"ApocalypseSurvival.Audio.MonsterDirector.WarningBypassesFullBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioDirectorWarningBudgetTest::RunTest(const FString& Parameters)
{
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	const FASMonsterAudioEventRule& WarningRule = Settings.SuicideWarningRule;
	if (!TestTrue(TEXT("The warning has a positive interval and voice limit"),
		WarningRule.MinInterval > 0.0f && WarningRule.MaxActive > 0))
	{
		return false;
	}

	const UASMassMonsterAudioProfile* Swarm = MakeProfile(EASMonsterAudioTier::Swarm);
	const TArray<FVector> Listeners = {FVector::ZeroVector};
	const TArray<FASMonsterAudioRequest> Warning = {
		MakeRequest(Swarm, EASMassMonsterAudioEvent::SuicideWarning, FVector::ZeroVector)};
	const TArray<FASMonsterAudioRequest> Hit = {
		MakeRequest(Swarm, EASMassMonsterAudioEvent::Hit, FVector::ZeroVector)};
	const int32 SwarmIndex = static_cast<int32>(EASMonsterAudioTier::Swarm);
	const int32 EliteIndex = static_cast<int32>(EASMonsterAudioTier::Elite);
	const int32 WarningIndex = static_cast<int32>(EASMassMonsterAudioEvent::SuicideWarning);
	const int32 SwarmCap = Settings.MaxActiveVoices - Settings.EliteReservedVoices;
	constexpr double FirstRequestTime = 1.0;
	const double WarningInterval = WarningRule.MinInterval;

	FASMonsterAudioBudgetState State;
	State.ActivePerTier[SwarmIndex] = SwarmCap;
	State.ActivePerTier[EliteIndex] = Settings.EliteReservedVoices;
	TestEqual(TEXT("Ordinary hits are rejected when the combat budget is full"),
		ASMonsterAudio::SelectPlans(Hit, Listeners, Settings, State, FirstRequestTime).Num(), 0);
	TestEqual(TEXT("The first warning is selected with the combat budget full"),
		ASMonsterAudio::SelectPlans(Warning, Listeners, Settings, State, FirstRequestTime).Num(), 1);
	TestEqual(TEXT("Warnings still respect their minimum interval"),
		ASMonsterAudio::SelectPlans(Warning, Listeners, Settings, State, FirstRequestTime + WarningInterval * 0.5).Num(), 0);

	const double SpacedInterval = WarningInterval * 2.0;
	for (int32 Index = 1; Index < WarningRule.MaxActive; ++Index)
	{
		TestEqual(TEXT("Warnings can fill their event limit while the combat budget is full"),
			ASMonsterAudio::SelectPlans(Warning, Listeners, Settings, State, FirstRequestTime + SpacedInterval * Index).Num(), 1);
	}
	TestEqual(TEXT("The next warning is rejected by the warning cap even after its minimum interval"),
		ASMonsterAudio::SelectPlans(Warning, Listeners, Settings, State,
			FirstRequestTime + SpacedInterval * WarningRule.MaxActive).Num(), 0);
	TestEqual(TEXT("Warnings count toward their own event limit"), State.ActivePerEvent[WarningIndex], WarningRule.MaxActive);
	TestEqual(TEXT("Warnings do not consume swarm voices"), State.ActivePerTier[SwarmIndex], SwarmCap);
	TestEqual(TEXT("The elite reserve remains unchanged"), State.ActivePerTier[EliteIndex], Settings.EliteReservedVoices);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioDirectorTimingTest,
	"ApocalypseSurvival.Audio.MonsterDirector.IntervalAndCull",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioDirectorTimingTest::RunTest(const FString& Parameters)
{
	const UASMonsterAudioSettings* Settings = GetDefault<UASMonsterAudioSettings>();
	const UASMassMonsterAudioProfile* Swarm = MakeProfile(EASMonsterAudioTier::Swarm);
	const TArray<FVector> Listeners = {FVector::ZeroVector};
	const TArray<FASMonsterAudioRequest> Hit = {MakeRequest(Swarm, EASMassMonsterAudioEvent::Hit, FVector::ZeroVector)};
	constexpr double FirstRequestTime = 1.0;
	const double HitInterval = Settings->HitRule.MinInterval;
	if (!TestTrue(TEXT("The project config enables a minimum interval for hits"), HitInterval > 0.0)) return false;

	FASMonsterAudioBudgetState State;
	TestEqual(TEXT("First hit plays"), ASMonsterAudio::SelectPlans(Hit, Listeners, *Settings, State, FirstRequestTime).Num(), 1);
	State.ResetActive();
	TestEqual(TEXT("Hit inside the minimum interval is dropped"),
		ASMonsterAudio::SelectPlans(Hit, Listeners, *Settings, State, FirstRequestTime + HitInterval * 0.5).Num(), 0);
	TestEqual(TEXT("Hit after the interval plays"),
		ASMonsterAudio::SelectPlans(Hit, Listeners, *Settings, State, FirstRequestTime + HitInterval * 2.0).Num(), 1);

	const FVector Far(Settings->CullDistance + 100.0f, 0.0f, 0.0f);
	FASMonsterAudioBudgetState FarState;
	FASMonsterAudioFrameStats Stats;
	FASMonsterAudioRequest Warning = MakeRequest(Swarm, EASMassMonsterAudioEvent::SuicideWarning, Far);
	Warning.StartTime = 0.25f;
	const TArray<FASMonsterAudioRequest> FarRequests = {
		MakeRequest(Swarm, EASMassMonsterAudioEvent::Death, Far), Warning};
	const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(FarRequests, Listeners, *Settings, FarState, 1.0, &Stats);
	TestEqual(TEXT("Far death is culled"), Stats.Culled, 1);
	TestFalse(TEXT("The warning rule disables start jitter"), Settings->SuicideWarningRule.bAllowStartJitter);
	if (TestEqual(TEXT("Far warning is selected"), Plans.Num(), 1))
	{
		TestTrue(TEXT("Selected event is the warning"), Plans[0].Event == EASMassMonsterAudioEvent::SuicideWarning);
		TestEqual(TEXT("Warning keeps its countdown seek offset"), Plans[0].StartTime, Warning.StartTime);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioSwarmBedDensityTest,
	"ApocalypseSurvival.Audio.MonsterDirector.SwarmBedDensity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioSwarmBedDensityTest::RunTest(const FString& Parameters)
{
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	if (!TestTrue(TEXT("Bed density settings are configured"), Settings.FullDensityCount > 0.0f
		&& Settings.DensityAttackTime > 0.0f && Settings.DensityReleaseTime > 0.0f))
	{
		return false;
	}
	TestEqual(TEXT("An empty swarm has zero density"), ASMonsterAudio::NormalizeSwarmDensity(0.0f, Settings.FullDensityCount), 0.0f);
	TestEqual(TEXT("Full count reaches full density"),
		ASMonsterAudio::NormalizeSwarmDensity(Settings.FullDensityCount, Settings.FullDensityCount), 1.0f);
	TestEqual(TEXT("Density clamps above the full count"),
		ASMonsterAudio::NormalizeSwarmDensity(2.0f * Settings.FullDensityCount, Settings.FullDensityCount), 1.0f);
	TestEqual(TEXT("Halfway through attack"), ASMonsterAudio::SmoothSwarmDensity(0.0f, 1.0f, 0.5f * Settings.DensityAttackTime, Settings), 0.5f);
	TestEqual(TEXT("Attack reaches the target"), ASMonsterAudio::SmoothSwarmDensity(0.0f, 1.0f, Settings.DensityAttackTime, Settings), 1.0f);
	TestEqual(TEXT("Halfway through release"), ASMonsterAudio::SmoothSwarmDensity(1.0f, 0.0f, 0.5f * Settings.DensityReleaseTime, Settings), 0.5f);
	TestEqual(TEXT("Release reaches the target"), ASMonsterAudio::SmoothSwarmDensity(1.0f, 0.0f, Settings.DensityReleaseTime, Settings), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioSwarmBedStartStopTest,
	"ApocalypseSurvival.Audio.MonsterDirector.SwarmBedStartStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioSwarmBedStartStopTest::RunTest(const FString& Parameters)
{
	using ASMonsterAudio::ESwarmBedAction;
	const UASMonsterAudioSettings& Settings = *GetDefault<UASMonsterAudioSettings>();
	if (!TestTrue(TEXT("Bed playback thresholds are configured"), Settings.BedStartThreshold >= 0.0f
		&& Settings.BedStartThreshold < 1.0f && Settings.BedStopDelay > 0.0f))
	{
		return false;
	}
	const float Low = Settings.BedStartThreshold;
	const float High = FMath::Lerp(Low, 1.0f, 0.5f);
	const float HalfDelay = 0.5f * Settings.BedStopDelay;
	float BelowThresholdTime = 0.0f;
	TestTrue(TEXT("Density at the threshold leaves the bed stopped"),
		ASMonsterAudio::UpdateSwarmBedPlayback(Low, HalfDelay, false, Settings, BelowThresholdTime) == ESwarmBedAction::None);
	TestTrue(TEXT("Crossing the threshold starts the bed"),
		ASMonsterAudio::UpdateSwarmBedPlayback(High, HalfDelay, false, Settings, BelowThresholdTime) == ESwarmBedAction::Start);
	TestTrue(TEXT("A short dip leaves the bed playing"),
		ASMonsterAudio::UpdateSwarmBedPlayback(Low, HalfDelay, true, Settings, BelowThresholdTime) == ESwarmBedAction::None);
	TestTrue(TEXT("Recovery keeps the existing bed playing"),
		ASMonsterAudio::UpdateSwarmBedPlayback(High, HalfDelay, true, Settings, BelowThresholdTime) == ESwarmBedAction::None);
	TestTrue(TEXT("Recovery resets the stop timer"),
		ASMonsterAudio::UpdateSwarmBedPlayback(Low, HalfDelay, true, Settings, BelowThresholdTime) == ESwarmBedAction::None);
	TestTrue(TEXT("Continuous low density reaches the stop delay"),
		ASMonsterAudio::UpdateSwarmBedPlayback(Low, HalfDelay, true, Settings, BelowThresholdTime) == ESwarmBedAction::Stop);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioListenerUsesPawnTest,
	"ApocalypseSurvival.Audio.MonsterDirector.ListenerUsesPawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioListenerUsesPawnTest::RunTest(const FString& Parameters)
{
	const FVector Pawn(100.0f, 200.0f, 0.0f);
	const FVector Camera(100.0f, 200.0f, 2700.0f);
	TestEqual(TEXT("Pawn is the distance origin when enabled"),
		ASMonsterAudio::SelectListenerPosition(true, &Pawn, Camera), Pawn);
	TestEqual(TEXT("Audio listener is used without a pawn"),
		ASMonsterAudio::SelectListenerPosition(true, nullptr, Camera), Camera);
	TestEqual(TEXT("Audio listener is used when disabled"),
		ASMonsterAudio::SelectListenerPosition(false, &Pawn, Camera), Camera);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioCombatAttenuationZoomTest,
	"ApocalypseSurvival.Audio.MonsterDirector.CombatAttenuationFollowsZoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioCombatAttenuationZoomTest::RunTest(const FString& Parameters)
{
	UASMonsterAudioSettings* Settings = MakeTestSettings();
	Settings->CombatAttenuationInnerRadiusAtMinZoom = 500.0f;
	Settings->CombatAttenuationInnerRadiusAtMaxZoom = 1000.0f;
	Settings->CombatAttenuationFalloffDistanceAtMinZoom = 1000.0f;
	Settings->CombatAttenuationFalloffDistanceAtMaxZoom = 2000.0f;

	using ASMonsterAudio::ComputeCombatAttenuationShape;
	TestEqual(TEXT("Full zoom-in inner radius"), ComputeCombatAttenuationShape(*Settings, 0.0f).InnerRadius, 500.0f);
	TestEqual(TEXT("Full zoom-in falloff"), ComputeCombatAttenuationShape(*Settings, 0.0f).FalloffDistance, 1000.0f);
	TestEqual(TEXT("Full zoom-out inner radius"), ComputeCombatAttenuationShape(*Settings, 1.0f).InnerRadius, 1000.0f);
	TestEqual(TEXT("Full zoom-out falloff"), ComputeCombatAttenuationShape(*Settings, 1.0f).FalloffDistance, 2000.0f);
	TestEqual(TEXT("Middle zoom inner radius is linear"), ComputeCombatAttenuationShape(*Settings, 0.5f).InnerRadius, 750.0f);
	TestEqual(TEXT("Middle zoom falloff is linear"), ComputeCombatAttenuationShape(*Settings, 0.5f).FalloffDistance, 1500.0f);
	TestEqual(TEXT("Debug zoom past the range stays at the far end"),
		ComputeCombatAttenuationShape(*Settings, 3.0f).InnerRadius, 1000.0f);
	TestEqual(TEXT("Negative zoom stays at the near end"),
		ComputeCombatAttenuationShape(*Settings, -1.0f).FalloffDistance, 1000.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioLongVoiceRefreshTest,
	"ApocalypseSurvival.Audio.MonsterDirector.LongVoiceAttenuationRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioLongVoiceRefreshTest::RunTest(const FString& Parameters)
{
	using ASMonsterAudio::ShouldRefreshLongVoiceAttenuation;
	constexpr float Threshold = 0.05f;
	TestFalse(TEXT("Unchanged zoom does nothing"), ShouldRefreshLongVoiceAttenuation(0.5f, 0.5f, 0.5f, Threshold));
	TestFalse(TEXT("A small step while zooming waits"), ShouldRefreshLongVoiceAttenuation(0.52f, 0.51f, 0.5f, Threshold));
	TestTrue(TEXT("A large change refreshes while zooming"), ShouldRefreshLongVoiceAttenuation(0.56f, 0.53f, 0.5f, Threshold));
	TestTrue(TEXT("A small change refreshes once the zoom settles"), ShouldRefreshLongVoiceAttenuation(0.52f, 0.52f, 0.5f, Threshold));
	TestTrue(TEXT("The first frame always applies"), ShouldRefreshLongVoiceAttenuation(1.0f, -1.0f, -1.0f, Threshold));
	return true;
}

#endif
