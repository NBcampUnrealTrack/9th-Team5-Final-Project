#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/ASOverheadActivityComponent.h"
#include "Characters/Player/ASOverheadHealthBarComponent.h"
#include "Core/Cheats/ASDeveloperAccess.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderWebTrap.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Camera/CameraShakeBase.h"
#include "Characters/Player/Components/ASEquipmentComponent.h"
#include "Characters/Player/Components/ASProgressionComponent.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Mass/Monster/Targeting/ASMonsterTargetableComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASElementTags.h"
#include "Core/Testing/ASCombatImpactTestLibrary.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerState.h"
#include "Relics/ASRelicComponent.h"
#include "Core/Team/ASTeamTypes.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "Core/Framework/ASGameState.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "GameplayEffectExtension.h"
#include "GAS/ASAbilitySet.h"
#include "Modules/ASModuleComponent.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Items/ASItemInstance.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "NavigationSystem.h"
#include "Blueprint/UserWidget.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "EngineUtils.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"

// 죽은 몸 경사 맞춤 (StartDeathSlopeAlign). 0 이면 예전처럼 수평으로 눕는다.
static TAutoConsoleVariable<int32> CVarDeathSlopeAlign(
	TEXT("as.Player.DeathSlopeAlign"),
	1,
	TEXT("1: 죽은 몸을 발밑 경사에 맞춰 기울여 눕힌다(비탈에서 몸이 땅에 묻히지 않게). 0: 수평으로 눕는다."),
	ECVF_Default);

namespace ASDeathSlopeAlign
{
	// 몸이 눕는 범위(발에서 약 1.7 m)를 덮도록 발 둘레 두 바퀴에서 바닥 높이를 잰다.
	constexpr float InnerRadius = 60.f;
	constexpr float OuterRadius = 120.f;
	constexpr int32 RingPoints = 8;
	// 발 높이에서 이만큼 넘게 다른 점은 벽 위나 낭떠러지 아래로 보고 뺀다 (40도 비탈의 120 cm 앞이 100 cm 높다).
	constexpr float MaxHeightFromFoot = 100.f;
	// 평면에서 이만큼 넘게 벗어난 점(턱, 돌)은 빼고 한 번 더 맞춘다.
	constexpr float MaxResidual = 25.f;
	constexpr int32 MinPoints = 6;
	constexpr float MinTiltDeg = 3.f;
	constexpr float MaxTiltDeg = 40.f;
	// 서서 죽을 때: 무릎이 꺾이고(0.3~0.9초) 뒤로 눕는(0.9~1.3초) 동안 기울인다. 쓰러진 채 죽으면 바로 기울인다.
	constexpr float StandingDelay = 0.4f;
	constexpr float StandingDuration = 0.9f;
	constexpr float LyingDuration = 0.4f;
	constexpr float MaxFootHover = 5.f;

	// z = A*dx + B*dy + C 최소제곱. 점이 모자라거나 한 줄에 몰리면 false.
	static bool FitPlane(const TArray<FVector>& Points, double& A, double& B, double& C)
	{
		double Sxx = 0, Sxy = 0, Sx = 0, Syy = 0, Sy = 0, N = 0, Sxz = 0, Syz = 0, Sz = 0;
		for (const FVector& P : Points)
		{
			Sxx += P.X * P.X; Sxy += P.X * P.Y; Sx += P.X; Syy += P.Y * P.Y; Sy += P.Y; N += 1.0;
			Sxz += P.X * P.Z; Syz += P.Y * P.Z; Sz += P.Z;
		}
		const double Det = Sxx * (Syy * N - Sy * Sy) - Sxy * (Sxy * N - Sy * Sx) + Sx * (Sxy * Sy - Syy * Sx);
		if (N < MinPoints || FMath::Abs(Det) < 1e-6)
		{
			return false;
		}
		A = (Sxz * (Syy * N - Sy * Sy) - Sxy * (Syz * N - Sy * Sz) + Sx * (Syz * Sy - Syy * Sz)) / Det;
		B = (Sxx * (Syz * N - Sz * Sy) - Sxz * (Sxy * N - Sy * Sx) + Sx * (Sxy * Sz - Syz * Sx)) / Det;
		C = (Sxx * (Syy * Sz - Sy * Syz) - Sxy * (Sxy * Sz - Sy * Sxz) + Sx * (Sxy * Syz - Syy * Sxz)) / Det;
		return true;
	}
}

namespace ASPlayerCharacterTargeting
{
	constexpr float BaseScore = 10.0f;

	EASMonsterTargetCapability GetCapabilities()
	{
		return static_cast<EASMonsterTargetCapability>(
			static_cast<uint8>(EASMonsterTargetCapability::PrimaryTarget)
			| static_cast<uint8>(EASMonsterTargetCapability::ThreatSource)
			| static_cast<uint8>(EASMonsterTargetCapability::GlobalCandidate));
	}
}

void AASPlayerCharacter::TurnToYaw(const float TargetYaw)
{
	if (GetKnockdownPhase() != EASKnockdownPhase::None || IsZombieGrabControlLocked())
	{
		return;
	}
	TurnTargetYaw = TargetYaw;
	TurnStartTime = GetWorld()->GetTimeSeconds();
	bTurningToYaw = true;
	SetActorTickEnabled(true);
}

void AASPlayerCharacter::ServerTurnToYaw_Implementation(const float TargetYaw)
{
	TurnToYaw(TargetYaw);
}

void AASPlayerCharacter::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bTurningToYaw)
	{
		SetActorTickEnabled(false);
		return;
	}
	if (GetKnockdownPhase() != EASKnockdownPhase::None)
	{
		bTurningToYaw = false;
		SetActorTickEnabled(false);
		return;
	}

	// 회전 시작 후 일정 시간이 지난 뒤에만, 새 이동 명령(가속)이 들어오면 회전을 취소한다.
	const bool bPastGrace = GetWorld()->GetTimeSeconds() - TurnStartTime > TurnCancelGraceTime;
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (bPastGrace && MoveComp && MoveComp->GetCurrentAcceleration().SizeSquared2D() > KINDA_SMALL_NUMBER)
	{
		bTurningToYaw = false;
		SetActorTickEnabled(false);
		return;
	}

	const float CurrentYaw = GetActorRotation().Yaw;
	const float NewYaw = FMath::FixedTurn(CurrentYaw, TurnTargetYaw, AttackTurnRate * DeltaSeconds);
	SetActorRotation(FRotator(0.0f, NewYaw, 0.0f));

	if (FMath::Abs(FRotator::NormalizeAxis(NewYaw - TurnTargetYaw)) < 1.0f)
	{
		bTurningToYaw = false;
		SetActorTickEnabled(false);
	}
}

AASPlayerCharacter::AASPlayerCharacter()
{
	// 부모는 Tick 을 끄지만, 공격 방향 회전(TurnToYaw) 동안만 켜서 쓴다.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	
	TeamId = ASTeam::Player();

	EquipmentComponent = CreateDefaultSubobject<UASEquipmentComponent>(TEXT("EquipmentComponent"));
	OverheadActivityComponent = CreateDefaultSubobject<UASOverheadActivityComponent>(TEXT("OverheadActivityComponent"));
	OverheadHealthBarComponent = CreateDefaultSubobject<UASOverheadHealthBarComponent>(TEXT("OverheadHealthBarComponent"));
	MonsterTargetableComponent = CreateDefaultSubobject<UASMonsterTargetableComponent>(TEXT("MonsterTargetableComponent"));
	MonsterTargetableComponent->ConfigureTargetProfile(
		ASPlayerCharacterTargeting::GetCapabilities(),
		ASPlayerCharacterTargeting::BaseScore,
		42.0f);

	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	
	// 내 캐릭터 발밑 원. 캡슐 바닥(반높이 96)에서 아래로 투영한다. 기본은 숨김.
	FootRingDecal = CreateDefaultSubobject<UDecalComponent>(TEXT("FootRingDecal"));
	FootRingDecal->SetupAttachment(GetCapsuleComponent());
	FootRingDecal->SetRelativeLocation(FVector(0.0f, 0.0f, -96.0f));
	FootRingDecal->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
	FootRingDecal->DecalSize = FVector(64.0f, 60.0f, 60.0f);
	FootRingDecal->SetFadeScreenSize(0.0f);
	FootRingDecal->SetVisibility(false);

	// 카메라가 회전하지 않으므로 캐릭터는 컨트롤러 방향이 아니라 걷는 방향을 본다.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->bOrientRotationToMovement = true;
	MoveComp->RotationRate = FRotator(0.0f, 1080.0f, 0.0f);
	MoveComp->bConstrainToPlane = true;
	MoveComp->bSnapToPlaneAtStart = true;

	// 클릭하면 바로 출발하고 바로 멈추게 한다. 롤 계열 캐릭터의 반응에 맞춘 값이다.
	MoveComp->MaxAcceleration = 8192.0f;
	MoveComp->BrakingDecelerationWalking = 8192.0f;

	// 길찾기 이동을 "가속(입력)"으로 굴리게 한다.
	// 기본값은 속도를 직접 넣는 방식인데, 클라이언트가 서버로 보내는 이동 기록에는
	// 그 속도가 들어가지 않는다. 그러면 서버는 캐릭터가 서 있다고 계산해서
	// 본인 클라이언트의 위치를 매 프레임 되돌려 놓는다.
	MoveComp->GetNavMovementProperties()->bUseAccelerationForPaths = true;
}

void AASPlayerCharacter::MulticastPlayMeleeHitStop_Implementation(const float Duration)
{
#if !UE_BUILD_SHIPPING
	// 테스트 계측 전용. 서버 실행만 세면 Multicast 발송 1회당 정확히 1회 기록된다.
	if (HasAuthority())
	{
		FASCombatImpactTestDiagnostics::RecordMeleeHitStopDispatch(this, Duration);
	}
#endif

	if (!IsLocallyControlled() || Duration <= 0.0f)
	{
		return;
	}

	USkeletalMeshComponent* SkeletalMesh = GetMesh();
	UAnimInstance* AnimInstance = SkeletalMesh ? SkeletalMesh->GetAnimInstance() : nullptr;
	UAnimMontage* ActiveMontage = AnimInstance ? AnimInstance->GetCurrentActiveMontage() : nullptr;
	if (!AnimInstance || !ActiveMontage)
	{
		return;
	}

	// 한 공격이 여러 대상을 맞혀도 ExecuteHit는 한 번만 호출되지만, 네트워크 재전송이나
	// 연속 공격이 겹칠 때는 기존 타이머를 연장하는 형태로 유지한다.
	if (HitStopAnimInstance.IsValid() && HitStopMontage.IsValid() && HitStopMontage != ActiveMontage)
	{
		ResumeMeleeHitStop();
	}

	HitStopAnimInstance = AnimInstance;
	HitStopMontage = ActiveMontage;
	AnimInstance->Montage_Pause(ActiveMontage);
	GetWorldTimerManager().SetTimer(MeleeHitStopTimerHandle, this, &AASPlayerCharacter::ResumeMeleeHitStop,
		Duration, false);
}

void AASPlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	AASPlayerState* ASPlayerState = GetPlayerState<AASPlayerState>();

	// 캐릭터 기본 스탯과 리스폰 상태를 먼저 정리한다.
	if (IsValid(ASPlayerState))
	{
		if (!ASPlayerState->GetCharacterDefinition())
		{
			ASPlayerState->SetCharacterDefinition(CharacterDefinition);
		}

		ASPlayerState->ApplyCharacterDefinitionOnce();
		ASPlayerState->ResetForRespawn();
	}

	InitAbilitySystemFromPlayerState();

	if (IsValid(ASPlayerState))
	{
		ASPlayerState->GrantDefaultAbilitySetOnce(DefaultAbilitySet);
		ASPlayerState->GrantCharacterAbilitySetOnce();

		ASPlayerState->GetModuleComponent()->InitializeForAvatar();

		// 리스폰이면 PlayerState에 기록된 무기를 새 캐릭터에 다시 장착한다.
		if (UASItemInstance* EquippedItem = ASPlayerState->GetEquippedItemRecord())
		{
			EquipmentComponent->EquipItem(EquippedItem, true);
		}
	}
}

void AASPlayerCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	InitAbilitySystemFromPlayerState();
}

void AASPlayerCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();
	UpdateFootRingVisibility();
}

void AASPlayerCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	UpdateFootRingVisibility();
}

void AASPlayerCharacter::UpdateFootRingVisibility()
{
	if (FootRingDecal)
	{
		FootRingDecal->SetVisibility(IsLocallyControlled());
	}
}

bool AASPlayerCharacter::IsDead() const
{
	const UASAbilitySystemComponent* ASC = Cast<UASAbilitySystemComponent>(GetAbilitySystemComponent());
	return IsValid(ASC) && ASC->IsDead();
}

bool AASPlayerCharacter::IsMonsterTargetable_Implementation() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return !IsDead() && !IsDowned() && (!ASC || !ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed));
}

FVector AASPlayerCharacter::GetMonsterTargetLocation_Implementation() const
{
	return GetActorLocation();
}

float AASPlayerCharacter::GetMonsterTargetRadius_Implementation() const
{
	return GetCapsuleComponent()->GetScaledCapsuleRadius();
}

EASMonsterTargetCapability AASPlayerCharacter::GetMonsterTargetCapabilities_Implementation() const
{
	return ASPlayerCharacterTargeting::GetCapabilities();
}

float AASPlayerCharacter::GetMonsterTargetBaseScore_Implementation() const
{
	return ASPlayerCharacterTargeting::BaseScore;
}

void AASPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearZombieGrabState();
	if (OverheadActivityComponent && HasAuthority()) OverheadActivityComponent->ClearActivity();
	if (OverheadHealthBarComponent) OverheadHealthBarComponent->Unbind();
	GetWorldTimerManager().ClearTimer(ImpactReactionTimerHandle);
	GetWorldTimerManager().ClearTimer(KnockdownPhaseTimerHandle);
	GetWorldTimerManager().ClearTimer(StaggerProtectionTimerHandle);
	GetWorldTimerManager().ClearTimer(MeleeHitStopTimerHandle);
	GetWorldTimerManager().ClearTimer(ImpactHitStopTimerHandle);
	GetWorldTimerManager().ClearTimer(StandUpTimerHandle);
	ClearLocalHitVignette();
	// 입력 제한 태그는 PlayerState 의 ASC 에 붙어 있어서, 캐릭터가 사라질 때 직접 떼야 다음 캐릭터에 남지 않는다.
	ClearBossHitLock();
	ClearMobHitAttackLock();
	
	// 외형이 아직 로드 중이면 취소한다. 이미 적용됐으면 메시는 컴포넌트가 붙잡고 있어서 핸들만 놓아도 된다.
	if (VisualMeshLoadHandle.IsValid())
	{
		VisualMeshLoadHandle->CancelHandle();
	}
	VisualMeshLoadHandle.Reset();

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (HasAuthority() && bDebugGodEnabled)
		{
			// ASC는 PlayerState에 남으므로 이전 캐릭터의 치트 상태를 정리한다.
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug, 1,
				EGameplayTagReplicationState::TagAndCountToAll);
			bDebugGodEnabled = false;
		}

		if (AASPlayerState* ASPlayerState = Cast<AASPlayerState>(ASC->GetOwnerActor()))
		{
			ASPlayerState->GetModuleComponent()->SuspendForAvatar(this);
		}
	}
	// ASC 는 PlayerState 에 남으므로 파괴되는 캐릭터의 구독을 반드시 풀어야 한다.
	UnbindDeathDelegates();
	
	UnbindProgressionDelegates();

	Super::EndPlay(EndPlayReason);
}

void AASPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 외형은 Soft 참조라 여기서 불러온다. 서버는 무기를 외형 손 소켓에 붙여야 하고
	// 클라이언트는 화면에 보여야 하므로 모든 머신에서 각자 로드한다.
	LoadVisualMeshAsync();
}

void AASPlayerCharacter::LoadVisualMeshAsync()
{
	// 지정이 없으면 BP 컴포넌트에 들어 있는 메시를 그대로 쓴다 (기존 방식)
	if (VisualMeshAsset.IsNull())
	{
		return;
	}

	TArray<FSoftObjectPath> AssetsToLoad;
	AssetsToLoad.Add(VisualMeshAsset.ToSoftObjectPath());
	if (!VisualAnimClass.IsNull())
	{
		AssetsToLoad.Add(VisualAnimClass.ToSoftObjectPath());
	}

	// 이미 메모리에 있으면 콜백이 바로 불린다.
	VisualMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetsToLoad, FStreamableDelegate::CreateUObject(this, &AASPlayerCharacter::OnVisualMeshLoaded));
}

bool AASPlayerCharacter::IsVisualReady() const
{
	if (!HasActorBegunPlay()) return false;
	const auto* VisualMesh = FindComponentByTag<USkeletalMeshComponent>(TEXT("EquipmentAttach"));
	if (!VisualMesh) VisualMesh = GetMesh();
	if (!VisualMesh || !VisualMesh->IsRegistered() || !VisualMesh->GetSkeletalMeshAsset()) return false;
	if (!VisualMeshAsset.IsNull() && (!VisualMeshAsset.IsValid()
		|| VisualMesh->GetSkeletalMeshAsset() != VisualMeshAsset.Get())) return false;
	return VisualAnimClass.IsNull() || (VisualAnimClass.IsValid() && VisualMesh->GetAnimInstance()
		&& VisualMesh->GetAnimInstance()->IsA(VisualAnimClass.Get()));
}

void AASPlayerCharacter::OnVisualMeshLoaded()
{
	USkeletalMeshComponent* VisualMesh = FindComponentByTag<USkeletalMeshComponent>(TEXT("EquipmentAttach"));
	USkeletalMesh* LoadedMesh = VisualMeshAsset.Get();
	if (!VisualMesh || !LoadedMesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("[VisualMesh] %s 외형 적용 실패 (컴포넌트 %s, 메시 %s)"),
			*GetName(), *GetNameSafe(VisualMesh), *GetNameSafe(LoadedMesh));
		return;
	}

	// 메시를 먼저 넣고 애님 BP를 정해야 그 메시 기준으로 애님 인스턴스가 만들어진다.
	VisualMesh->SetSkeletalMeshAsset(LoadedMesh);
	UClass* LoadedAnimClass = VisualAnimClass.Get();
	if (LoadedAnimClass)
	{
		VisualMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		VisualMesh->SetAnimInstanceClass(LoadedAnimClass);
	}

	// 처음부터 메시가 있던 때와 같은 상태로 맞춘다.
	// 1) 외형은 기본 메시(Manny)의 포즈를 리타겟하므로 Manny 다음에 틱해야 한다.
	// 2) 컴포넌트가 메시 없이 등록됐으므로 틱과 애님 초기화를 다시 확실히 건다.
	VisualMesh->AddTickPrerequisiteComponent(GetMesh());
	VisualMesh->SetComponentTickEnabled(true);
	VisualMesh->InitAnim(true);

	UE_LOG(LogTemp, Log, TEXT("[VisualMesh] %s 외형 적용: %s / 애님 %s / 인스턴스 %s / 틱 %d / 부모 %s"),
		*GetName(), *LoadedMesh->GetName(), *GetNameSafe(LoadedAnimClass),
		*GetNameSafe(VisualMesh->GetAnimInstance()), VisualMesh->IsComponentTickEnabled() ? 1 : 0,
		*GetNameSafe(VisualMesh->GetAttachParent()));

	// 서버: 로드 전에 장착된 무기는 숨긴 기본 메시(Mesh) 손에 붙어 있다.
	// 외형 메시에 같은 소켓이 있으면 그쪽으로 옮긴다. 부착 정보는 클라이언트로 복제된다.
	if (HasAuthority() && EquipmentComponent)
	{
		AActor* EquippedActor = EquipmentComponent->GetEquippedActor();
		USceneComponent* WeaponRoot = EquippedActor ? EquippedActor->GetRootComponent() : nullptr;
		if (WeaponRoot && WeaponRoot->GetAttachParent() == GetMesh())
		{
			const FName SocketName = WeaponRoot->GetAttachSocketName();
			if (VisualMesh->DoesSocketExist(SocketName))
			{
				EquippedActor->AttachToComponent(VisualMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
			}
		}
	}
}

void AASPlayerCharacter::OnAbilitySystemInitialized()
{
	Super::OnAbilitySystemInitialized();

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (OverheadHealthBarComponent) OverheadHealthBarComponent->BindAbilitySystem(ASC);

	// PlayerState 가 다시 복제되면 또 불릴 수 있다. 두 번 걸리지 않게 먼저 푼다.
	UnbindDeathDelegates();

	// 죽음 판정은 서버만 한다. 클라이언트는 아래 태그로 알게 된다.
	if (HasAuthority())
	{
		HealthChangedHandle = ASC
			->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
			.AddUObject(this, &AASPlayerCharacter::HandleHealthChanged);
	}
	
	// 피격 연출은 모든 머신에서 체력 감소를 보고 직접 재생한다 (체력은 복제된다).
	if (IsValid(ASC))
	{
		if (HitReactHealthHandle.IsValid())
		{
			ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
				.Remove(HitReactHealthHandle);
		}
		HitReactHealthHandle = ASC
			->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
			.AddUObject(this, &AASPlayerCharacter::HandleHealthChangedForHitReact);
	}

	DeadTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleDeadTagChanged);

	DownedTagChangedHandle = ASC
	->RegisterGameplayTagEvent(ASGameplayTags::State_Downed, EGameplayTagEventType::NewOrRemoved)
	.AddUObject(this, &AASPlayerCharacter::HandleDownedTagChanged);

	StaggeredTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_Staggered, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleStaggeredTagChanged);
	HitLockedTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_HitLocked, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleHitLockedTagChanged);
	KnockdownFallingTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Falling, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleKnockdownPhaseTagChanged);
	KnockdownLyingTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Lying, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleKnockdownPhaseTagChanged);
	KnockdownGettingUpTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_GettingUp, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleKnockdownPhaseTagChanged);
	KnockdownGroggyTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Groggy, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleKnockdownPhaseTagChanged);
	
	InvulnerableTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_Invulnerable, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleInvulnerableTagChanged);

	WebBoundTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::State_WebBound, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleWebBoundTagChanged);

	BindZombieGrabEvents(*ASC);
	
	FrozenTagChangedHandle = ASC
		->RegisterGameplayTagEvent(ASGameplayTags::Debuff_Element_Frozen, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &AASPlayerCharacter::HandleFrozenTagChanged);
		
	
	// 속성 상태이상 아이콘: 화상·빙결·표식·약화 태그를 감시한다.
	const FGameplayTag ElementStatusTags[] = {
		ASGameplayTags::Debuff_Element_Burn,
		ASGameplayTags::Debuff_Element_Frozen,
		ASGameplayTags::Debuff_Element_Marked,
		ASGameplayTags::Debuff_Element_Weakened };
	for (const FGameplayTag& StatusTag : ElementStatusTags)
	{
		ElementStatusTagHandles.Add(StatusTag, ASC
			->RegisterGameplayTagEvent(StatusTag, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &AASPlayerCharacter::HandleElementStatusTagChanged));
	}

	// 늦게 접속한 클라이언트는 이미 죽어 있는 플레이어를 받을 수 있다. 태그 알림은 그때 오지 않는다.
	if (IsDead())
	{
		ApplyLocalDeath();
	}
	
	// 늦게 접속한 클라이언트는 이미 쓰러진 플레이어를 받을 수 있다.
	if (IsDowned())
	{
		HandleDownedTagChanged(ASGameplayTags::State_Downed, 1);
	}

	if (IsStaggered())
	{
		HandleStaggeredTagChanged(ASGameplayTags::State_Staggered, 1);
	}
	if (GetKnockdownPhase() != EASKnockdownPhase::None)
	{
		UpdateKnockdownPresentation();
	}
	
	// 클라이언트에서는 새 캐릭터보다 무적 태그가 먼저 도착할 수 있다. 그때는 태그 알림이 오지 않는다.
	const int32 InvulnerableCount = ASC->GetTagCount(ASGameplayTags::State_Invulnerable);
	if (InvulnerableCount > 0)
	{
		HandleInvulnerableTagChanged(ASGameplayTags::State_Invulnerable, InvulnerableCount);
	}


	if (IsWebBound())
	{
		HandleWebBoundTagChanged(ASGameplayTags::State_WebBound, 1);
	}
	
	
	// 늦게 접속하거나 리스폰한 경우, 이미 붙어 있는 상태이상 아이콘을 맞춘다.
	for (const TPair<FGameplayTag, FDelegateHandle>& Pair : ElementStatusTagHandles)
	{
		const int32 StatusCount = ASC->GetTagCount(Pair.Key);
		if (StatusCount > 0)
		{
			HandleElementStatusTagChanged(Pair.Key, StatusCount);
		}
	}

	// 늦은 ASC 초기화나 리스폰 뒤에도 서버 Registry가 현재 상태와 일치해야 한다.
	RefreshMonsterTargetingRegistration();
	
	BindProgressionDelegates();

	// 클라이언트는 폰과 PlayerState(ASC)가 따로 복제되어 도착 순서가 매번 다르다.
	// 폰이 먼저 오면 HUD가 ASC 없이 스킬바 연결을 시도해 빈 채로 남으므로,
	// ASC가 준비된 지금 HUD에 다시 연결하라고 알린다. (로컬 플레이어만, 중복 호출돼도 안전)
	if (IsLocallyControlled())
	{
		if (AASPlayerController* LocalController = Cast<AASPlayerController>(GetController()))
		{
			LocalController->OnLocalPawnChanged.Broadcast(this);
		}
	}
}

void AASPlayerCharacter::InitAbilitySystemFromPlayerState()
{
	AASPlayerState* ASPlayerState = GetPlayerState<AASPlayerState>();
	if (!IsValid(ASPlayerState))
	{
		return;
	}

	// ASC 의 주인은 PlayerState, 아바타는 이 캐릭터다.
	InitAbilitySystem(ASPlayerState->GetASAbilitySystemComponent(), ASPlayerState);
}

void AASPlayerCharacter::UnbindDeathDelegates()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (HealthChangedHandle.IsValid())
		{
			ASC
				->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
				.Remove(HealthChangedHandle);
		}
		
		if (HitReactHealthHandle.IsValid())
		{
			ASC
				->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
				.Remove(HitReactHealthHandle);
		}

		if (DeadTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
				.Remove(DeadTagChangedHandle);
		}
		
		if (DownedTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_Downed, EGameplayTagEventType::NewOrRemoved)
				.Remove(DownedTagChangedHandle);
		}

		if (StaggeredTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_Staggered, EGameplayTagEventType::NewOrRemoved)
				.Remove(StaggeredTagChangedHandle);
		}
		if (HitLockedTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_HitLocked, EGameplayTagEventType::NewOrRemoved)
				.Remove(HitLockedTagChangedHandle);
		}
		if (KnockdownFallingTagChangedHandle.IsValid())
		{
			ASC->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Falling, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownFallingTagChangedHandle);
		}
		if (KnockdownLyingTagChangedHandle.IsValid())
		{
			ASC->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Lying, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownLyingTagChangedHandle);
		}
		if (KnockdownGroggyTagChangedHandle.IsValid())
		{
			ASC->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_Groggy, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownGroggyTagChangedHandle);
		}
		if (KnockdownGettingUpTagChangedHandle.IsValid())
		{
			ASC->RegisterGameplayTagEvent(ASGameplayTags::State_KnockdownPhase_GettingUp, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownGettingUpTagChangedHandle);
		}
		if (InvulnerableTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_Invulnerable, EGameplayTagEventType::NewOrRemoved)
				.Remove(InvulnerableTagChangedHandle);
		}

		if (WebBoundTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::State_WebBound, EGameplayTagEventType::NewOrRemoved)
				.Remove(WebBoundTagChangedHandle);
		}
		UnbindZombieGrabEvents(*ASC);
		
		if (FrozenTagChangedHandle.IsValid())
		{
			ASC
				->RegisterGameplayTagEvent(ASGameplayTags::Debuff_Element_Frozen, EGameplayTagEventType::NewOrRemoved)
				.Remove(FrozenTagChangedHandle);
		}
		
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : ElementStatusTagHandles)
		{
			ASC->RegisterGameplayTagEvent(Pair.Key, EGameplayTagEventType::NewOrRemoved).Remove(Pair.Value);
		}
	}

	HealthChangedHandle.Reset();
	HitReactHealthHandle.Reset();
	DeadTagChangedHandle.Reset();
	DownedTagChangedHandle.Reset();
	StaggeredTagChangedHandle.Reset();
	KnockdownFallingTagChangedHandle.Reset();
	KnockdownLyingTagChangedHandle.Reset();
	KnockdownGettingUpTagChangedHandle.Reset();
	KnockdownGroggyTagChangedHandle.Reset();
	InvulnerableTagChangedHandle.Reset();
	WebBoundTagChangedHandle.Reset();
	FrozenTagChangedHandle.Reset();
	ElementStatusTagHandles.Reset();
}

void AASPlayerCharacter::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (Data.NewValue > 0.0f || !HasAuthority() || !IsValid(ASC) || IsDead() || IsDowned())
	{
		return;
	}

	// 멀티 규칙: 바로 죽지 않고 쓰러져서 파티원의 부활을 기다린다.
	const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	if (GameMode && GameMode->IsDownedEnabled())
	{
		EnterDowned();
		return;
	}

	// 누가 죽였는지를 이벤트에 싣는다. 효과로 깎인 경우에만 알 수 있고, 디버그 명령처럼 직접 바꾼 경우는 비어 있다.
	FGameplayEventData Payload;
	Payload.EventTag = ASGameplayTags::GameplayEvent_Death;
	Payload.Target = this;
	if (Data.GEModData != nullptr)
	{
		Payload.ContextHandle = Data.GEModData->EffectSpec.GetEffectContext();
		Payload.Instigator = Payload.ContextHandle.GetOriginalInstigator();
		Payload.OptionalObject = Data.GEModData->EffectSpec.Def;
	}

	RequestDeath(Payload);
}

