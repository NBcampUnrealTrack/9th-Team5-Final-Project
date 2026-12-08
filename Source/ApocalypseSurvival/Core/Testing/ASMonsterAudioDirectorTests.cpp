#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioStrideTest,
	"ApocalypseSurvival.Audio.MonsterDirector.StrideSteps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioStrideTest::RunTest(const FString& Parameters)
{
	using ASMonsterAudio::AdvanceStride;
	float Accumulated = 0.0f;
	TestFalse(TEXT("Less than a stride makes no step"), AdvanceStride(Accumulated, 150.0f, 200.0f));
	TestTrue(TEXT("Crossing the stride makes a step"), AdvanceStride(Accumulated, 60.0f, 200.0f));
	TestEqual(TEXT("The remainder carries over"), Accumulated, 10.0f);
	int32 Steps = 0;
	Accumulated = 0.0f;
	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		// 1800 cm/s at 60 fps: about one step every 200 cm.
		Steps += AdvanceStride(Accumulated, 30.0f, 200.0f) ? 1 : 0;
	}
	TestEqual(TEXT("Steps follow the distance travelled"), Steps, 15);
	TestFalse(TEXT("A zero stride never steps"), AdvanceStride(Accumulated, 1000.0f, 0.0f));

	TestEqual(TEXT("Standing still primes the first step"), ASMonsterAudio::PrimeFirstStride(0.0f, 100.0f, 0.25f), 75.0f);
	TestEqual(TEXT("Priming never pulls a nearer step back"), ASMonsterAudio::PrimeFirstStride(90.0f, 100.0f, 0.25f), 90.0f);
	float Primed = ASMonsterAudio::PrimeFirstStride(0.0f, 130.0f, 0.25f);
	TestFalse(TEXT("A primed walk is silent before the first step distance"), AdvanceStride(Primed, 30.0f, 130.0f));
	TestTrue(TEXT("A short move of a quarter stride steps once"), AdvanceStride(Primed, 5.0f, 130.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioTagTimingTest,
	"ApocalypseSurvival.Audio.MonsterDirector.TagSoundTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioTagTimingTest::RunTest(const FString& Parameters)
{
	float Delay = 0.0f;
	float StartTime = 0.0f;
	ASMonsterAudio::ResolveEndAlignedTiming(1.0f, 2.5f, Delay, StartTime);
	TestEqual(TEXT("A short clip waits until it can end on time"), Delay, 1.5f);
	TestEqual(TEXT("A waiting clip starts from its beginning"), StartTime, 0.0f);
	ASMonsterAudio::ResolveEndAlignedTiming(1.0f, 0.4f, Delay, StartTime);
	TestEqual(TEXT("A long clip starts now"), Delay, 0.0f);
	TestEqual(TEXT("A long clip skips its head"), StartTime, 0.6f, 0.0001f);
	ASMonsterAudio::ResolveEndAlignedTiming(1.0f, -1.0f, Delay, StartTime);
	TestEqual(TEXT("A passed end plays the clip's end at once"), StartTime, 1.0f);

	TestEqual(TEXT("Index 0 keeps the pitch"), ASMonsterAudio::GetIndexPitch(0.1f, 0), 1.0f);
	TestEqual(TEXT("Each index lowers the pitch"), ASMonsterAudio::GetIndexPitch(0.1f, 2), 0.8f, 0.0001f);
	TestEqual(TEXT("A negative step raises the pitch"), ASMonsterAudio::GetIndexPitch(-0.05f, 4), 1.2f, 0.0001f);
	TestEqual(TEXT("Pitch stays playable"), ASMonsterAudio::GetIndexPitch(0.3f, 10), 0.5f);

	TestEqual(TEXT("One take always plays take 0"), ASMonsterAudio::PickTake(1, 0, 0.7f), 0);
	TestEqual(TEXT("No last take can pick the first"), ASMonsterAudio::PickTake(4, INDEX_NONE, 0.0f), 0);
	TestEqual(TEXT("No last take can pick the last"), ASMonsterAudio::PickTake(4, INDEX_NONE, 0.999f), 3);
	bool bRepeated = false;
	TArray<bool> Seen;
	Seen.Init(false, 4);
	for (int32 Last = 0; Last < 4; ++Last)
	{
		for (int32 Step = 0; Step < 30; ++Step)
		{
			const int32 Take = ASMonsterAudio::PickTake(4, Last, Step / 30.0f);
			bRepeated |= Take == Last || Take < 0 || Take > 3;
			Seen[FMath::Clamp(Take, 0, 3)] = true;
		}
	}
	TestFalse(TEXT("The last take is never picked again"), bRepeated);
	TestTrue(TEXT("Every take can be picked"), !Seen.Contains(false));

	TestTrue(TEXT("No interval never throttles"), ASMonsterAudio::IsCueIntervalElapsed(10.0, 10.0, 0.0f));
	TestFalse(TEXT("A repeat inside the interval is dropped"), ASMonsterAudio::IsCueIntervalElapsed(10.0, 10.1, 0.12f));
	TestTrue(TEXT("A repeat after the interval plays"), ASMonsterAudio::IsCueIntervalElapsed(10.0, 10.2, 0.12f));
	TestTrue(TEXT("The first cue always plays"),
		ASMonsterAudio::IsCueIntervalElapsed(-TNumericLimits<double>::Max(), 0.0, 4.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioTagSelectionTest,
	"ApocalypseSurvival.Audio.MonsterDirector.TagSoundSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioTagSelectionTest::RunTest(const FString& Parameters)
{
	UASMonsterAudioSettings* Settings = MakeTestSettings();
	UASMassMonsterAudioProfile* Profile = MakeProfile(EASMonsterAudioTier::Elite);
	const FGameplayTag Launch = ASBossSpiderAudioTags::Charge_Launch;
	const FGameplayTag Missing = ASBossSpiderAudioTags::Charge_Wall;

	FASMonsterTagSound Entry;
	Entry.Sound = NewObject<USoundWave>(GetTransientPackage());
	Entry.Layer = EASMonsterAudioLayer::Strike;
	TestTrue(TEXT("Editor helper accepts a registered tag"),
		UASMassMonsterAudioProfile::SetProfileTagSound(Profile, Launch.GetTagName(), Entry));
	TestTrue(TEXT("Body tags are registered for profiles"),
		UASMassMonsterAudioProfile::SetProfileTagSound(Profile, ASMonsterAudioTags::Body_Death.GetTag().GetTagName(), Entry));
	TestFalse(TEXT("Editor helper rejects an unknown tag"),
		UASMassMonsterAudioProfile::SetProfileTagSound(Profile, FName(TEXT("MonsterAudio.Test.DoesNotExist")), Entry));
	TestTrue(TEXT("Remove helper clears a tag sound"),
		UASMassMonsterAudioProfile::RemoveProfileTagSound(Profile, ASMonsterAudioTags::Body_Death.GetTag().GetTagName()));
	TestNull(TEXT("A removed tag has no sound"), Profile->FindTagSound(ASMonsterAudioTags::Body_Death.GetTag()));
	TestFalse(TEXT("Remove helper rejects an unknown tag"),
		UASMassMonsterAudioProfile::RemoveProfileTagSound(Profile, FName(TEXT("MonsterAudio.Test.DoesNotExist"))));
	TestNotNull(TEXT("Tag sound is found"), Profile->FindTagSound(Launch));
	if (const FASMonsterTagSound* Found = Profile->FindTagSound(Launch))
	{
		TestEqual(TEXT("A tag sound without variants has one take"), Found->GetTakeCount(), 1);
		TestTrue(TEXT("An unknown take falls back to Sound"), Found->GetTake(3) == Found->Sound.Get());
	}
	FASMonsterTagSound WithVariants = Entry;
	WithVariants.Variants.Add(NewObject<USoundWave>(GetTransientPackage()));
	TestEqual(TEXT("Variants add takes"), WithVariants.GetTakeCount(), 2);
	TestTrue(TEXT("Take 1 is the first variant"), WithVariants.GetTake(1) == WithVariants.Variants[0].Get());
	TestNull(TEXT("Missing tag has no sound"), Profile->FindTagSound(Missing));
	TestTrue(TEXT("Strike layer maps to its event"),
		ASMonsterAudio::GetLayerEvent(EASMonsterAudioLayer::Strike) == EASMassMonsterAudioEvent::PatternStrike);
	TestNull(TEXT("Pattern events have no event sound"), Profile->GetSound(EASMassMonsterAudioEvent::PatternStrike));

	FASMonsterAudioRequest Known = MakeRequest(Profile, EASMassMonsterAudioEvent::PatternStrike, FVector::ZeroVector);
	Known.Tag = Launch;
	Known.Index = 2;
	Known.Source = FObjectKey(Profile);
	FASMonsterAudioRequest Unknown = MakeRequest(Profile, EASMassMonsterAudioEvent::PatternStrike, FVector(10.0, 0.0, 0.0));
	Unknown.Tag = Missing;
	FASMonsterAudioBudgetState State;
	FASMonsterAudioFrameStats Stats;
	const TArray<FASMonsterAudioRequest> Requests{Known, Unknown};
	const TArray<FVector> Listeners{FVector::ZeroVector};
	const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(Requests, Listeners, *Settings, State, 10.0, &Stats);
	if (TestEqual(TEXT("Only the tag with a sound plays"), Plans.Num(), 1))
	{
		TestTrue(TEXT("The plan keeps its tag"), Plans[0].Tag == Launch);
		TestEqual(TEXT("The plan keeps its index"), Plans[0].Index, 2);
		TestTrue(TEXT("The plan keeps its source actor for MinInterval"), Plans[0].Source == FObjectKey(Profile));
	}
	TestEqual(TEXT("The missing tag is rejected"), Stats.Rejected, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioTagIntervalPerTagTest,
	"ApocalypseSurvival.Audio.MonsterDirector.PatternIntervalPerTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioTagIntervalPerTagTest::RunTest(const FString& Parameters)
{
	UASMonsterAudioSettings* Settings = MakeTestSettings();
	Settings->PatternStrikeRule.MinInterval = 0.1f;
	Settings->PatternStrikeRule.MaxActive = 8;
	UASMassMonsterAudioProfile* Profile = MakeProfile(EASMonsterAudioTier::Elite);
	FASMonsterTagSound Entry;
	Entry.Sound = NewObject<USoundWave>(GetTransientPackage());
	Entry.Layer = EASMonsterAudioLayer::Strike;
	const FGameplayTag Land = ASBossSpiderAudioTags::Charge_Launch;
	const FGameplayTag Wave = ASBossSpiderAudioTags::Charge_Wall;
	UASMassMonsterAudioProfile::SetProfileTagSound(Profile, Land.GetTagName(), Entry);
	UASMassMonsterAudioProfile::SetProfileTagSound(Profile, Wave.GetTagName(), Entry);

	FASMonsterAudioRequest A = MakeRequest(Profile, EASMassMonsterAudioEvent::PatternStrike, FVector::ZeroVector);
	A.Tag = Land;
	FASMonsterAudioRequest B = MakeRequest(Profile, EASMassMonsterAudioEvent::PatternStrike, FVector(10.0, 0.0, 0.0));
	B.Tag = Wave;
	FASMonsterAudioRequest ADuplicate = A;
	ADuplicate.Location = FVector(20.0, 0.0, 0.0);
	const TArray<FVector> Listeners{FVector::ZeroVector};

	FASMonsterAudioBudgetState State;
	FASMonsterAudioFrameStats Stats;
	const TArray<FASMonsterAudioRequest> Frame{A, B, ADuplicate};
	const TArray<FASMonsterAudioPlan> Plans = ASMonsterAudio::SelectPlans(Frame, Listeners, *Settings, State, 10.0, &Stats);
	TestEqual(TEXT("Different tags on one layer both start in the same frame"), Plans.Num(), 2);
	TestEqual(TEXT("The same tag twice in one frame is still deduplicated"), Stats.Rejected, 1);

	const TArray<FASMonsterAudioRequest> Soon{A};
	TestEqual(TEXT("The same tag inside MinInterval is rejected"),
		ASMonsterAudio::SelectPlans(Soon, Listeners, *Settings, State, 10.05).Num(), 0);
	TestEqual(TEXT("The same tag after MinInterval plays"),
		ASMonsterAudio::SelectPlans(Soon, Listeners, *Settings, State, 10.2).Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterAudioFindProfileActorTest,
	"ApocalypseSurvival.Audio.MonsterDirector.FindProfileActorFollowsInstigator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonsterAudioFindProfileActorTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	APawn* Boss = World->SpawnActor<APawn>();
	AActor* ControllerStandIn = World->SpawnActor<AActor>();
	FActorSpawnParameters EggParams;
	EggParams.Owner = ControllerStandIn;
	EggParams.Instigator = Boss;
	AActor* Egg = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, EggParams);
	AActor* Orphan = World->SpawnActor<AActor>();
	auto IsBoss = [Boss](const AActor* Candidate) { return Candidate == Boss; };

	TestTrue(TEXT("The bound actor finds itself"), ASMonsterAudio::FindProfileActor(Boss, IsBoss) == Boss);
	TestTrue(TEXT("An egg owned by a non-bound actor reaches the boss through Instigator"),
		ASMonsterAudio::FindProfileActor(Egg, IsBoss) == Boss);
	TestNull(TEXT("An unrelated actor has no profile actor"), ASMonsterAudio::FindProfileActor(Orphan, IsBoss));
	TestNull(TEXT("Body sounds do not borrow the boss profile through Instigator"),
		ASMonsterAudio::FindProfileActor(Egg, IsBoss, EASMonsterProfileLookup::Self));
	TestNull(TEXT("Event sounds follow Owner only, as before Task12c"),
		ASMonsterAudio::FindProfileActor(Egg, IsBoss, EASMonsterProfileLookup::Owners));
	TestTrue(TEXT("Body death uses the actor's own profile only"),
		ASMonsterAudio::GetTagLookup(ASMonsterAudioTags::Body_Death.GetTag()) == EASMonsterProfileLookup::Self);
	TestTrue(TEXT("Egg tags follow Instigator"),
		ASMonsterAudio::GetTagLookup(ASBossSpiderPresentationTags::Egg_Destroy.GetTag())
			== EASMonsterProfileLookup::OwnersAndInstigator);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHumanoidBossAudioTagsTest,
	"ApocalypseSurvival.Audio.HumanoidBoss.TagsResolveThroughProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHumanoidBossAudioTagsTest::RunTest(const FString& Parameters)
{
	const FGameplayTag Tags[] = {
		ASHumanoidBossAudioTags::Melee_WindupVoice, ASHumanoidBossAudioTags::Melee_Swing,
		ASHumanoidBossAudioTags::Melee_Impact, ASHumanoidBossAudioTags::Combo_WindupVoice,
		ASHumanoidBossAudioTags::Combo_Swing, ASHumanoidBossAudioTags::Combo_Impact,
		ASHumanoidBossAudioTags::Combo_Move, ASHumanoidBossAudioTags::Combo_HitSwoosh, ASHumanoidBossAudioTags::Kick_Hit, ASHumanoidBossAudioTags::Slam_Hit1,
		ASHumanoidBossAudioTags::Slam_Hit2, ASHumanoidBossAudioTags::Guard_Start,
		ASHumanoidBossAudioTags::Guard_Hit, ASHumanoidBossAudioTags::Guard_Break,
		ASHumanoidBossAudioTags::Jump_Launch, ASHumanoidBossAudioTags::Jump_Land,
		ASHumanoidBossAudioTags::Leap_WindupVoice, ASHumanoidBossAudioTags::Leap_Launch,
		ASHumanoidBossAudioTags::Leap_Land, ASHumanoidBossAudioTags::Charge_WindupVoice,
		ASHumanoidBossAudioTags::Charge_Launch, ASHumanoidBossAudioTags::Charge_Stop,
		ASHumanoidBossAudioTags::Charge_Wall, ASHumanoidBossAudioTags::Charge_Contact,
		ASHumanoidBossAudioTags::Uppercut_Swing, ASHumanoidBossAudioTags::Uppercut_Impact,
	};
	for (const FGameplayTag& Tag : Tags)
	{
		TestTrue(FString::Printf(TEXT("Tag %s is registered"), *Tag.ToString()), Tag.IsValid());
		TestTrue(FString::Printf(TEXT("Tag %s resolves through its owning boss profile"), *Tag.ToString()),
			ASMonsterAudio::GetTagLookup(Tag) == EASMonsterProfileLookup::OwnersAndInstigator);
	}

	UASMassMonsterAudioProfile* Profile = MakeProfile(EASMonsterAudioTier::Elite);
	FASMonsterTagSound Entry;
	Entry.Sound = NewObject<USoundWave>(GetTransientPackage());
	Profile->TagSounds.Add(ASHumanoidBossAudioTags::Melee_Swing, Entry);
	TestNotNull(TEXT("A configured giant tag resolves to its profile entry"),
		Profile->FindTagSound(ASHumanoidBossAudioTags::Melee_Swing));
	TestNull(TEXT("An unconfigured giant tag remains silent"),
		Profile->FindTagSound(ASHumanoidBossAudioTags::Melee_Impact));
	return true;
}

#endif
