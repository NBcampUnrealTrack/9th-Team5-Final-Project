#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"

#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"
#include "AIController.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASPlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "Net/UnrealNetwork.h"
#include "NativeGameplayTags.h"
#include "Characters/Enemy/Data/ASHumanoidBossComboConfig.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossLeapAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossChargeAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossComboAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PhaseSpeedMultiplierTag, "Data.HumanoidBoss.PhaseSpeed");
}

UASHumanoidBossPhaseSpeedEffect::UASHumanoidBossPhaseSpeedEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	auto& Modifier = Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = UASCombatAttributeSet::GetMoveSpeedAttribute();
	// Compound: multiplied after the summed Multiplicitive channel, so guard/slow factors multiply with it.
	Modifier.ModifierOp = EGameplayModOp::MultiplyCompound;
	FSetByCallerFloat Value; Value.DataTag = PhaseSpeedMultiplierTag;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Value);
}

FGameplayTag UASHumanoidBossPhaseSpeedEffect::GetMultiplierTag() { return PhaseSpeedMultiplierTag; }

UASHumanoidBossPhaseComponent::UASHumanoidBossPhaseComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.0f;
	SetIsReplicatedByDefault(true);
}

EASHumanoidBossStage UASHumanoidBossPhaseComponent::DesiredStage(float HealthPercent)
{
	return DesiredStage(HealthPercent, 0.5f);
}

EASHumanoidBossStage UASHumanoidBossPhaseComponent::DesiredStage(float HealthPercent, float TwoHandHealthThreshold)
{
	if (HealthPercent <= 0.0f) return EASHumanoidBossStage::Dead;
	if (HealthPercent <= TwoHandHealthThreshold) return EASHumanoidBossStage::TwoHand;
	return HealthPercent <= 0.7f ? EASHumanoidBossStage::OneHandEnraged : EASHumanoidBossStage::OneHand;
}

float UASHumanoidBossPhaseComponent::ClampDamageForPhaseGate(float Damage, float Health, float MaxHealth, float TwoHandThreshold, float ChipDamage, EASHumanoidBossStage Stage)
{
	if (Damage <= 0.0f) return Damage;
	const float Chip = FMath::Max(0.0f, ChipDamage);
	if (Stage == EASHumanoidBossStage::Transition) return FMath::Min(Damage, Chip);
	if (Stage != EASHumanoidBossStage::OneHand && Stage != EASHumanoidBossStage::OneHandEnraged) return Damage;
	// 전환 지점까지 남은 체력만큼은 그대로 들어가고, 이미 지점에 닿았다면(전환이 아직 시작되기 전 포함) 최소 피해만 들어간다.
	const float Room = Health - MaxHealth * TwoHandThreshold;
	return Room > 0.0f ? FMath::Min(Damage, Room) : FMath::Min(Damage, Chip);
}

float UASHumanoidBossPhaseComponent::ClampIncomingDamage(float Damage, float Health, float MaxHealth) const
{
	// 양손(2페이즈) 단계에서는 죽을 때까지 모든 피해를 줄여서 받는다.
	if (Damage > 0.0f && State.Stage == EASHumanoidBossStage::TwoHand)
		Damage *= 1.0f - FMath::Clamp(TwoHandDamageReduction, 0.0f, 1.0f);
	if (!bProtectUntilPhaseChange || MaxHealth <= 0.0f) return Damage;
	return ClampDamageForPhaseGate(Damage, Health, MaxHealth, TwoHandHealthThreshold, TransitionChipDamage, State.Stage);
}

float UASHumanoidBossPhaseComponent::ServerTime() const
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void UASHumanoidBossPhaseComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UASHumanoidBossPhaseComponent, State);
	DOREPLIFETIME(UASHumanoidBossPhaseComponent, bGuarding);
	DOREPLIFETIME(UASHumanoidBossPhaseComponent, GuardBreakHealthFill);
}

void UASHumanoidBossPhaseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!Monster || !Monster->HasAuthority() || !Monster->IsMonsterInitialized()) return;
	if (Monster->IsDead())
	{
		StopRecoveryTurn();
		if (State.Stage != EASHumanoidBossStage::Dead) SetStage(EASHumanoidBossStage::Dead);
		return;
	}
	if (!bAppliedInitialSpeed)
	{
		SetStage(State.Stage);
		bAppliedInitialSpeed = true;
	}
	if (UpdateFlinch(*Monster)) return;
	const bool bAttacking = Monster->GetCombatComponent()->IsPatternAttackActive();
	if (bAttacking) bWasAttacking = true;
	else
	{
		AActor* Target = Monster->GetTargetingComponent()->GetTargetActor();
		if (!IsValid(Target)) Target = FacingTarget.Get();
		if (bWasAttacking) { bWasAttacking = false; BeginRecoveryTurn(Target); }
		if (bRecoveryTurning)
		{
			TurnElapsed += DeltaTime;
			const float Alpha = FMath::Clamp(TurnElapsed / TurnDuration, 0.0f, 1.0f);
			Monster->SetActorRotation(FRotator(0, TurnStartYaw + FMath::FindDeltaAngleDegrees(TurnStartYaw, TurnEndYaw) * Alpha, 0));
			if (Alpha >= 1) StopRecoveryTurn();
		}
		else FaceTarget(Target);
	}

	if (State.Stage == EASHumanoidBossStage::Transition)
	{
		if (!TransitionMontage || ServerTime() - State.StartServerTime >= TransitionMontage->GetPlayLength() - State.StartOffset) SetStage(EASHumanoidBossStage::TwoHand);
		return;
	}
	const auto Desired = DesiredStage(Monster->GetCombatComponent()->GetHealthPercent(), TwoHandHealthThreshold);
	if (State.Stage == EASHumanoidBossStage::TwoHand) return;
	if (Desired == EASHumanoidBossStage::TwoHand)
	{
		// A pattern still winding up is interrupted by the grip change; one already swinging finishes first,
		// then the boss only chases until the next hit (hurt + grip change) or DeferredGripWindow (grip change only).
		if (Monster->GetCombatComponent()->IsPatternAttackActive() && !CancelPatternInWindup(*Monster))
		{
			bDeferredGrip = true;
			return;
		}
		float StartOffset = 0.0f;
		if (bDeferredGrip)
		{
			const float Health = Monster->GetCombatComponent()->GetHealthPercent();
			if (!bDeferredGripWaiting) { bDeferredGripWaiting = true; DeferredGripStart = ServerTime(); DeferredGripHealth = Health; }
			const bool bHit = Health < DeferredGripHealth;
			if (!bHit && ServerTime() - DeferredGripStart < DeferredGripWindow) return;
			bDeferredGrip = bDeferredGripWaiting = false;
			if (!bHit) StartOffset = GetTransitionHurtSkipOffset();
		}
		if (!TransitionMontage)
		{
			// Without the presentation, switching grips directly keeps two-hand patterns selectable.
			UE_LOG(LogTemp, Warning, TEXT("[HumanoidBoss] TransitionMontage is not set on %s; switching to two hands without the transition."), *GetNameSafe(GetOwner()));
			SetStage(EASHumanoidBossStage::TwoHand);
			return;
		}
		if (auto* Boss = Cast<AASMonsterCharacter>(GetOwner()))
			Boss->SendMonsterAudioCue(ASHumanoidBossAudioTags::Groggy, EASMonsterAudioCueKind::Play, Boss->GetActorLocation());
		SetStage(EASHumanoidBossStage::Transition, StartOffset);
	}
	else if (Desired == EASHumanoidBossStage::OneHandEnraged && State.Stage == EASHumanoidBossStage::OneHand)
	{
		SetStage(Desired);
	}
}