void AASPlayerCharacter::HandleHealthChangedForHitReact(const FOnAttributeChangeData& Data)
{
	const float Damage = Data.OldValue - Data.NewValue;

	// 다운·사망시키는 피해: 피격 모션은 생략하지만, 맞은 본인 화면 효과는 가장 강하게 낸다.
	if (Data.NewValue <= 0.0f)
	{
		if (HasAuthority() && Damage > 0.0f)
		{
			SendHitFeedback(false, 1.0f, IsHitFromBoss(Data));
		}
		return;
	}
	if (!TryConsumeHitReactCooldown(Damage))
	{
		return;
	}

	if (AASPlayerState* PS = GetPlayerState<AASPlayerState>())
	{
		if (UASRelicComponent* RelicComp = PS->GetRelicComponent())
		{
			RelicComp->OnRelicEvent_TakeDamage(Damage);
		}
	}

	if (IsZombieGrabControlLocked())
	{
		return;
	}
	if (!bApplyingZombieSlamDamage)
	{
		OnHitReact(Damage);
	}

	// 피격음·붉은 테두리·흔들림은 맞은 본인만 본다.
	// 도트 여부·피해 크기·보스 여부는 서버만 알 수 있어서 서버가 정해 보낸다.
	if (!HasAuthority())
	{
		return;
	}
	const bool bPeriodic = Data.GEModData && Data.GEModData->EffectSpec.GetPeriod() > 0.0f;
	const bool bBossHit = !bPeriodic && IsHitFromBoss(Data);
	SendHitFeedback(bPeriodic, ComputeHitFeedbackStrength(Damage), bBossHit);

	// 도트 피해는 입력 제한을 걸지 않는다.
	if (bPeriodic)
	{
		return;
	}
	// 일반 공격은 보스·잡몹 모두 공격·스킬만 잠깐 막는다. 이동·회피는 그대로.
	// 강경직 이상(Heavy, Knockdown)은 ApplyImpactReaction에서 입력 전체 제한을 추가로 건다.
	ApplyMobHitAttackLock();
}

bool AASPlayerCharacter::IsHitFromBoss(const FOnAttributeChangeData& Data) const
{
	if (!Data.GEModData)
	{
		return false;
	}
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Data.GEModData->EffectSpec.GetContext().GetInstigator());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	return Definition && Definition->StaggerResistance == EASStaggerResistance::Boss;
}

void AASPlayerCharacter::ApplyBossHitLock()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !ASC || BossHitLockDuration <= 0.0f || IsDead() || IsDowned())
	{
		return;
	}
	if (!bBossHitLocked)
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_HitLocked, 1, EGameplayTagReplicationState::TagAndCountToAll);
		bBossHitLocked = true;
	}
	// 제한 중에 또 맞으면 시간을 처음부터 다시 센다.
	GetWorldTimerManager().SetTimer(BossHitLockTimerHandle, this, &AASPlayerCharacter::ClearBossHitLock,
		BossHitLockDuration, false);
}

void AASPlayerCharacter::ClearBossHitLock()
{
	GetWorldTimerManager().ClearTimer(BossHitLockTimerHandle);
	if (!bBossHitLocked)
	{
		return;
	}
	bBossHitLocked = false;
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_HitLocked, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void AASPlayerCharacter::ApplyMobHitAttackLock()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	// 이미 걸려 있으면 시간을 늘리지 않는다. 계속 맞아도 계속 묶이지 않게.
	if (!HasAuthority() || !ASC || MobHitAttackLockDuration <= 0.0f || bMobHitAttackLocked || IsDead() || IsDowned())
	{
		return;
	}
	ASC->AddLooseGameplayTag(ASGameplayTags::State_AttackLocked, 1, EGameplayTagReplicationState::TagAndCountToAll);
	bMobHitAttackLocked = true;
	GetWorldTimerManager().SetTimer(MobHitAttackLockTimerHandle, this, &AASPlayerCharacter::ClearMobHitAttackLock,
		MobHitAttackLockDuration, false);
}

void AASPlayerCharacter::ClearMobHitAttackLock()
{
	GetWorldTimerManager().ClearTimer(MobHitAttackLockTimerHandle);
	if (!bMobHitAttackLocked)
	{
		return;
	}
	bMobHitAttackLocked = false;
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_AttackLocked, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void AASPlayerCharacter::HandleHitLockedTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount <= 0)
	{
		return;
	}
	// 입력은 컨트롤러가 태그를 보고 막는다. 여기서는 이미 진행 중인 이동만 멈춘다.
	StopMovementKeepHeldMove();
}

void AASPlayerCharacter::StopMovementKeepHeldMove()
{
	if (AController* OwnController = GetController())
	{
		if (AASPlayerController* PlayerController = Cast<AASPlayerController>(OwnController))
		{
			// 경로만 멈추고 우클릭 홀드는 유지한다 (로컬 컨트롤러에서만 동작).
			PlayerController->CancelMovementForCommittedAbility(true);
		}
		else
		{
			OwnController->StopMovement();
		}
	}
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}
}

void AASPlayerCharacter::ClientPlayHitFeedback_Implementation(const bool bPeriodic, const float Strength, const bool bBossHit)
{
	PlayLocalHitFeedback(bPeriodic, Strength, bBossHit);
}

void AASPlayerCharacter::SendHitFeedback(const bool bPeriodic, const float Strength, const bool bBossHit)
{
	if (IsLocallyControlled())
	{
		PlayLocalHitFeedback(bPeriodic, Strength, bBossHit);
	}
	else
	{
		ClientPlayHitFeedback(bPeriodic, Strength, bBossHit);
	}
}

float AASPlayerCharacter::ComputeHitFeedbackStrength(const float Damage) const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	const float MaxHealth = ASC ? ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()) : 0.0f;
	if (MaxHealth <= 0.0f)
	{
		return 1.0f;
	}
	return FMath::GetMappedRangeValueClamped(
		FVector2D(HitFeedbackSmallDamageRatio, HitFeedbackLargeDamageRatio), FVector2D(0.0f, 1.0f), Damage / MaxHealth);
}

void AASPlayerCharacter::PlayLocalHitFeedback(const bool bPeriodic, const float Strength, const bool bBossHit)
{
	if (!IsLocallyControlled())
	{
		return;
	}

	PlayLocalHitSound(bPeriodic);

	// 붉은 테두리: 도트는 따로 정한 약한 값, 그 외는 피해 크기에 따라.
	const float VignetteOpacity = bPeriodic ? DotHitVignetteOpacity : FMath::Lerp(HitVignetteMinOpacity, 1.0f, Strength);
	if (VignetteOpacity > 0.0f)
	{
		PlayLocalHitVignette(VignetteOpacity);
	}

	// 보스 피격 흔들림: 피해 크기에 따라 세기를 나눈다. 맞은 본인 카메라에서만 재생한다.
	if (bBossHit && BossHitCameraShake)
	{
		if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
		{
			if (PlayerController->PlayerCameraManager)
			{
				PlayerController->PlayerCameraManager->StartCameraShake(BossHitCameraShake,
					FMath::Lerp(BossHitShakeMinScale, 1.0f, Strength));
				if (AASPlayerCameraManager* CameraManager = Cast<AASPlayerCameraManager>(PlayerController->PlayerCameraManager))
				{
					CameraManager->SuppressMotionBlur(HitShakeBlurOffDuration);
				}
			}
		}
	}
}

void AASPlayerCharacter::PlayLocalHitSound(bool bPeriodic)
{
	// 도트 피해는 전용 사운드가 있으면 그걸 쓰고, 없으면 일반 피격음을 쓴다
	USoundBase* Sound = (bPeriodic && DotHitSound) ? DotHitSound.Get() : HitSound.Get();
	if (!Sound || !IsLocallyControlled())
	{
		return;
	}
	UGameplayStatics::PlaySound2D(this, Sound, bPeriodic ? DotHitSoundVolume : 1.0f);
}

void AASPlayerCharacter::PlayLocalHitVignette(const float Opacity)
{
	const auto* GameState = GetWorld()->GetGameState<AASGameState>();
	if (GameState && GameState->IsGameEnded()) return;

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!HitVignetteWidgetClass || !PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}

	// 처음 맞을 때 한 번 만들어 두고 이후에는 투명도만 바꾼다. HUD보다 아래에 그린다.
	if (!HitVignetteWidget)
	{
		HitVignetteWidget = CreateWidget<UUserWidget>(PlayerController, HitVignetteWidgetClass);
		if (!HitVignetteWidget)
		{
			return;
		}
		HitVignetteWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
		HitVignetteWidget->AddToViewport(-1);
	}

	// 남아 있는 효과보다 약하면 그 값을 유지한다. 큰 피격 직후 작은 피격으로 효과가 약해지지 않게.
	HitVignetteStartOpacity = FMath::Clamp(FMath::Max(Opacity, HitVignetteWidget->GetRenderOpacity()), 0.0f, 1.0f);
	HitVignetteStartTime = GetWorld()->GetTimeSeconds();
	HitVignetteWidget->SetRenderOpacity(HitVignetteStartOpacity);
	GetWorldTimerManager().SetTimer(HitVignetteTimerHandle, this, &AASPlayerCharacter::TickHitVignetteFade, 0.016f, true);
}

void AASPlayerCharacter::ClearLocalHitVignette()
{
	GetWorldTimerManager().ClearTimer(HitVignetteTimerHandle);
	if (HitVignetteWidget)
	{
		HitVignetteWidget->RemoveFromParent();
		HitVignetteWidget = nullptr;
	}
}

void AASPlayerCharacter::TickHitVignetteFade()
{
	if (!HitVignetteWidget)
	{
		GetWorldTimerManager().ClearTimer(HitVignetteTimerHandle);
		return;
	}

	const float Alpha = static_cast<float>(GetWorld()->GetTimeSeconds() - HitVignetteStartTime)
		/ FMath::Max(0.05f, HitVignetteDuration);
	HitVignetteWidget->SetRenderOpacity(HitVignetteStartOpacity * FMath::Clamp(1.0f - Alpha, 0.0f, 1.0f));
	if (Alpha >= 1.0f)
	{
		GetWorldTimerManager().ClearTimer(HitVignetteTimerHandle);
	}
}

bool AASPlayerCharacter::TryConsumeHitReactCooldown(float HitStrength)
{
	if (HitStrength < HitReactMinDamage || IsDead() || IsDowned())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (LastHitReactTime >= 0.0 && Now - LastHitReactTime < HitReactCooldown)
	{
		return false;
	}
	LastHitReactTime = Now;
	return true;
}

void AASPlayerCharacter::MulticastDebugNoDamageHitReact_Implementation(float AttemptedDamage)
{
	if (TryConsumeHitReactCooldown(AttemptedDamage))
	{
		OnHitReact(0.0f);
	}
}

void AASPlayerCharacter::RequestDeath(const FGameplayEventData& Payload)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || IsDead())
	{
		return;
	}

	// 사망 어빌리티가 이 이벤트로 켜진다. 돌려주는 값은 켜진 어빌리티 수다.
	const int32 ActivatedCount = ASC->HandleGameplayEvent(ASGameplayTags::GameplayEvent_Death, &Payload);
	if (ActivatedCount == 0)
	{
		// 어빌리티 세트에 사망 어빌리티가 없다. 연출 없이 바로 죽인다. 리스폰이 막히는 것보다 낫다.
		UE_LOG(LogTemp, Warning, TEXT("[Player] %s 사망 어빌리티가 없어 연출 없이 사망 처리한다. DA_AbilitySet_Player 에 GA_Death 를 넣어야 한다."), *GetName());
		ASC->CancelAllAbilities();
		StartDeath();
		FinishDeath();
	}
}

bool AASPlayerCharacter::IsDowned() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed);
}

float AASPlayerCharacter::GetServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.f;
	}
	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

float AASPlayerCharacter::GetDownedTimeRemaining() const
{
	if (!IsDowned())
	{
		return 0.f;
	}
	if (BleedOutPausedRemaining >= 0.f)
	{
		return BleedOutPausedRemaining;
	}
	return FMath::Max(0.f, BleedOutEndServerTime - GetServerTimeSeconds());
}

float AASPlayerCharacter::GetReviveProgress() const
{
	if (!bBeingRevived || ActiveReviveDuration <= 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp((GetServerTimeSeconds() - ReviveStartServerTime) / ActiveReviveDuration, 0.f, 1.f);
}

AASPlayerCharacter* AASPlayerCharacter::GetCurrentReviveTarget() const
{
	// 파티원이 3명뿐이라 매번 훑어도 부담이 없다.
	for (TActorIterator<AASPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AASPlayerCharacter* Other = *It;
		if (Other && Other != this && Other->IsBeingRevived() && Other->ReplicatedReviver == this)
		{
			return Other;
		}
	}
	return nullptr;
}

float AASPlayerCharacter::GetCurrentVisionRadius() const
{
	const UASVisionSourceComponent* VisionSource = FindComponentByClass<UASVisionSourceComponent>();
	const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* FogManager = VisionSubsystem ? VisionSubsystem->GetFogOfWarManager() : nullptr;
	const UASVisionDefinition* VisionDefinition = FogManager ? FogManager->GetVisionDefinition() : nullptr;
	if (!VisionSource || !VisionDefinition)
	{
		return -1.0f;
	}

	// 서버 시간 기준 밤 비율이라 서버·클라이언트가 같은 반경을 얻는다.
	return VisionSource->GetVisionRadius(VisionDefinition->Settings, FogManager->GetNightAlpha());
}

float AASPlayerCharacter::ResolveAttackRange(const AActor* Avatar, const UASItemDefinition* Definition)
{
	if (!Definition)
	{
		return 0.0f;
	}

	const float WeaponRange = FMath::Max(0.0f, Definition->AttackRange);
	return WeaponRange;
}

void AASPlayerCharacter::OnRep_LyingDown()
{
	// 부활(누운 자세 해제) 이펙트. 쓰러진 채 죽으면 bLyingDown이 켜진 채라 여기 오지 않는다.
	// 아래 몽타주 확인보다 먼저 둬서 애니가 없어도 이펙트는 나오게 한다.
	if (!bLyingDown && GetNetMode() != NM_DedicatedServer)
	{
		if (ReviveEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(ReviveEffect, GetRootComponent(), NAME_None,
				FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
		}
		// 부활 소리는 부활한 본인에게만 들린다 (이펙트는 모두에게 보임)
		if (ReviveSound && IsLocallyControlled())
		{
			UGameplayStatics::PlaySound2D(this, ReviveSound);
		}
	}

	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance || !DownedMontage)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(StandUpTimerHandle);

	if (bLyingDown)
	{
		// 쓰러짐: 처음부터 재생, 마지막 누운 자세 유지 (몽타주 Auto Blend Out 끔)
		AnimInstance->Montage_Play(DownedMontage, 1.f);
		return;
	}

	// 부활: 지금 자세에서 거꾸로 재생해 일어선다
	FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(DownedMontage);
	if (!MontageInstance)
	{
		return;
	}

	const float CurrentPosition = MontageInstance->GetPosition();
	MontageInstance->SetPlayRate(-StandUpPlayRate);
	MontageInstance->SetPlaying(true); // 끝에서 멈춰 있던 몽타주를 다시 움직인다

	// 처음 자세(서 있음)에 도착할 때쯤 몽타주를 끝내 원래 이동 애니메이션으로 돌아간다
	GetWorldTimerManager().SetTimer(StandUpTimerHandle, this, &AASPlayerCharacter::FinishStandUp,
		FMath::Max(0.05f, CurrentPosition / StandUpPlayRate), false);
}

void AASPlayerCharacter::FinishStandUp()
{
	if (UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
	{
		AnimInstance->Montage_Stop(0.2f, DownedMontage);
	}
}

bool AASPlayerCharacter::IsStaggered() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered);
}

