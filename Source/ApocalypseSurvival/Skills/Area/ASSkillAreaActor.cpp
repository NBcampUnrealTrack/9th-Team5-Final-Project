#include "Skills/Area/ASSkillAreaActor.h"

#include "Skills/Debug/ASSkillDamageDebug.h"
#include "Skills/ASSkillFX.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "DrawDebugHelpers.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	//LoopFX Niagara에 넘기는 크기 값 이름 (User Parameter "AreaScale"). 스프라이트는 컴포넌트 크기를 안 따라가서 이 값으로 키움
	const FName LoopFXAreaScaleParam(TEXT("AreaScale"));

	void SetLoopFXAreaScale(UFXSystemComponent* Component, float Value)
	{
		if (UNiagaraComponent* Niagara = Cast<UNiagaraComponent>(Component))
		{
			Niagara->SetVariableFloat(LoopFXAreaScaleParam, Value);
		}
	}

	//팝 인: 0 -> Overshoot(60% 지점) -> 1. 처음엔 빠르고 끝에 느려짐
	float EvaluatePopIn(float T, float Overshoot)
	{
		T = FMath::Clamp(T, 0.0f, 1.0f);
		if (T < 0.6f)
		{
			const float U = T / 0.6f;
			return Overshoot * (1.0f - (1.0f - U) * (1.0f - U));
		}

		const float U = (T - 0.6f) / 0.4f;
		return FMath::Lerp(Overshoot, 1.0f, U * U * (3.0f - 2.0f * U));
	}

	//팝 아웃: 1 -> 살짝 부풂(33% 지점) -> 0. 줄어들 때는 점점 빨라짐
	float EvaluatePopOut(float T, float Overshoot)
	{
		T = FMath::Clamp(T, 0.0f, 1.0f);
		const float Peak = 1.0f + (Overshoot - 1.0f) * 0.66f;
		if (T < 0.33f)
		{
			const float U = T / 0.33f;
			return FMath::Lerp(1.0f, Peak, U * (2.0f - U));
		}

		const float U = (T - 0.33f) / 0.67f;
		return Peak * (1.0f - U * U);
	}
}

AASSkillAreaActor::AASSkillAreaActor()
{
	//따라가기용 Tick (따라갈 타겟이 있을 때 서버에서만 켬)
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetReplicatingMovement(true);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;
}

void AASSkillAreaActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AASSkillAreaActor, Radius);
	DOREPLIFETIME_CONDITION(AASSkillAreaActor, Duration, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASSkillAreaActor, TickInterval, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASSkillAreaActor, bDamageOnSpawn, COND_InitialOnly);
}

void AASSkillAreaActor::InitArea(
	const FGameplayEffectSpecHandle& InDamageSpec,
	AActor* InInstigatorAvatar,
	float InRadius,
	float InDuration,
	float InTickInterval,
	bool bInDamageOnSpawn,
	bool bInCanHitPlayers,
	bool bInDrawDebug,
	const FASCombatImpactContext& InImpactContext)
{
	DamageSpec = InDamageSpec;
	ImpactContext = InImpactContext;
	InstigatorAvatar = InInstigatorAvatar;
	Radius = InRadius;
	Duration = FMath::Max(0.05f, InDuration);
	TickInterval = FMath::Max(0.05f, InTickInterval);
	bDamageOnSpawn = bInDamageOnSpawn;
	bCanHitPlayers = bInCanHitPlayers;
	bDrawDebug = bInDrawDebug;
}

void AASSkillAreaActor::SetExtraEffectSpecs(const TArray<FGameplayEffectSpecHandle>& InEffectSpecs)
{
	ExtraEffectSpecs = InEffectSpecs;
}

void AASSkillAreaActor::SetFollowTarget(const FASCombatTargetRef& InTarget)
{
	FollowTarget = InTarget;
}

void AASSkillAreaActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateFollow();
	UpdateLoopFXPop(DeltaSeconds);
}

void AASSkillAreaActor::UpdateFollow()
{
	if (!HasAuthority() || !FollowTarget.IsValid())
	{
		return;
	}

	UASCombatTargetSubsystem* CombatTargets = GetWorld() ? GetWorld()->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!CombatTargets)
	{
		return;
	}

	FASCombatTargetQuery Query;
	Query.Instigator = InstigatorAvatar.Get();
	Query.bCanHitPlayers = bCanHitPlayers;

	//타겟이 죽었거나 사라짐 -> 그 자리에 남음
	if (!CombatTargets->RefreshTarget(Query, FollowTarget))
	{
		FollowTarget.Reset();
		//팝 연출용 Tick은 유지
		SetActorTickEnabled(HasLoopFXPop());
		return;
	}

	FVector NewLocation = FollowTarget.GetLocation();

	//Actor는 위치가 몸 중앙이라 발밑으로 내림 (Mass는 이미 발밑 기준)
	if (const AActor* TargetActor = FollowTarget.GetActor())
	{
		NewLocation.Z -= TargetActor->GetSimpleCollisionHalfHeight();
	}

	SetActorLocation(NewLocation);
}

