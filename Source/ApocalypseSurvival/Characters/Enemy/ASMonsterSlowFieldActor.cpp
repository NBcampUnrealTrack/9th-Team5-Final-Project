#include "Characters/Enemy/ASMonsterSlowFieldActor.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterGroundFieldMeshComponent.h"
#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

namespace
{
	const FName VisualScaleParameter(TEXT("VisualScale"));
	const FName VisualOpacityParameter(TEXT("VisualOpacity"));
	constexpr float GroundFieldUpdateInterval = 1.0f / 60.0f;
}

TMap<TWeakObjectPtr<UAbilitySystemComponent>, AASMonsterSlowFieldActor::FSharedSlowState>
	AASMonsterSlowFieldActor::SharedSlowEffects;

AASMonsterSlowFieldActor::AASMonsterSlowFieldActor()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	TriggerSphere = CreateDefaultSubobject<USphereComponent>(TEXT("TriggerSphere"));
	TriggerSphere->SetupAttachment(SceneRoot);
	TriggerSphere->OnComponentBeginOverlap.AddDynamic(this, &AASMonsterSlowFieldActor::HandleBeginOverlap);
	TriggerSphere->OnComponentEndOverlap.AddDynamic(this, &AASMonsterSlowFieldActor::HandleEndOverlap);
	ConfigureCollision();

	GroundField = CreateDefaultSubobject<UASMonsterGroundFieldMeshComponent>(TEXT("GroundField"));
	GroundField->SetupAttachment(SceneRoot);
}

void AASMonsterSlowFieldActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	SetupGroundFieldPresentation();
}

void AASMonsterSlowFieldActor::BeginPlay()
{
	Super::BeginPlay();
	ConfigureCollision();
	SetupGroundFieldPresentation();
	BP_OnSlowFieldInitialized();
	UpdateGroundFieldPresentation();
	StartGroundFieldPresentationUpdates();
	// Every pool of one monster kind shares a single loop at the pool nearest the player.
	UASMonsterAudioDirector::RegisterActorLoop(this, EASMassMonsterAudioEvent::FieldLoop);

	if (!HasAuthority())
	{
		return;
	}

	TArray<AActor*> ExistingOverlaps;
	TriggerSphere->GetOverlappingActors(ExistingOverlaps, APawn::StaticClass());
	for (AActor* Actor : ExistingOverlaps)
	{
		ApplySlowToActor(Actor);
	}
}

void AASMonsterSlowFieldActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(GroundFieldTimerHandle);
	UASMonsterAudioDirector::UnregisterActorLoop(this);
	if (HasAuthority())
	{
		ReleaseAllAffectedTargets();
	}

	Super::EndPlay(EndPlayReason);
}

void AASMonsterSlowFieldActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASMonsterSlowFieldActor, Radius);
	DOREPLIFETIME_CONDITION(AASMonsterSlowFieldActor, Duration, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASMonsterSlowFieldActor, StartServerTime, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AASMonsterSlowFieldActor, ProjectedPresentation, COND_InitialOnly);
	DOREPLIFETIME(AASMonsterSlowFieldActor, FadeStartServerTime);
}

void AASMonsterSlowFieldActor::InitializeField(const FGameplayEffectSpecHandle& InSlowEffectSpec,
	AActor* InInstigatorAvatar, const float InRadius, const float InDuration,
	const FASSlowFieldProjectedPresentation& InProjectedPresentation)
{
	if (!HasAuthority())
	{
		return;
	}

	SlowEffectSpec = InSlowEffectSpec;
	InstigatorAvatar = InInstigatorAvatar;
	Radius = FMath::Max(1.0f, InRadius);
	Duration = FMath::Max(0.05f, InDuration);
	StartServerTime = GetSynchronizedWorldTime();
	ProjectedPresentation = InProjectedPresentation;
	TriggerSphere->SetSphereRadius(Radius);
	if (!ProjectedPresentation.Material)
	{
		SetLifeSpan(Duration);
	}
	ForceNetUpdate();
}

void AASMonsterSlowFieldActor::ScheduleProjectedFade(const float InFadeStartServerTime)
{
	if (!HasAuthority() || !ProjectedPresentation.Material || FadeStartServerTime >= 0.0f)
	{
		return;
	}

	FadeStartServerTime = InFadeStartServerTime;
	const float RemainingLife = FadeStartServerTime - GetSynchronizedWorldTime() + ProjectedPresentation.FadeDuration;
	SetLifeSpan(FMath::Max(UE_KINDA_SMALL_NUMBER, RemainingLife));
	ForceNetUpdate();
}

