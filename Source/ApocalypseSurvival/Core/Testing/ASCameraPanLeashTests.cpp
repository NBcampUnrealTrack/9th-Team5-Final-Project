#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCameraPanLeashTest,
	"ApocalypseSurvival.Camera.PanLeash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCameraPanLeashTest::RunTest(const FString& Parameters)
{
	// 카메라 매니저는 소유 컨트롤러가 있어야 한다 (GetViewTarget 이 확인한다). 보스 등장 카메라 테스트와 같은 방식으로 만든다.
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("CameraPanLeashTest")));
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
	// 아래에서 옮기므로 움직일 수 있게 한다 (스태틱 메시 액터의 기본은 Static 이라 게임 월드에서 옮겨지지 않는다).
	Pawn->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Camera->InitializeFor(Player);
	Camera->SetViewTarget(Pawn);
	Camera->MaxPanDistanceFromPawn = 1000.0f;
	Camera->FocusInterpSpeed = 0.0f;

	FTViewTarget ViewTarget;
	ViewTarget.Target = Pawn;
	const FVector PawnLocation = Pawn->GetActorLocation();

	// 첫 프레임은 뷰 타깃이 바뀐 것으로 보고 폰 위치를 비춘다.
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("First frame focuses on the pawn"), Camera->FocusLocation.Equals(PawnLocation, 0.01));

	// 한계 안은 그대로 둔다.
	Camera->FocusLocation = PawnLocation + FVector(300.0, 400.0, 0.0);
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("Focus inside the leash is kept"), Camera->FocusLocation.Equals(PawnLocation + FVector(300.0, 400.0, 0.0), 0.01));

	// 한계 밖은 같은 방향으로 한계까지 당긴다. 높이는 폰을 따른다.
	Camera->FocusLocation = PawnLocation + FVector(3000.0, 0.0, 250.0);
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("Focus outside the leash is pulled back"), Camera->FocusLocation.Equals(PawnLocation + FVector(1000.0, 0.0, 0.0), 0.01));

	// 대각선도 방향을 지킨 채 거리만 줄인다.
	Camera->FocusLocation = PawnLocation + FVector(-3000.0, 4000.0, 0.0);
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("Diagonal offset keeps its direction"), Camera->FocusLocation.Equals(PawnLocation + FVector(-600.0, 800.0, 0.0), 0.01));

	// 폰이 걸어서 멀어지면 포커스가 끌려간다.
	Camera->FocusLocation = PawnLocation;
	Pawn->SetActorLocation(PawnLocation + FVector(0.0, 2500.0, 0.0));
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("Focus is dragged after the pawn"), Camera->FocusLocation.Equals(PawnLocation + FVector(0.0, 1500.0, 0.0), 0.01));

	// 화면이 실제로 비추는 지점도 같다.
	TestTrue(TEXT("Displayed focus matches"), Camera->ViewFocusLocation.Equals(Camera->FocusLocation, 0.01));

	// 0 이면 제한하지 않는다.
	Camera->MaxPanDistanceFromPawn = 0.0f;
	Camera->FocusLocation = Pawn->GetActorLocation() + FVector(9000.0, 0.0, 0.0);
	Camera->UpdateViewTargetInternal(ViewTarget, 0.016f);
	TestTrue(TEXT("Zero disables the leash"), Camera->FocusLocation.Equals(Pawn->GetActorLocation() + FVector(9000.0, 0.0, 0.0), 0.01));

	// 스크롤 속도 배율: 같은 시간 동안 배율만큼 멀리 간다.
	Camera->PanSpeed = 1000.0f;
	Camera->FocusLocation = FVector::ZeroVector;
	Camera->AddPanInput(FVector2D(1.0, 0.0), 1.0f, 0.5f);
	TestEqual(TEXT("Half speed moves half as far"), Camera->FocusLocation.Size2D(), 500.0, 0.01);
	Camera->FocusLocation = FVector::ZeroVector;
	Camera->AddPanInput(FVector2D(0.0, 1.0), 1.0f, 2.0f);
	TestEqual(TEXT("Double speed moves twice as far"), Camera->FocusLocation.Size2D(), 2000.0, 0.01);

	// 마우스·방향키로 미는 동안에도 한계를 넘지 않는다.
	Camera->MaxPanDistanceFromPawn = 1000.0f;
	Camera->FocusLocation = Pawn->GetActorLocation();
	Camera->AddPanInput(FVector2D(1.0, 0.0), 10.0f, 1.0f);
	TestEqual(TEXT("Panning stops at the leash"), FVector::Dist2D(Camera->FocusLocation, Pawn->GetActorLocation()), 1000.0, 0.01);

	Cleanup();
	return true;
}

#endif
