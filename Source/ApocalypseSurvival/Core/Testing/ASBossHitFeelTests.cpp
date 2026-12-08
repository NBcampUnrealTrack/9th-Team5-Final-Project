#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASBossHitFeelSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHitFeelShouldTriggerTest,
	"ApocalypseSurvival.BossHitFeel.ShouldTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHitFeelShouldTriggerTest::RunTest(const FString& Parameters)
{
	UASBossHitFeelSettings* Settings = NewObject<UASBossHitFeelSettings>();
	TestFalse(TEXT("Damage below MinDamage is ignored"), Settings->ShouldTrigger(0.99f, 1.0, 0.0));
	TestTrue(TEXT("Damage at MinDamage triggers"), Settings->ShouldTrigger(1.0f, 1.0, 0.0));
	TestFalse(TEXT("The minimum trigger interval is enforced"), Settings->ShouldTrigger(2.0f, 1.079, 1.0));
	TestTrue(TEXT("A trigger is allowed when the minimum interval has elapsed"), Settings->ShouldTrigger(2.0f, 1.08, 1.0));
	Settings->bEnabled = false;
	TestFalse(TEXT("Disabled settings do not trigger"), Settings->ShouldTrigger(2.0f, 2.0, 0.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHitFeelResolveScalesTest,
	"ApocalypseSurvival.BossHitFeel.ResolveScales",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHitFeelResolveScalesTest::RunTest(const FString& Parameters)
{
	UASBossHitFeelSettings* Settings = NewObject<UASBossHitFeelSettings>();
	TestEqual(TEXT("Attacking hit stop is skipped at zero scale"), Settings->ResolveHitStopDuration(true), 0.0f);
	TestEqual(TEXT("Attacking flicker uses its configured scale"), Settings->ResolveFlickerPlayRate(true), 0.5f);
	TestEqual(TEXT("Non-attacking hit stop uses its base duration"), Settings->ResolveHitStopDuration(false), 0.05f);
	TestEqual(TEXT("Non-attacking flicker uses its base playback rate"), Settings->ResolveFlickerPlayRate(false), 1.0f);
	Settings->bHitStopEnabled = false;
	Settings->bFlickerEnabled = false;
	TestEqual(TEXT("Disabled hit stop resolves to zero"), Settings->ResolveHitStopDuration(false), 0.0f);
	TestEqual(TEXT("Disabled flicker resolves to zero"), Settings->ResolveFlickerPlayRate(false), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHitFeelFlashIntensityTest,
	"ApocalypseSurvival.BossHitFeel.FlashIntensity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHitFeelFlashIntensityTest::RunTest(const FString& Parameters)
{
	UASBossHitFeelSettings* Settings = NewObject<UASBossHitFeelSettings>();
	TestEqual(TEXT("Default flash intensity is returned"), Settings->ResolveFlashIntensity(false), 1.5f);
	TestEqual(TEXT("Attacking flash intensity uses its configured scale"), Settings->ResolveFlashIntensity(true), 0.75f);
	Settings->AttackingFlashScale = 0.0f;
	TestEqual(TEXT("Attacking flash is skipped at zero scale"), Settings->ResolveFlashIntensity(true), 0.0f);
	Settings->bHitStopFlashEnabled = false;
	TestEqual(TEXT("Disabled hit stop flash resolves to zero"), Settings->ResolveFlashIntensity(false), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHitFeelPickFlickerEntryTest,
	"ApocalypseSurvival.BossHitFeel.PickFlickerEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHitFeelPickFlickerEntryTest::RunTest(const FString& Parameters)
{
	TArray<FASBossHitFlickerEntry> Entries;
	FASBossHitFlickerEntry Head;
	Head.Label = TEXT("Head");
	Head.Montage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/Test/AM_Head.AM_Head")));
	Head.Weight = 1.0f;
	Entries.Add(Head);
	FASBossHitFlickerEntry UpperBody;
	UpperBody.Label = TEXT("UpperBody");
	UpperBody.Montage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(TEXT("/Game/Test/AM_UpperBody.AM_UpperBody")));
	UpperBody.Weight = 3.0f;
	Entries.Add(UpperBody);

	TestEqual(TEXT("The first weighted range selects the head entry"), UASBossHitFeelSettings::PickFlickerEntry(Entries, 0.0f), 0);
	TestEqual(TEXT("The second weighted range selects the upper body entry"), UASBossHitFeelSettings::PickFlickerEntry(Entries, 0.25f), 1);
	TestEqual(TEXT("The final random boundary selects the last positive entry"), UASBossHitFeelSettings::PickFlickerEntry(Entries, 1.0f), 1);
	Entries.Reset();
	TestEqual(TEXT("An empty list has no selection"), UASBossHitFeelSettings::PickFlickerEntry(Entries, 0.5f), INDEX_NONE);
	Entries.Add(FASBossHitFlickerEntry());
	TestEqual(TEXT("Entries without montages have no selection"), UASBossHitFeelSettings::PickFlickerEntry(Entries, 0.5f), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHitFeelSettingsDefaultsTest,
	"ApocalypseSurvival.BossHitFeel.SettingsDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHitFeelSettingsDefaultsTest::RunTest(const FString& Parameters)
{
	const UASBossHitFeelSettings* Settings = GetDefault<UASBossHitFeelSettings>();
	TestTrue(TEXT("Hit stop duration is within its clamp range"), Settings->HitStopDuration >= 0.0f && Settings->HitStopDuration <= 0.3f);
	TestTrue(TEXT("Hit stop dilation is within its clamp range"), Settings->HitStopTimeDilation >= 0.01f && Settings->HitStopTimeDilation <= 1.0f);
	TestTrue(TEXT("Flicker play rate is within its clamp range"), Settings->FlickerPlayRate >= 0.1f && Settings->FlickerPlayRate <= 4.0f);
	TestTrue(TEXT("Attacking scales are within their clamp ranges"), Settings->AttackingHitStopScale >= 0.0f && Settings->AttackingHitStopScale <= 1.0f
		&& Settings->AttackingFlickerScale >= 0.0f && Settings->AttackingFlickerScale <= 1.0f);
	TestTrue(TEXT("Flash settings are within their clamp ranges"), Settings->HitStopFlashDuration >= 0.01f && Settings->HitStopFlashDuration <= 1.0f
		&& Settings->HitStopFlashIntensity >= 0.0f && Settings->HitStopFlashIntensity <= 5.0f
		&& Settings->AttackingFlashScale >= 0.0f && Settings->AttackingFlashScale <= 1.0f);
	TestTrue(TEXT("All intervals and durations are nonnegative"), Settings->MinDamage >= 0.0f && Settings->MinTriggerInterval >= 0.0f
		&& Settings->HitStopMinInterval >= 0.0f && Settings->HitStopMaxDuration >= 0.0f
		&& Settings->FlickerBlendInTime >= 0.0f && Settings->FlickerBlendOutTime >= 0.0f && Settings->FlickerMinInterval >= 0.0f);
	return true;
}

#endif