FASKnockdownTiming AASPlayerCharacter::ComputeKnockdownTiming(
	const float DownTime, const float FallDuration, const float GetUpDuration, const bool bLockDuringGetUp)
{
	const auto SafeDuration = [](const float Value)
	{
		return FMath::IsFinite(Value) ? FMath::Max(0.0f, Value) : 0.0f;
	};

	FASKnockdownTiming Timing;
	Timing.FallDuration = SafeDuration(FallDuration);
	Timing.GetUpDuration = SafeDuration(GetUpDuration);
	Timing.LyingDuration = FMath::Max(0.0f, SafeDuration(DownTime) - Timing.FallDuration);
	Timing.ControlLockDuration = FMath::Max(SafeDuration(DownTime), Timing.FallDuration)
		+ (bLockDuringGetUp ? Timing.GetUpDuration : 0.0f);
	return Timing;
}

EASKnockdownPhase AASPlayerCharacter::GetKnockdownPhase() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC)
	{
		return EASKnockdownPhase::None;
	}
	if (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockdownPhase_Falling)) return EASKnockdownPhase::Falling;
	if (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockdownPhase_Lying)) return EASKnockdownPhase::Lying;
	if (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockdownPhase_GettingUp)) return EASKnockdownPhase::GettingUp;
	if (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockdownPhase_Groggy)) return EASKnockdownPhase::Groggy;
	return EASKnockdownPhase::None;
}

float AASPlayerCharacter::GetKnockdownSectionDuration(const FName SectionName, const float PlayRate) const
{
	if (!KnockdownMontage || PlayRate <= 0.0f)
	{
		return 0.0f;
	}
	const int32 SectionIndex = KnockdownMontage->GetSectionIndex(SectionName);
	return SectionIndex == INDEX_NONE ? 0.0f : FMath::Max(0.0f, KnockdownMontage->GetSectionLength(SectionIndex) / PlayRate);
}

float AASPlayerCharacter::GetKnockdownFallDuration() const
{
	return GetKnockdownSectionDuration(KnockdownFallSection, KnockdownFallPlayRate);
}

void AASPlayerCharacter::HandleKnockdownPhaseTagChanged(const FGameplayTag, const int32)
{
	if (GetKnockdownPhase() == EASKnockdownPhase::None)
	{
		const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
		if (ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown))
		{
			return;
		}
	}
	UpdateKnockdownPresentation();
}

void AASPlayerCharacter::UpdateKnockdownPresentation()
{
	const EASKnockdownPhase Phase = IsDead() || IsDowned() ? EASKnockdownPhase::None : GetKnockdownPhase();
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = Phase == EASKnockdownPhase::None;
	}
	if (Phase != EASKnockdownPhase::None)
	{
		bTurningToYaw = false;
		SetActorTickEnabled(false);
	}
	if (Phase == LocalKnockdownPhase)
	{
		return;
	}
	const bool bLeavingGetUp = LocalKnockdownPhase == EASKnockdownPhase::GettingUp;
	if (LocalKnockdownPhase == EASKnockdownPhase::Lying && Phase != EASKnockdownPhase::Lying)
	{
		ZombieSlamTorsoDepth = 0.0f;
	}
	LocalKnockdownPhase = Phase;
	GetWorldTimerManager().ClearTimer(KnockdownAirHoldTimerHandle);
	GetWorldTimerManager().ClearTimer(KnockdownAirResumeTimerHandle);
	if (Phase == EASKnockdownPhase::Falling || Phase == EASKnockdownPhase::Lying || Phase == EASKnockdownPhase::Groggy)
	{
		SetActorRotation(FRotator(0.0f, KnockdownFacingYaw, 0.0f));
	}

	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (bLeavingGetUp && LocalZombieThrowGetUpMontage)
	{
		if (AnimInstance)
		{
			AnimInstance->Montage_Stop(0.2f, LocalZombieThrowGetUpMontage);
		}
		LocalZombieThrowGetUpMontage = nullptr;
	}
	if (AnimInstance && GroggyMontage && Phase != EASKnockdownPhase::Groggy)
	{
		AnimInstance->Montage_Stop(0.15f, GroggyMontage);
	}
	if (Phase == EASKnockdownPhase::Groggy && !IsDead() && !IsDowned())
	{
		UE_LOG(LogTemp, Display, TEXT("[Knockdown] Groggy presentation Player=%s NetMode=%d AnimInstance=%d GroggyMontage=%s"),
			*GetName(), static_cast<int32>(GetNetMode()), static_cast<int32>(AnimInstance != nullptr), *GetNameSafe(GroggyMontage));
		if (AnimInstance && GroggyMontage && GetNetMode() != NM_DedicatedServer)
		{
			AnimInstance->Montage_Play(GroggyMontage, 1.0f);
		}
		OnKnockdownPhaseChanged(Phase);
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[Knockdown] Presentation Player=%s NetMode=%d Phase=%d AnimInstance=%d Montage=%s"),
		*GetName(), static_cast<int32>(GetNetMode()), static_cast<int32>(Phase), static_cast<int32>(AnimInstance != nullptr), *GetNameSafe(KnockdownMontage));
	if (Phase != EASKnockdownPhase::None && (!AnimInstance || !KnockdownMontage || GetNetMode() == NM_DedicatedServer))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Knockdown] Montage skipped Player=%s AnimInstance=%d Montage=%d DedicatedServer=%d"),
			*GetName(), static_cast<int32>(AnimInstance != nullptr), static_cast<int32>(KnockdownMontage != nullptr), static_cast<int32>(GetNetMode() == NM_DedicatedServer));
	}
	if (Phase == EASKnockdownPhase::None || IsDead() || IsDowned())
	{
		if (AnimInstance && KnockdownMontage)
		{
			AnimInstance->Montage_Stop(0.2f, KnockdownMontage);
		}
		OnKnockdownPhaseChanged(EASKnockdownPhase::None);
		return;
	}

	if (AnimInstance && KnockdownMontage && GetNetMode() != NM_DedicatedServer)
	{
		switch (Phase)
		{
		case EASKnockdownPhase::Falling:
			AnimInstance->Montage_Play(KnockdownMontage, KnockdownFallPlayRate);
			AnimInstance->Montage_JumpToSection(KnockdownFallSection, KnockdownMontage);
			// The Lying signal arrives after the fall ends; keep the clip on the lie section so it cannot run on into get-up early.
			AnimInstance->Montage_SetNextSection(KnockdownFallSection, KnockdownLieSection, KnockdownMontage);
			AnimInstance->Montage_SetNextSection(KnockdownLieSection, KnockdownLieSection, KnockdownMontage);
			if (KnockdownAirHangTime > 0.0f)
			{
				// 맞자마자 쓰러지기 시작해 반쯤 누운 자세에서 멈추고, 체공이 끝나는 시점에 이어서 재생한다.
				const float HoldDelay = KnockdownAirHoldFraction * GetKnockdownFallDuration();
				if (KnockdownAirHangTime > HoldDelay)
				{
					const TWeakObjectPtr<UAnimInstance> WeakAnim(AnimInstance);
					// 재생 속도를 0으로 두면 재개하는 순간 몽타주가 Fall 끝으로 도약하는 것이 로그로 확인되어, 일시정지/재개 API를 쓴다.
					GetWorldTimerManager().SetTimer(KnockdownAirHoldTimerHandle, FTimerDelegate::CreateLambda([WeakAnim, Montage = KnockdownMontage]()
					{
						if (WeakAnim.IsValid() && WeakAnim->Montage_IsPlaying(Montage)) WeakAnim->Montage_Pause(Montage);
					}),
						FMath::Max(KINDA_SMALL_NUMBER, HoldDelay), false);
					// 재개할 때 남은 Fall 구간을 쓰러짐 단계가 끝나기까지 남은 시간에 딱 맞춰 재생한다. 히트스톱 등으로 멈춘 위치가 밀려도
					// Fall이 일찍 끝나 Lie 구간이 반복 재생되지 않는다.
					const float RemainingPhaseTime = FMath::Max(0.05f, GetKnockdownFallDuration() - HoldDelay);
					GetWorldTimerManager().SetTimer(KnockdownAirResumeTimerHandle, FTimerDelegate::CreateLambda(
						[WeakAnim, Montage = KnockdownMontage, RemainingPhaseTime]()
					{
						if (!WeakAnim.IsValid() || !Montage || !WeakAnim->Montage_IsActive(Montage)) return;
						const float SectionLeft = Montage->GetSectionTimeLeftFromPos(WeakAnim->Montage_GetPosition(Montage));
						WeakAnim->Montage_Resume(Montage);
						WeakAnim->Montage_SetPlayRate(Montage, FMath::Max(0.05f, SectionLeft / RemainingPhaseTime));
					}), KnockdownAirHangTime, false);
				}
			}
			break;
		case EASKnockdownPhase::Lying:
			if (!AnimInstance->Montage_IsActive(KnockdownMontage))
			{
				AnimInstance->Montage_Play(KnockdownMontage, KnockdownFallPlayRate);
				AnimInstance->Montage_SetNextSection(KnockdownLieSection, KnockdownLieSection, KnockdownMontage);
			}
			AnimInstance->Montage_JumpToSection(KnockdownLieSection, KnockdownMontage);
			if (KnockdownLandingLie > 0.0f)
			{
				// 체공 뒤 착지: 누운 구간을 누워 있는 시간에 맞춰 한 번 재생하고 그대로 일어나기로 이어 가, 프레임이 건너뛰어지지 않게 한다.
				const float LieLength = GetKnockdownSectionDuration(KnockdownLieSection, 1.0f);
				AnimInstance->Montage_SetNextSection(KnockdownLieSection, KnockdownGetUpSection, KnockdownMontage);
				AnimInstance->Montage_Resume(KnockdownMontage);
				AnimInstance->Montage_SetPlayRate(KnockdownMontage, LieLength > 0.0f ? FMath::Max(0.05f, LieLength / KnockdownLandingLie) : KnockdownFallPlayRate);
			}
			else
			{
				AnimInstance->Montage_SetPlayRate(KnockdownMontage, 0.0f);
			}
			break;
		case EASKnockdownPhase::GettingUp:
			if (LocalZombieThrowGetUpMontage && AnimInstance->Montage_IsPlaying(LocalZombieThrowGetUpMontage))
			{
				break;
			}
			if (!AnimInstance->Montage_IsActive(KnockdownMontage))
			{
				AnimInstance->Montage_Play(KnockdownMontage, KnockdownGetUpPlayRate);
			}
			// 누운 구간에서 이미 일어나기로 넘어왔다면 다시 점프하지 않고 그대로 이어 간다.
			if (!(KnockdownLandingLie > 0.0f && AnimInstance->Montage_GetCurrentSection(KnockdownMontage) == KnockdownGetUpSection))
			{
				AnimInstance->Montage_JumpToSection(KnockdownGetUpSection, KnockdownMontage);
			}
			AnimInstance->Montage_Resume(KnockdownMontage);
			AnimInstance->Montage_SetPlayRate(KnockdownMontage, KnockdownGetUpPlayRate);
			break;
		default:
			break;
		}
		// Playing=0 right after Montage_Play means the montage was rejected (slot missing in the AnimBP or wrong skeleton).
		UE_LOG(LogTemp, Display, TEXT("[Knockdown] Montage Player=%s Phase=%d Playing=%d Section=%s Position=%.3f"),
			*GetName(), static_cast<int32>(Phase), static_cast<int32>(AnimInstance->Montage_IsPlaying(KnockdownMontage)),
			*AnimInstance->Montage_GetCurrentSection(KnockdownMontage).ToString(), AnimInstance->Montage_GetPosition(KnockdownMontage));
	}
	OnKnockdownPhaseChanged(Phase);
}

void AASPlayerCharacter::ClientSetKnockdownFacing_Implementation(const float Yaw)
{
	KnockdownFacingYaw = Yaw;
	SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
	UE_LOG(LogTemp, Display, TEXT("[Knockdown] Facing applied on owner Player=%s Yaw=%.1f"), *GetName(), Yaw);
}

void AASPlayerCharacter::OnRep_KnockdownSerial()
{
	// 같은 단계에서 다시 넉다운되면 단계 변화가 없으므로 연출을 강제로 처음부터 다시 시작한다.
	LocalKnockdownPhase = EASKnockdownPhase::None;
	UpdateKnockdownPresentation();
}

void AASPlayerCharacter::OnRep_KnockdownFacingYaw()
{
	const EASKnockdownPhase Phase = GetKnockdownPhase();
	if (Phase == EASKnockdownPhase::Falling || Phase == EASKnockdownPhase::Lying || Phase == EASKnockdownPhase::Groggy)
	{
		SetActorRotation(FRotator(0.0f, KnockdownFacingYaw, 0.0f));
	}
}

void AASPlayerCharacter::ClearKnockdownPhase(const bool bRemoveReactionTags, const bool bStopMontage)
{
	GetWorldTimerManager().ClearTimer(KnockdownPhaseTimerHandle);
	PendingZombieThrowGetUpMontage = nullptr;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (HasAuthority() && IsValid(ASC))
	{
		const FGameplayTag PhaseTags[] = { ASGameplayTags::State_KnockdownPhase_Falling,
			ASGameplayTags::State_KnockdownPhase_Lying, ASGameplayTags::State_KnockdownPhase_GettingUp,
			ASGameplayTags::State_KnockdownPhase_Groggy };
		for (const FGameplayTag& Tag : PhaseTags)
		{
			ASC->SetLooseGameplayTagCount(Tag, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}
		if (bRemoveReactionTags)
		{
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_KnockedDown, 0, EGameplayTagReplicationState::TagAndCountToAll);
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_Staggered, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
	if (bStopMontage)
	{
		if (UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
		{
			if (KnockdownMontage) AnimInstance->Montage_Stop(0.2f, KnockdownMontage);
			if (GroggyMontage) AnimInstance->Montage_Stop(0.2f, GroggyMontage);
			if (LocalZombieThrowGetUpMontage) AnimInstance->Montage_Stop(0.2f, LocalZombieThrowGetUpMontage);
		}
	}
	LocalZombieThrowGetUpMontage = nullptr;
	if (bRemoveReactionTags)
	{
		UpdateKnockdownPresentation();
		FinishZombieGrabRecovery();
	}
}

void AASPlayerCharacter::HandleKnockdownPhaseTransition()
{
	if (!HasAuthority())
	{
		return;
	}
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!IsValid(ASC)) return;
	UE_LOG(LogTemp, Display, TEXT("[Knockdown] Phase timer Player=%s CurrentPhase=%d Dead=%d Downed=%d"),
		*GetName(), static_cast<int32>(GetKnockdownPhase()), static_cast<int32>(IsDead()), static_cast<int32>(IsDowned()));
	if (IsDead() || IsDowned())
	{
		ClearKnockdownPhase(true, true);
		return;
	}

	switch (GetKnockdownPhase())
	{
	case EASKnockdownPhase::Falling:
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_KnockdownPhase_Falling, 1, EGameplayTagReplicationState::TagAndCountToAll);
		ASC->AddLooseGameplayTag(ASGameplayTags::State_KnockdownPhase_Lying, 1, EGameplayTagReplicationState::TagAndCountToAll);
		GetWorldTimerManager().SetTimer(KnockdownPhaseTimerHandle, this, &AASPlayerCharacter::HandleKnockdownPhaseTransition,
			FMath::Max(KINDA_SMALL_NUMBER, ActiveKnockdownTiming.LyingDuration), false);
		break;
	case EASKnockdownPhase::Lying:
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_KnockdownPhase_Lying, 1, EGameplayTagReplicationState::TagAndCountToAll);
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_KnockedDown, 1, EGameplayTagReplicationState::TagAndCountToAll);
		if (!bLockControlDuringGetUp)
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Staggered, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
		ASC->AddLooseGameplayTag(ASGameplayTags::State_KnockdownPhase_GettingUp, 1, EGameplayTagReplicationState::TagAndCountToAll);
		PlayZombieThrowGetUp();
		GetWorldTimerManager().SetTimer(KnockdownPhaseTimerHandle, this, &AASPlayerCharacter::HandleKnockdownPhaseTransition,
			FMath::Max(KINDA_SMALL_NUMBER, ActiveKnockdownTiming.GetUpDuration), false);
		break;
	case EASKnockdownPhase::GettingUp:
		ClearKnockdownPhase(true, false);
		break;
	case EASKnockdownPhase::Groggy:
		// 그로기 시간이 지나도록 넉다운 공격이 이어지지 않았다. 그냥 풀어 준다.
		ClearKnockdownPhase(true, true);
		break;
	default:
		break;
	}
}

