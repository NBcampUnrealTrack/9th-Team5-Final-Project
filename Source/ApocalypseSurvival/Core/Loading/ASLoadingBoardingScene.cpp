#include "Core/Loading/ASLoadingBoardingScene.h"

#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Core/Framework/ASGameInstance.h"
#include "Core/Loading/ASLoadingDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/GameInstance.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FName EquipmentAttachTag(TEXT("EquipmentAttach"));
	const FName BlockoutColorParameter(TEXT("Color"));
	constexpr double FirstStep = .25;
	constexpr double StepDelay = .43;
	constexpr double WalkDuration = 2.0;
	constexpr double GroupApproachDuration = 1.40;
	constexpr float BoardingTimeScale = 2.f;
	constexpr double DepartureTimeScale = 2.0;

	USkeletalMeshComponent* FindAppearanceTemplate(const AASPlayerCharacter& Defaults)
	{
		if (auto* Native = Defaults.FindComponentByTag<USkeletalMeshComponent>(EquipmentAttachTag)) return Native;

		auto* ActualClass = Cast<UBlueprintGeneratedClass>(Defaults.GetClass());
		for (const UClass* Class = ActualClass; const auto* Blueprint = Cast<UBlueprintGeneratedClass>(Class); Class = Class->GetSuperClass())
		{
			if (!Blueprint->SimpleConstructionScript) continue;
			for (const USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
			{
				auto* Template = Cast<USkeletalMeshComponent>(Node->GetActualComponentTemplate(ActualClass));
				if (Template && Template->ComponentHasTag(EquipmentAttachTag)) return Template;
			}
		}
		return nullptr;
	}

	void ApplyMesh(USkeletalMeshComponent& Component, const USkeletalMeshComponent& Template, USkeletalMesh* Mesh)
	{
		Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component.SetGenerateOverlapEvents(false);
		Component.SetCanEverAffectNavigation(false);
		Component.SetSkeletalMeshAsset(Mesh);
		Component.VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		for (int32 Index = 0; Index < Template.GetNumMaterials(); ++Index)
			if (UMaterialInterface* Material = Template.GetMaterial(Index)) Component.SetMaterial(Index, Material);
	}

	void TintBlockout(UStaticMeshComponent& Part, const FLinearColor& Color)
	{
		if (auto* Material = Part.CreateDynamicMaterialInstance(0))
			Material->SetVectorParameterValue(BlockoutColorParameter, Color);
	}
}