bool UASHumanoidBossPhaseComponent::UpdateFlinch(AASMonsterCharacter& Monster)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Health = Monster.GetCombatComponent()->GetHealthPercent();
	if (LastHealthPercent >= 0.0f && Health < LastHealthPercent) RecentHealthDrops.Add({ Now, LastHealthPercent - Health });
	LastHealthPercent = Health;
	RecentHealthDrops.RemoveAll([Now, this](const TPair<double, float>& Drop) { return Now - Drop.Key > FlinchWindow; });
	const bool bBlockedStage = State.Stage == EASHumanoidBossStage::Transition || State.Stage == EASHumanoidBossStage::Dead;
	if (bFlinching)
	{
		if (bBlockedStage || Now >= FlinchEndTime) EndFlinch();
		else { StopForAttackWindup(); return true; }
	}
	const int32 PhaseIndex = IsTwoHanded() ? 1 : 0;
	if (!FlinchMontage || bBlockedStage || bFlinched[PhaseIndex]) return false;
	// 두 손 전환 지점에 닿은 뒤에는 전환 연출이 대신 움찔 동작을 한다.
	if (!IsTwoHanded() && Health <= TwoHandHealthThreshold) return false;
	float Lost = 0.0f;
	for (const TPair<double, float>& Drop : RecentHealthDrops) Lost += Drop.Value;
	if (Lost < FlinchHealthFraction) return false;
	// 선딜 중인 패턴은 끊고, 이미 휘두르는 중이면 끝난 뒤(윈도우가 남아 있는 동안) 다시 확인한다.
	if (Monster.GetCombatComponent()->IsPatternAttackActive() && !CancelPatternInWindup(Monster)) return false;
	bFlinched[PhaseIndex] = true;
	RecentHealthDrops.Reset();
	StopRecoveryTurn();
	bFlinching = true;
	FlinchEndTime = Now + FlinchMontage->GetPlayLength() / FlinchPlayRate;
	StopForAttackWindup();
	auto* Movement = Monster.GetCharacterMovement();
	FlinchSavedMode = Movement->MovementMode; FlinchSavedCustomMode = Movement->CustomMovementMode;
	Movement->DisableMovement();
	Monster.SendMonsterAudioCue(ASHumanoidBossAudioTags::Groggy, EASMonsterAudioCueKind::Play, Monster.GetActorLocation());
	MulticastRecoveryTurn(FlinchMontage, FlinchPlayRate);
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBoss] 움찔 리액션: Boss=%s Phase=%d"), *GetOwner()->GetName(), PhaseIndex + 1);
	return true;
}

void UASHumanoidBossPhaseComponent::EndFlinch()
{
	if (!bFlinching) return;
	bFlinching = false;
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()); Monster && !Monster->IsDead())
		Monster->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(FlinchSavedMode), FlinchSavedCustomMode);
	MulticastRecoveryTurn(nullptr, 1);
}

bool UASHumanoidBossPhaseComponent::CancelPatternInWindup(AASMonsterCharacter& Monster)
{
	UAbilitySystemComponent* ASC = Monster.GetAbilitySystemComponent();
	const FGameplayAbilitySpecHandle Handle = Monster.GetCombatComponent()->GetActivePatternAbilityHandle();
	const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const auto* Pattern = Spec ? Cast<UASMonsterPatternAbility>(Spec->GetPrimaryInstance()) : nullptr;
	if (!Pattern || !Pattern->IsInPatternWindup()) return false;
	ASC->CancelAbilityHandle(Handle);
	return !Monster.GetCombatComponent()->IsPatternAttackActive();
}

float UASHumanoidBossPhaseComponent::GetTransitionHurtSkipOffset() const
{
	// The transition montage is authored as [hurt][Idle_1H -> 2H]; skipping starts at the last segment.
	if (!TransitionMontage || TransitionMontage->SlotAnimTracks.IsEmpty()) return 0.0f;
	const TArray<FAnimSegment>& Segments = TransitionMontage->SlotAnimTracks[0].AnimTrack.AnimSegments;
	return Segments.Num() > 1 ? Segments.Last().StartPos : 0.0f;
}

void UASHumanoidBossPhaseComponent::SetStage(EASHumanoidBossStage Stage, float StartOffset)
{
	State.Stage = Stage;
	State.StartServerTime = ServerTime();
	State.StartOffset = Stage == EASHumanoidBossStage::Transition ? StartOffset : 0.0f;
	auto* Monster = CastChecked<AASMonsterCharacter>(GetOwner());
	if (Stage == EASHumanoidBossStage::Transition || Stage == EASHumanoidBossStage::Dead)
	{
		StopRecoveryTurn();
		if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
	}
	if (Stage != EASHumanoidBossStage::Dead) ApplyStageSpeed(Stage);
	OnRep_State();
	Monster->ForceNetUpdate();
}

