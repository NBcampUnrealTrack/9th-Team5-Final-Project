#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASGameInstance.h"
#include "Core/Loading/ASLoadingBoardingScene.h"
#include "Core/Loading/ASLoadingDefinition.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/UI/ViewModels/ASLoadingScreenViewModel.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLoadingRetryTest, "ApocalypseSurvival.Loading.RetryAfterInterval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLoadingRetryTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UASGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("LoadingRetryTest")));
	UWorld* World = Instance->GetWorld();
	auto* Flow = Instance->GetSubsystem<UASLoadingFlowSubsystem>();
	Instance->LoadingDefinition = NewObject<UASLoadingDefinition>(Instance);
	Instance->LoadingDefinition->LoadingMap = World;
	Flow->BeginLoading(FText::GetEmpty(), 120.0f, false);
	Flow->bPreparingInLoadingLevel = true;
	Flow->StartedAt -= 121.0;
	Flow->NextPreloadRetryAt = Flow->StartedAt + Flow->PreloadRetryInterval;

	const FString MapPath = TEXT("/Game/ApocalypseSurvival/Maps/Loading_Proto");
	Flow->PreloadedDestination = MapPath;
	Flow->PreloadTask = Flow->BeginTask(FText::FromString(TEXT("Loading test map")), Flow);
	Flow->PreloadStartedAt = Flow->StartedAt;
	Flow->PendingPreloads = 2;
	Flow->PreloadedMapObjects.Emplace(World);
	Flow->HandleMapPackagePreloaded(NAME_None, nullptr, EAsyncLoadingResult::Failed,
		Flow->PreloadGeneration, false, MapPath);
	TestEqual(TEXT("The failed request is queued separately from in-flight work"), Flow->PendingPreloads, 1);
	const double RetryAt = Flow->NextPreloadRetryAt;
	Flow->RetryFailedPreloads(RetryAt - 0.5);
	TestEqual(TEXT("The failed request waits for the retry interval"), Flow->FailedReadAheadPackages.Num(), 1);
	Flow->Tick(0.0f);
	TestEqual(TEXT("Passing 120 seconds keeps the preparation screen active"), Flow->GetStatus().Phase, EASLoadingPhase::Preparing);
	TestEqual(TEXT("Only the failed request is restarted"), Flow->PendingPreloads, 2);
	TestTrue(TEXT("The successful map and preparation task survive the retry"),
		Flow->PreloadedMapObjects.Num() == 1 && Flow->Tasks.Contains(Flow->PreloadTask));
	TestTrue(TEXT("A further failure is eligible for another retry interval"), Flow->NextPreloadRetryAt >= RetryAt + 120.0);
	const FString MissingMap = TEXT("/Game/ApocalypseSurvival/Maps/LoadingRetryTest_Missing");
	Flow->QueueMapPackage(MissingMap, false);
	const double SecondRetryAt = Flow->NextPreloadRetryAt;
	Flow->RetryFailedPreloads(SecondRetryAt);
	TestTrue(TEXT("An unavailable package remains queued after a subsequent attempt"),
		Flow->FailedReadAheadPackages.Contains(MissingMap) && Flow->NextPreloadRetryAt >= SecondRetryAt + 120.0);

	Flow->CancelLoading();
	TestTrue(TEXT("Cancellation clears retries and invalidates pending requests"),
		Flow->FailedReadAheadPackages.IsEmpty() && Flow->PendingPreloads == 0);
	Flow->bAwaitingMatchStart = true;
	Flow->AwaitDestination = MapPath;
	Flow->AwaitStartedAt = FPlatformTime::Seconds() - 121.0;
	Flow->TickAwaitMatchStart(FPlatformTime::Seconds());
	TestTrue(TEXT("A destination still loading after 120 seconds keeps its overlay"), Flow->bAwaitingMatchStart);

	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLoadingPartyProgressTest, "ApocalypseSurvival.Loading.PartyProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLoadingPartyProgressTest::RunTest(const FString& Parameters)
{
	auto* ViewModel = NewObject<UASLoadingScreenViewModel>();
	FASLoadingStatus Status;
	Status.Phase = EASLoadingPhase::Preparing;
	Status.bInLoadingLevel = true;
	FASLoadingMember Party[] = { { 1, TEXT("Host") }, { 2, TEXT("Guest") } };
	Party[0].SetTravelStage(EASLoadingMemberStage::PreparingAssets, 42);
	ViewModel->Update(Status, EASLoadingMemberStage::PreparingAssets, Party);
	const auto& Members = ViewModel->Presentation.Members;
	if (!TestEqual(TEXT("Each party member has a fill value"), Members.Num(), 2)) return false;
	TestEqual(TEXT("A reported percentage sets the same proportion of the row"), Members[0].Progress, 0.42f);
	TestEqual(TEXT("A player still entering starts empty"), Members[1].Progress, 0.0f);

	Party[0].Progress = 60;
	Party[1].SetTravelStage(EASLoadingMemberStage::Arrived, FASLoadingMember::ArrivedProgress);
	ViewModel->Update(Status, EASLoadingMemberStage::PreparingAssets, Party);
	TestEqual(TEXT("Progress updates even within the same stage"), Members[0].Progress, 0.6f);
	TestEqual(TEXT("A destination arrival fills the entire row"), Members[1].Progress, 1.0f);

	Status.Phase = EASLoadingPhase::WaitingForPlayers;
	Party[0].SetTravelStage(EASLoadingMemberStage::Ready, FASLoadingMember::ReadyProgress);
	Party[1].SetTravelStage(EASLoadingMemberStage::PreparingAssets, 42);
	ViewModel->Update(Status, EASLoadingMemberStage::Ready, Party);
	TestEqual(TEXT("A ready party member has a full row while waiting"), Members[0].Progress, 1.0f);
	TestEqual(TEXT("A party member still preparing shows their reported progress"), Members[1].Progress, 0.42f);

	Status.Phase = EASLoadingPhase::Traveling;
	Status.bInLoadingLevel = false;
	Party[0].SetTravelStage(EASLoadingMemberStage::Traveling, FASLoadingMember::TravelingProgress);
	ViewModel->Update(Status, EASLoadingMemberStage::Traveling, Party);
	TestEqual(TEXT("A full row stays full through map travel"), Members[0].Progress, 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLoadingBoardingPartyTest, "ApocalypseSurvival.Loading.BoardingParty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLoadingBoardingPartyTest::RunTest(const FString& Parameters)
{
	const auto* Roster = LoadObject<UASCharacterRoster>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Data/Player/Characters/DA_CharacterRoster.DA_CharacterRoster"));
	if (!TestNotNull(TEXT("Character roster"), Roster)
		|| !TestTrue(TEXT("Roster has three selectable characters"), Roster->Characters.Num() >= 3)) return false;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Boarding test world"), World)) return false;

	TArray<AASLoadingBoardingScene*> Scenes;
	TArray<TObjectPtr<const UASCharacterDefinition>> Party;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		Party.Add(Roster->Characters[Index]);
		auto* Scene = World->SpawnActor<AASLoadingBoardingScene>();
		if (!TestNotNull(TEXT("Boarding scene"), Scene) || !TestTrue(TEXT("Request the selected appearances"), Scene->PrepareParty(Party)))
		{
			World->DestroyWorld(false);
			return false;
		}
		Scenes.Add(Scene);
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, World, Scenes, Party, Deadline = FPlatformTime::Seconds() + 20.0]
	{
		const bool bLoading = Scenes.ContainsByPredicate([](const AASLoadingBoardingScene* Scene) { return !Scene->ArePartyAssetsReady(); });
		if (bLoading && FPlatformTime::Seconds() < Deadline) return false;
		for (int32 Index = 0; Index < Scenes.Num(); ++Index)
		{
			AASLoadingBoardingScene& Scene = *Scenes[Index];
			if (!TestTrue(TEXT("Build the requested boarding cast"), Scene.ArePartyAssetsReady() && Scene.BuildParty())) continue;
			TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Scene);
			Meshes.Remove(FindObjectFast<USkeletalMeshComponent>(&Scene, TEXT("AnimatedHelicopter")));
			TArray<USkeletalMesh*> VisibleAppearances;
			for (const USkeletalMeshComponent* Mesh : Meshes)
				if (Mesh->IsVisible()) VisibleAppearances.Add(Mesh->GetSkeletalMeshAsset());
			TestEqual(TEXT("One visible character per party member"), VisibleAppearances.Num(), Index + 1);
			for (int32 Member = 0; Member <= Index; ++Member)
			{
				const AASPlayerCharacter* Defaults = Party[Member]->CharacterClass.GetDefaultObject();
				if (USkeletalMesh* SelectedAppearance = Defaults->GetVisualMeshAsset().Get())
					TestTrue(TEXT("The cast includes the selected appearance"), VisibleAppearances.Contains(SelectedAppearance));
			}
			const auto* Camera = Scene.FindComponentByClass<UCameraComponent>();
			const auto* Helicopter = FindObjectFast<UStaticMeshComponent>(&Scene, TEXT("Helicopter"));
			if (!TestNotNull(TEXT("Boarding camera"), Camera) || !TestNotNull(TEXT("Helicopter component"), Helicopter)) continue;
			const FVector ShoulderStart = Camera->GetRelativeLocation();
			const double HalfWidthAtUnitDepth = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * .5));
			for (const USkeletalMeshComponent* Mesh : Meshes)
			{
				if (!Mesh->IsVisible()) continue;
				const FVector CameraSpace = Camera->GetComponentTransform().InverseTransformPosition(
					Mesh->GetComponentLocation() + FVector::UpVector * 100);
				TestTrue(TEXT("Each member starts inside the shoulder shot horizontally"),
					CameraSpace.X > 0 && FMath::Abs(CameraSpace.Y) < CameraSpace.X * HalfWidthAtUnitDepth);
			}
			const FVector GroundedAircraft = Helicopter->GetComponentLocation();
			const double LastWalkStart = .50 + .86 * Index;
			const double BoardingCompletedAt = LastWalkStart + 4.0;
			const double TakeoffStart = BoardingCompletedAt + .52;
			TestFalse(TEXT("The scene is active during the slower boarding"), Scene.UpdateBoarding(2.0));
			TestTrue(TEXT("Camera follows the cast toward the ramp"), Camera->GetRelativeLocation().Y < ShoulderStart.Y);
			if (Index > 0)
			{
				TArray<const USkeletalMeshComponent*> Cast;
				for (const USkeletalMeshComponent* Mesh : Meshes)
					if (Mesh->GetAttachParent() == Scene.GetRootComponent()) Cast.Add(Mesh);
				TestEqual(TEXT("One approach path per party member"), Cast.Num(), Index + 1);

				bool bPathsStayClear = true;
				bool bMembersKeepTheirDistance = true;
				TSet<const USkeletalMeshComponent*> HiddenMembers;
				bool bHiddenBelowFrame = true;
				for (double Time = 2.0; Time < BoardingCompletedAt; Time += .05)
				{
					Scene.UpdateBoarding(Time);
					const double VerticalSlope = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * .5)) / Camera->AspectRatio;
					for (int32 Member = 0; Member < Cast.Num(); ++Member)
					{
						const USkeletalMeshComponent* Mesh = Cast[Member];
						const FVector Position = Mesh->GetComponentLocation();
						bPathsStayClear &= Mesh->GetRelativeLocation().Y > 250.0;
						for (int32 Other = Member + 1; Other < Cast.Num(); ++Other)
							bMembersKeepTheirDistance &= FVector::DistSquared2D(Position, Cast[Other]->GetComponentLocation()) >= FMath::Square(100.0);
						if (Mesh->bHiddenInGame && !HiddenMembers.Contains(Mesh))
						{
							HiddenMembers.Add(Mesh);
							const FVector Head = Camera->GetComponentTransform().InverseTransformPosition(Position + FVector::UpVector * 210.0);
							bHiddenBelowFrame &= Head.X > 0.0 && Head.Z < -Head.X * VerticalSlope;
						}
					}
				}
				TestTrue(TEXT("Party members keep a meter of separation during the approach"), bMembersKeepTheirDistance);
				TestTrue(TEXT("Party members stay outside the ramp and cabin"), bPathsStayClear);
				TestEqual(TEXT("Every member completes the approach before takeoff"), HiddenMembers.Num(), Cast.Num());
				TestTrue(TEXT("Party members are below the frame when they disappear"), bHiddenBelowFrame);
			}
			TestFalse(TEXT("The camera rises before the last member boards"), Scene.UpdateBoarding(BoardingCompletedAt - .10));
			TestTrue(TEXT("Camera looks above the horizon during the rise"), Camera->GetRelativeRotation().Pitch > 0.0);
			if (Index == 0)
				TestTrue(TEXT("The solo member remains visible before boarding completes"), Meshes.ContainsByPredicate(
					[](const USkeletalMeshComponent* Mesh) { return Mesh->IsVisible() && !Mesh->bHiddenInGame; }));
			TestFalse(TEXT("The scene holds briefly after the last member boards"), Scene.UpdateBoarding(BoardingCompletedAt + .1));
			TestTrue(TEXT("The helicopter stays grounded through boarding and the hold"), Helicopter->GetComponentLocation().Equals(GroundedAircraft));
			for (const USkeletalMeshComponent* Mesh : Meshes)
				TestTrue(TEXT("Characters are out of view before liftoff"), Mesh->bHiddenInGame);
			TestFalse(TEXT("The scene remains active past the original departure duration"), Scene.UpdateBoarding(TakeoffStart + 2.85));
			TestTrue(TEXT("The helicopter lifts off and moves forward"),
				Helicopter->GetComponentLocation().Z > GroundedAircraft.Z && Helicopter->GetComponentLocation().X > GroundedAircraft.X);
			TestFalse(TEXT("The helicopter remains on screen just before 5.7 seconds have elapsed"), Scene.UpdateBoarding(TakeoffStart + 5.69));
			TestTrue(TEXT("The scene completes after the doubled departure duration"), Scene.UpdateBoarding(TakeoffStart + 5.71));
		}
		World->DestroyWorld(false);
		return true;
	}));
	return true;
}

#endif