void AASPlayerCharacter::ReleaseGroggy()
{
	if (!HasAuthority() || GetKnockdownPhase() != EASKnockdownPhase::Groggy)
	{
		return;
	}

	ClearKnockdownPhase(true, true);
}

void AASPlayerCharacter::ApplyImpactReaction(const FASCombatImpactContext& ImpactContext)
{
	ApplyImpactReactionInternal(ImpactContext, false);
}

void AASPlayerCharacter::ApplyImpactReactionInternal(const FASCombatImpactContext& ImpactContext,
	const bool bForcedGrabKnockdown, const float ForcedLyingDuration)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || IsDead() || IsDowned())
	{
		return;
	}
	
	// 강경직 이상은 입력을 전부 짧게 막고, 맞은 본인 화면에서 히트스탑을 재생한다.
	// 슈퍼아머 등으로 경직 반응이 무시돼도 이 둘은 적용한다.
	if (!bForcedGrabKnockdown
		&& (ImpactContext.Preset == EASImpactPreset::Heavy || ImpactContext.Preset == EASImpactPreset::Knockdown))
	{
		ApplyBossHitLock();
		ClientPlayImpactHitStop(ImpactHitStopDuration);
	}

	const UASCombatImpactSettings* ImpactSettings = GetDefault<UASCombatImpactSettings>();
	if (!ImpactSettings)
	{
		return;
	}

	const EASResolvedHitReaction Reaction = ImpactSettings->ResolvePlayerReaction(
		ImpactContext.Preset,
		!bForcedGrabKnockdown && ASC->HasMatchingGameplayTag(ASGameplayTags::State_SuperArmor),
		!bForcedGrabKnockdown && ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected)
			&& !ImpactContext.bIgnorePlayerStaggerProtection);
	if (Reaction != EASResolvedHitReaction::StrongStagger
		&& Reaction != EASResolvedHitReaction::Knockdown)
	{
		if (ImpactContext.Preset == EASImpactPreset::Knockdown || ImpactContext.Preset == EASImpactPreset::Heavy)
		{
			UE_LOG(LogTemp, Display, TEXT("[Knockdown] Reaction ignored Player=%s Preset=%d Resolved=%d SuperArmor=%d StaggerProtected=%d"),
				*GetName(), static_cast<int32>(ImpactContext.Preset), static_cast<int32>(Reaction),
				static_cast<int32>(ASC->HasMatchingGameplayTag(ASGameplayTags::State_SuperArmor)),
				static_cast<int32>(ASC->HasMatchingGameplayTag(ASGameplayTags::State_StaggerProtected)));
		}
		return;
	}

	FGameplayTagContainer SurvivingTags;
	SurvivingTags.AddTag(ASGameplayTags::Ability_Behavior_SurvivesDeath);
	ASC->CancelAbilities(nullptr, &SurvivingTags);
	GetWorldTimerManager().ClearTimer(ImpactReactionTimerHandle);
	GetWorldTimerManager().ClearTimer(KnockdownPhaseTimerHandle);

	const bool bStartsLying = bForcedGrabKnockdown && ForcedLyingDuration > 0.0f;
	if (Reaction == EASResolvedHitReaction::Knockdown)
	{
		const bool bWasGroggy = GetKnockdownPhase() == EASKnockdownPhase::Groggy;
		ClearKnockdownPhase(false, false);
		KnockdownFacingYaw = GetActorRotation().Yaw;
		if (ImpactContext.bAlignPlayerFallToHitDirection && !ImpactContext.HitDirection.GetSafeNormal2D().IsNearlyZero())
		{
			KnockdownFacingYaw = (-ImpactContext.HitDirection.GetSafeNormal2D()).Rotation().Yaw;
			SetActorRotation(FRotator(0.0f, KnockdownFacingYaw, 0.0f));
		}

		if (ImpactContext.PlayerGroggyDuration > 0.0f)
		{
			// 그로기: 쓰러지지 않고 제자리에서 행동불가. 이어지는 넉다운 공격이 오면 그쪽이 이 상태를 끊는다.
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_Staggered, 0, EGameplayTagReplicationState::TagAndCountToAll);
			ASC->AddLooseGameplayTag(ASGameplayTags::State_Staggered, 1, EGameplayTagReplicationState::TagAndCountToAll);
			ASC->AddLooseGameplayTag(ASGameplayTags::State_KnockdownPhase_Groggy, 1, EGameplayTagReplicationState::TagAndCountToAll);
			GetWorldTimerManager().SetTimer(KnockdownPhaseTimerHandle, this, &AASPlayerCharacter::HandleKnockdownPhaseTransition,
				FMath::Max(KINDA_SMALL_NUMBER, ImpactContext.PlayerGroggyDuration), false);
			UE_LOG(LogTemp, Display, TEXT("[Knockdown] Groggy Applied Player=%s Duration=%.2f GroggyMontage=%s"),
				*GetName(), ImpactContext.PlayerGroggyDuration, *GetNameSafe(GroggyMontage));
			return;
		}
		if (bWasGroggy)
		{
			// 그로기가 올려 둔 경직 카운트를 비워서 아래에서 넉다운 몫만 남긴다.
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_Staggered, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}

		const float DownTime = ImpactContext.PlayerReactionDurationOverride > 0.0f
			? ImpactContext.PlayerReactionDurationOverride
			: ImpactSettings->GetPlayerReactionDuration(Reaction);
		KnockdownAirHangTime = FMath::Max(0.0f, ImpactContext.PlayerAirHangTime);
		KnockdownLandingLie = KnockdownAirHangTime > 0.0f ? FMath::Max(0.0f, ImpactContext.PlayerLandingLieDuration) : 0.0f;
		// 체공 동안 쓰러짐 연출이 멈춰 있으므로, 멈춘 만큼 쓰러짐 단계를 늘려 착지 뒤에 나머지 연출이 끝나게 한다.
		const float FallSectionDuration = GetKnockdownSectionDuration(KnockdownFallSection, KnockdownFallPlayRate);
		const float AirHoldExtra = FMath::Max(0.0f, KnockdownAirHangTime - KnockdownAirHoldFraction * FallSectionDuration);
		ActiveKnockdownTiming = ComputeKnockdownTiming(
			bStartsLying ? ForcedLyingDuration : DownTime,
			bStartsLying ? 0.0f : FallSectionDuration + AirHoldExtra,
			GetKnockdownSectionDuration(KnockdownGetUpSection, KnockdownGetUpPlayRate),
			bLockControlDuringGetUp);
		if (KnockdownAirHangTime > 0.0f && ImpactContext.PlayerLandingLieDuration > ActiveKnockdownTiming.LyingDuration)
		{
			// 체공 뒤 착지해서 이 시간만큼은 누워 있다가 일어난다. 그만큼 조작 잠금도 늘린다.
			ActiveKnockdownTiming.ControlLockDuration += ImpactContext.PlayerLandingLieDuration - ActiveKnockdownTiming.LyingDuration;
			ActiveKnockdownTiming.LyingDuration = ImpactContext.PlayerLandingLieDuration;
		}
		UE_LOG(LogTemp, Display, TEXT("[Knockdown] Applied Player=%s Override=%.2f DownTime=%.2f Fall=%.2f Lying=%.2f GetUp=%.2f ControlLock=%.2f WasGroggy=%d Montage=%s"),
			*GetName(), ImpactContext.PlayerReactionDurationOverride, DownTime, ActiveKnockdownTiming.FallDuration,
			ActiveKnockdownTiming.LyingDuration, ActiveKnockdownTiming.GetUpDuration, ActiveKnockdownTiming.ControlLockDuration,
			static_cast<int32>(bWasGroggy), *GetNameSafe(KnockdownMontage));
		// 쓰러진 중에 다시 쓰러뜨려도(어퍼컷) 카운트가 쌓이지 않게 1로 맞춘다.
		ASC->SetLooseGameplayTagCount(ASGameplayTags::State_KnockedDown, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	// 해제 타이머는 하나뿐이라 Add로 쌓으면 한 번만 빠져 보호 태그가 영구히 남는다. 항상 1로 맞춘다.
	ASC->SetLooseGameplayTagCount(ASGameplayTags::State_Staggered, 1, EGameplayTagReplicationState::TagAndCountToAll);
	ASC->SetLooseGameplayTagCount(ASGameplayTags::State_StaggerProtected, 1, EGameplayTagReplicationState::TagAndCountToAll);
	
	if (Reaction == EASResolvedHitReaction::Knockdown)
	{
		const FGameplayTag InitialPhase = bStartsLying ? ASGameplayTags::State_KnockdownPhase_Lying
			: ASGameplayTags::State_KnockdownPhase_Falling;
		const float InitialDuration = bStartsLying ? ActiveKnockdownTiming.LyingDuration : ActiveKnockdownTiming.FallDuration;
		ASC->AddLooseGameplayTag(InitialPhase, 1, EGameplayTagReplicationState::TagAndCountToAll);
		GetWorldTimerManager().SetTimer(KnockdownPhaseTimerHandle, this, &AASPlayerCharacter::HandleKnockdownPhaseTransition,
			FMath::Max(KINDA_SMALL_NUMBER, InitialDuration), false);
		++KnockdownSerial;
		if (!IsLocallyControlled())
		{
			ClientSetKnockdownFacing(KnockdownFacingYaw);
		}
		if (GetNetMode() != NM_DedicatedServer)
		{
			OnRep_KnockdownSerial();
		}
	}
	else
	{
		GetWorldTimerManager().SetTimer(ImpactReactionTimerHandle, this, &AASPlayerCharacter::ClearImpactReaction,
			FMath::Max(KINDA_SMALL_NUMBER, ImpactSettings->GetPlayerReactionDuration(Reaction)), false);
	}
	const float ProtectionDuration = Reaction == EASResolvedHitReaction::Knockdown
		? FMath::Max(ImpactSettings->GetPlayerProtectionDuration(Reaction), ActiveKnockdownTiming.ControlLockDuration + 0.1f)
		: ImpactSettings->GetPlayerProtectionDuration(Reaction);
	GetWorldTimerManager().SetTimer(StaggerProtectionTimerHandle, this, &AASPlayerCharacter::ClearStaggerProtection,
		FMath::Max(KINDA_SMALL_NUMBER, ProtectionDuration), false);
}

bool AASPlayerCharacter::ApplyChargeKnockback(const FVector& Direction, const bool bEffectsApplied,
	const float Distance, const float Height, const float Duration, const bool bUncappedLaunch)
{
	if (!bEffectsApplied)
	{
		// Debug invulnerability allows testing the movement without taking damage.
		const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
		const int32 DebugCount = ASC ? ASC->GetTagCount(ASGameplayTags::State_Invulnerable_Debug) : 0;
		if (DebugCount <= 0 || ASC->GetTagCount(ASGameplayTags::State_Invulnerable) != DebugCount)
		{
			return false;
		}
	}

	// 일반 돌진 넉백은 짧게 제한하고, 어퍼컷처럼 띄우는 공격만 높이와 체공 시간을 제한 없이 쓴다.
	if (bUncappedLaunch)
	{
		return StartKnockback(Direction, Distance, FMath::Max(Height, 55.0f), FMath::Max(Duration, 0.25f), 0.0f, false);
	}
	return StartKnockback(Direction, FMath::Min(Distance, 220.0f), FMath::Clamp(Height, 55.0f, 80.0f),
		FMath::Clamp(Duration, 0.25f, 0.40f), 0.0f, false);
}

bool AASPlayerCharacter::ApplyLandingKnockback(const FVector& Direction, const float Distance,
	const float Height, const float Duration, const float InitialSeparationDistance)
{
	return StartKnockback(Direction, Distance, Height, Duration, InitialSeparationDistance, true);
}

bool AASPlayerCharacter::StartKnockback(const FVector& Direction, const float Distance, const float Height,
	const float Duration, const float InitialSeparationDistance, const bool bReplaceActiveKnockback,
	const FName ReplacementSourceName)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const FVector LaunchDirection = Direction.GetSafeNormal2D();
	if (!HasAuthority() || !Movement || IsDead() || IsDowned() || Distance <= 0.0f || LaunchDirection.IsNearlyZero())
	{
		return false;
	}

	// 잡힌 동안에는 캡슐 충돌과 이동이 꺼져 있다. 이때 넉백으로 낙하 상태가 되면 충돌 없이 땅을 지나 떨어진다.
	// 좀비의 던지기는 잡힘 태그를 먼저 떼고(FinishZombieGrab) 이 함수를 부르므로 그대로 된다.
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed))
	{
		return false;
	}

	static const FName ChargeKnockbackName(TEXT("ChargeKnockback"));
	const FName KnockbackName = ReplacementSourceName.IsNone() ? ChargeKnockbackName : ReplacementSourceName;
	if (bReplaceActiveKnockback)
	{
		Movement->RemoveRootMotionSource(ChargeKnockbackName);
		if (!ReplacementSourceName.IsNone())
		{
			Movement->RemoveRootMotionSource(ReplacementSourceName);
		}
	}
	else if (Movement->GetRootMotionSource(KnockbackName).IsValid())
	{
		// Consecutive contacts during the same launch keep its original trajectory.
		return true;
	}

	float RemainingDistance = Distance;
	if (InitialSeparationDistance > 0.0f)
	{
		// 착지 프레임의 캡슐 겹침은 스윕으로 먼저 해소한다. 실제 이동량은 넉백 거리에 포함한다.
		const FVector StartLocation = GetActorLocation();
		Movement->MoveUpdatedComponent(LaunchDirection * InitialSeparationDistance, GetActorQuat(), true);
		const double SeparationProgress = FVector::DotProduct(GetActorLocation() - StartLocation, LaunchDirection);
		RemainingDistance = static_cast<float>(FMath::Max(0.0, Distance - SeparationProgress));
	}

	TSharedPtr<FRootMotionSource_JumpForce> Knockback = MakeShared<FRootMotionSource_JumpForce>();
	Knockback->InstanceName = KnockbackName;
	Knockback->AccumulateMode = ERootMotionAccumulateMode::Override;
	Knockback->Priority = 500;
	Knockback->Duration = Duration;
	Knockback->Rotation = LaunchDirection.Rotation();
	Knockback->Distance = RemainingDistance;
	Knockback->Height = Height;
	Knockback->bDisableTimeout = false;
	Knockback->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Knockback->FinishVelocityParams.SetVelocity = FVector::ZeroVector;

	if (Movement->ApplyRootMotionSource(Knockback) == static_cast<uint16>(ERootMotionSourceID::Invalid))
	{
		return false;
	}
	StopMovementKeepHeldMove();
	Movement->SetMovementMode(MOVE_Falling);
	// 착지했을 때 물체 위에 올라갔는지 비교할 시작 발 위치
	KnockbackStartFeet = GetActorLocation() - FVector(0.0f, 0.0f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	bCheckKnockbackLanding = ReplacementSourceName.IsNone();
	ForceNetUpdate();
	return true;
}

void AASPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	if (HasAuthority() && ZombieThrowLandingEffect.IsValid())
	{
		ResolveZombieThrowLanding();
		return;
	}
	if (!bCheckKnockbackLanding)
	{
		return;
	}
	bCheckKnockbackLanding = false;
	if (!HasAuthority())
	{
		return;
	}

	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Feet = GetActorLocation() - FVector(0.0f, 0.0f, HalfHeight);
	// 시작 높이보다 계단 하나 이상 높으면 자동차·상자 같은 물체 위에 올라간 것이다.
	const float MaxRise = GetCharacterMovement()->MaxStepHeight + 20.0f;
	if (Feet.Z - KnockbackStartFeet.Z <= MaxRise)
	{
		return;
	}

	// 착지 지점 아래, 시작 높이에서 가장 가까운 길을 찾는다. 못 찾으면 넉백 시작 위치로 돌린다.
	FVector Destination = KnockbackStartFeet;
	if (const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		FNavLocation NavLocation;
		const FVector Query(Feet.X, Feet.Y, KnockbackStartFeet.Z);
		if (NavSys->ProjectPointToNavigation(Query, NavLocation, FVector(400.0f, 400.0f, MaxRise)))
		{
			Destination = NavLocation.Location;
		}
	}
	SetActorLocation(Destination + FVector(0.0f, 0.0f, HalfHeight), false, nullptr, ETeleportType::TeleportPhysics);
	ForceNetUpdate();
}

void AASPlayerCharacter::EnterDowned()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || IsDead() || IsDowned())
	{
		return;
	}
	if (OverheadActivityComponent) OverheadActivityComponent->ClearActivity();

	// 하던 공격, 스킬, 회피를 끊는다. 사망과 같이 SurvivesDeath 가 붙은 것만 남긴다.
	FGameplayTagContainer SurvivingTags;
	SurvivingTags.AddTag(ASGameplayTags::Ability_Behavior_SurvivesDeath);
	ASC->CancelAbilities(nullptr, &SurvivingTags);
	
	// 교체 중이었으면 즉시 끝내 다운 자세가 보이게 한다
	if (EquipmentComponent)
	{
		EquipmentComponent->CancelWeaponSwap();
	}

	// 모든 머신에 복제되는 태그. 이 줄에서 서버의 HandleDownedTagChanged 가 바로 불린다.
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Downed, 1, EGameplayTagReplicationState::TagAndCountToAll);

	// 누운 자세 (서버는 OnRep 이 자동으로 불리지 않아 직접 부른다)
	bLyingDown = true;
	OnRep_LyingDown();
	
	GetWorldTimerManager().SetTimer(BleedOutTimerHandle, this, &AASPlayerCharacter::BleedOut, DownedDuration, false);

	// UI용: 사망 예정 시각을 모든 머신에 알린다
	BleedOutEndServerTime = GetServerTimeSeconds() + DownedDuration;
	BleedOutPausedRemaining = -1.f;

	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->OnPlayerDowned(GetController());
	}
}

void AASPlayerCharacter::BleedOut()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || !IsDowned())
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(BleedOutTimerHandle);

	// 사망을 먼저 시작해서 사망 태그가 붙은 뒤에 쓰러짐 태그를 뗀다. 그 사이 이동이 잠깐 살아나지 않게 하기 위해서다.
	FGameplayEventData Payload;
	Payload.EventTag = ASGameplayTags::GameplayEvent_Death;
	Payload.Target = this;
	RequestDeath(Payload);

	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Downed, 1, EGameplayTagReplicationState::TagAndCountToAll);
}

void AASPlayerCharacter::HandleDownedTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	RefreshMonsterTargetingRegistration();
	if (NewCount > 0)
	{
		ClearZombieThrow();
		ClearZombieGrabRecovery();
		UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
		if (ASC && (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown)
			|| GetKnockdownPhase() != EASKnockdownPhase::None))
		{
			ClearKnockdownPhase(true, true);
			GetWorldTimerManager().ClearTimer(StaggerProtectionTimerHandle);
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_StaggerProtected, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}
		UpdateKnockdownPresentation();
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();

	if (NewCount > 0)
	{
		// 진행 중인 길찾기를 끊고 제자리에 멈춘다. 충돌은 유지해서 파티원이 다가갈 수 있게 한다.
		if (AController* OwnController = GetController())
		{
			OwnController->StopMovement();
		}
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
		OnDownedChanged(true);
	}
	else
	{
		// 부활이면 다시 걷는다. 시간 초과로 사망하는 중이면 사망 처리가 이동을 맡는다.
		if (!IsDead() && !IsStaggered() && !IsWebBound() && !IsZombieGrabControlLocked())
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
		OnDownedChanged(false);
	}
}

void AASPlayerCharacter::HandleStaggeredTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	if (NewCount > 0)
	{
		StopMovementKeepHeldMove();
		// State.Staggered가 이동 입력을 차단한다. MovementMode까지 MOVE_None으로 만들면
		// 돌진처럼 경직과 함께 적용되는 Root Motion 넉백도 실행되지 않는다.
		OnStaggerChanged(true);
	}
	else
	{
		if (!IsDead() && !IsDowned() && !IsWebBound() && !IsZombieGrabControlLocked()
			&& MoveComp->MovementMode == MOVE_None)
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
		OnStaggerChanged(false);
	}
}


void AASPlayerCharacter::HandleFrozenTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		StopMovementKeepHeldMove();
		// 얼어붙은 표현: 그 자세로 애니메이션을 멈춘다.
		if (USkeletalMeshComponent* MeshComp = GetMesh())
		{
			MeshComp->GlobalAnimRateScale = 0.0f;
		}
	}
	else
	{
		if (USkeletalMeshComponent* MeshComp = GetMesh())
		{
			MeshComp->GlobalAnimRateScale = 1.0f;
		}
	}
}


void AASPlayerCharacter::HandleElementStatusTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	// 머리 위 상태 아이콘 표시용. 태그는 GE로 복제되므로 모든 머신에서 불린다.
	OnElementStatusChanged(Tag, NewCount > 0);
}

void AASPlayerCharacter::HandleInvulnerableTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!IsValid(ASC))
	{
		return;
	}

	// 부모 태그 개수에는 치트 무적·회피 무적(하위 태그)도 포함된다. 그만큼 빼서 실제 무적 효과만 본다.
	const int32 DebugCount = ASC->GetTagCount(ASGameplayTags::State_Invulnerable_Debug);
	const int32 DodgeCount = ASC->GetTagCount(ASGameplayTags::State_Invulnerable_Dodge);
	OnInvulnerableChanged(NewCount - DebugCount - DodgeCount > 0);
}

bool AASPlayerCharacter::IsWebBound() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_WebBound);
}

void AASPlayerCharacter::SetActiveWebTrap(AASBossSpiderWebTrap* InTrap)
{
	if (HasAuthority() && IsValid(InTrap))
	{
		ActiveWebTrap = InTrap;
	}
}

void AASPlayerCharacter::ClearActiveWebTrap(AASBossSpiderWebTrap* ExpectedTrap)
{
	if (HasAuthority() && (!ExpectedTrap || ActiveWebTrap.Get() == ExpectedTrap))
	{
		ActiveWebTrap.Reset();
	}
}

void AASPlayerCharacter::HandleWebBoundTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}


	if (NewCount > 0)
	{
		// 이미 실행 중이던 공격/스킬도 속박 중에는 유지되면 안 된다.
		// 사망·지속형 시스템 Ability만 기존 Death 처리와 같은 예외 규칙으로 남긴다.
		if (HasAuthority())
		{
			if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
			{
				FGameplayTagContainer SurvivingTags;
				SurvivingTags.AddTag(ASGameplayTags::Ability_Behavior_SurvivesDeath);
				ASC->CancelAbilities(nullptr, &SurvivingTags);
			}
		}

		if (AController* OwnController = GetController())
		{
			OwnController->StopMovement();
		}
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
		OnWebBoundChanged(true);
	}
	else
	{
		if (HasAuthority())
		{
			ActiveWebTrap.Reset();
		}
		if (!IsDead() && !IsDowned() && !IsStaggered() && !IsZombieGrabControlLocked())
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
		OnWebBoundChanged(false);
	}
}

void AASPlayerCharacter::ClearImpactReaction()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC))
	{
		return;
	}

	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_KnockedDown, 1,
		EGameplayTagReplicationState::TagAndCountToAll);
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Staggered, 1,
		EGameplayTagReplicationState::TagAndCountToAll);
}

void AASPlayerCharacter::ClearStaggerProtection()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (HasAuthority() && IsValid(ASC))
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_StaggerProtected, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
	}
}

void AASPlayerCharacter::ResumeMeleeHitStop()
{
	if (UAnimInstance* AnimInstance = HitStopAnimInstance.Get())
	{
		if (UAnimMontage* Montage = HitStopMontage.Get(); Montage && AnimInstance->Montage_IsActive(Montage))
		{
			AnimInstance->Montage_Resume(Montage);
		}
	}

	HitStopAnimInstance.Reset();
	HitStopMontage.Reset();
}

void AASPlayerCharacter::ClientPlayImpactHitStop_Implementation(const float Duration)
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp || Duration <= 0.0f)
	{
		return;
	}
	// 얼어붙은 상태면 이미 애니메이션이 멈춰 있으니 건드리지 않는다.
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Frozen))
	{
		return;
	}

	// 이동 계산은 그대로 두고 보이는 애니메이션만 멈춘다. 막 시작한 경직·넉다운 몽타주도 같이 멈춘다.
	MeshComp->GlobalAnimRateScale = 0.0f;
	bImpactHitStopActive = true;
	// 멈춘 중에 또 맞으면 시간을 처음부터 다시 센다.
	GetWorldTimerManager().SetTimer(ImpactHitStopTimerHandle, this, &AASPlayerCharacter::ResumeImpactHitStop,
		Duration, false);
}

void AASPlayerCharacter::ResumeImpactHitStop()
{
	GetWorldTimerManager().ClearTimer(ImpactHitStopTimerHandle);
	if (!bImpactHitStopActive)
	{
		return;
	}
	bImpactHitStopActive = false;

	// 멈춘 사이 얼어붙었으면 얼음이 풀릴 때 되돌리도록 그대로 둔다.
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Frozen))
	{
		return;
	}
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->GlobalAnimRateScale = 1.0f;
	}
}

void AASPlayerCharacter::RefreshMonsterTargetingRegistration()
{
	if (!HasAuthority() || !MonsterTargetableComponent)
	{
		return;
	}

	// 등록을 해제하면 이미 이 Handle을 보유한 Mass 몬스터도 다음 ResolveTarget부터 즉시 실패한다.
	MonsterTargetableComponent->SetTargetingEnabled(IsMonsterTargetable_Implementation());
}

void AASPlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AASPlayerCharacter, bBeingRevived);
	DOREPLIFETIME(AASPlayerCharacter, BleedOutEndServerTime);
	DOREPLIFETIME(AASPlayerCharacter, BleedOutPausedRemaining);
	DOREPLIFETIME(AASPlayerCharacter, ReviveStartServerTime);
	DOREPLIFETIME(AASPlayerCharacter, ActiveReviveDuration);
	DOREPLIFETIME(AASPlayerCharacter, ReplicatedReviver);
	DOREPLIFETIME(AASPlayerCharacter, bLyingDown);
	DOREPLIFETIME(AASPlayerCharacter, KnockdownFacingYaw);
	DOREPLIFETIME(AASPlayerCharacter, KnockdownAirHangTime);
	DOREPLIFETIME(AASPlayerCharacter, KnockdownLandingLie);
	DOREPLIFETIME(AASPlayerCharacter, KnockdownSerial);
}

void AASPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// 캐릭터 전용 매핑을 추가한다. 리스폰으로 새 캐릭터가 붙어도 같은 에셋이라 중복되지 않는다.
	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			if (CharacterMappingContext)
			{
				Subsystem->AddMappingContext(CharacterMappingContext, 1);
			}
			if (BreakFreeMappingContext)
			{
				Subsystem->AddMappingContext(BreakFreeMappingContext, 1);
			}
		}
	}

	if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (ReviveAction)
		{
			EnhancedInput->BindAction(ReviveAction, ETriggerEvent::Started, this, &AASPlayerCharacter::OnRevivePressed);
		}
		if (SpectateNextAction)
		{
			EnhancedInput->BindAction(SpectateNextAction, ETriggerEvent::Started, this, &AASPlayerCharacter::OnSpectateNextPressed);
		}
		if (BreakFreeAction)
		{
			EnhancedInput->BindAction(BreakFreeAction, ETriggerEvent::Started, this, &AASPlayerCharacter::OnBreakFreePressed);
		}
	}
}

void AASPlayerCharacter::OnBreakFreePressed()
{
	if (IsWebBound())
	{
		ServerSubmitBreakFreeInput();
	}
}

void AASPlayerCharacter::ServerSubmitBreakFreeInput_Implementation()
{
	if (!IsWebBound())
	{
		return;
	}

	if (AASBossSpiderWebTrap* Trap = ActiveWebTrap.Get())
	{
		Trap->ServerRegisterBreakFreeInput(this);
	}
}

void AASPlayerCharacter::OnRevivePressed()
{
	if (IsDead() || IsDowned() || IsWebBound())
	{
		return;
	}

	AASPlayerCharacter* Target = FindReviveTarget();
	if (!Target)
	{
		// 부활할 파티원이 없으면 F 는 주변 일반 등급 아이템 일괄 줍기
		ServerPickupNearbyUncommonItems();
		return;
	}

	// 부활 중에 움직이면 취소되므로 이동을 먼저 멈춘다.
	if (AController* OwnController = GetController())
	{
		OwnController->StopMovement();
	}
	GetCharacterMovement()->StopMovementImmediately();

	ServerRequestRevive(Target);
}