float UASHumanoidBossPhaseComponent::GetStageSpeedMultiplier(EASHumanoidBossStage Stage) const
{
	switch (Stage)
	{
	case EASHumanoidBossStage::Transition: return 0.0f;
	case EASHumanoidBossStage::OneHand: return WalkSpeedMultiplier;
	default: return RunSpeedMultiplier;
	}
}

void UASHumanoidBossPhaseComponent::ApplyStageSpeed(EASHumanoidBossStage Stage)
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	UAbilitySystemComponent* ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	if (!ASC) return;
	RemoveStageSpeed();
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(this);
	const FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UASHumanoidBossPhaseSpeedEffect::StaticClass(), 1.0f, Context);
	if (!Spec.IsValid()) return;
	Spec.Data->SetSetByCallerMagnitude(UASHumanoidBossPhaseSpeedEffect::GetMultiplierTag(), GetStageSpeedMultiplier(Stage));
	StageSpeedEffect = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
}

void UASHumanoidBossPhaseComponent::RemoveStageSpeed()
{
	if (!StageSpeedEffect.IsValid()) return;
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()))
		if (UAbilitySystemComponent* ASC = Monster->GetAbilitySystemComponent()) ASC->RemoveActiveGameplayEffect(StageSpeedEffect);
	StageSpeedEffect.Invalidate();
}

void UASHumanoidBossPhaseComponent::OnRep_State()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	auto* Anim = Monster && Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !TransitionMontage) return;
	if (State.Stage == EASHumanoidBossStage::Transition)
	{
		const float Elapsed = State.StartOffset + FMath::Max(0.0f, ServerTime() - State.StartServerTime);
		if (Elapsed < TransitionMontage->GetPlayLength()) Anim->Montage_Play(TransitionMontage, 1.0f, EMontagePlayReturnType::MontageLength, Elapsed, false);
	}
	else if (Anim->Montage_IsPlaying(TransitionMontage)) Anim->Montage_Stop(0.1f, TransitionMontage);
}

bool UASHumanoidBossPhaseComponent::AllowsPattern(const FASMonsterPatternEntry& Pattern) const
{
	if (bRecoveryTurning || bFlinching || State.Stage == EASHumanoidBossStage::Transition || State.Stage == EASHumanoidBossStage::Dead) return false;
	const auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!IsTwoHanded() && Monster && Monster->GetCombatComponent()->GetHealthPercent() <= TwoHandHealthThreshold) return false;
	if (const auto* Leap = Pattern.RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>())
		return Leap->RequiredPhase == (IsTwoHanded() ? 2 : 1);
	if (const auto* Charge = Pattern.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>())
		return Charge->RequiredPhase == (IsTwoHanded() ? 2 : 1);
	const auto* Config = Pattern.RuntimeConfig.GetPtr<FASHumanoidBossMeleeConfig>();
	if (const auto* Combo = Pattern.RuntimeConfig.GetPtr<FASHumanoidBossComboConfig>())
		return Combo->RequiredPhase == (IsTwoHanded() ? 2 : 1)
			&& (!Combo->bEnragedOnly || Combo->Mode == EASHumanoidBossComboMode::Dodge || State.Stage == EASHumanoidBossStage::OneHandEnraged);
	return !Config || Config->RequiredPhase == 0 || Config->RequiredPhase == (IsTwoHanded() ? 2 : 1);
}

void UASHumanoidBossPhaseComponent::BeginPlay()
{
	Super::BeginPlay();
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()); Monster && Monster->HasAuthority())
	{
		Monster->SetManagedCombatFacingEnabled(true);
		DeathDelegate = Monster->OnMonsterDied.AddUObject(this, &ThisClass::HandleMonsterDied);
	}
	if (GetOwner()->HasAuthority())
		if (auto* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
		{
			ThreatDelegate = Combat->OnNonTargetedSkillCommitted.AddUObject(this, &ThisClass::OnSkillThreat);
#if !UE_BUILD_SHIPPING
			ContactDelegate = Combat->OnPlayerDamageContact.AddUObject(this, &ThisClass::OnPlayerDamageContact);
#endif
		}
}