void AASSkillAreaActor::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority())
	{
		//클라이언트는 이펙트만
		StartLocalPulseVFX();
		StartLoopFX();
		return;
	}

	//따라갈 타겟이 있으면 첫 데미지 전에 위치를 맞추고 Tick 켜기
	if (FollowTarget.IsValid())
	{
		UpdateFollow();
		SetActorTickEnabled(FollowTarget.IsValid());
	}

	//예: 3초 / 0.5초 = 6번
	TicksRemaining = FMath::Max(1, FMath::FloorToInt(Duration / TickInterval + KINDA_SMALL_NUMBER));

	if (bDamageOnSpawn)
	{
		DoDamageTick();
	}

	if (TicksRemaining > 0)
	{
		GetWorldTimerManager().SetTimer(TickTimerHandle, this, &AASSkillAreaActor::DoDamageTick, TickInterval, true);
	}

	//마지막 틱이 끝난 뒤 사라지도록 약간 여유
	SetLifeSpan(Duration + 0.05f);

	//리슨서버 호스트 화면 이펙트 (따라가기 위치를 맞춘 뒤)
	StartLocalPulseVFX();
	StartLoopFX();
}

void AASSkillAreaActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopLoopFX();

	//시간이 다 돼서 사라질 때만 (레벨 종료 등은 제외). 클라이언트는 서버가 장판을 지울 때 같이 사라짐
	if (EndPlayReason == EEndPlayReason::Destroyed)
	{
		PlayLocalEndSound();
	}

	Super::EndPlay(EndPlayReason);
}