void AASPlayerCharacter::ServerPickupNearbyUncommonItems_Implementation()
{
	if (IsDead() || IsDowned() || IsWebBound()) return;
	const AController* OwnController = GetController();
	const UASItemInteractionComponent* Interaction = OwnController ? OwnController->FindComponentByClass<UASItemInteractionComponent>() : nullptr;
	UASInventoryComponent* PlayerInventory = Interaction ? Interaction->GetPlayerInventory() : nullptr;
	if (!PlayerInventory) return;

	// 범위는 BulkPickupRadius. Pickup 에도 같은 거리를 넘겨서 다시 검사한다.
	TArray<AASDroppedItem*> NearbyDrops;
	for (TActorIterator<AASDroppedItem> It(GetWorld()); It; ++It)
	{
		AASDroppedItem* Drop = *It;
		const UASItemInstance* Item = Drop ? Drop->GetDroppedItem() : nullptr;
		const UASItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
		// 일반 등급만, 무기는 장착 선택이 필요해서 일괄 줍기에서 뺀다
		if (!Definition || Definition->Rarity != EASLootRarity::Uncommon || Definition->ItemType == EASItemType::Weapon) continue;
		if (FVector::DistSquared(Drop->GetActorLocation(), GetActorLocation()) > FMath::Square(BulkPickupRadius)) continue;
		NearbyDrops.Add(Drop);
	}

	// 줍는 중에 드롭 액터가 사라질 수 있어서 다 모은 뒤에 줍는다
	for (AASDroppedItem* Drop : NearbyDrops)
	{
		if (IsValid(Drop)) Drop->Pickup(this, PlayerInventory, BulkPickupRadius);
	}
}

AASPlayerCharacter* AASPlayerCharacter::FindReviveTarget() const
{
	AASPlayerCharacter* BestTarget = nullptr;
	float BestDistanceSq = FMath::Square(ReviveRange);

	for (TActorIterator<AASPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AASPlayerCharacter* Other = *It;
		if (Other == this || !Other->IsDowned() || Other->IsDead() || Other->IsBeingRevived())
		{
			continue;
		}

		const float DistanceSq = FVector::DistSquared(Other->GetActorLocation(), GetActorLocation());
		if (DistanceSq <= BestDistanceSq)
		{
			BestDistanceSq = DistanceSq;
			BestTarget = Other;
		}
	}

	return BestTarget;
}

void AASPlayerCharacter::ServerRequestRevive_Implementation(AASPlayerCharacter* Target)
{
	// 클라이언트 요청이라 서버에서 다시 확인한다.
	if (!Target || Target == this || IsDead() || IsDowned() || IsWebBound())
	{
		return;
	}
	
	// 팀 부활 횟수가 남아 있어야 부활을 시작할 수 있다. (차감은 완료할 때)
	const AASGameState* GS = GetWorld()->GetGameState<AASGameState>();
	if (!GS || GS->GetTeamRevivesRemaining() <= 0)
	{
		return;
	}

	if (FVector::DistSquared(Target->GetActorLocation(), GetActorLocation()) > FMath::Square(Target->ReviveRange))
	{
		return;
	}

	Target->StartRevive(this);
}

void AASPlayerCharacter::StartRevive(AASPlayerCharacter* Reviver)
{
	if (!HasAuthority() || !Reviver || !IsDowned() || IsDead() || bBeingRevived || Reviver->IsWebBound())
	{
		return;
	}

	ActiveReviver = Reviver;
	ReplicatedReviver = Reviver;
	UAbilitySystemComponent* ReviverASC = Reviver->GetAbilitySystemComponent();
	const float Reduction = ReviverASC ? ReviverASC->GetNumericAttribute(UASPlayerAttributeSet::GetReviveTimeReductionAttribute()) : 0.f;
	ActiveReviveDuration = ReviveDuration * (1.f - Reduction);
	ReviveStartServerTime = GetServerTimeSeconds();
	bBeingRevived = true;
	OnRep_BeingRevived(); // 서버는 OnRep 이 자동으로 불리지 않는다.

	// 부활시키는 사람이 공격, 스킬, 회피를 쓰면 취소한다.
	if (ReviverASC)
	{
		ReviverAbilitySystem = ReviverASC;
		ReviverAbilityActivatedHandle = ReviverASC->AbilityActivatedCallbacks.AddUObject(this, &AASPlayerCharacter::HandleReviverAbilityActivated);
	}

	// 부활받는 동안은 사망까지 남은 시간이 줄지 않는다.
	GetWorldTimerManager().PauseTimer(BleedOutTimerHandle);
	
	// UI용: 멈춘 시점의 남은 시간과 부활 시작 시각
	BleedOutPausedRemaining = GetWorldTimerManager().GetTimerRemaining(BleedOutTimerHandle);

	constexpr float TickInterval = 0.1f;
	GetWorldTimerManager().SetTimer(ReviveTickTimerHandle, this, &AASPlayerCharacter::TickRevive, TickInterval, true);

	UE_LOG(LogTemp, Log, TEXT("[Downed] %s 가 %s 부활 시작"), *GetNameSafe(Reviver), *GetName());
}

void AASPlayerCharacter::TickRevive()
{
	const AASPlayerCharacter* Reviver = ActiveReviver.Get();

	// 부활시키는 사람이 움직이거나, 멀어지거나, 쓰러지거나, 죽으면 취소. 범위와 속도에 약간 여유를 둔다.
	constexpr float RangeMargin = 50.f;
	constexpr float MoveSpeedThreshold = 50.f;
	const bool bStillValid = IsDowned() && Reviver && !Reviver->IsDead() && !Reviver->IsDowned() && !Reviver->IsWebBound()
		&& Reviver->GetVelocity().SizeSquared2D() <= FMath::Square(MoveSpeedThreshold)
		&& FVector::DistSquared(Reviver->GetActorLocation(), GetActorLocation()) <= FMath::Square(ReviveRange + RangeMargin);

	if (!bStillValid)
	{
		CancelRevive();
		return;
	}

	if (GetServerTimeSeconds() - ReviveStartServerTime >= ActiveReviveDuration)
	{
		Revive();
	}
}

void AASPlayerCharacter::HandleReviverAbilityActivated(UGameplayAbility* Ability)
{
	UE_LOG(LogTemp, Log, TEXT("[Downed] 부활 중 어빌리티 사용(%s)"), *GetNameSafe(Ability));
	CancelRevive();
}

void AASPlayerCharacter::ClearReviver()
{
	// ASC 는 PlayerState 에 남으므로 구독을 반드시 푼다.
	if (UAbilitySystemComponent* ReviverASC = ReviverAbilitySystem.Get())
	{
		ReviverASC->AbilityActivatedCallbacks.Remove(ReviverAbilityActivatedHandle);
	}

	ReviverAbilitySystem.Reset();
	ActiveReviver.Reset();
	ReplicatedReviver = nullptr;
	ReviverAbilityActivatedHandle.Reset();
	ActiveReviver.Reset();
}

void AASPlayerCharacter::CancelRevive()
{
	if (!HasAuthority() || !bBeingRevived)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(ReviveTickTimerHandle);
	ClearReviver();
	bBeingRevived = false;
	OnRep_BeingRevived();

	// 멈춰 둔 사망 타이머를 이어서 진행
	GetWorldTimerManager().UnPauseTimer(BleedOutTimerHandle);
	
	// UI용: 남은 시간이 다시 줄어들기 시작
	BleedOutEndServerTime = GetServerTimeSeconds() + GetWorldTimerManager().GetTimerRemaining(BleedOutTimerHandle);
	BleedOutPausedRemaining = -1.f;

	UE_LOG(LogTemp, Log, TEXT("[Downed] %s 부활 취소"), *GetName());
}

void AASPlayerCharacter::Revive()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || !IsDowned() || IsDead())
	{
		return;
	}
	
	// 완료하는 순간 팀 부활 횟수를 쓴다. 그사이 다른 사람이 마지막 횟수를 썼으면 부활 실패
	AASGameState* GS = GetWorld()->GetGameState<AASGameState>();
	if (!GS || !GS->ConsumeTeamRevive())
	{
		CancelRevive();
		return;
	}

	GetWorldTimerManager().ClearTimer(ReviveTickTimerHandle);
	GetWorldTimerManager().ClearTimer(BleedOutTimerHandle);
	ClearReviver();
	bBeingRevived = false;
	bReviveCompleting = true;	// 서버: 이번 종료는 부활 완료 (부활자 일어나기 동작)
	OnRep_BeingRevived();
	bReviveCompleting = false;

	// 체력을 먼저 채운 뒤 쓰러짐 태그를 뗀다. 체력이 0 인 채로 태그가 떨어지면 다시 쓰러질 수 있다.
	const float MaxHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
	ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), MaxHealth * ReviveHealthRatio);
	ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Downed, 1, EGameplayTagReplicationState::TagAndCountToAll);
	
	// 부활: 일어서기
	bLyingDown = false;
	OnRep_LyingDown();

	UE_LOG(LogTemp, Log, TEXT("[Downed] %s 부활 완료 (체력 %.0f)"), *GetName(), MaxHealth * ReviveHealthRatio);
	
	// 이번 부활로 팀 부활 횟수를 다 썼으면, 쓰러져 있는 다른 사람은 더 살릴 수 없으므로 바로 사망 처리
	if (GS->GetTeamRevivesRemaining() <= 0)
	{
		if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
		{
			GameMode->KillUnrevivablePlayers();
		}
	}
}

void AASPlayerCharacter::OnRep_BeingRevived()
{
	if (HasAuthority())
	{
		if (AASPlayerState* State = GetPlayerState<AASPlayerState>())
		{
			State->SetTeamBeingRevived(bBeingRevived);
		}
	}
	OnBeingRevivedChanged(bBeingRevived);
	UpdateReviverAnimation();
}

void AASPlayerCharacter::UpdateReviverAnimation()
{
	if (bBeingRevived)
	{
		AASPlayerCharacter* Reviver = ReplicatedReviver;
		if (Reviver && ReviverMontage)
		{
			ReviverAnimTarget = Reviver;
			// 아이템 사용 동작을 재사용한다: 무기를 숨기고 맨손 자세. 이동은 막지 않는다(움직이면 부활 취소).
			Reviver->PlayItemUseMontage(ReviverMontage, false);
		}
		return;
	}
	// 부활 완료: 일어나기 섹션으로 / 취소: 몽타주를 바로 끝낸다.
	// 완료 여부: 서버는 Revive()가 세운 표시, 클라이언트는 같이 복제된 누운 자세(완료면 이미 false)로 판단한다.
	AASPlayerCharacter* Reviver = ReviverAnimTarget.Get();
	ReviverAnimTarget.Reset();
	UAnimInstance* AnimInstance = Reviver && Reviver->GetMesh() ? Reviver->GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance || !ReviverMontage || !AnimInstance->Montage_IsPlaying(ReviverMontage))
	{
		return;
	}

	const bool bReviveCompleted = HasAuthority() ? bReviveCompleting : !bLyingDown;
	if (bReviveCompleted)
	{
		AnimInstance->Montage_JumpToSection(ReviverStandSection, ReviverMontage);
	}
	else
	{
		AnimInstance->Montage_Stop(0.2f, ReviverMontage);
	}
}

void AASPlayerCharacter::OnSpectateNextPressed()
{
	// 살아 있을 때 좌클릭은 공격이다. 사망(관전) 중일 때만 처리한다.
	if (!IsDead())
	{
		return;
	}
	
	ServerRequestSpectateNext();
}

void AASPlayerCharacter::MulticastHideCorpse_Implementation()
{
	// 붙어 있는 액터(무기 등)도 같이 숨기고 끈다.
	TArray<AActor*> AttachedActors;
	GetAttachedActors(AttachedActors, true, true);
	for (AActor* Attached : AttachedActors)
	{
		if (IsValid(Attached))
		{
			Attached->SetActorHiddenInGame(true);
			Attached->SetActorEnableCollision(false);
			Attached->SetActorTickEnabled(false);
		}
	}

	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	SetActorTickEnabled(false);

	// 메시 애니메이션, 이동 컴포넌트 같은 컴포넌트 틱도 끈다.
	TInlineComponentArray<UActorComponent*> Components(this);
	for (UActorComponent* Component : Components)
	{
		Component->SetComponentTickEnabled(false);
	}
}

void AASPlayerCharacter::ServerRequestSpectateNext_Implementation()
{
	if (!IsDead())
	{
		return;
	}
	
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->SpectateNext(Cast<APlayerController>(GetController()));
	}
}

void AASPlayerCharacter::HandleDeadTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	RefreshMonsterTargetingRegistration();

	if (NewCount > 0)
	{
		ClearZombieThrow();
		ClearZombieGrabRecovery();
		UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
		if (HasAuthority() && ASC && (ASC->HasMatchingGameplayTag(ASGameplayTags::State_KnockedDown)
			|| GetKnockdownPhase() != EASKnockdownPhase::None))
		{
			ClearKnockdownPhase(true, true);
			GetWorldTimerManager().ClearTimer(StaggerProtectionTimerHandle);
			ASC->SetLooseGameplayTagCount(ASGameplayTags::State_StaggerProtected, 0, EGameplayTagReplicationState::TagAndCountToAll);
		}
		UpdateKnockdownPresentation();
		if (HasAuthority())
		{
			if (AASBossSpiderWebTrap* Trap = ActiveWebTrap.Get())
			{
				Trap->ReleaseCapturedPlayer(this);
			}
		}
		ApplyLocalDeath();
	}
	else
	{
		// 클라이언트에서는 새 캐릭터가 태그 제거보다 먼저 도착할 수 있다. 그러면 새 몸이
		// 연결 직후 검사에서 죽은 것으로 보여 사망 처리가 걸리고, 뒤늦게 태그가 떨어진다.
		// 그때 되돌려 주지 않으면 충돌이 꺼진 채 걷기 시작해 바닥을 뚫고 떨어진다.
		RestoreFromDeath();
	}
}

void AASPlayerCharacter::StartDeath()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!HasAuthority() || !IsValid(ASC) || IsDead())
	{
		return;
	}
	if (OverheadActivityComponent) OverheadActivityComponent->ClearActivity();
	
	// 교체 중이었으면 즉시 끝내 사망 애니메이션이 보이게 한다
	if (EquipmentComponent)
	{
		EquipmentComponent->CancelWeaponSwap();
	}

	// 모든 머신에 복제되는 태그다. Minimal 방식은 Mixed 모드에서 본인 클라이언트가 받지 못해 쓰지 않는다.
	// 이 줄에서 서버의 HandleDeadTagChanged 가 바로 불린다. 다른 어빌리티 취소는 사망 어빌리티가 맡는다.
	ASC->AddLooseGameplayTag(ASGameplayTags::State_Dead, 1, EGameplayTagReplicationState::TagAndCountToAll);
}

void AASPlayerCharacter::FinishDeath()
{
	if (!HasAuthority() || !IsDead() || bDeathFinished)
	{
		return;
	}
	bDeathFinished = true;

	// 데스카운트와 리스폰은 게임모드 규칙이다. 테스트 게임모드처럼 다른 클래스면 리스폰은 없다.
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->OnPlayerDied(GetController());
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Player] %s 사망. 게임모드가 AASGameMode 가 아니라 리스폰하지 않는다."), *GetName());
	}
}

void AASPlayerCharacter::ApplyLocalDeath()
{
	// 진행 중인 길찾기를 끊는다. 명령을 내린 머신의 컨트롤러가 들고 있다.
	if (AController* OwnController = GetController())
	{
		OwnController->StopMovement();
	}

	// 이동을 완전히 끈다. 중력도 같이 꺼지므로 충돌을 꺼도 바닥으로 빠지지 않는다.
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->StopMovementImmediately();
	MoveComp->DisableMovement();

	// 시체가 길을 막거나 몬스터 공격 판정에 걸리지 않게 한다.
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 비탈에서 죽은 몸이 땅에 묻히지 않게 몸을 경사에 맞춘다.
	StartDeathSlopeAlign();

	OnDeathStarted();
}

