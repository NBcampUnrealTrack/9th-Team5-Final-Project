#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderEgg.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterAudioSettings.h"
#include "Mass/Monster/Audio/ASMonsterCameraShakeLibrary.h"
#include "Mass/Monster/Audio/ASMonsterImpactCameraShake.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace
{
	constexpr EAutomationTestFlags ShakeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	UClass* FindConfiguredBossSpiderClass()
	{
		for (const FASMonsterActorAudioBinding& Binding : GetDefault<UASMonsterAudioSettings>()->ActorAudioProfiles)
		{
			UClass* Class = Binding.ActorClass.LoadSynchronous();
			const AASMonsterCharacter* Monster = Class ? Cast<AASMonsterCharacter>(Class->GetDefaultObject()) : nullptr;
			const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
			if (Definition && Cast<UASBossSpiderPatternSet>(Definition->PatternSet.Get()))
			{
				return Class;
			}
		}
		return nullptr;
	}

	UWorld* CreateShakeTestWorld(UClass* BossClass, UASMassMonsterAudioProfile* Profile)
	{
		FASMonsterActorAudioBinding Binding;
		Binding.ActorClass = BossClass;
		Binding.Profile = Profile;
		const TGuardValue<TArray<FASMonsterActorAudioBinding>> OverrideBindings(
			GetMutableDefault<UASMonsterAudioSettings>()->ActorAudioProfiles, {Binding});
		return UWorld::CreateWorld(EWorldType::Game, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeFalloffTest,
	"ApocalypseSurvival.Monster.CameraShake.Falloff.XYOnly", ShakeTestFlags)

bool FASMonsterCameraShakeFalloffTest::RunTest(const FString& Parameters)
{
	FASMonsterCameraShakeEntry Entry;
	Entry.InnerRadius = 500.0f;
	Entry.OuterRadius = 1800.0f;
	double Distance;
	TestEqual(TEXT("Vertical distance does not affect the inner radius"),
		ASMonsterCameraShake::CalculateFalloff(Entry, FVector(300.0, 0.0, 2000.0), FVector::ZeroVector, Distance), 1.0f);
	TestEqual(TEXT("Falloff is linear between radii"),
		ASMonsterCameraShake::CalculateFalloff(Entry, FVector(1150.0, 0.0, 0.0), FVector::ZeroVector, Distance), 0.5f);
	TestEqual(TEXT("Outside the outer radius the shake has zero scale"),
		ASMonsterCameraShake::CalculateFalloff(Entry, FVector(2000.0, 0.0, 0.0), FVector::ZeroVector, Distance), 0.0f);
	return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeSendTest,
	"ApocalypseSurvival.Monster.CameraShake.Send.ShakeOnlyTag", ShakeTestFlags)

bool FASMonsterCameraShakeSendTest::RunTest(const FString& Parameters)
{
	UClass* BossClass = FindConfiguredBossSpiderClass();
	if (!TestNotNull(TEXT("Configured boss spider class"), BossClass))
	{
		return false;
	}

	const FGameplayTag ShakeOnly = ASBossSpiderPresentationTags::PoisonOrb_Fire.GetTag();
	const FGameplayTag Unconfigured = ASBossSpiderPresentationTags::CeilingSlam_Land.GetTag();
	UASMassMonsterAudioProfile* Profile = NewObject<UASMassMonsterAudioProfile>();
	Profile->CameraShakes.Add(ShakeOnly).ShakeClass = UASMonsterImpactCameraShake::StaticClass();
	UWorld* World = CreateShakeTestWorld(BossClass, Profile);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	AASMonsterCharacter* Boss = World->SpawnActor<AASMonsterCharacter>(BossClass);
	if (!TestNotNull(TEXT("Boss sender"), Boss))
	{
		return false;
	}
	TestFalse(TEXT("The test tag has no sound"), UASMonsterAudioDirector::HasActorCue(Boss, ShakeOnly));

	UFunction* Multicast = Boss->FindFunction(TEXT("MulticastPlayMonsterAudioCue"));
	if (!TestNotNull(TEXT("Existing multicast"), Multicast))
	{
		return false;
	}
	TestTrue(TEXT("The existing RPC is a reliable multicast"),
		Multicast->HasAllFunctionFlags(FUNC_Net | FUNC_NetMulticast | FUNC_NetReliable));

	int32 SendCount = 0;
	FOnProcessEvent PreviousHook = AActor::ProcessEventDelegate;
	ON_SCOPE_EXIT { AActor::ProcessEventDelegate = MoveTemp(PreviousHook); };
	AActor::ProcessEventDelegate.BindLambda([&](AActor* Actor, UFunction* Function, void* Args)
	{
		if (Actor == Boss && Function == Multicast)
		{
			++SendCount;
			return true;
		}
		return PreviousHook.IsBound() && PreviousHook.Execute(Actor, Function, Args);
	});

	Boss->SendMonsterAudioCue(ShakeOnly, EASMonsterAudioCueKind::LoopStart, FVector::ZeroVector);
	TestEqual(TEXT("Shake-only cue invokes multicast once"), SendCount, 1);
	Boss->SendMonsterAudioCue(Unconfigured, EASMonsterAudioCueKind::Play, FVector::ZeroVector);
	TestEqual(TEXT("A cue without sound or shake does not invoke multicast"), SendCount, 1);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeCueKindTest,
	"ApocalypseSurvival.Monster.CameraShake.Kind.LoopStop", ShakeTestFlags)

bool FASMonsterCameraShakeCueKindTest::RunTest(const FString& Parameters)
{
	const FGameplayTag Fire = ASBossSpiderPresentationTags::PoisonOrb_Fire.GetTag();
	TestTrue(TEXT("Poison Orb Add starts a shake"), ASMonsterCameraShake::IsStartCue(Fire, EASMonsterAudioCueKind::LoopStart));
	TestFalse(TEXT("Poison Orb Remove does not start a shake"), ASMonsterCameraShake::IsStartCue(Fire, EASMonsterAudioCueKind::LoopStop));
	TestFalse(TEXT("Poison Orb Execute does not start a shake"), ASMonsterCameraShake::IsStartCue(Fire, EASMonsterAudioCueKind::Play));
	TestTrue(TEXT("Ordinary one-shot cues can start a shake"), ASMonsterCameraShake::IsStartCue(
		ASBossSpiderPresentationTags::CeilingSlam_Land.GetTag(), EASMonsterAudioCueKind::Play));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeIndexScaleTest,
	"ApocalypseSurvival.Monster.CameraShake.Index.Scale", ShakeTestFlags)

bool FASMonsterCameraShakeIndexScaleTest::RunTest(const FString& Parameters)
{
	FASMonsterCameraShakeEntry Entry;
	Entry.IndexBase = 1;
	Entry.ScalePerIndexMultiplier = 0.8f;
	TestEqual(TEXT("First wave uses full scale"), ASMonsterCameraShake::CalculateIndexScale(Entry, 1), 1.0f);
	TestEqual(TEXT("Second wave uses one multiplier"), ASMonsterCameraShake::CalculateIndexScale(Entry, 2), 0.8f);
	TestEqual(TEXT("Third wave uses two multipliers"), ASMonsterCameraShake::CalculateIndexScale(Entry, 3), 0.64f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeFirstIndexTest,
	"ApocalypseSurvival.Monster.CameraShake.Index.OnlyFirst", ShakeTestFlags)

bool FASMonsterCameraShakeFirstIndexTest::RunTest(const FString& Parameters)
{
	FASMonsterCameraShakeEntry Entry;
	Entry.IndexBase = 0;
	Entry.bOnlyFirstIndex = true;
	TestTrue(TEXT("First fissure step is accepted"), ASMonsterCameraShake::PassesIndexFilter(Entry, 0));
	TestFalse(TEXT("Second fissure step is rejected"), ASMonsterCameraShake::PassesIndexFilter(Entry, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeOverlapTest,
	"ApocalypseSurvival.Monster.CameraShake.Overlap.Replace", ShakeTestFlags)

bool FASMonsterCameraShakeOverlapTest::RunTest(const FString& Parameters)
{
	constexpr float ExistingScale = 1.0f;
	constexpr float ShakeDuration = 0.6f;
	constexpr float ReplaceRatio = 1.0f;
	constexpr double Elapsed = 0.3;
	TestFalse(TEXT("Weaker shake is rejected"),
		ASMonsterCameraShake::CanReplaceShake(0.4f, ExistingScale, Elapsed, ShakeDuration, ReplaceRatio));
	TestTrue(TEXT("Stronger shake replaces the current shake"),
		ASMonsterCameraShake::CanReplaceShake(0.6f, ExistingScale, Elapsed, ShakeDuration, ReplaceRatio));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeIntervalTest,
	"ApocalypseSurvival.Monster.CameraShake.MinInterval", ShakeTestFlags)

bool FASMonsterCameraShakeIntervalTest::RunTest(const FString& Parameters)
{
	constexpr double LastPlayedAt = 1.0;
	constexpr float MinInterval = 0.3f;
	TestFalse(TEXT("The same tag is rejected before its interval"),
		ASMonsterCameraShake::CanPlayForInterval(LastPlayedAt + 0.1, LastPlayedAt, MinInterval));
	TestTrue(TEXT("The same tag is accepted after its interval"),
		ASMonsterCameraShake::CanPlayForInterval(LastPlayedAt + 0.35, LastPlayedAt, MinInterval));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonsterCameraShakeOwnBodyTest,
	"ApocalypseSurvival.Monster.CameraShake.BodyTag.OwnClassOnly", ShakeTestFlags)

bool FASMonsterCameraShakeOwnBodyTest::RunTest(const FString& Parameters)
{
	UClass* BossClass = FindConfiguredBossSpiderClass();
	if (!TestNotNull(TEXT("Configured boss spider class"), BossClass))
	{
		return false;
	}
	const UASMonsterPatternSet* PatternSet = BossClass->GetDefaultObject<AASMonsterCharacter>()->GetMonsterDefinition()->PatternSet;
	FASResolvedMonsterPatternSet ResolvedPatterns;
	if (!TestTrue(TEXT("Boss pattern set resolves"), PatternSet->ResolvePatternSet(ResolvedPatterns)))
	{
		return false;
	}

	TSubclassOf<AASBossSpiderEgg> EggClass;
	for (const FASMonsterPatternEntry& Pattern : ResolvedPatterns.PatternEntries)
	{
		if (const FASBossSpiderEggSummonConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderEggSummonConfig>())
		{
			EggClass = Config->EggActorClass;
			break;
		}
	}
	if (!TestNotNull(TEXT("Configured boss spider egg class"), EggClass.Get()))
	{
		return false;
	}

	const FGameplayTag Death = ASMonsterAudioTags::Body_Death.GetTag();
	const FGameplayTag Ring = ASMonsterAudioTags::Attack_RingBurst.GetTag();
	UASMassMonsterAudioProfile* Profile = NewObject<UASMassMonsterAudioProfile>();
	Profile->CameraShakes.Add(Death).ShakeClass = UASMonsterImpactCameraShake::StaticClass();
	Profile->CameraShakes.Add(Ring).ShakeClass = UASMonsterImpactCameraShake::StaticClass();
	UWorld* World = CreateShakeTestWorld(BossClass, Profile);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AASMonsterCharacter* Boss = World->SpawnActor<AASMonsterCharacter>(BossClass);
	if (!TestNotNull(TEXT("Boss owner"), Boss))
	{
		return false;
	}
	FActorSpawnParameters EggParams;
	EggParams.Owner = Boss;
	EggParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AASBossSpiderEgg* Egg = World->SpawnActor<AASBossSpiderEgg>(EggClass.Get(), EggParams);
	if (!TestNotNull(TEXT("Owned egg"), Egg))
	{
		return false;
	}

	TestTrue(TEXT("Boss resolves its death shake"), UASMonsterCameraShakeLibrary::HasActorCameraShake(Boss, Death));
	TestTrue(TEXT("Ordinary tags can resolve the owner's profile"), UASMonsterCameraShakeLibrary::HasActorCameraShake(Egg, Ring));
	TestFalse(TEXT("Egg cannot resolve the owner's death shake"), UASMonsterCameraShakeLibrary::HasActorCameraShake(Egg, Death));
	return true;
}

#endif
