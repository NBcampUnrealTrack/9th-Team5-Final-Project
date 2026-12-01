#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCameraAudioFocusTest,
	"ApocalypseSurvival.Camera.AudioListenerFollowsFocus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCameraAudioFocusTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("CameraAudioFocusTest")));
	UWorld* World = Instance->GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	World->InitializeActorsForPlay(FURL());
	APlayerController* Player = World->SpawnActor<APlayerController>();
	AASPlayerCameraManager* Camera = World->SpawnActor<AASPlayerCameraManager>();
	AStaticMeshActor* Pawn = World->SpawnActor<AStaticMeshActor>(FVector(500.0, 500.0, 100.0), FRotator::ZeroRotator);
	const auto Cleanup = [&]()
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	if (!TestNotNull(TEXT("Controller"), Player) || !TestNotNull(TEXT("Camera"), Camera) || !TestNotNull(TEXT("Stand-in pawn"), Pawn))
	{
		Cleanup();
		return false;
	}
	Pawn->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Camera->InitializeFor(Player);
	Camera->SetViewTarget(Pawn);
	Camera->bUseFocusAsAudioListener = true;
	Camera->FocusInterpSpeed = 0.0f;
	Camera->TargetCameraDistance = Camera->ViewCameraDistance = 2500.0f;

	// 테스트 컨트롤러에는 ULocalPlayer가 없어 엔진 버전에 따라 IsLocalController()가 false다.
	// 로컬 여부 판단은 UpdateAudioListenerFocus의 몫이므로, 여기서는 포커스 적용만 검증한다.
	FTViewTarget View;
	View.Target = Pawn;
	FVector Override;

	// 공통식: 시점에서 바라보는 방향으로 카메라 거리만큼 가면 포커스다.
	Camera->UpdateViewTargetInternal(View, 0.0f);
	TestTrue(TEXT("View formula lands on the followed focus"),
		AASPlayerCameraManager::ComputeViewFocus(View.POV, Camera->ViewCameraDistance).Equals(Camera->ViewFocusLocation, 0.1));

	// 자유 이동: 보고 있는 바닥, 높이는 폰 높이.
	Camera->SetFreeFocusLocation(FVector(1500.0, -500.0, 0.0));
	Camera->UpdateViewTargetInternal(View, 0.016f);
	Camera->ApplyAudioListenerFocus();
	const FVector FreeFocus(1500.0, -500.0, 100.0);
	TestTrue(TEXT("Free camera: focus is the viewed ground at pawn height"), Camera->GetAudioFocusLocation().Equals(FreeFocus, 0.1));
	TestTrue(TEXT("Free camera: controller has the listener override"), Player->GetAudioListenerAttenuationOverridePosition(Override));
	TestTrue(TEXT("Free camera: override is the focus"), Override.Equals(FreeFocus, 0.1));

	// 폰 고정: 폰 위치.
	Camera->SetLockedToPawn(true);
	Pawn->SetActorLocation(FVector(-700.0, 900.0, 50.0));
	Camera->UpdateViewTargetInternal(View, 0.016f);
	Camera->ApplyAudioListenerFocus();
	TestTrue(TEXT("Locked camera: focus is the pawn"), Camera->GetAudioFocusLocation().Equals(Pawn->GetActorLocation(), 0.1));
	const FVector LockedFocus = Camera->GetAudioFocusLocation();

	// 보스 인트로: 인트로 카메라가 보는 지점.
	Camera->FillCameraCache(View.POV);
	const FVector Boss(-4000.0, 4000.0, 300.0);
	Camera->BeginBossIntro(Boss);
	Camera->SetBossIntroBlend(0.0f);
	Camera->ApplyAudioListenerFocus();
	TestTrue(TEXT("Boss intro start: focus is unchanged"), Camera->GetAudioFocusLocation().Equals(LockedFocus, 0.1));
	Camera->SetBossIntroBlend(1.0f);
	Camera->ApplyAudioListenerFocus();
	TestTrue(TEXT("Boss intro end of blend: focus is the boss"), Camera->GetAudioFocusLocation().Equals(Boss, 0.1));
	Player->GetAudioListenerAttenuationOverridePosition(Override);
	TestTrue(TEXT("Boss intro: override follows the intro view"), Override.Equals(Boss, 0.1));
	Camera->EndBossIntro();

	// 끄는 설정: 엔진 기본(카메라 위치)으로 되돌린다.
	Camera->bUseFocusAsAudioListener = false;
	Camera->ApplyAudioListenerFocus();
	TestFalse(TEXT("Disabled: controller override is cleared"), Player->GetAudioListenerAttenuationOverridePosition(Override));

	Cleanup();
	return true;
}

#endif