void AASSkillAreaActor::PlayLocalEndSound() const
{
	if (!EndSound || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	UASSoundSubsystem::PlayManagedSoundAtLocation(this, EndSound, GetFXLocation(), FRotator::ZeroRotator,
		EndSoundVolume, 1.0f, 0.0f, EndSoundAttenuation, nullptr, this);
}

void AASSkillAreaActor::StartLoopFX()
{
	//데디서버는 화면이 없음
	if (!LoopFX || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	//장판 소유가 아닌 컴포넌트로 만들어서 붙임 (장판이 사라져도 바로 지워지지 않고 서서히 꺼지게)
	const float Scale = Radius / FMath::Max(1.0f, LoopFXBaseRadius);
	LoopFXBaseScale = Scale;
	LoopFXStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	LoopFXLastAlpha = LoopFXPopInTime > 0.0f ? 0.01f : 1.0f;

	//팝 인이 있으면 거의 0 크기에서 시작 (0이면 일부 이펙트가 경고를 띄워서 아주 작은 값)
	const float StartScale = LoopFXPopInTime > 0.0f ? Scale * 0.01f : Scale;
	LoopFXComponent = ASSkillFX::SpawnAtLocation(this, LoopFX, GetFXLocation(), FRotator::ZeroRotator, FVector(StartScale));
	if (LoopFXComponent)
	{
		//SpawnAtLocation은 절대 좌표로 고정돼서 붙여도 안 따라옴 -> 상대 좌표로 풀고 붙임
		LoopFXComponent->SetAbsolute(false, false, false);
		LoopFXComponent->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);

		//스프라이트용 크기 값 (NS에 AreaScale이 없으면 무시됨)
		SetLoopFXAreaScale(LoopFXComponent, StartScale);

		//팝 연출은 Tick에서 크기 갱신 (클라이언트도 켬)
		if (HasLoopFXPop())
		{
			SetActorTickEnabled(true);
		}
	}
}

void AASSkillAreaActor::UpdateLoopFXPop(float DeltaSeconds)
{
	if (!HasLoopFXPop() || !GetWorld())
	{
		return;
	}

	//Tick이 잠깐 꺼져 있어도 어긋나지 않게 월드 시간으로 계산
	const float Elapsed = GetWorld()->GetTimeSeconds() - LoopFXStartTime;

	//팝 인과 팝 아웃이 겹치지 않게 장판 시간의 절반까지만
	const float PopIn = FMath::Min(LoopFXPopInTime, Duration * 0.5f);
	const float PopOut = FMath::Min(LoopFXPopOutTime, Duration * 0.5f);
	const float PopOutStart = Duration - PopOut;

	float Alpha = 1.0f;
	if (PopOut > 0.0f && Elapsed >= PopOutStart)
	{
		Alpha = EvaluatePopOut((Elapsed - PopOutStart) / PopOut, LoopFXPopOvershoot);
	}
	else if (PopIn > 0.0f && Elapsed < PopIn)
	{
		Alpha = EvaluatePopIn(Elapsed / PopIn, LoopFXPopOvershoot);
	}

	//0이면 일부 이펙트가 경고를 띄워서 아주 작은 값까지만
	Alpha = FMath::Max(Alpha, 0.01f);

	//유지 구간(1배)에서는 매 프레임 다시 넣지 않음
	if (!FMath::IsNearlyEqual(Alpha, LoopFXLastAlpha))
	{
		LoopFXComponent->SetRelativeScale3D(FVector(LoopFXBaseScale * Alpha));
		SetLoopFXAreaScale(LoopFXComponent, LoopFXBaseScale * Alpha);
		LoopFXLastAlpha = Alpha;
	}
}

bool AASSkillAreaActor::HasLoopFXPop() const
{
	return IsValid(LoopFXComponent) && (LoopFXPopInTime > 0.0f || LoopFXPopOutTime > 0.0f);
}

void AASSkillAreaActor::StopLoopFX()
{
	if (!LoopFXComponent)
	{
		return;
	}

	//팝 아웃을 쓰면 줄어든 직후 남은 입자까지 바로 지움 (수명이 긴 서클 입자가 남지 않게)
	if (LoopFXPopOutTime > 0.0f)
	{
		LoopFXComponent->DeactivateImmediate();
		LoopFXComponent->DestroyComponent();
		LoopFXComponent = nullptr;
		return;
	}

	//새 입자만 멈추고 남은 입자는 끝까지 재생 (다 끝나면 자동 삭제)
	LoopFXComponent->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	LoopFXComponent->Deactivate();
	LoopFXComponent = nullptr;
}

void AASSkillAreaActor::StartLocalPulseVFX()
{
	//데디서버는 화면이 없음
	if ((!PulseNiagara && !PulseSound) || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	//서버 판정과 같은 횟수 (예: 3초 / 0.5초 = 6번)
	VFXPulsesRemaining = FMath::Max(1, FMath::FloorToInt(Duration / TickInterval + KINDA_SMALL_NUMBER));

	if (bDamageOnSpawn)
	{
		PlayLocalPulseVFX();
	}

	if (VFXPulsesRemaining > 0)
	{
		GetWorldTimerManager().SetTimer(VFXTimerHandle, this, &AASSkillAreaActor::PlayLocalPulseVFX, TickInterval, true);
	}
}

void AASSkillAreaActor::PlayLocalPulseVFX()
{
	if (VFXPulsesRemaining <= 0)
	{
		GetWorldTimerManager().ClearTimer(VFXTimerHandle);
		return;
	}

	--VFXPulsesRemaining;

	//클라이언트는 복제된 위치 (따라가는 장판도 같이 움직임)
	const FVector FXLocation = GetFXLocation();
	if (PulseNiagara)
	{
		const float Scale = Radius / FMath::Max(1.0f, PulseNiagaraBaseRadius);
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, PulseNiagara, FXLocation, FRotator::ZeroRotator, FVector(Scale));
	}

	//펄스 소리 (사운드 매니저로 재생 → 효과음 볼륨 설정 적용)
	if (PulseSound)
	{
		UASSoundSubsystem::PlayManagedSoundAtLocation(this, PulseSound, FXLocation, FRotator::ZeroRotator,
			PulseSoundVolume, 1.0f, 0.0f, PulseSoundAttenuation, nullptr, this);
	}

	if (VFXPulsesRemaining <= 0)
	{
		GetWorldTimerManager().ClearTimer(VFXTimerHandle);
	}
}

void AASSkillAreaActor::DoDamageTick()
{
	if (TicksRemaining <= 0)
	{
		GetWorldTimerManager().ClearTimer(TickTimerHandle);
		return;
	}

	--TicksRemaining;

	//타이머가 Tick보다 먼저 올 수 있어서 판정 직전에 위치 갱신
	UpdateFollow();

	const FVector Center = GetActorLocation();
	TArray<FGameplayEffectSpecHandle> EffectSpecs;
	if (DamageSpec.IsValid())
	{
		EffectSpecs.Add(DamageSpec);
	}

	//추가 GE (슬로우 등). 데미지 계산에는 영향 없음 (Data.Damage가 없는 GE)
	for (const FGameplayEffectSpecHandle& ExtraSpec : ExtraEffectSpecs)
	{
		if (ExtraSpec.IsValid())
		{
			EffectSpecs.Add(ExtraSpec);
		}
	}

	FASCombatApplyResult ApplyResult;
	if (UASCombatTargetSubsystem* CombatTargets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
	{
		FASCombatTargetQuery Query;
		Query.SearchOrigin = Center;
		Query.SearchRadius = Radius;
		Query.Instigator = InstigatorAvatar.Get();
		Query.bCanHitPlayers = bCanHitPlayers;
		ImpactContext.HitLocation = Center;
		ApplyResult = CombatTargets->ResolveAndApply(Query, EffectSpecs, ImpactContext);
	}

	//DebugShowSkillDamage 1
	ASSkillDamageDebug::Report(this, EffectSpecs, ApplyResult, Center);
	ASSkillFX::PlayHitFeedback(EffectSpecs, ApplyResult, Center);
	
	if (ShouldDrawDebug())
	{
		DrawDebugSphere(GetWorld(), Center, Radius, 16,
			ApplyResult.HasAnyHit() ? FColor::Red : FColor::Orange, false, TickInterval * 0.8f);
	}

	BP_OnAreaTick(ApplyResult.ActorTargets);
	OnAreaTick(ApplyResult, Center);

	if (TicksRemaining <= 0)
	{
		GetWorldTimerManager().ClearTimer(TickTimerHandle);
	}
}

bool AASSkillAreaActor::ShouldDrawDebug() const
{
	return bDrawDebug && ASSkillDamageDebug::IsSkillDrawEnabled();
}

FVector AASSkillAreaActor::GetFXLocation() const
{
	FVector Location = GetActorLocation();

	//지형(WorldStatic)만 검사해서 몬스터·캐릭터 위에 뜨지 않게
	if (bSnapFXToGround && GetWorld())
	{
		//1) 걷는 바닥으로 표시된 면(랜드스케이프, WalkableGround 프리셋) 우선: 지붕·소품·땅에 묻힌 충돌체를 건너뜀
		//   장판 위치보다 조금 위까지는 발밑 바닥으로 봄 (도로가 지형보다 몇 cm 높은 곳에서 지형 밑에 그려지지 않게)
		//   검사 범위는 기존과 같음 (위 100, 아래 500)
		constexpr float FXMarkedGroundSlack = 50.0f;
		FHitResult MarkedGround;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ASSkillAreaFXGround), false, this);
		Params.AddIgnoredActor(InstigatorAvatar.Get());
		const FVector Start = Location + FVector(0.0f, 0.0f, 100.0f);
		const FVector End = Location - FVector(0.0f, 0.0f, 500.0f);

		if (FASMonsterIndicatorGroundProjection::FindTelegraphGround(*this, Location + FVector(0.0f, 0.0f, FXMarkedGroundSlack),
			MarkedGround, 100.0f - FXMarkedGroundSlack, 500.0f + FXMarkedGroundSlack))
		{
			Location.Z = MarkedGround.ImpactPoint.Z;
		}
		//2) 표시된 바닥이 없는 맵·위치는 기존처럼 처음 닿은 WorldStatic
		else if (GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			Location.Z = Hit.ImpactPoint.Z;
		}
		else
		{
			//바닥을 못 찾았고 시전자 위치에 생긴 장판(레드라인처럼 시전자에 붙는 장판)이면 시전자 발밑으로
			//(시전자 위치는 캡슐 중심 = 허리 높이. 서버는 BeginPlay 때 아직 안 붙어 있어서 위치로 판단)
			const AActor* FeetActor = GetAttachParentActor() ? GetAttachParentActor() : InstigatorAvatar.Get();
			if (FeetActor && FVector::DistSquared(FeetActor->GetActorLocation(), GetActorLocation()) < FMath::Square(1.0f))
			{
				Location.Z = FeetActor->GetActorLocation().Z - FeetActor->GetSimpleCollisionHalfHeight();
			}
		}
	}

	Location.Z += FXHeightOffset;
	return Location;
}

void AASSkillAreaActor::ExecuteCueAt(const FGameplayTag& CueTag, const FVector& Location, float Magnitude) const
{
	if (!CueTag.IsValid())
	{
		return;
	}

	//장판은 ASC가 없으니 시전자 ASC로 실행 (서버에서 부르면 ASC가 모든 화면에 복제)
	UAbilitySystemComponent* InstigatorASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InstigatorAvatar.Get());
	if (!InstigatorASC)
	{
		return;
	}

	FGameplayCueParameters CueParams;
	CueParams.Location = Location;
	CueParams.RawMagnitude = Magnitude;
	CueParams.Instigator = InstigatorAvatar.Get();
	CueParams.EffectCauser = const_cast<AASSkillAreaActor*>(this);
	CueParams.SourceObject = this;
	CueParams.NormalizedMagnitude = TickInterval;
	InstigatorASC->ExecuteGameplayCue(CueTag, CueParams);
}
