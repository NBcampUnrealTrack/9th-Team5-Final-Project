#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASBossEncounter.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASBossHealthBarWidget.h"
#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Settings/ASBossIntroSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Widgets/Images/SImage.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "TimerManager.h"
#include "MapSystem/Vision/ASFogDisplayComponent.h"
#include "Engine/PostProcessVolume.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroFlightCurveTest,
	"ApocalypseSurvival.BossIntro.FlightCurve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroFlightCurveTest::RunTest(const FString& Parameters)
{
	const FVector Landing(100.0f, -50.0f, 25.0f);
	const FVector StartOffset(300.0f, 400.0f, 3500.0f);
	TestTrue(TEXT("Flight begins at the exact departure point"),
		AASBossEncounter::ComputeFlightLocation(Landing, StartOffset, 0.0f, 1.4f, 1500.0f).Equals(Landing + StartOffset));
	TestTrue(TEXT("Flight ends at the exact landing point"),
		AASBossEncounter::ComputeFlightLocation(Landing, StartOffset, 1.4f, 1.4f, 1500.0f).Equals(Landing));
	const FVector Midpoint = AASBossEncounter::ComputeFlightLocation(Landing, StartOffset, 0.7f, 1.4f, 1500.0f);
	TestEqual(TEXT("The arc reaches its linear midpoint height plus arc height"), Midpoint.Z, Landing.Z + 1750.0f + 1500.0f);
	TestFalse(TEXT("Flight midpoint contains no NaN"), Midpoint.ContainsNaN());
	TestTrue(TEXT("A nonpositive duration lands immediately"),
		AASBossEncounter::ComputeFlightLocation(Landing, StartOffset, 0.0f, 0.0f, 1500.0f).Equals(Landing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroShakeCurveTest,
	"ApocalypseSurvival.BossIntro.ShakeCurve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroShakeCurveTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("There is no shake before landing"), AASBossEncounter::ComputeBossIntroShake(-0.01f, 14.0f, 18.0f, 1.0f).IsZero());
	TestTrue(TEXT("Shake starts near its maximum amplitude"), FMath::IsNearlyEqual(
		AASBossEncounter::ComputeBossIntroShake(0.0f, 14.0f, 18.0f, 1.0f).Size(), 14.0f, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Shake ends after its duration"), AASBossEncounter::ComputeBossIntroShake(1.0f, 14.0f, 18.0f, 1.0f).IsZero());
	TestTrue(TEXT("Zero amplitude disables shake"), AASBossEncounter::ComputeBossIntroShake(0.1f, 0.0f, 18.0f, 1.0f).IsZero());
	float PreviousEnvelope = 14.0f;
	for (int32 Index = 1; Index <= 10; ++Index)
	{
		const float Time = Index / 10.0f;
		const float Envelope = 14.0f * (1.0f - Time);
		TestTrue(TEXT("The shake amplitude envelope decreases monotonically"), Envelope <= PreviousEnvelope);
		TestTrue(TEXT("The shake remains within its decreasing amplitude envelope"),
			AASBossEncounter::ComputeBossIntroShake(Time, 14.0f, 18.0f, 1.0f).Size() <= Envelope + KINDA_SMALL_NUMBER);
		PreviousEnvelope = Envelope;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroSettingsDefaultsTest,
	"ApocalypseSurvival.BossIntro.SettingsDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroSettingsDefaultsTest::RunTest(const FString& Parameters)
{
	const UASBossIntroSettings* Settings = GetDefault<UASBossIntroSettings>();
	// IntroDuration and the montage slots are tuned in DefaultGame.ini, so only their validity is checked.
	TestTrue(TEXT("Intro duration covers the flight"), Settings->IntroDuration >= Settings->FlightDuration + Settings->RoarStartDelay);
	TestEqual(TEXT("Flight duration default"), Settings->FlightDuration, 1.4f);
	TestEqual(TEXT("Flight start height default"), Settings->FlightStartHeight, 3500.0f);
	TestEqual(TEXT("Flight start distance default"), Settings->FlightStartDistance, 6000.0f);
	TestEqual(TEXT("Flight arc height default"), Settings->FlightArcHeight, 1500.0f);
	TestEqual(TEXT("Approach yaw default"), Settings->FlightApproachYawOffset, 0.0f);
	TestEqual(TEXT("Roar start delay default"), Settings->RoarStartDelay, 0.0f);
	TestEqual(TEXT("Roar play rate default"), Settings->RoarPlayRate, 1.0f);
	TestEqual(TEXT("Roar volume default"), Settings->RoarSoundVolumeMultiplier, 1.0f);
	TestTrue(TEXT("Roar sound defaults empty"), Settings->RoarSound.IsNull());
	TestTrue(TEXT("Landing sound defaults empty"), Settings->LandingSound.IsNull());
	TestEqual(TEXT("Shake amplitude default"), Settings->CameraShakeAmplitude, 14.0f);
	TestEqual(TEXT("Shake frequency default"), Settings->CameraShakeFrequency, 18.0f);
	TestEqual(TEXT("Shake duration default"), Settings->CameraShakeDuration, 1.0f);
	for (int32 Index = 0; Index <= 70; ++Index)
	{
		const float Elapsed = Index / 10.0f;
		TestTrue(TEXT("Camera blend stays within the intro range"), AASBossEncounter::GetCameraBlend(Elapsed) >= 0.0f
			&& AASBossEncounter::GetCameraBlend(Elapsed) <= 1.0f);
		TestTrue(TEXT("Health fill stays within the intro range"), AASBossEncounter::GetHealthFill(Elapsed) >= 0.0f
			&& AASBossEncounter::GetHealthFill(Elapsed) <= 1.0f);
	}
	TestEqual(TEXT("Camera blend is zero at the intro timeout"), AASBossEncounter::GetCameraBlend(Settings->IntroDuration), 0.0f);
	TestEqual(TEXT("Health fill is full at the intro timeout"), AASBossEncounter::GetHealthFill(Settings->IntroDuration), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroPauseTest,
	"ApocalypseSurvival.BossIntro.PauseAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroPauseTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("BossIntroPauseTest")));
	UWorld* World = Instance->GetWorld();
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	World->InitializeActorsForPlay(FURL());
	APlayerController* Player = World->SpawnActor<APlayerController>();
	Player->PlayerState = World->SpawnActor<APlayerState>();
	AASBossEncounter* Encounter = World->SpawnActor<AASBossEncounter>();
	AWorldSettings* Settings = World->GetWorldSettings();
	Settings->NotifyBeginPlay();
	bool bGameplayTimerFired = false;
	FTimerHandle GameplayTimer;
	World->GetTimerManager().SetTimer(GameplayTimer, [&bGameplayTimerFired]() { bGameplayTimerFired = true; }, 0.01f, false);
	TestTrue(TEXT("The introduction ticks while gameplay is paused"), Encounter->PrimaryActorTick.bTickEvenWhenPaused);
	Encounter->MulticastBeginIntro_Implementation(FVector::ZeroVector);
	TestTrue(TEXT("The introduction pauses the gameplay world"), World->IsPaused());
	TestTrue(TEXT("The renderer allows camera movement during the pause"), World->bIsCameraMoveableWhenPaused);
	Encounter->IntroStartTime = FPlatformTime::Seconds() - GetDefault<UASBossIntroSettings>()->IntroDuration - 0.1;
	const double PreviousGameTime = World->GetTimeSeconds();
	World->Tick(LEVELTICK_All, 0.1f);
	TestTrue(TEXT("Real time finishes the introduction even with zero gameplay delta"), Encounter->bIntroFinished);
	TestEqual(TEXT("Gameplay time does not advance during the introduction"), World->GetTimeSeconds(), PreviousGameTime);
	TestFalse(TEXT("Gameplay timers remain stopped"), bGameplayTimerFired);
	World->GetTimerManager().ClearTimer(GameplayTimer);
	TestFalse(TEXT("Finishing the introduction resumes gameplay"), World->IsPaused());
	TestFalse(TEXT("The paused-camera rendering flag is restored"), World->bIsCameraMoveableWhenPaused);
	Encounter = World->SpawnActor<AASBossEncounter>();

	APlayerState* PreviousPauser = World->SpawnActor<APlayerState>();
	Settings->SetPauserPlayerState(PreviousPauser);
	World->bIsCameraMoveableWhenPaused = true;
	Encounter->MulticastBeginIntro_Implementation(FVector::ZeroVector);
	Encounter->FinishLocalIntro();
	TestTrue(TEXT("An earlier pause is preserved"), Settings->GetPauserPlayerState() == PreviousPauser);
	TestTrue(TEXT("An existing paused-camera setting is preserved"), World->bIsCameraMoveableWhenPaused);
	Encounter->FinishLocalIntro();
	TestTrue(TEXT("Repeated cleanup preserves the previous pause"), Settings->GetPauserPlayerState() == PreviousPauser);
	Settings->SetPauserPlayerState(nullptr);

	TestEqual(TEXT("Health starts empty"), AASBossEncounter::GetHealthFill(0.0f), 0.0f);
	TestEqual(TEXT("Health waits for the camera"), AASBossEncounter::GetHealthFill(0.75f), 0.0f);
	TestEqual(TEXT("Health reaches halfway after one fill second"), AASBossEncounter::GetHealthFill(1.75f), 0.5f);
	TestEqual(TEXT("Health is full before the hold"), AASBossEncounter::GetHealthFill(2.75f), 1.0f);
	TestEqual(TEXT("Camera remains on the boss during the hold"), AASBossEncounter::GetCameraBlend(3.5f), 1.0f);
	TestEqual(TEXT("Camera returns exactly to its previous view"), AASBossEncounter::GetCameraBlend(GetDefault<UASBossIntroSettings>()->IntroDuration), 0.0f);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroReplicationRecoveryTest,
	"ApocalypseSurvival.BossIntro.ReplicationRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroReplicationRecoveryTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("BossIntroReplicationRecoveryTest")));
	UWorld* World = Instance->GetWorld();
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	World->InitializeActorsForPlay(FURL());
	APlayerController* Player = World->SpawnActor<APlayerController>();
	Player->PlayerState = World->SpawnActor<APlayerState>();
	AASBossEncounter* Encounter = World->SpawnActor<AASBossEncounter>();
	Encounter->IntroState = 1;
	Encounter->OnRep_IntroState();
	TestTrue(TEXT("Replicated state starts an intro without its multicast"), Encounter->bIntroStarted);
	TestFalse(TEXT("Presentation waits for a boss and local viewport"), Encounter->bLocalIntroActive);
	const double StartTime = Encounter->IntroStartTime;
	Encounter->MulticastBeginIntro_Implementation(FVector::ZeroVector);
	TestEqual(TEXT("A later multicast does not restart the intro timer"), Encounter->IntroStartTime, StartTime);
	Encounter->IntroState = 2;
	Encounter->OnRep_IntroState();
	TestTrue(TEXT("Replicated completion restores the world without its multicast"), Encounter->bIntroFinished);
	TestFalse(TEXT("Completion unpauses the world"), World->IsPaused());
	Encounter->MulticastBeginIntro_Implementation(FVector::ZeroVector);
	TestFalse(TEXT("A stale start cannot pause a completed encounter"), World->IsPaused());

	Encounter = World->SpawnActor<AASBossEncounter>();
	Encounter->IntroState = 2;
	Encounter->OnRep_IntroState();
	TestTrue(TEXT("Receiving only completion is supported"), Encounter->bIntroFinished);
	Encounter->Tick(0.0f);
	TestFalse(TEXT("A completed encounter does not restart while recovering its health bar"), Encounter->bIntroStarted);
	Player->Destroy();
	UClass* ControllerClass = LoadClass<AASPlayerController>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PlayerController.BP_PlayerController_C"));
	AASPlayerController* LocalController = ControllerClass ? World->SpawnActor<AASPlayerController>(ControllerClass) : nullptr;
	UClass* BossClass = LoadClass<AASMonsterCharacter>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss.BP_HumanoidBoss_C"));
	AASMonsterCharacter* Boss = BossClass ? World->SpawnActor<AASMonsterCharacter>(BossClass) : nullptr;
	if (TestNotNull(TEXT("Humanoid boss"), Boss))
	{
		Encounter = World->SpawnActor<AASBossEncounter>();
		Encounter->Boss = Boss;
		// This synthetic viewport can exercise the missing-asset path without an engine game layer.
		Encounter->bResolvedHealthBarClass = true;
		UASAbilitySystemComponent* ASC = Boss->GetASAbilitySystemComponent();
		if (TestNotNull(TEXT("Boss health source"), ASC))
		{
			ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetMaxHealthAttribute(), 100.0f);
			ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 45.0f);
		}
		Encounter->IntroState = 2;
		Encounter->OnRep_IntroState();
		TestFalse(TEXT("Health bar waits while the local viewport is missing"), Encounter->LegacyHealthBar.IsValid());
		UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
		Instance->GetWorldContext()->GameViewport = Viewport;
		Viewport->Init(*Instance->GetWorldContext(), Instance, false);
		const TSharedRef<SViewport> ViewportWidget = SNew(SViewport);
		const TSharedRef<FSceneViewport> SceneViewport = Viewport->CreateViewport(ViewportWidget);
		TestTrue(TEXT("The viewport client is bound to the test viewport"), Viewport->GetGameViewport() == &SceneViewport.Get());
		FString Error;
		ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
		if (TestNotNull(TEXT("Local player"), Local) && TestNotNull(TEXT("Local controller"), LocalController))
		{
			LocalController->SetPlayer(Local);
			Encounter->Tick(0.0f);
			TestTrue(TEXT("Completion without start recovers the health bar once the viewport is ready"), Encounter->LegacyHealthBar.IsValid());
			TestTrue(TEXT("Recovered health bar does not intercept gameplay input"), Encounter->LegacyHealthBar.IsValid() && Encounter->LegacyHealthBar->GetVisibility() == EVisibility::HitTestInvisible);
			UASBossHealthBarViewModel* Model = Encounter->HealthBarViewModel.Get();
			if (TestNotNull(TEXT("Recovered health bar model"), Model) && ASC)
			{
				TestEqual(TEXT("Recovered health bar displays current health"), Model->GetHealthFill(), 0.45f);
				TestEqual(TEXT("Recovery does not show a damage trail"), Model->GetDamageTrailFill(), 0.45f);

				ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 35.0f);
				Model->Advance(0.0);
				TestEqual(TEXT("Damage updates the main fill"), Model->GetHealthFill(), 0.35f);
				TestEqual(TEXT("Damage briefly retains the previous fill"), Model->GetDamageTrailFill(), 0.45f);
				Model->Advance(0.5);
				TestEqual(TEXT("The damage trail catches up to current health"), Model->GetDamageTrailFill(), 0.35f);

				ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 40.0f);
				Model->Advance(0.0);
				TestEqual(TEXT("Healing snaps the damage trail to current health"), Model->GetDamageTrailFill(), 0.40f);
			}
		}
		Encounter->Destroy();
	}

	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossCameraRestoreTest,
	"ApocalypseSurvival.BossIntro.RestoresFreeCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossCameraRestoreTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("BossIntroCameraTest")));
	UWorld* World = Instance->GetWorld();
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	World->InitializeActorsForPlay(FURL());
	APlayerController* Player = World->SpawnActor<APlayerController>();
	AActor* Target = World->SpawnActor<AActor>();
	Target->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
	AASPlayerCameraManager* Camera = World->SpawnActor<AASPlayerCameraManager>();
	Camera->InitializeFor(Player);
	Camera->SetViewTarget(Target);
	Camera->FocusLocation = FVector(1500.0f, -800.0f, 100.0f);
	Camera->ViewFocusLocation = FVector(1400.0f, -750.0f, 100.0f);
	Camera->TargetCameraDistance = 3000.0f;
	Camera->ViewCameraDistance = 2500.0f;
	Camera->LastViewTarget = Target;
	FTViewTarget View;
	View.Target = Target;
	Camera->UpdateViewTargetInternal(View, 0.0f);
	const FVector PreviousFocus = Camera->FocusLocation;
	const FMinimalViewInfo PreviousView = View.POV;
	Camera->FillCameraCache(PreviousView);
	Camera->BeginBossIntro(FVector(-4000.0f, 4000.0f, 100.0f));
	Camera->SetBossIntroBlend(1.0f);
	Camera->UpdateViewTargetInternal(View, 0.0f);
	TestFalse(TEXT("Introduction moves the camera away from the previous view"), View.POV.Location.Equals(PreviousView.Location));
	Camera->SetBossIntroFocus(FVector(-5000.0f, 4500.0f, 200.0f));
	Camera->SetBossIntroBlend(1.0f);
	const FVector PreviousIntroLocation = Camera->BossIntroView.Location;
	Camera->SetBossIntroShake(FVector(12.0f, -4.0f, 3.0f));
	TestTrue(TEXT("Shake offset applies only to the intro camera view"),
		Camera->BossIntroView.Location.Equals(PreviousIntroLocation + FVector(12.0f, -4.0f, 3.0f)));
	Camera->EndBossIntro();
	Camera->UpdateViewTargetInternal(View, 0.0f);
	TestTrue(TEXT("Camera returns to the exact previous position, not the pawn"), View.POV.Location.Equals(PreviousView.Location));
	TestTrue(TEXT("Camera rotation is preserved"), View.POV.Rotation.Equals(PreviousView.Rotation));
	TestEqual(TEXT("Camera field of view is preserved"), View.POV.FOV, PreviousView.FOV);
	TestTrue(TEXT("Free camera destination is preserved"), Camera->FocusLocation.Equals(PreviousFocus));
	TestEqual(TEXT("Requested zoom is preserved"), Camera->TargetCameraDistance, 3000.0f);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroRenderingTest,
	"ApocalypseSurvival.BossIntro.HealthBarPixelsWhilePaused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FASBossIntroRenderingTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("BossIntroRenderingTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	AASBossEncounter* Encounter = World->SpawnActor<AASBossEncounter>();
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	Encounter->InitializeHealthBarViewModel();
	Encounter->ResolveHealthBarClass();
	TSharedPtr<SWidget> HealthBar;
	if (Encounter->HealthBarWidgetClass)
	{
		Encounter->HealthBarWidget = CreateWidget<UASBossHealthBarWidget>(Instance, Encounter->HealthBarWidgetClass);
		if (TestNotNull(TEXT("Authored boss health bar"), Encounter->HealthBarWidget.Get()))
		{
			Encounter->HealthBarWidget->SetViewModel(Encounter->HealthBarViewModel);
			HealthBar = Encounter->HealthBarWidget->TakeWidget();
		}
	}
	else
	{
		Encounter->BuildLegacyHealthBar();
		HealthBar = Encounter->LegacyHealthBar;
	}
	FWidgetRenderer Renderer(false, true);
	TArray<int32> FilledPixelCounts;
	const float ElapsedTimes[] = {0.75f, 1.75f, 2.75f};
	for (int32 Index = 0; HealthBar && Index < UE_ARRAY_COUNT(ElapsedTimes); ++Index)
	{
		Encounter->UpdateLocalIntro(ElapsedTimes[Index]);
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(HealthBar.ToSharedRef(), FVector2D(800.0f, 150.0f));
		TArray<FColor> Pixels;
		if (!Target || !Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels))
		{
			AddError(TEXT("Could not read the rendered boss health bar"));
			break;
		}
		int32 FilledPixels = 0;
		for (const FColor& Pixel : Pixels)
		{
			if (Pixel.R > 40 && Pixel.R > Pixel.G * 2 && Pixel.R > Pixel.B * 2) ++FilledPixels;
		}
		FilledPixelCounts.Add(FilledPixels);
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(800, 150, Pixels, Png);
		const FString Path = FPaths::ProjectSavedDir() / FString::Printf(TEXT("Automation/BossHealth-%d.png"), Index * 50);
		FFileHelper::SaveArrayToFile(Png, *Path);
		AddInfo(FString::Printf(TEXT("Health %d%%: %d filled pixels"), Index * 50, FilledPixels));
	}
	if (FilledPixelCounts.Num() == 3)
	{
		TestEqual(TEXT("Empty health bar contains no red fill"), FilledPixelCounts[0], 0);
		TestTrue(TEXT("Half health visibly fills the bar"), FilledPixelCounts[1] > 1000);
		TestTrue(TEXT("Full health visibly fills twice the area of half health"),
			FMath::Abs(FilledPixelCounts[2] - FilledPixelCounts[1] * 2) < 200);
	}
	TestTrue(TEXT("Rendering the UI does not unpause gameplay"), World->IsPaused());
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Encounter->RemoveHealthBar();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroFogTest,
	"ApocalypseSurvival.BossIntro.LocalFogRevealAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FASBossIntroFogTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	AActor* Owner = World->SpawnActor<AActor>();
	UASFogDisplayComponent* Fog = NewObject<UASFogDisplayComponent>(Owner);
	Fog->WorldFogVolume = World->SpawnActor<APostProcessVolume>();
	Fog->WorldFogVolume->BlendWeight = 0.7f;
	Fog->ExploredCells.Init(0, 64);
	Fog->VisibleCells.Init(0, 64);
	Fog->ShownAlpha.Init(235, 64);
	const TArray<uint8> PreviousExplored = Fog->ExploredCells;
	const TArray<uint8> PreviousVisible = Fog->VisibleCells;
	const TArray<uint8> PreviousAlpha = Fog->ShownAlpha;
	const FVector Center(2500.0f, -1000.0f, 100.0f);
	Fog->SetBossIntroActive(true, Center);
	const FVector2D Center2D(Center.X, Center.Y);
	TestEqual(TEXT("The whole-map fog remains enabled"), Fog->WorldFogVolume->BlendWeight, 0.7f);
	TestEqual(TEXT("Boss center is clear"), Fog->GetBossIntroFogOpacityScale(Center2D), 0.0f);
	TestEqual(TEXT("The inner 500cm is clear"), Fog->GetBossIntroFogOpacityScale(Center2D + FVector2D(500.0f, 0.0f)), 0.0f);
	const float SoftEdge = Fog->GetBossIntroFogOpacityScale(Center2D + FVector2D(550.0f, 0.0f));
	TestTrue(TEXT("The outer edge fades smoothly"), SoftEdge > 0.0f && SoftEdge < 1.0f);
	TestEqual(TEXT("Fog beyond 600cm stays unchanged"), Fog->GetBossIntroFogOpacityScale(Center2D + FVector2D(601.0f, 0.0f)), 1.0f);
	TestTrue(TEXT("Introduction does not explore the map"), Fog->ExploredCells == PreviousExplored);
	TestTrue(TEXT("Introduction does not change logical enemy visibility"), Fog->VisibleCells == PreviousVisible);
	TestTrue(TEXT("Introduction preserves the original fog mask"), Fog->ShownAlpha == PreviousAlpha);
	Fog->SetBossIntroActive(false);
	TestEqual(TEXT("Original fog returns at the boss center"), Fog->GetBossIntroFogOpacityScale(Center2D), 1.0f);
	TestEqual(TEXT("Restoring does not change the world fog weight"), Fog->WorldFogVolume->BlendWeight, 0.7f);

	// Render the uploaded texture too, so swapped world/grid axes cannot pass the radius checks alone.
	Fog->ResolutionX = 64;
	Fog->ResolutionY = 64;
	Fog->FogWorldMin = FVector2D(-3200.0f, -3200.0f);
	Fog->FogWorldMax = FVector2D(3200.0f, 3200.0f);
	Fog->ShownAlpha.Init(235, 64 * 64);
	Fog->VisibleCells.Init(0, 64 * 64);
	Fog->FogTexture = UTexture2D::CreateTransient(64, 64, PF_B8G8R8A8);
	Fog->FogTexture->SRGB = false;
	Fog->FogTexture->UpdateResource();
	Fog->SetBossIntroActive(true, FVector(1000.0f, 1500.0f, 0.0f));
	FSlateBrush Brush;
	Brush.SetResourceObject(Fog->FogTexture);
	Brush.ImageSize = FVector2D(64.0f, 64.0f);
	Brush.DrawAs = ESlateBrushDrawType::Image;
	const TSharedRef<SImage> Image = SNew(SImage).Image(&Brush);
	FWidgetRenderer Renderer(false, true);
	auto ReadPixels = [&]()
	{
		TArray<FColor> Pixels;
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Image, FVector2D(64.0f, 64.0f));
		if (Target) Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		return Pixels;
	};
	TArray<FColor> Pixels = ReadPixels();
	if (TestEqual(TEXT("Fog texture rendered"), Pixels.Num(), 64 * 64))
	{
		TestTrue(TEXT("Uploaded pixels clear the boss location"), Pixels[22 * 64 + 47].A < 20);
		TestTrue(TEXT("Uploaded pixels preserve distant fog"), Pixels[0].A > 200);
		TestTrue(TEXT("World axes are mapped to the correct texture coordinates"), Pixels[47 * 64 + 22].A > 200);
	}
	Fog->SetBossIntroActive(false);
	Pixels = ReadPixels();
	if (Pixels.Num() == 64 * 64)
	{
		TestTrue(TEXT("Uploaded pixels restore fog after the introduction"), Pixels[22 * 64 + 47].A > 200);
	}
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroLandingTimingTest,
	"ApocalypseSurvival.BossIntro.LandingTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroLandingTimingTest::RunTest(const FString& Parameters)
{
	// Frame 30 (0.5 s) is held; frame 45 (0.75 s) must hit at touchdown 1.4 s into the flight.
	TestEqual(TEXT("Playback resumes early enough for the hit to land at touchdown"),
		AASBossEncounter::GetLandingMontageStartTime(1.4f, 0.75f, 0.5f, 0.5f), 0.9f);
	TestTrue(TEXT("Normal speed resumes 0.25 s before touchdown"), FMath::IsNearlyEqual(
		AASBossEncounter::GetLandingMontageStartTime(1.4f, 0.75f, 0.5f, 1.0f), 1.15f, KINDA_SMALL_NUMBER));
	TestEqual(TEXT("A hit time before the start position resumes at touchdown"),
		AASBossEncounter::GetLandingMontageStartTime(1.4f, 0.2f, 0.5f, 1.0f), 1.4f);
	TestEqual(TEXT("A flight shorter than the lead time never resumes before the start"),
		AASBossEncounter::GetLandingMontageStartTime(0.1f, 0.75f, 0.0f, 1.0f), 0.0f);
	TestEqual(TEXT("Invalid input resumes immediately"),
		AASBossEncounter::GetLandingMontageStartTime(NAN, 0.75f, 0.5f, 1.0f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroProfileSelectionTest,
	"ApocalypseSurvival.BossIntro.ProfileSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroProfileSelectionTest::RunTest(const FString& Parameters)
{
	const UASBossIntroSettings* Settings = GetDefault<UASBossIntroSettings>();
	const FASBossIntroProfile DefaultProfile = Settings->GetDefaultProfile();
	TestEqual(TEXT("Default duration preserves the flat setting"), DefaultProfile.IntroDuration, Settings->IntroDuration);
	TestEqual(TEXT("Default flight duration preserves the flat setting"), DefaultProfile.FlightDuration, Settings->FlightDuration);
	TestEqual(TEXT("Default flight height preserves the flat setting"), DefaultProfile.FlightStartHeight, Settings->FlightStartHeight);
	TestEqual(TEXT("Default flight distance preserves the flat setting"), DefaultProfile.FlightStartDistance, Settings->FlightStartDistance);
	TestEqual(TEXT("Default flight arc preserves the flat setting"), DefaultProfile.FlightArcHeight, Settings->FlightArcHeight);
	TestEqual(TEXT("Default yaw preserves the flat setting"), DefaultProfile.FlightApproachYawOffset, Settings->FlightApproachYawOffset);
	TestTrue(TEXT("Default flight montage preserves the flat setting"), DefaultProfile.FlightMontage.ToSoftObjectPath() == Settings->FlightMontage.ToSoftObjectPath());
	TestEqual(TEXT("Default flight montage rate preserves the flat setting"), DefaultProfile.FlightMontagePlayRate, Settings->FlightMontagePlayRate);
	TestTrue(TEXT("Default landing montage preserves the flat setting"), DefaultProfile.LandingMontage.ToSoftObjectPath() == Settings->LandingMontage.ToSoftObjectPath());
	TestEqual(TEXT("Default landing start preserves the flat setting"), DefaultProfile.LandingMontageStartTime, Settings->LandingMontageStartTime);
	TestEqual(TEXT("Default landing impact preserves the flat setting"), DefaultProfile.LandingMontageImpactTime, Settings->LandingMontageImpactTime);
	TestEqual(TEXT("Default landing rate preserves the flat setting"), DefaultProfile.LandingMontagePlayRate, Settings->LandingMontagePlayRate);
	TestEqual(TEXT("Default slowdown time preserves the flat setting"), DefaultProfile.LandingMontageSlowdownTime, Settings->LandingMontageSlowdownTime);
	TestEqual(TEXT("Default slowdown rate preserves the flat setting"), DefaultProfile.LandingMontageSlowRate, Settings->LandingMontageSlowRate);
	TestTrue(TEXT("Default sheathe montage preserves the flat setting"), DefaultProfile.SheatheMontage.ToSoftObjectPath() == Settings->SheatheMontage.ToSoftObjectPath());
	TestEqual(TEXT("Default sheathe rate preserves the flat setting"), DefaultProfile.SheatheMontagePlayRate, Settings->SheatheMontagePlayRate);
	TestTrue(TEXT("Default follow-up montage preserves the flat setting"), DefaultProfile.RoarMontage.ToSoftObjectPath() == Settings->RoarMontage.ToSoftObjectPath());
	TestEqual(TEXT("Default follow-up delay preserves the flat setting"), DefaultProfile.RoarStartDelay, Settings->RoarStartDelay);
	TestEqual(TEXT("Default follow-up rate preserves the flat setting"), DefaultProfile.RoarPlayRate, Settings->RoarPlayRate);
	TestTrue(TEXT("Default follow-up sound preserves the flat setting"), DefaultProfile.RoarSound.ToSoftObjectPath() == Settings->RoarSound.ToSoftObjectPath());
	TestEqual(TEXT("Default sound volume preserves the flat setting"), DefaultProfile.RoarSoundVolumeMultiplier, Settings->RoarSoundVolumeMultiplier);
	TestTrue(TEXT("Default landing sound preserves the flat setting"), DefaultProfile.LandingSound.ToSoftObjectPath() == Settings->LandingSound.ToSoftObjectPath());
	TestEqual(TEXT("Default shake amplitude preserves the flat setting"), DefaultProfile.CameraShakeAmplitude, Settings->CameraShakeAmplitude);
	TestEqual(TEXT("Default shake frequency preserves the flat setting"), DefaultProfile.CameraShakeFrequency, Settings->CameraShakeFrequency);
	TestEqual(TEXT("Default shake duration preserves the flat setting"), DefaultProfile.CameraShakeDuration, Settings->CameraShakeDuration);
	TestEqual(TEXT("Default phase fallback preserves the flat setting"), DefaultProfile.bFallbackToPhaseTransitionMontage, Settings->bFallbackToPhaseTransitionMontage);

	TestTrue(TEXT("The boss is snapped to the landing point while the intro runs"), AASBossEncounter::ShouldSnapBossToLanding(true, false));
	TestFalse(TEXT("A finished intro never snaps the boss back (e.g. boss death mid-fight)"), AASBossEncounter::ShouldSnapBossToLanding(true, true));
	TestFalse(TEXT("An intro that never started never snaps the boss"), AASBossEncounter::ShouldSnapBossToLanding(false, false));
	TestEqual(TEXT("A missing boss falls back to the default profile"), Settings->ResolveProfile(nullptr).IntroDuration, DefaultProfile.IntroDuration);
	const FASBossIntroProfile Stationary = Settings->GetStationaryProfile();
	TestEqual(TEXT("The stationary profile starts at the landing point"), Stationary.FlightStartHeight + Stationary.FlightStartDistance + Stationary.FlightArcHeight, 0.0f);
	TestEqual(TEXT("The stationary profile has no camera shake"), Stationary.CameraShakeAmplitude, 0.0f);
	TestTrue(TEXT("The stationary profile has no montages or sounds"), Stationary.LandingMontage.IsNull() && Stationary.RoarMontage.IsNull()
		&& Stationary.SheatheMontage.IsNull() && Stationary.FlightMontage.IsNull() && Stationary.RoarSound.IsNull() && Stationary.LandingSound.IsNull());
	TestEqual(TEXT("The stationary profile keeps the original 4.5 second introduction"), Stationary.IntroDuration, 4.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossIntroReverseLandingTimingTest,
	"ApocalypseSurvival.BossIntro.ReverseLandingTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossIntroReverseLandingTimingTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Reverse montage resumes so the impact frame lands at touchdown"), FMath::IsNearlyEqual(
		AASBossEncounter::GetLandingMontageStartTime(1.2f, 0.24f, 0.967f, -1.0f), 0.473f, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Positive playback timing remains unchanged"), FMath::IsNearlyEqual(
		AASBossEncounter::GetLandingMontageStartTime(1.4f, 0.75f, 0.5f, 1.0f), 1.15f, KINDA_SMALL_NUMBER));
	return true;
}

#endif