float UASHumanoidBossPhaseComponent::GetDeathMontageDuration() const
{
	return DeathMontage ? FMath::Max(0.0f, DeathMontage->GetPlayLength()) / FMath::Max(0.1f, DeathMontagePlayRate) : 0.0f;
}

void UASHumanoidBossPhaseComponent::HandleMonsterDied()
{
	if (!DeathMontage || !GetWorld()) return;
	// 사망 처리 직후 진행 중이던 공격 Ability가 취소되며 몽타주를 멈추므로, 다음 틱에 재생한다.
	GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossDeath] Boss=%s Montage=%s"), *GetNameSafe(GetOwner()), *GetNameSafe(DeathMontage));
		MulticastPlayDeath(DeathMontage);
	}));
}

void UASHumanoidBossPhaseComponent::MulticastPlayDeath_Implementation(UAnimMontage* Montage)
{
	const auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	auto* Anim = Monster && Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !Montage) return;
	StopRecoveryTurn();
	Anim->Montage_Stop(0.1f);
	Anim->Montage_Play(Montage, FMath::Max(0.1f, DeathMontagePlayRate));
	StartDeathPresentation();
}

float UASHumanoidBossPhaseComponent::ComputeDeathCameraBlend(const float Elapsed, const float BlendIn)
{
	if (!FMath::IsFinite(Elapsed) || !FMath::IsFinite(BlendIn) || Elapsed <= 0.0f) return 0.0f;
	if (BlendIn <= 0.0f || Elapsed >= BlendIn) return 1.0f;
	return Elapsed / BlendIn;
}

void UASHumanoidBossPhaseComponent::StartDeathPresentation()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;
	const AActor* Boss = GetOwner();
	if (!Boss) return;
	DeathCameraTarget = Boss->GetActorLocation();
	FTimerManager& Timers = World->GetTimerManager();
	if (!DeathSound.IsNull())
	{
		const auto Play = [this]()
		{
			if (USoundBase* Sound = DeathSound.LoadSynchronous())
				UGameplayStatics::PlaySoundAtLocation(this, Sound, DeathCameraTarget, DeathSoundVolume);
		};
		if (DeathSoundDelay <= 0.0f) Play();
		else Timers.SetTimer(DeathSoundTimer, FTimerDelegate::CreateWeakLambda(this, Play), DeathSoundDelay, false);
	}
	AASPlayerController* Player = Cast<AASPlayerController>(World->GetFirstPlayerController());
	if (!bDeathCameraFocus || !Player || !Player->IsLocalController() || !Player->GetASPlayerCameraManager()) return;
	// 카메라는 결과화면까지 보스에 머문다. 되돌리지 않는다.
	Player->GetASPlayerCameraManager()->BeginBossIntro(DeathCameraTarget);
	if (bDeathBlocksInput) Player->SetBossIntroInputBlocked(true);
	DeathPresentationStart = FPlatformTime::Seconds();
	Timers.SetTimer(DeathCameraTimer, FTimerDelegate::CreateUObject(this, &ThisClass::TickDeathCamera), 0.01f, true);
	TickDeathCamera();
}

void UASHumanoidBossPhaseComponent::TickDeathCamera()
{
	const AASPlayerController* Player = GetWorld() ? Cast<AASPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
	AASPlayerCameraManager* Camera = Player ? Player->GetASPlayerCameraManager() : nullptr;
	const float Alpha = ComputeDeathCameraBlend(static_cast<float>(FPlatformTime::Seconds() - DeathPresentationStart), DeathCameraBlendIn);
	if (Camera) Camera->SetBossIntroBlend(Alpha);
	if (!Camera || Alpha >= 1.0f) GetWorld()->GetTimerManager().ClearTimer(DeathCameraTimer);
}