AASLoadingBoardingScene::AASLoadingBoardingScene()
{
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("BoardingOrigin"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("SideCamera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetRelativeLocation(FVector(75, 635, 172));
	Camera->SetRelativeRotation(FVector(-41, -550, -32).Rotation());
	Camera->bConstrainAspectRatio = true;
	Camera->AspectRatio = 16.f / 9.f;
	FPostProcessSettings& PostProcess = Camera->PostProcessSettings;
	PostProcess.bOverride_AutoExposureMethod = true;
	PostProcess.AutoExposureMethod = AEM_Manual;
	PostProcess.bOverride_AutoExposureBias = true;
	PostProcess.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PostProcess.AutoExposureApplyPhysicalCameraExposure = false;

	PostProcess.bOverride_DepthOfFieldEnabled = true;
	PostProcess.DepthOfFieldEnabled = true;
	PostProcess.bOverride_DepthOfFieldSensorWidth = true;
	PostProcess.bOverride_DepthOfFieldFocalDistance = true;
	PostProcess.bOverride_DepthOfFieldFstop = true;
	PostProcess.bOverride_MotionBlurAmount = true;
	PostProcess.bOverride_MotionBlurMax = true;
	PostProcess.bOverride_MotionBlurTargetFPS = true;

	// Separate cool shadows from warm highlights while keeping the fuselage's midtone detail.
	PostProcess.bOverride_ColorSaturation = true;
	PostProcess.bOverride_ColorContrast = true;
	PostProcess.bOverride_ColorGainShadows = true;
	PostProcess.bOverride_ColorGammaMidtones = true;
	PostProcess.bOverride_ColorGainHighlights = true;
	PostProcess.bOverride_BloomIntensity = true;
	PostProcess.bOverride_BloomThreshold = true;
	PostProcess.bOverride_VignetteIntensity = true;

	AircraftRoot = CreateDefaultSubobject<USceneComponent>(TEXT("AircraftRoot"));
	AircraftRoot->SetupAttachment(RootComponent);
	RotorAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("RotorAudio"));
	RotorAudio->SetupAttachment(AircraftRoot);
	RotorAudio->SetAutoActivate(false);
	RotorAudio->bAllowSpatialization = false;

	Helicopter = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Helicopter"));
	Helicopter->SetupAttachment(AircraftRoot);
	Helicopter->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AnimatedHelicopter = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("AnimatedHelicopter"));
	AnimatedHelicopter->SetupAttachment(AircraftRoot);
	AnimatedHelicopter->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AnimatedHelicopter->SetCanEverAffectNavigation(false);
	AnimatedHelicopter->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	AnimatedHelicopter->SetVisibility(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SkyMesh(TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SkyMaterial(
		TEXT("/Engine/EngineSky/M_Sky_Panning_Clouds2.M_Sky_Panning_Clouds2"));
	auto AddPart = [this](const TCHAR* Name, UStaticMesh* Mesh, FVector Position, FVector Scale, float Pitch = 0.f)
	{
		auto* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(RootComponent);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetRelativeLocation(Position);
		Part->SetRelativeRotation(FRotator(Pitch, 0, 0));
		Part->SetRelativeScale3D(Scale);
		return Part;
	};
	HangarFloor = AddPart(TEXT("HangarFloor"), Cube.Object, FVector(0, -1900, -17), FVector(75, 75, .32));
	SkyDome = AddPart(TEXT("SkyDome"), SkyMesh.Object, FVector::ZeroVector, FVector(200.f));
	SkyDome->SetMaterial(0, SkyMaterial.Object);
	SkyDome->SetCastShadow(false);
	MainRotor = AddPart(TEXT("MainRotor"), Cube.Object, FVector(4, 0, 300), FVector(10.2, .44, .085));
	BlockoutParts = {
		AddPart(TEXT("CabinRoof"), Cube.Object, FVector(18, 0, 220), FVector(3.6, 2.08, .39)),
		AddPart(TEXT("CabinFloor"), Cube.Object, FVector(18, 0, 22), FVector(3.65, 2.08, .27)),
		AddPart(TEXT("CabinBack"), Cube.Object, FVector(18, -95, 126), FVector(3.6, .18, 1.98)),
		AddPart(TEXT("DoorRearPost"), Cube.Object, FVector(-115, 90, 126), FVector(.94, .22, 1.98)),
		AddPart(TEXT("Cockpit"), Sphere.Object, FVector(182, 0, 125), FVector(3.08, 2.13, 2.3)),
		AddPart(TEXT("CockpitGlass"), Sphere.Object, FVector(235, 19, 165), FVector(1.97, 1.88, 1.43)),
		AddPart(TEXT("TailBoom"), Cube.Object, FVector(-307, -15, 160), FVector(3.64, .63, .43), -9),
		AddPart(TEXT("TailFin"), Cube.Object, FVector(-478, -15, 206), FVector(.31, .29, 1.36), -17),
		AddPart(TEXT("TailRotor"), Cube.Object, FVector(-471, 7, 224), FVector(1.3, .06, .12), 36),
		AddPart(TEXT("RotorMast"), Cube.Object, FVector(4, 0, 268), FVector(.22, .22, .61)),
		MainRotor,
		AddPart(TEXT("FarSkid"), Cube.Object, FVector(21, -115, 5), FVector(4.8, .19, .14)),
		AddPart(TEXT("NearSkid"), Cube.Object, FVector(21, 115, 5), FVector(4.8, .19, .14)),
		AddPart(TEXT("Ramp"), Cube.Object, FVector(34, 165, 16), FVector(1.15, 1.32, .1)),
	};
	for (UStaticMeshComponent* Part : BlockoutParts) Part->SetupAttachment(AircraftRoot);
	BlockoutParts.Last()->SetRelativeRotation(FRotator(0, 0, -15));
	IdleAnimation = TSoftObjectPtr<UAnimSequence>(FSoftObjectPath(
		TEXT("/Game/ContentPack/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle")));
	WalkAnimation = TSoftObjectPtr<UAnimSequence>(FSoftObjectPath(
		TEXT("/Game/ContentPack/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd")));

	auto AddLight = [this](const TCHAR* Name, USceneComponent* Parent, FVector Position, const FLinearColor& Color, float Intensity)
	{
		auto* Light = CreateDefaultSubobject<UPointLightComponent>(Name);
		Light->SetupAttachment(Parent);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRelativeLocation(Position);
		Light->SetLightColor(Color);
		Light->SetIntensity(Intensity);
		Light->SetAttenuationRadius(2600);
		Light->SetCastShadows(false);
	};
	AddLight(TEXT("KeyLight"), RootComponent, FVector(-350, 530, 670), FLinearColor(1.f, .88f, .71f), 6500.f);
	AddLight(TEXT("FillLight"), AircraftRoot, FVector(490, 480, 495), FLinearColor(.54f, .74f, 1.f), 4200.f);
}

void AASLoadingBoardingScene::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyCameraTuning();
	UpdateAircraftVisibility();
}

const FASLoadingBoardingCamera& AASLoadingBoardingScene::GetCameraTuning() const
{
	const auto* Instance = Cast<UASGameInstance>(GetGameInstance());
	return Instance && Instance->LoadingDefinition
		? Instance->LoadingDefinition->BoardingCamera : GetDefault<UASLoadingDefinition>()->BoardingCamera;
}

void AASLoadingBoardingScene::ApplyCameraTuning()
{
	const auto& Tuning = GetCameraTuning();
	Camera->SetFieldOfView(Tuning.BoardingFov);
	FPostProcessSettings& PostProcess = Camera->PostProcessSettings;
	PostProcess.AutoExposureBias = Tuning.ExposureBias;
	PostProcess.MotionBlurMax = Tuning.MotionBlurMax;
	PostProcess.MotionBlurTargetFPS = Tuning.MotionBlurTargetFPS;
	PostProcess.BloomThreshold = Tuning.BloomThreshold;
	PostProcess.BloomIntensity = Tuning.BloomIntensity;
	PostProcess.VignetteIntensity = Tuning.VignetteIntensity;
	PostProcess.DepthOfFieldSensorWidth = Tuning.SensorWidth;
	PostProcess.ColorSaturation = Tuning.Saturation;
	PostProcess.ColorContrast = Tuning.Contrast;
	PostProcess.ColorGainShadows = Tuning.ShadowGain;
	PostProcess.ColorGammaMidtones = Tuning.MidtoneGamma;
	PostProcess.ColorGainHighlights = Tuning.HighlightGain;
}

void AASLoadingBoardingScene::UpdateAircraftVisibility()
{
	const bool bUseAnimatedAircraft = AnimatedHelicopter->GetSkeletalMeshAsset() != nullptr;
	const bool bUseStaticAircraft = !bUseAnimatedAircraft && Helicopter->GetStaticMesh() != nullptr;
	AnimatedHelicopter->SetVisibility(bUseAnimatedAircraft);
	Helicopter->SetVisibility(bUseStaticAircraft);
	const bool bUseBlockout = !bUseAnimatedAircraft && !bUseStaticAircraft;
	for (UStaticMeshComponent* Part : BlockoutParts) Part->SetVisibility(bUseBlockout);
}

bool AASLoadingBoardingScene::PrepareParty(const TArray<TObjectPtr<const UASCharacterDefinition>>& Party)
{
	if (Party.IsEmpty() || PartyAssetHandle) return false;
	ApplyCameraTuning();
	TArray<FSoftObjectPath> Paths { IdleAnimation.ToSoftObjectPath(), WalkAnimation.ToSoftObjectPath() };
	for (const UASCharacterDefinition* Character : Party)
	{
		const auto* Defaults = Character && Character->CharacterClass ? Character->CharacterClass.GetDefaultObject() : nullptr;
		if (!Defaults || !Defaults->GetMesh()->GetSkeletalMeshAsset()) return false;
		Paths.AddUnique(Defaults->GetVisualMeshAsset().ToSoftObjectPath());
		Paths.AddUnique(Defaults->GetVisualAnimClass().ToSoftObjectPath());
	}
	Paths.RemoveAll([](const FSoftObjectPath& Path) { return Path.IsNull(); });
	PartyAssetHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
	if (!PartyAssetHandle) return false;
	if (RotorVolume > 0.f && !RotorLoop.IsNull())
	{
		// An optional sound should not hold up the boarding shot while it loads.
		RotorAudioHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(RotorLoop.ToSoftObjectPath());
	}
	Characters = Party;
	UpdateAircraftVisibility();
	for (UStaticMeshComponent* Part : BlockoutParts)
	{
		if (Part->IsVisible())
			TintBlockout(*Part, Part->GetFName() == TEXT("CockpitGlass") ? FLinearColor(.045f, .12f, .15f) : FLinearColor(.21f, .28f, .255f));
	}
	TintBlockout(*HangarFloor, FLinearColor(.095f, .12f, .135f));
	if (auto* Material = SkyDome->CreateDynamicMaterialInstance(0))
	{
		Material->SetVectorParameterValue(TEXT("Overall Color"), FLinearColor(.045f, .045f, .045f));
		Material->SetVectorParameterValue(TEXT("Zenith Color"), FLinearColor(.09f, .23f, .48f));
		Material->SetVectorParameterValue(TEXT("Horizon color"), FLinearColor(.27f, .39f, .54f));
		Material->SetVectorParameterValue(TEXT("Cloud color"), FLinearColor(.7f, .75f, .8f));
		Material->SetScalarParameterValue(TEXT("Sun brightness"), 0.0f);
		Material->SetScalarParameterValue(TEXT("Stars brightness"), 0.0f);
	}
	return true;
}

bool AASLoadingBoardingScene::ArePartyAssetsReady() const
{
	return PartyAssetHandle && PartyAssetHandle->HasLoadCompleted();
}

bool AASLoadingBoardingScene::BuildParty()
{
	if (!IdleAnimation.IsValid() || !WalkAnimation.IsValid()) return false;
	for (const UASCharacterDefinition* Character : Characters)
	{
		const AASPlayerCharacter* Defaults = Character->CharacterClass.GetDefaultObject();
		const USkeletalMeshComponent* MeshTemplate = Defaults->GetMesh();
		USkeletalMeshComponent* AppearanceTemplate = FindAppearanceTemplate(*Defaults);
		const auto& SoftAppearance = Defaults->GetVisualMeshAsset();
		const auto& SoftAnimClass = Defaults->GetVisualAnimClass();
		if ((!SoftAppearance.IsNull() && !SoftAppearance.IsValid()) || (!SoftAnimClass.IsNull() && !SoftAnimClass.IsValid()))
			return false;

		auto* PoseMesh = NewObject<USkeletalMeshComponent>(this);
		PoseMesh->SetupAttachment(RootComponent);
		ApplyMesh(*PoseMesh, *MeshTemplate, MeshTemplate->GetSkeletalMeshAsset());
		PoseMesh->RegisterComponent();
		PoseMesh->PlayAnimation(IdleAnimation.Get(), true);

		USkeletalMesh* AppearanceMesh = SoftAppearance.Get();
		if (!AppearanceMesh && AppearanceTemplate) AppearanceMesh = AppearanceTemplate->GetSkeletalMeshAsset();
		if (AppearanceMesh)
		{
			auto* VisibleMesh = NewObject<USkeletalMeshComponent>(this);
			VisibleMesh->SetupAttachment(PoseMesh);
			ApplyMesh(*VisibleMesh, AppearanceTemplate ? *AppearanceTemplate : *MeshTemplate, AppearanceMesh);
			if (AppearanceTemplate) VisibleMesh->SetRelativeTransform(AppearanceTemplate->GetRelativeTransform());
			VisibleMesh->SetAnimInstanceClass(SoftAnimClass.IsNull() && AppearanceTemplate
				? AppearanceTemplate->GetAnimClass() : SoftAnimClass.Get());
			VisibleMesh->AddTickPrerequisiteComponent(PoseMesh);
			PoseMesh->SetVisibility(false);
			VisibleMesh->RegisterComponent();
		}
		CastMeshes.Add(PoseMesh);
		CastWalking.Add(false);
	}
	UpdateBoarding(0.0);
	return !CastMeshes.IsEmpty();
}

bool AASLoadingBoardingScene::UpdateBoarding(double Elapsed)
{
	const double BoardingTime = Elapsed / BoardingTimeScale;
	const int32 Count = CastMeshes.Num();
	const bool bGroupBoarding = Count > 1;
	const FVector ApproachForward = (RampStart - FormationCenter).GetSafeNormal2D(UE_SMALL_NUMBER, -FVector::YAxisVector);
	const FVector ApproachRight = FVector::CrossProduct(FVector::UpVector, ApproachForward);
	FVector FollowPosition = FormationCenter;
	FVector GroupTravel = FVector::ZeroVector;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		auto* Mesh = CastMeshes[Index].Get();
		const AASPlayerCharacter* Defaults = Characters[Index]->CharacterClass.GetDefaultObject();
		const FTransform MeshOffset = Defaults->GetMesh()->GetRelativeTransform();
		const float HalfHeight = Defaults->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
		const double WalkStart = FirstStep + Index * StepDelay;
		const double MoveDuration = bGroupBoarding ? GroupApproachDuration : WalkDuration;
		const double Progress = FMath::Clamp((BoardingTime - WalkStart) / MoveDuration, 0.0, 1.0);
		FVector Position, Direction;
		if (bGroupBoarding)
		{
			const double Slot = Index - (Count - 1) * .5;
			const FVector Lane = ApproachRight * Slot * FormationSpacing;
			const FVector Start = FormationCenter + Lane - ApproachForward * Slot * FormationDepthSpacing * .5;
			const FVector ApproachEnd = RampStart + Lane - ApproachForward * GroupStopBeforeRamp;
			Position = FMath::Lerp(Start, ApproachEnd, Progress);
			Direction = ApproachEnd - Start;
			// Begin behind the rear member and follow the group's advance into the shot.
			FollowPosition = Start;
			GroupTravel += Position - Start;
		}
		else
		{
			const FVector Points[] = { FormationCenter, RampStart, Doorway, Cabin };
			const double SegmentTimes[] = { 0.0, .55, .81, 1.0 };
			const int32 Segment = Progress < SegmentTimes[1] ? 0 : Progress < SegmentTimes[2] ? 1 : 2;
			Direction = Points[Segment + 1] - Points[Segment];
			Position = FMath::Lerp(Points[Segment], Points[Segment + 1],
				(Progress - SegmentTimes[Segment]) / (SegmentTimes[Segment + 1] - SegmentTimes[Segment]));
			FollowPosition = Position;
		}
		const FRotator Facing(0, Direction.Rotation().Yaw, 0);
		const FVector Offset = MeshOffset.GetLocation() + FVector(0, 0, HalfHeight);
		Mesh->SetRelativeLocationAndRotation(Position + Facing.RotateVector(Offset), Facing.Quaternion() * MeshOffset.GetRotation());
		Mesh->SetRelativeScale3D(MeshOffset.GetScale3D());
		if (Progress > 0.0 && !CastWalking[Index])
		{
			Mesh->PlayAnimation(WalkAnimation.Get(), true);
			Mesh->SetPlayRate(1.f / BoardingTimeScale);
			CastWalking[Index] = true;
		}
		Mesh->SetHiddenInGame(Progress >= 1.0, true);
	}
	if (bGroupBoarding) FollowPosition += GroupTravel / Count;
	const double LastWalkStart = FirstStep + FMath::Max(0, Count - 1) * StepDelay;
	return UpdateCameraAndAircraft(Elapsed, FollowPosition, LastWalkStart);
}