float AASMonsterSlowFieldActor::GetProgress() const
{
	return Duration > 0.0f
		? FMath::Clamp((GetSynchronizedWorldTime() - StartServerTime) / Duration, 0.0f, 1.0f)
		: 1.0f;
}

void AASMonsterSlowFieldActor::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComponent, const int32 OtherBodyIndex, const bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (HasAuthority())
	{
		ApplySlowToActor(OtherActor);
	}
}

void AASMonsterSlowFieldActor::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComponent, const int32 OtherBodyIndex)
{
	if (HasAuthority())
	{
		RemoveSlowFromActor(OtherActor);
	}
}

void AASMonsterSlowFieldActor::ConfigureCollision()
{
	TriggerSphere->SetSphereRadius(FMath::Max(1.0f, Radius));
	TriggerSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerSphere->SetCollisionObjectType(ECC_WorldDynamic);
	TriggerSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerSphere->SetGenerateOverlapEvents(true);
	TriggerSphere->SetCanEverAffectNavigation(false);
}

void AASMonsterSlowFieldActor::SetupGroundFieldPresentation()
{
	const bool bUseOverride = ProjectedPresentation.Material != nullptr;
	if ((GroundFieldMaterial && bUsesProjectedPresentation == bUseOverride) || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const auto ApplyProjectedMaterial = [this, bUseOverride](UMaterialInterface* Material,
		const float SpreadDuration, const float ShrinkDuration)
	{
		if (!Material)
		{
			return false;
		}

		UMaterialInstanceDynamic* ProjectedMaterial = UMaterialInstanceDynamic::Create(Material, GroundField);
		if (!GroundField->SetGroundFieldMaterial(ProjectedMaterial))
		{
			return false;
		}

		GroundFieldMaterial = ProjectedMaterial;
		bUsesProjectedPresentation = bUseOverride;
		VisualSpreadDuration = SpreadDuration;
		VisualShrinkDuration = ShrinkDuration;
		LastVisualScale = -1.0f;
		return true;
	};

	const TArray<FASMonsterProjectedFieldPresentation>& Presentations =
		GetDefault<UASMonsterAttackIndicatorSettings>()->ProjectedSlowFields;
	const TInlineComponentArray<UNiagaraComponent*> NiagaraComponents(this);
	for (UNiagaraComponent* Niagara : NiagaraComponents)
	{
		const UNiagaraSystem* System = Niagara->GetAsset();
		if (!System)
		{
			continue;
		}

		const FSoftObjectPath SystemPath(System);
		const FASMonsterProjectedFieldPresentation* Presentation = Presentations.FindByPredicate(
			[&SystemPath](const FASMonsterProjectedFieldPresentation& Entry)
			{
				return Entry.SourceSystem.ToSoftObjectPath() == SystemPath;
			});
		if (!Presentation || Presentation->ReplacedEmitter.IsNone())
		{
			continue;
		}

		UMaterialInterface* Material = bUseOverride ? ProjectedPresentation.Material.Get() : Presentation->GroundMaterial.LoadSynchronous();
		const float SpreadDuration = bUseOverride ? ProjectedPresentation.SpreadDuration : Presentation->SpreadDuration;
		const float ShrinkDuration = bUseOverride ? 0.0f : Presentation->ShrinkDuration;
		if (!ApplyProjectedMaterial(Material, SpreadDuration, ShrinkDuration))
		{
			continue;
		}

		// The Blueprint still sets Niagara's radius and lifetime and activates the remaining emitters.
		Niagara->SetEmitterEnable(Presentation->ReplacedEmitter, false);
		return;
	}

	if (bUseOverride)
	{
		ApplyProjectedMaterial(ProjectedPresentation.Material.Get(), ProjectedPresentation.SpreadDuration, 0.0f);
	}
}

void AASMonsterSlowFieldActor::StartGroundFieldPresentationUpdates()
{
	if (!GroundFieldMaterial || GetWorldTimerManager().IsTimerActive(GroundFieldTimerHandle))
	{
		return;
	}

	FTimerManagerTimerParameters TimerParameters;
	TimerParameters.bLoop = true;
	TimerParameters.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(GroundFieldTimerHandle, this, &ThisClass::UpdateGroundFieldPresentation,
		GroundFieldUpdateInterval, TimerParameters);
}

void AASMonsterSlowFieldActor::UpdateGroundFieldPresentation()
{
	if (!GroundFieldMaterial)
	{
		return;
	}

	const float ServerNow = GetSynchronizedWorldTime();
	const float Age = FMath::Max(0.0f, ServerNow - StartServerTime);
	const float Spread = VisualSpreadDuration > 0.0f ? Age / VisualSpreadDuration : 1.0f;
	const float Shrink = VisualShrinkDuration > 0.0f ? (Duration - Age) / VisualShrinkDuration : 1.0f;
	const float VisualScale = FMath::Clamp(FMath::Min(Spread, Shrink), 0.0f, 1.0f);
	if (!FMath::IsNearlyEqual(VisualScale, LastVisualScale))
	{
		GroundFieldMaterial->SetScalarParameterValue(VisualScaleParameter, VisualScale);
		LastVisualScale = VisualScale;
	}
	if (bUsesProjectedPresentation && FadeStartServerTime >= 0.0f && ServerNow >= FadeStartServerTime)
	{
		const float Opacity = ProjectedPresentation.FadeDuration > 0.0f
			? 1.0f - FMath::Clamp((ServerNow - FadeStartServerTime) / ProjectedPresentation.FadeDuration, 0.0f, 1.0f)
			: 0.0f;
		GroundFieldMaterial->SetScalarParameterValue(VisualOpacityParameter, Opacity);
	}
	GroundField->UpdateGroundField(GetActorLocation(), Radius);
}

void AASMonsterSlowFieldActor::ApplySlowToActor(AActor* Actor)
{
	if (!IsEligibleTarget(Actor) || !SlowEffectSpec.IsValid())
	{
		return;
	}

	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor);
	const TWeakObjectPtr<UAbilitySystemComponent> TargetKey(TargetASC);
	if (!IsValid(TargetASC) || AffectedAbilitySystems.Contains(TargetKey))
	{
		return;
	}

	FSharedSlowState& SharedState = SharedSlowEffects.FindOrAdd(TargetKey);
	if (SharedState.ReferenceCount == 0 || !SharedState.Handle.IsValid())
	{
		SharedState.Handle = TargetASC->ApplyGameplayEffectSpecToSelf(*SlowEffectSpec.Data.Get());
	}

	if (SharedState.Handle.IsValid())
	{
		++SharedState.ReferenceCount;
		AffectedAbilitySystems.Add(TargetKey);
	}
}