void UASHumanoidBossPhaseComponent::OnPlayerDamageContact(AActor* Instigator, AActor* Target, bool bInvulnerable)
{
	if (Instigator == GetOwner()) ReportHit(Target, bInvulnerable);
}

void UASHumanoidBossPhaseComponent::SetGuarding(bool bValue)
{
	if (!GetOwner()->HasAuthority()) return;
	bGuarding = bValue;
	GuardBreakHealthFill = 0.0f;
	GetOwner()->ForceNetUpdate();
}

void UASHumanoidBossPhaseComponent::SetGuarding(bool bValue, float InGuardBreakHealthFill)
{
	if (!GetOwner()->HasAuthority()) return;
	bGuarding = bValue;
	GuardBreakHealthFill = bValue && FMath::IsFinite(InGuardBreakHealthFill)
		? FMath::Max(InGuardBreakHealthFill, 0.0f)
		: 0.0f;
	GetOwner()->ForceNetUpdate();
}

void UASHumanoidBossPhaseComponent::StopForAttackWindup()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!Monster || !Monster->HasAuthority()) return;
	if (auto* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
	Monster->GetCharacterMovement()->StopMovementImmediately();
}

void UASHumanoidBossPhaseComponent::FaceTarget(AActor* Target)
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!Monster || !Monster->HasAuthority() || Monster->IsDead() || !IsValid(Target)) return;
	FacingTarget = Target;
	// The grip transition is a stationary presentation; keep the remembered target but do not rotate.
	if (State.Stage == EASHumanoidBossStage::Transition) return;
	auto* Movement = Monster->GetCharacterMovement();
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = false;
	const FVector Direction = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (!Direction.IsNearlyZero()) Monster->SetActorRotation(FMath::RInterpConstantTo(Monster->GetActorRotation(), Direction.Rotation(), GetWorld()->GetDeltaSeconds(), 360));
}

void UASHumanoidBossPhaseComponent::OnSkillThreat(const FASCombatTargetQuery& Threat)
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	// 회피는 1페이즈(한손) 전체에서 쓴다. 분노 여부와 무관하다.
	if (!Monster || Monster->IsDead() || !Monster->IsMonsterInitialized()
		|| (State.Stage != EASHumanoidBossStage::OneHand && State.Stage != EASHumanoidBossStage::OneHandEnraged)
		|| Monster->GetCombatComponent()->IsPatternAttackActive() || FMath::FRand() >= DodgeChance) return;
	auto* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	if (Combat && Combat->FindActorTargets(Threat).Contains(Monster))
		Monster->GetCombatComponent()->TryRequestPatternAttackById(ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Dodge1H")), const_cast<AActor*>(Threat.Instigator));
}

void UASHumanoidBossPhaseComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (auto* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
	{
		if (ThreatDelegate.IsValid()) Combat->OnNonTargetedSkillCommitted.Remove(ThreatDelegate);
		if (ContactDelegate.IsValid()) Combat->OnPlayerDamageContact.Remove(ContactDelegate);
	}
	ThreatDelegate.Reset(); ContactDelegate.Reset();
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()); Monster && DeathDelegate.IsValid()) Monster->OnMonsterDied.Remove(DeathDelegate);
	DeathDelegate.Reset();
	if (GetOwner() && GetOwner()->HasAuthority()) RemoveStageSpeed();
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()))
		if (auto* Anim = Monster->GetMesh()->GetAnimInstance(); Anim && TransitionMontage && Anim->Montage_IsPlaying(TransitionMontage)) Anim->Montage_Stop(0.0f, TransitionMontage);
	Super::EndPlay(Reason);
}


bool UASHumanoidBossPhaseComponent::IsBasicMelee(FGameplayTag Id)
{
	for (int32 Variant = 1; Variant <= 3; ++Variant)
		if (Id == ASHumanoidBossTags::GetPhaseMeleeTag(false, Variant)) return true;
	return Id == ASHumanoidBossTags::GetPhaseMeleeTag(true, 1) || Id == ASHumanoidBossTags::GetPhaseMeleeTag(true, 2);
}