bool AASLoadingBoardingScene::UpdateCameraAndAircraft(double Elapsed, const FVector& FollowPosition, double LastWalkStart)
{
	const auto& Tuning = GetCameraTuning();
	const double BoardingCompletedAt = (LastWalkStart + WalkDuration) * BoardingTimeScale;
	const bool bGroupBoarding = CastMeshes.Num() > 1;
	const double CameraRiseStart = bGroupBoarding
		? (FirstStep + GroupApproachDuration * .58) * BoardingTimeScale
		: (LastWalkStart + WalkDuration * .54) * BoardingTimeScale;
	// In the group shot, clear the approach before the first member reaches the closed aircraft.
	const double CameraRiseEnd = bGroupBoarding
		? (FirstStep + GroupApproachDuration * .96) * BoardingTimeScale
		: BoardingCompletedAt + .42;
	const double TakeoffStart = BoardingCompletedAt + .52;
	constexpr double DepartureDuration = 2.85;
	const double TakeoffTime = (Elapsed - TakeoffStart) / DepartureTimeScale;
	const double LiftAlpha = FMath::Clamp(TakeoffTime / .95, 0.0, 1.0);
	const double FlightAlpha = FMath::Clamp((TakeoffTime - .72) / (DepartureDuration - .72), 0.0, 1.0);
	const double LiftHeight = DepartureOffset.Z * .36;
	const double Lift = FMath::SmoothStep(0.0, 1.0, LiftAlpha) * LiftHeight;
	const FVector DepartureTravel = (DepartureOffset - FVector::UpVector * LiftHeight) * FMath::Square(FlightAlpha)
		+ FVector::UpVector * Lift;
	AircraftRoot->SetRelativeLocationAndRotation(DepartureTravel, FRotator(-7.0 * FlightAlpha, -32.0 * FlightAlpha, -8.0 * FlightAlpha));

	// Accelerate the placeholder rotor while the camera rises and the party finishes boarding.
	const double RotorTime = FMath::Max(0.0, Elapsed - CameraRiseStart);
	const double SpinUpTime = .65;
	const double SpinAngle = (RotorTime < SpinUpTime ? FMath::Square(RotorTime) / (2.0 * SpinUpTime) : RotorTime - SpinUpTime * .5) * 460.0;
	MainRotor->SetRelativeRotation(FRotator(0.0, FMath::Fmod(SpinAngle, 360.0), 0.0));

	// Use a stable shoulder axis as the rear member rounds the ramp, then ease up to the skyward shot.
	const FVector Forward = (Doorway - FormationCenter).GetSafeNormal2D(UE_SMALL_NUMBER, -FVector::YAxisVector);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector ShoulderPosition = FollowPosition - Forward * 190.0 + Right * 75.0 + FVector::UpVector * 172.0;
	const FVector ShoulderLookAt = FMath::Lerp(FollowPosition, Doorway, .65) + Forward * 195.0 + FVector::UpVector * 140.0;
	const double CameraBlend = FMath::SmoothStep(0.0, 1.0,
		FMath::Clamp((Elapsed - CameraRiseStart) / (CameraRiseEnd - CameraRiseStart), 0.0, 1.0));
	const FVector CameraPosition = FMath::Lerp(ShoulderPosition, SkyCameraPosition, CameraBlend);
	const FVector CameraLookAt = FMath::Lerp(ShoulderLookAt, SkyLookAt + DepartureTravel * .48, CameraBlend);
	const FVector CameraDirection = (CameraLookAt - CameraPosition).GetSafeNormal();
	Camera->SetRelativeLocationAndRotation(CameraPosition, CameraDirection.Rotation());
	Camera->SetFieldOfView(FMath::Lerp(Tuning.BoardingFov, Tuning.DepartureFov, static_cast<float>(CameraBlend)));

	// Follow the cast's depth during the approach, then pull focus to the moving cabin.
	const FVector CastFocus = FollowPosition + Forward * (bGroupBoarding ? Tuning.PartyFocusLead : 0.f)
		+ FVector::UpVector * Tuning.CastFocusHeight;
	const FVector CabinFocus = AircraftRoot->GetRelativeTransform().TransformPosition(Cabin + FVector::UpVector * Tuning.CabinFocusHeight);
	const FVector FocusTarget = FMath::Lerp(CastFocus, CabinFocus, CameraBlend);
	FPostProcessSettings& PostProcess = Camera->PostProcessSettings;
	PostProcess.DepthOfFieldFocalDistance = static_cast<float>(FMath::Max(
		static_cast<double>(Tuning.MinimumFocusDistance), FVector::DotProduct(FocusTarget - CameraPosition, CameraDirection)));
	PostProcess.DepthOfFieldFstop = FMath::Lerp(bGroupBoarding ? Tuning.PartyFStop : Tuning.SoloFStop,
		Tuning.DepartureFStop, static_cast<float>(CameraBlend));
	const double RiseBlur = 4.0 * CameraBlend * (1.0 - CameraBlend);
	const double TakeoffBlur = FMath::SmoothStep(0.0, 1.0, LiftAlpha) * (1.0 - FMath::SmoothStep(0.0, 1.0, FlightAlpha));
	PostProcess.MotionBlurAmount = FMath::Lerp(Tuning.IdleBlur, Tuning.MovingBlur,
		static_cast<float>(FMath::Max(RiseBlur, TakeoffBlur)));

	UpdateRotorAudio((DepartureDuration - TakeoffTime) * DepartureTimeScale);
	return TakeoffTime >= DepartureDuration;
}

