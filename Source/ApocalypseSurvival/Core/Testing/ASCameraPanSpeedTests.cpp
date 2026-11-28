#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCameraPanSpeedTest,
	"ApocalypseSurvival.Camera.PanSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCameraPanSpeedTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("CameraPanSpeedTest")));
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
	Camera->InitializeFor(Player);
	Camera->SetViewTarget(Pawn);

	// 스크롤 속도 배율을 확인한다.
	Camera->PanSpeed = 1000.0f;
	Camera->FocusLocation = FVector::ZeroVector;
	Camera->AddPanInput(FVector2D(1.0, 0.0), 1.0f, 0.5f);
	TestEqual(TEXT("Half speed moves half as far"), Camera->FocusLocation.Size2D(), 500.0, 0.01);
	Camera->FocusLocation = FVector::ZeroVector;
	Camera->AddPanInput(FVector2D(0.0, 1.0), 1.0f, 2.0f);
	TestEqual(TEXT("Double speed moves twice as far"), Camera->FocusLocation.Size2D(), 2000.0, 0.01);

	Cleanup();
	return true;
}

#endif