void UASHumanoidBossPhaseComponent::OnPatternStarted(FGameplayTag Id)
{
	if (const auto* Monster = Cast<AASMonsterCharacter>(GetOwner()))
		if (auto* Target = Monster->GetCombatComponent()->GetRequestedPatternTarget()) FacingTarget = Target;
	ConsecutiveBasicAttacks = IsBasicMelee(Id) ? FMath::Min(2, ConsecutiveBasicAttacks + 1) : 0;
	LeapFollowUpExpire = 0.0; ChargeFollowUpExpire = 0.0;
#if !UE_BUILD_SHIPPING
	const FString Message = FString::Printf(TEXT("[HumanoidBossUse] %s Boss=%s"), *Id.ToString(), *GetOwner()->GetName());
	UE_LOG(LogTemp, Display, TEXT("%s"), *Message);
	MulticastDebugMessage(Message, false);
#endif
}

float UASHumanoidBossPhaseComponent::GetPostAttackRecovery(FGameplayTag PatternId, float DefaultRecovery) const
{
	// 가드 뒤 돌진 연계 중에는 대기 없이 바로 이어 가서 가드 해제 동작과 돌진 준비 동작이 끊기지 않게 한다.
	return IsBasicMelee(PatternId) || IsChargeFollowUpActive() ? 0.0f : DefaultRecovery;
}

float UASHumanoidBossPhaseComponent::GetSelectionWeight(const FASMonsterPatternEntry& Pattern) const
{
	float Weight = Pattern.SelectionWeight * (ConsecutiveBasicAttacks >= 2 && Pattern.PatternId == ASHumanoidBossTags::GetSpecialPatternTag(TEXT("Approach1H")) ? 3.0f : 1.0f);
	if (IsChargeFollowUpActive())
	{
		// 돌진을 거의 확정으로 고른다. 나머지는 0이 아닌 아주 작은 값이라 돌진이 불가능할 때만 뽑힌다.
		Weight *= Pattern.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>() ? 1000.0f : 0.001f;
	}
	else if (IsLeapFollowUpActive() || bWallChargeLeapLock)
	{
		// 점프 공격을 거의 확정으로 고르고 돌진은 제외한다. 나머지는 0이 아닌 아주 작은 값이라 점프 공격이 불가능할 때만 뽑힌다.
		if (Pattern.RuntimeConfig.GetPtr<FASHumanoidBossChargeConfig>()) return 0.0f;
		Weight *= Pattern.RuntimeConfig.GetPtr<FASHumanoidBossLeapConfig>() ? 1000.0f : 0.001f;
	}
	return Weight;
}

void UASHumanoidBossPhaseComponent::QueueLeapFollowUp(float Duration)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld() || Duration <= 0.0f) return;
	LeapFollowUpExpire = GetWorld()->GetTimeSeconds() + Duration;
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] 벽 기절 후 점프 공격 연계 예약: Boss=%s %.1f초"), *GetOwner()->GetName(), Duration);
}

void UASHumanoidBossPhaseComponent::ReportChargeResult(bool bHitWall)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	ConsecutiveWallCharges = bHitWall ? ConsecutiveWallCharges + 1 : 0;
	if (bHitWall && ConsecutiveWallCharges >= WallChargesBeforeLeapLock && !bWallChargeLeapLock)
	{
		bWallChargeLeapLock = true;
		UE_LOG(LogTemp, Display, TEXT("[HumanoidBossCharge] 벽 돌진 %d회 연속: 점프 공격을 쓸 때까지 돌진 제한 Boss=%s"), ConsecutiveWallCharges, *GetOwner()->GetName());
	}
	else if (!bHitWall) bWallChargeLeapLock = false;
}

void UASHumanoidBossPhaseComponent::ReportLeapStarted()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	ConsecutiveWallCharges = 0; bWallChargeLeapLock = false;
}