void AASPlayerCharacter::RestoreFromDeath()
{
	StopDeathSlopeAlign();

	// ApplyLocalDeath 가 끈 것을 같은 순서로 되돌린다. 충돌을 먼저 켜야 걷기 모드가 바닥을 찾는다.
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	GetCharacterMovement()->SetDefaultMovementMode();
}

void AASPlayerCharacter::StartDeathSlopeAlign()
{
	using namespace ASDeathSlopeAlign;
	StopDeathSlopeAlign();

	UWorld* World = GetWorld();
	USkeletalMeshComponent* MeshComp = GetMesh();
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (CVarDeathSlopeAlign.GetValueOnGameThread() == 0 || GetNetMode() == NM_DedicatedServer || !World || !MeshComp || !Capsule)
	{
		return;
	}

	// 캐릭터가 설 수 있는 바닥만 맞힌다. 캡슐의 충돌 응답을 그대로 쓰고 다른 캐릭터는 뺀다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASDeathSlopeTrace), false, this);
	FCollisionResponseParams Response;
	Capsule->InitSweepCollisionParams(Params, Response);
	Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();

	const FVector ActorLoc = GetActorLocation();
	const float FootZ = ActorLoc.Z - Capsule->GetScaledCapsuleHalfHeight();
	auto TraceGround = [&](const float X, const float Y, float& OutZ)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, FVector(X, Y, FootZ + 150.f), FVector(X, Y, FootZ - 250.f), Channel, Params, Response)
			&& Hit.bBlockingHit)
		{
			OutZ = Hit.ImpactPoint.Z;
			return true;
		}
		return false;
	};

	float CenterZ = 0.f;
	if (!TraceGround(ActorLoc.X, ActorLoc.Y, CenterZ))
	{
		return;
	}

	// 발 둘레 바닥 점 (발 기준 상대 좌표)
	TArray<FVector> Points;
	Points.Add(FVector(0.f, 0.f, CenterZ));
	for (const float Radius : { InnerRadius, OuterRadius })
	{
		for (int32 Index = 0; Index < RingPoints; ++Index)
		{
			const float Angle = 2.f * UE_PI * Index / RingPoints;
			const float DX = Radius * FMath::Cos(Angle);
			const float DY = Radius * FMath::Sin(Angle);
			float Z = 0.f;
			if (TraceGround(ActorLoc.X + DX, ActorLoc.Y + DY, Z) && FMath::Abs(Z - CenterZ) <= MaxHeightFromFoot)
			{
				Points.Add(FVector(DX, DY, Z));
			}
		}
	}

	double A = 0.0, B = 0.0, C = 0.0;
	if (!FitPlane(Points, A, B, C))
	{
		return;
	}
	// 턱이나 돌에 걸린 점을 빼고 한 번 더 맞춘다.
	TArray<FVector> Kept;
	for (const FVector& P : Points)
	{
		if (FMath::Abs(P.Z - (A * P.X + B * P.Y + C)) <= MaxResidual)
		{
			Kept.Add(P);
		}
	}
	if (Kept.Num() < Points.Num() && !FitPlane(Kept, A, B, C))
	{
		return;
	}

	FVector Normal = FVector(-A, -B, 1.0).GetSafeNormal();
	const float TiltDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal.Z, -1.0, 1.0))));
	if (TiltDeg < MinTiltDeg)
	{
		return;
	}
	FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector, Normal);
	if (TiltDeg > MaxTiltDeg)
	{
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal();
		Tilt = FQuat(Axis, FMath::DegreesToRadians(MaxTiltDeg));
		Normal = Tilt.RotateVector(FVector::UpVector);
	}

	// 발밑 평면 위 한 점을 축으로 기울인다. 발은 평면에서 지금 떠 있는 만큼(최대 5 cm)만 뜬다.
	const FTransform MeshWorld = MeshComp->GetComponentTransform();
	const FVector Pivot(ActorLoc.X, ActorLoc.Y, C);
	const float Hover = FMath::Clamp(static_cast<float>(MeshWorld.GetLocation().Z - C), 0.f, MaxFootHover);
	const FTransform TiltedWorld(Tilt * MeshWorld.GetRotation(), Pivot + Normal * Hover, MeshWorld.GetScale3D());

	DeathSlopeMeshFrom = MeshComp->GetRelativeTransform();
	DeathSlopeMeshTo = TiltedWorld.GetRelativeTransform(Capsule->GetComponentTransform());
	DeathSlopeAlignStartTime = World->GetTimeSeconds();
	DeathSlopeAlignDelay = bLyingDown ? 0.f : StandingDelay;
	DeathSlopeAlignDuration = bLyingDown ? LyingDuration : StandingDuration;
	bDeathSlopeMeshMoved = true;
	GetWorldTimerManager().SetTimer(DeathSlopeAlignTimerHandle, this, &AASPlayerCharacter::TickDeathSlopeAlign, 1.f / 60.f, true);

	UE_LOG(LogTemp, Log, TEXT("[Player] %s 죽은 몸 경사 맞춤: %.1f도, 바닥 점 %d개"), *GetName(), TiltDeg, Kept.Num() < Points.Num() ? Kept.Num() : Points.Num());
}

void AASPlayerCharacter::TickDeathSlopeAlign()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	UWorld* World = GetWorld();
	if (!MeshComp || !World || !bDeathSlopeMeshMoved)
	{
		GetWorldTimerManager().ClearTimer(DeathSlopeAlignTimerHandle);
		return;
	}

	const float Elapsed = static_cast<float>(World->GetTimeSeconds() - DeathSlopeAlignStartTime) - DeathSlopeAlignDelay;
	const float Alpha = DeathSlopeAlignDuration > 0.f ? FMath::Clamp(Elapsed / DeathSlopeAlignDuration, 0.f, 1.f) : 1.f;
	FTransform Blended;
	Blended.Blend(DeathSlopeMeshFrom, DeathSlopeMeshTo, FMath::SmoothStep(0.f, 1.f, Alpha));
	MeshComp->SetRelativeTransform(Blended);

	if (Alpha >= 1.f)
	{
		GetWorldTimerManager().ClearTimer(DeathSlopeAlignTimerHandle);
	}
}

void AASPlayerCharacter::StopDeathSlopeAlign()
{
	GetWorldTimerManager().ClearTimer(DeathSlopeAlignTimerHandle);
	if (!bDeathSlopeMeshMoved)
	{
		return;
	}
	bDeathSlopeMeshMoved = false;
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeTransform(DeathSlopeMeshFrom);
	}
}

void AASPlayerCharacter::DebugAddExp(int32 Amount)
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(Cast<APlayerController>(GetController()))) return;
	// 경험치는 서버만 바꿀 수 있다. 클라이언트에서 입력하면 서버에 요청한다.
	if (!HasAuthority())
	{
		ServerDebugAddExp(Amount);
		return;
	}
	
	AASPlayerState* ASPlayerState = GetPlayerState<AASPlayerState>();
	UASProgressionComponent* Progression = ASPlayerState ? ASPlayerState->GetProgressionComponent() : nullptr;
	if (!Progression)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Debug] 성장 컴포넌트를 찾지 못함"));
		return;
	}
	
	Progression->AddExperience(Amount);
}

void AASPlayerCharacter::ServerDebugAddExp_Implementation(int32 Amount)
{
	DebugAddExp(Amount);
}

void AASPlayerCharacter::DebugKillSelf()
{
	if (!ASDeveloperAccess::CanUseGameplayCommands(Cast<APlayerController>(GetController()))) return;
	if (!HasAuthority())
	{
		ServerDebugKillSelf();
		return;
	}
	
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		// 실제 피해와 같은 경로(체력 0 -> 쓰러짐 또는 사망)를 탄다.
		ASC->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 0.f);
	}
}

void AASPlayerCharacter::ServerDebugKillSelf_Implementation()
{
	DebugKillSelf();
}

void AASPlayerCharacter::ToggleDebugInvulnerability()
{
	if (!HasAuthority() || !ASDeveloperAccess::CanUseGameplayCommands(Cast<APlayerController>(GetController())))
	{
		return;
	}

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC)
	{
		UE_LOG(LogTemp, Warning, TEXT("[DebugGod] AbilitySystemComponent is not ready."));
		return;
	}

	bDebugGodEnabled = !bDebugGodEnabled;
	if (bDebugGodEnabled)
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
	}
	else
	{
		// 회피·리스폰 보호 등 다른 출처의 무적은 유지한다.
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_Invulnerable_Debug, 1,
			EGameplayTagReplicationState::TagAndCountToAll);
	}

	const FString Message = FString::Printf(TEXT("[DebugGod] Invulnerability %s"),
		bDebugGodEnabled ? TEXT("ON") : TEXT("OFF"));
	UE_LOG(LogTemp, Log, TEXT("%s: %s"), *GetNameSafe(this), *Message);
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->ClientMessage(Message);
	}
}

bool AASPlayerCharacter::ToggleDebugNoDamage()
{
	if (HasAuthority() && ASDeveloperAccess::CanUseGameplayCommands(Cast<APlayerController>(GetController())))
	{
		bDebugNoDamageEnabled = !bDebugNoDamageEnabled;
	}
	return bDebugNoDamageEnabled;
}

bool AASPlayerCharacter::IsDebugNoDamageEnabled() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return bDebugNoDamageEnabled || (ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Debug_NoDamage));
}

void AASPlayerCharacter::DebugSelectCharacter(int32 Index)
{
	UGameInstance* GameInstance = GetGameInstance();
	UASCharacterSelectSubsystem* SelectSubsystem = GameInstance ? GameInstance->GetSubsystem<UASCharacterSelectSubsystem>() : nullptr;
	if (!SelectSubsystem)
	{
		return;
	}
	
	const UASCharacterDefinition* Definition = DebugCharacterRoster ? DebugCharacterRoster->GetCharacterAt(Index) : nullptr;
	if (!Definition)
	{
		const FString Message = FString::Printf(TEXT("[CharacterSelect] %d 번 캐릭터가 없다. BP_PlayerCharacter의 DebugCharacterRoster를 확인."), Index);
		UE_LOG(LogTemp, Warning, TEXT("%s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, Message);
		}
		return;
	}
	
	SelectSubsystem->SetSelectedCharacter(Definition);
	DebugShowSelectedCharacter();
}

void AASPlayerCharacter::DebugShowSelectedCharacter()
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UASCharacterSelectSubsystem* SelectSubsystem = GameInstance ? GameInstance->GetSubsystem<UASCharacterSelectSubsystem>() : nullptr;
	const UASCharacterDefinition* Definition = SelectSubsystem ? SelectSubsystem->GetSelectedCharacter() : nullptr;
	
	const FString Message = Definition
		? FString::Printf(TEXT("[CharacterSelect] 선택: %s / 캐릭터 BP: %s"), *GetNameSafe(Definition), *GetNameSafe(SelectSubsystem->GetSelectedPawnClass().Get()))
		: FString(TEXT("[CharacterSelect] 선택 없음"));
	
	UE_LOG(LogTemp, Log, TEXT("%s"), *Message);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Cyan, Message);
	}
}

void AASPlayerCharacter::BindProgressionDelegates()
{
	const AASPlayerState* ASPlayerState = GetPlayerState<AASPlayerState>();
	if (UASProgressionComponent* Progression = ASPlayerState ? ASPlayerState->GetProgressionComponent() : nullptr)
	{
		Progression->OnLevelChanged.AddUniqueDynamic(this, &ThisClass::HandleLevelChanged);
	}
}

void AASPlayerCharacter::UnbindProgressionDelegates()
{
	const AASPlayerState* ASPlayerState = GetPlayerState<AASPlayerState>();
	if (UASProgressionComponent* Progression = ASPlayerState ? ASPlayerState->GetProgressionComponent() : nullptr)
	{
		Progression->OnLevelChanged.RemoveDynamic(this, &ThisClass::HandleLevelChanged);
	}
}

void AASPlayerCharacter::HandleLevelChanged(int32 NewLevel)
{
	// 화면이 없는 데디케이티드 서버는 연출이 필요 없다
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	
	if (LevelUpEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(LevelUpEffect, GetRootComponent(), NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
	}
	
	// 레벨업 소리는 본인에게만 들린다 (이펙트는 모두에게 보임)
	if (LevelUpSound && IsLocallyControlled())
	{
		UGameplayStatics::PlaySound2D(this, LevelUpSound);
	}
	
	OnLevelUp(NewLevel);
}


void AASPlayerCharacter::PlayItemUseMontage(UAnimMontage* Montage, bool bLockMovement)
{
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!Montage || !AnimInstance || IsDead())
	{
		return;
	}

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();

	// 이미 아이템을 쓰는 중이면 태그를 또 붙이지 않는다 (개수가 쌓이면 끝나도 안 떨어진다)
	if (ASC && !ActiveItemUseMontage.IsValid())
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_UsingItem);
	}

	// 줍기처럼 제자리에서 하는 동작은 이동과 입력을 잠그고, 진행 중인 이동을 멈춘다
	if (ASC && bLockMovement && !bItemUseLocksMovement)
	{
		ASC->AddLooseGameplayTag(ASGameplayTags::State_ItemUseLocked);
		bItemUseLocksMovement = true;

		if (AASPlayerController* PlayerController = Cast<AASPlayerController>(GetController()))
		{
			PlayerController->CancelMovementForCommittedAbility();
			PlayerController->StopMovement();
		}
		GetCharacterMovement()->StopMovementImmediately();
	}

	ActiveItemUseMontage = Montage;
	SetEquippedWeaponVisible(false);

	if (AnimInstance->Montage_Play(Montage) <= 0.0f)
	{
		FinishItemUse();
		return;
	}

	FOnMontageEnded EndDelegate = FOnMontageEnded::CreateUObject(this, &AASPlayerCharacter::HandleItemUseMontageEnded);
	AnimInstance->Montage_SetEndDelegate(EndDelegate, Montage);
}

bool AASPlayerCharacter::IsUsingItem() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_UsingItem);
}

void AASPlayerCharacter::HandleItemUseMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	// 같은 아이템을 연달아 써서 새 몽타주가 이전 것을 끊은 경우는 아직 사용 중이다
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance && ActiveItemUseMontage.IsValid() && AnimInstance->Montage_IsPlaying(ActiveItemUseMontage.Get()))
	{
		return;
	}
	FinishItemUse();
}

void AASPlayerCharacter::FinishItemUse()
{
	ActiveItemUseMontage.Reset();
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->RemoveLooseGameplayTag(ASGameplayTags::State_UsingItem);
		if (bItemUseLocksMovement)
		{
			ASC->RemoveLooseGameplayTag(ASGameplayTags::State_ItemUseLocked);
		}
	}
	bItemUseLocksMovement = false;
	SetEquippedWeaponVisible(true);
}

void AASPlayerCharacter::SetEquippedWeaponVisible(bool bVisible)
{
	// 장비 데이터(인벤토리·퀵슬롯)는 그대로 두고 이 머신 화면에서만 숨긴다
	const UASEquipmentComponent* Equipment = FindComponentByClass<UASEquipmentComponent>();
	AActor* Weapon = Equipment ? Equipment->GetEquippedActor() : nullptr;
	if (Weapon && Weapon->GetRootComponent())
	{
		Weapon->GetRootComponent()->SetVisibility(bVisible, true);
	}
}