void AASMonsterSlowFieldActor::RemoveSlowFromActor(AActor* Actor)
{
	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor);
	const TWeakObjectPtr<UAbilitySystemComponent> TargetKey(TargetASC);
	if (!IsValid(TargetASC) || !AffectedAbilitySystems.Remove(TargetKey))
	{
		return;
	}

	FSharedSlowState* SharedState = SharedSlowEffects.Find(TargetKey);
	if (!SharedState)
	{
		return;
	}

	SharedState->ReferenceCount = FMath::Max(0, SharedState->ReferenceCount - 1);
	if (SharedState->ReferenceCount == 0)
	{
		if (SharedState->Handle.IsValid())
		{
			TargetASC->RemoveActiveGameplayEffect(SharedState->Handle);
		}
		SharedSlowEffects.Remove(TargetKey);
	}
}

void AASMonsterSlowFieldActor::ReleaseAllAffectedTargets()
{
	TArray<TWeakObjectPtr<UAbilitySystemComponent>> Targets;
	Targets.Reserve(AffectedAbilitySystems.Num());
	for (const TWeakObjectPtr<UAbilitySystemComponent>& TargetASC : AffectedAbilitySystems)
	{
		Targets.Add(TargetASC);
	}

	for (const TWeakObjectPtr<UAbilitySystemComponent>& TargetASC : Targets)
	{
		if (TargetASC.IsValid())
		{
			RemoveSlowFromActor(TargetASC->GetAvatarActor());
		}
	}
	AffectedAbilitySystems.Reset();
}

bool AASMonsterSlowFieldActor::IsEligibleTarget(const AActor* Actor) const
{
	return IsValid(Actor)
		&& Actor != InstigatorAvatar.Get()
		&& UASCombatTargetSubsystem::IsValidActorTarget(Actor, InstigatorAvatar.Get(), true);
}

float AASMonsterSlowFieldActor::GetSynchronizedWorldTime() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GameState = World->GetGameState())
		{
			return GameState->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}

	return 0.0f;
}

void AASMonsterSlowFieldActor::OnRep_FieldConfig()
{
	ConfigureCollision();
	SetupGroundFieldPresentation();
	BP_OnSlowFieldInitialized();
	if (HasActorBegunPlay())
	{
		UpdateGroundFieldPresentation();
		StartGroundFieldPresentationUpdates();
	}
}