void UASHumanoidBossPhaseComponent::QueueChargeFollowUp(float Duration, float WindupScale)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld() || Duration <= 0.0f) return;
	ChargeFollowUpExpire = GetWorld()->GetTimeSeconds() + Duration;
	ChargeFollowUpWindupScale = FMath::Clamp(WindupScale, 0.05f, 1.0f);
	UE_LOG(LogTemp, Display, TEXT("[HumanoidBossGuard] 가드 후 돌진 연계 예약: Boss=%s %.1f초 선딜 x%.2f"), *GetOwner()->GetName(), Duration, ChargeFollowUpWindupScale);
}

bool UASHumanoidBossPhaseComponent::IsChargeFollowUpActive() const
{
	return ChargeFollowUpExpire > 0.0 && GetWorld() && GetWorld()->GetTimeSeconds() < ChargeFollowUpExpire;
}

bool UASHumanoidBossPhaseComponent::IsLeapFollowUpActive() const
{
	return LeapFollowUpExpire > 0.0 && GetWorld() && GetWorld()->GetTimeSeconds() < LeapFollowUpExpire;
}

void UASHumanoidBossPhaseComponent::ReportHit(AActor* Player, bool bInvulnerable)
{
#if !UE_BUILD_SHIPPING
	const auto* Monster = CastChecked<AASMonsterCharacter>(GetOwner());
	const FString Message = FString::Printf(TEXT("[HumanoidBossHit] Hit=1 Pattern=%s Player=%s Invulnerable=%d"),
		*Monster->GetCombatComponent()->GetLastStartedPatternId().ToString(), *GetNameSafe(Player), bInvulnerable);
	UE_LOG(LogTemp, Display, TEXT("%s"), *Message);
	MulticastDebugMessage(Message, true);
#endif
}

void UASHumanoidBossPhaseComponent::MulticastDebugMessage_Implementation(const FString& Message, bool bHit)
{
#if !UE_BUILD_SHIPPING
	// 화면 출력은 없앴다. 같은 내용은 서버 Output Log의 [HumanoidBossUse]/[HumanoidBossHit]에 남는다.
#endif
}


void UASHumanoidBossPhaseComponent::BeginRecoveryTurn(AActor* Target)
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	if (!Monster || !IsValid(Target) || State.Stage == EASHumanoidBossStage::Transition) return;
	const FVector Direction = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) return;
	const float Delta = FMath::FindDeltaAngleDegrees(Monster->GetActorRotation().Yaw, Direction.Rotation().Yaw);
	if (FMath::Abs(Delta) < 5) return;
	auto* Montage = IsTwoHanded() ? (Delta < 0 ? TurnTwoHandLeft.Get() : TurnTwoHandRight.Get()) : (Delta < 0 ? TurnOneHandLeft.Get() : TurnOneHandRight.Get());
	if (!Montage) return;
	TurnStartYaw = Monster->GetActorRotation().Yaw; TurnEndYaw = Direction.Rotation().Yaw;
	TurnElapsed = 0; TurnDuration = FMath::Clamp(FMath::Abs(Delta) / 360, 0.15f, 0.5f); bRecoveryTurning = true;
	StopForAttackWindup();
	auto* Movement = Monster->GetCharacterMovement(); TurnSavedMode = Movement->MovementMode; TurnSavedCustomMode = Movement->CustomMovementMode;
	Movement->DisableMovement();
	MulticastRecoveryTurn(Montage, Montage->GetPlayLength() / TurnDuration);
}

void UASHumanoidBossPhaseComponent::StopRecoveryTurn()
{
	if (!bRecoveryTurning) return;
	bRecoveryTurning = false;
	// Death handling disables movement; restoring the pre-turn mode would re-enable it on the corpse.
	if (auto* Monster = Cast<AASMonsterCharacter>(GetOwner()); Monster && !Monster->IsDead())
		Monster->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(TurnSavedMode), TurnSavedCustomMode);
	MulticastRecoveryTurn(nullptr, 1);
}

void UASHumanoidBossPhaseComponent::MulticastRecoveryTurn_Implementation(UAnimMontage* Montage, float PlayRate)
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwner());
	auto* Anim = Monster && Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim) return;
	if (PlayingTurn) Anim->Montage_Stop(0.05f, PlayingTurn);
	PlayingTurn = Montage;
	if (Montage) Anim->Montage_Play(Montage, PlayRate);
}