void AASLoadingBoardingScene::UpdateRotorAudio(double SecondsRemaining)
{
	constexpr double FadeOutDuration = 1.25;
	if (SecondsRemaining <= FadeOutDuration)
	{
		const auto PlayState = RotorAudio->GetPlayState();
		if (SecondsRemaining > 0.0 && (PlayState == EAudioComponentPlayState::Playing || PlayState == EAudioComponentPlayState::FadingIn))
			RotorAudio->FadeOut(static_cast<float>(SecondsRemaining), 0.f);
		return;
	}
	if (!RotorAudio->GetSound() && RotorVolume > 0.f)
	{
		if (USoundBase* Sound = RotorLoop.Get())
		{
			if (const UASSoundSubsystem* Audio = UGameInstance::GetSubsystem<UASSoundSubsystem>(GetGameInstance()))
				RotorAudio->SoundClassOverride = Audio->GetEffectsSoundClass();
			RotorAudio->SetSound(Sound);
			RotorAudio->SetVolumeMultiplier(RotorVolume);
			RotorAudio->FadeIn(.4f);
		}
	}
}

void AASLoadingBoardingScene::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	RotorAudio->Stop();
	if (RotorAudioHandle) RotorAudioHandle->CancelHandle();
	RotorAudioHandle.Reset();
	if (PartyAssetHandle) PartyAssetHandle->CancelHandle();
	PartyAssetHandle.Reset();
	Super::EndPlay(EndPlayReason);
}
