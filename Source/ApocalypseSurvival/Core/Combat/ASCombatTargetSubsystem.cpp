#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "NativeGameplayTags.h"

#include <GAS/ASAbilityTags.h>
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASPhysicsAssetHitZones.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Effects/ASMonsterDamageGameplayEffect.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "MassEntitySubsystem.h"
#include "MassEntityManager.h"
#include "MassSimulationSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GenericTeamAgentInterface.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageEffect.h"
#include "Mass/Monster/Targeting/ASMonsterTargetable.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Skills/ASSkillTags.h"
#include "Relics/ASRelicComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASCombatTargetSubsystem)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_HeavyImpactDamage, "Damage.Impact.Heavy");

namespace
{
	const FName PhysicsAssetHitZonesTag(TEXT("Combat.PhysicsAssetHitZones"));

	const AASMonsterCharacter* FindDamageSourceMonster(const AActor* Source)
	{
		for (const AActor* Actor = Source; IsValid(Actor); Actor = Actor->GetOwner())
		{
			if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Actor)) return Monster;
			if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Actor->GetInstigator())) return Monster;
		}
		return nullptr;
	}

	const AASMonsterCharacter* FindDamageSourceMonster(const FGameplayEffectContextHandle& Context)
	{
		if (const UAbilitySystemComponent* SourceASC = Context.GetOriginalInstigatorAbilitySystemComponent())
		{
			if (const AASMonsterCharacter* Monster = FindDamageSourceMonster(SourceASC->GetAvatarActor())) return Monster;
		}
		if (const AASMonsterCharacter* Monster = FindDamageSourceMonster(Context.GetOriginalInstigator())) return Monster;
		return FindDamageSourceMonster(Context.GetEffectCauser());
	}

	bool IsDamageApplication(const FGameplayEffectSpec& Spec)
	{
		if (!Spec.Def) return false;
		if (Spec.GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f) < 0.0f) return true;
		FGameplayTagContainer AssetTags;
		Spec.GetAllAssetTags(AssetTags);
		if (AssetTags.HasTag(ASGameplayTags::Effect_Damage)) return true;

		return Spec.Def->Modifiers.ContainsByPredicate([&Spec](const FGameplayModifierInfo& Modifier)
		{
			if (Modifier.Attribute != UASHealthAttributeSet::GetHealthAttribute()) return false;
			float Magnitude = 0.0f;
			return Modifier.ModifierMagnitude.AttemptCalculateMagnitude(Spec, Magnitude, false) && Magnitude < 0.0f;
		});
	}

	bool GrabProtectionBlocksSource(const AASPlayerCharacter& Player, const FGameplayEffectSpec& Spec,
		const bool bGrabbed)
	{
		const FGameplayEffectContextHandle Context = Spec.GetEffectContext();
		const AASMonsterCharacter* Monster = FindDamageSourceMonster(Context);
		const bool bFromMonster = Monster || (Spec.Def && (Spec.Def->IsA<UASMonsterDamageGameplayEffect>()
			|| Spec.Def->IsA<UASMassMonsterDamageEffect>())) || Cast<UASMassMonsterDamageEffect>(Context.GetSourceObject());
		return (bGrabbed || bFromMonster) && Player.ShouldBlockZombieGrabDamage(Monster);
	}

	bool IsActorTargetAllowed(const AActor* Target, const FASCombatTargetQuery& Query)
	{
		if (Query.bHitAllTeams)
		{
			return IsValid(Target)
				&& UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target));
		}
		return UASCombatTargetSubsystem::IsValidActorTarget(Target, Query.Instigator, Query.bCanHitPlayers);
	}

	bool IsAliveActorTarget(const AActor* Target)
	{
		const UAbilitySystemComponent* TargetASC =
			UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target));
		return TargetASC
			&& !TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
			&& !TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
			&& !TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Dead);
	}

	bool PassesActorTargetFilters(const AActor* Actor, const FASCombatTargetQuery& Query)
	{
		return (!Query.ExplicitActor || Actor == Query.ExplicitActor)
			&& IsActorTargetAllowed(Actor, Query)
			&& (!Query.bRequireAlive || IsAliveActorTarget(Actor))
			&& (!Query.bRequireVisibleToLocalTeam || UASVisionFunctionLibrary::IsActorVisibleToLocalTeam(Actor));
	}

	/**
	 * Actor 대상도 Mass 대상처럼 외곽 반경을 공간 판정에 반영한다.
	 * Overlap/Sweep은 후보를 넓게 찾을 뿐, Cone/Radius/Box의 최종 경계는 이 값 없이 Actor 중심만 검사했다.
	 */
	float GetActorTargetHitRadius(const AActor* Actor)
	{
		if (!IsValid(Actor))
		{
			return 0.0f;
		}

		if (Actor->GetClass()->ImplementsInterface(UASMonsterTargetable::StaticClass()))
		{
			return FMath::Max(0.0f, IASMonsterTargetable::Execute_GetMonsterTargetRadius(const_cast<AActor*>(Actor)));
		}

		const ACharacter* Character = Cast<ACharacter>(Actor);
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		return Capsule ? FMath::Max(0.0f, Capsule->GetScaledCapsuleRadius()) : 0.0f;
	}
}

bool UASCombatTargetSubsystem::DeferUntilMassIdle(FTimerHandle& PendingTimer, FTimerDelegate Callback)
{
	UMassEntitySubsystem* Entities = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!Entities || !Entities->GetEntityManager().IsProcessing()) return false;
	if (!GetWorld()->GetTimerManager().IsTimerActive(PendingTimer))
	{
		PendingTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(MoveTemp(Callback));
		ASCombatDiagnostics::Record(this, TEXT("Combat.DeferredUntilMassIdle"));
	}
	return true;
}

void UASCombatTargetSubsystem::AddMassTickPrerequisites(FTickFunction& TickFunction)
{
	TickFunction.TickGroup = TG_PostUpdateWork;
	TickFunction.EndTickGroup = TG_LastDemotable;
	if (UMassSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<UMassSimulationSubsystem>())
	{
		FMassProcessingPhaseManager& Phases = Simulation->GetMutablePhaseManager();
		for (uint8 Index = 0; Index < static_cast<uint8>(EMassProcessingPhase::MAX); ++Index)
		{
			TickFunction.AddPrerequisite(Simulation, Phases.GetProcessingPhaseTickFunction(static_cast<EMassProcessingPhase>(Index)));
		}
	}
}

bool FASCombatTargetHitSet::ContainsActor(const AActor* Actor) const
{
	return IsValid(Actor) && Actors.Contains(Actor);
}

bool FASCombatTargetRef::IsValid() const
{
	return Actor.IsValid() || MassTargetId != 0;
}

bool FASCombatTargetRef::IsActor() const
{
	return Actor.IsValid();
}

bool FASCombatTargetRef::IsMass() const
{
	return MassTargetId != 0;
}

AActor* FASCombatTargetRef::GetActor() const
{
	return Actor.Get();
}

void FASCombatTargetRef::Reset()
{
	Actor.Reset();
	MassTargetId = 0;
	MassNetworkId = 0;
	Location = FVector::ZeroVector;
	HitRadius = 0.0f;
}

bool FASCombatTargetHitSet::AddActor(AActor* Actor)
{
	if (!IsValid(Actor))
	{
		return false;
	}

	const int32 PreviousNum = Actors.Num();
	Actors.Add(Actor);
	return Actors.Num() > PreviousNum;
}

int32 FASCombatTargetHitSet::Num() const
{
	return Actors.Num() + NonActorTargetIds.Num();
}

void FASCombatTargetHitSet::Reset()
{
	Actors.Reset();
	NonActorTargetIds.Reset();
}

bool UASCombatTargetSubsystem::IsValidActorTarget(
	const AActor* Target,
	const AActor* Instigator,
	const bool bCanHitPlayers)
{
	if (!IsValid(Target) || Target == Instigator)
	{
		return false;
	}

	if (!bCanHitPlayers)
	{
		if (const APawn* Pawn = Cast<APawn>(Target); Pawn && Pawn->IsPlayerControlled())
		{
			return false;
		}
	}

	if (const IGenericTeamAgentInterface* InstigatorTeam = Cast<IGenericTeamAgentInterface>(Instigator))
	{
		if (InstigatorTeam->GetTeamAttitudeTowards(*Target) != ETeamAttitude::Hostile)
		{
			return false;
		}
	}

	return UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target)) != nullptr;
}

bool UASCombatTargetSubsystem::BlocksZombieGrabEffectApplication(const AASPlayerCharacter& Player,
	const FGameplayEffectSpec& Spec)
{
	const UAbilitySystemComponent* ASC = Player.GetAbilitySystemComponent();
	if (!ASC) return false;
	const bool bGrabbed = ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed);
	return (bGrabbed || ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabRecovery))
		&& IsDamageApplication(Spec) && GrabProtectionBlocksSource(Player, Spec, bGrabbed);
}

bool UASCombatTargetSubsystem::BlocksZombieGrabDamage(const AASPlayerCharacter& Player, const FGameplayEffectSpec& Spec)
{
	const UAbilitySystemComponent* ASC = Player.GetAbilitySystemComponent();
	if (!ASC) return false;
	const bool bRecovery = ASC->HasMatchingGameplayTag(ASGameplayTags::State_GrabRecovery);
	const bool bGrabbed = ASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed);
	// A period that is already executing was applied before attachment. Preserve it during the hold.
	return (bRecovery || (bGrabbed && Spec.GetPeriod() <= 0.f)) && GrabProtectionBlocksSource(Player, Spec, bGrabbed);
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToActor(
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Target)
{
	if (!IsValid(Target))
	{
		return 0;
	}

	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target);
	if (!TargetASC
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Dead))
	{
		return 0;
	}

	// A confirmed contact is observable even when invulnerability rejects its damage.
	UWorld* TargetWorld = Target->GetWorld();
	UASCombatTargetSubsystem* Subsystem = TargetWorld ? TargetWorld->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	const AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
	if (Subsystem && Subsystem->OnPlayerDamageContact.IsBound() && Player)
	{
		const bool bInvulnerable = TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable);
		for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
		{
			if (EffectSpec.IsValid() && EffectSpec.Data->GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0) < 0)
				Subsystem->OnPlayerDamageContact.Broadcast(EffectSpec.Data->GetContext().GetInstigator(), Target,
					bInvulnerable || BlocksZombieGrabEffectApplication(*Player, *EffectSpec.Data));
		}
	}
	if (TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable)) return 0;
	int32 AppliedSpecCount = 0;
	for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
	{
		if (!EffectSpec.IsValid() || (Player && BlocksZombieGrabEffectApplication(*Player, *EffectSpec.Data))) continue;
		TargetASC->ApplyGameplayEffectSpecToSelf(*EffectSpec.Data.Get());
		++AppliedSpecCount;
	}
	return AppliedSpecCount;
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecToActor(
	const FGameplayEffectSpecHandle& EffectSpec,
	AActor* Target)
{
	return ApplyEffectSpecsToActor(TConstArrayView<FGameplayEffectSpecHandle>(&EffectSpec, 1), Target);
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToActor(
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Target,
	const FASCombatImpactContext& ImpactContext)
{
	// 속성 약점: 몬스터가 약점 속성으로 맞으면 피해에 배율을 곱한 사본을 적용한다.
	// 원본 Spec은 범위 공격에서 여러 대상이 같이 쓰므로 직접 바꾸지 않는다.
	const AASMonsterCharacter* TargetMonster = Cast<AASMonsterCharacter>(Target);
	const UASMonsterDefinition* TargetDefinition = TargetMonster ? TargetMonster->GetMonsterDefinition() : nullptr;
	const UASCombatImpactSettings* ElementSettings = GetDefault<UASCombatImpactSettings>();
	const float ElementMultiplier = (TargetDefinition && ElementSettings)
		? ElementSettings->GetElementDamageMultiplier(ImpactContext.Element, TargetDefinition->Element)
		: 1.0f;
	const bool bTagHeavyImpact = TargetMonster && TargetMonster->UsesIncomingImpactTags()
		&& (ImpactContext.Preset == EASImpactPreset::Heavy || ImpactContext.Preset == EASImpactPreset::Knockdown);

	int32 AppliedSpecCount = 0;
	if (FMath::IsNearlyEqual(ElementMultiplier, 1.0f) && !bTagHeavyImpact)
	{
		AppliedSpecCount = ApplyEffectSpecsToActor(EffectSpecs, Target);
	}
	else
	{
		TArray<FGameplayEffectSpecHandle> ScaledSpecs;
		for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
		{
			if (!EffectSpec.IsValid())
			{
				continue;
			}
			FGameplayEffectSpecHandle ScaledSpec(new FGameplayEffectSpec(*EffectSpec.Data.Get()));
			if (bTagHeavyImpact)
			{
				ScaledSpec.Data->AddDynamicAssetTag(TAG_HeavyImpactDamage);
			}
			const float BaseDamage = ScaledSpec.Data->GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f);
			if (!FMath::IsNearlyZero(BaseDamage))
			{
				ScaledSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, BaseDamage * ElementMultiplier);
			}
			ScaledSpecs.Add(ScaledSpec);
		}
		AppliedSpecCount = ApplyEffectSpecsToActor(ScaledSpecs, Target);
	}

	if (AppliedSpecCount > 0)
	{
		if (IsValid(Target) && Target->HasAuthority())
		{
			ASCombatEvents::ReportAmmoImpact(ImpactContext, *Target);
		}
		// 속성: 대지 경직·넉백 보정과 상태이상 적용. 규칙은 ASElementStatusLibrary 안에서만 정한다.
		AActor* ElementInstigator = nullptr;
		for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
		{
			if (EffectSpec.IsValid())
			{
				ElementInstigator = EffectSpec.Data->GetContext().GetInstigator();
				break;
			}
		}

		if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Target))
		{
			const FASCombatImpactContext ElementImpact = UASElementStatusLibrary::ResolveElementImpact(ImpactContext,
				TargetDefinition ? TargetDefinition->StaggerResistance : EASStaggerResistance::Normal, false);
			if (!Monster->TryApplyAmmoStun(ElementImpact))
			{
				Monster->ApplyImpactReaction(ElementImpact);
			}
			Monster->ApplyImpactKnockback(ElementImpact);
			UASElementStatusLibrary::ApplyAmmoSlowToActor(*Monster, ImpactContext.AmmoControl);
		}
		else if (AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target))
		{
			Player->ApplyImpactReaction(
				UASElementStatusLibrary::ResolveElementImpact(ImpactContext, EASStaggerResistance::Normal, true));
		}

		UASElementStatusLibrary::ApplyElementStatusToActor(Target, ElementInstigator, ImpactContext.GetStatusElement());
	}
	return AppliedSpecCount;
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecToActor(
	const FGameplayEffectSpecHandle& EffectSpec,
	AActor* Target,
	const FASCombatImpactContext& ImpactContext)
{
	return ApplyEffectSpecsToActor(TConstArrayView<FGameplayEffectSpecHandle>(&EffectSpec, 1), Target, ImpactContext);
}

TArray<AActor*> UASCombatTargetSubsystem::FindActorTargetsInRadius(
	const FVector& Center,
	const float Radius,
	const AActor* Instigator,
	const bool bCanHitPlayers) const
{
	FASCombatTargetQuery Query;
	Query.SearchOrigin = Center;
	Query.SearchRadius = Radius;
	Query.Instigator = Instigator;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = bCanHitPlayers;
	Query.bRequireAlive = false;
	return FindActorTargets(Query);
}

TArray<AActor*> UASCombatTargetSubsystem::FindActorTargets(const FASCombatTargetQuery& Query) const
{
	TMap<AActor*, FVector> HitZones;
	return FindActorTargetsInternal(Query, &Query, HitZones);
}

void UASCombatTargetSubsystem::RegisterPhysicsAssetTarget(ACharacter& Character)
{
	const USkeletalMeshComponent* Mesh = Character.GetMesh();
	if (Mesh && Mesh->ComponentHasTag(PhysicsAssetHitZonesTag) && Mesh->GetPhysicsAsset())
	{
		PhysicsAssetTargets.Add(&Character);
	}
}

void UASCombatTargetSubsystem::UnregisterPhysicsAssetTarget(ACharacter& Character)
{
	PhysicsAssetTargets.Remove(&Character);
}

void UASCombatTargetSubsystem::FindPhysicsAssetHits(const FASCombatTargetQuery& Query,
	TMap<AActor*, FVector>& OutHits) const
{
	if (PhysicsAssetTargets.IsEmpty() || Query.ExplicitActor)
	{
		return;
	}

	// Planar strikes can reach bodies above or below the attack origin on the same floor.
	// The attack's vertical span still limits which bodies can enter the planar test.
	const ACharacter* Instigator = Cast<ACharacter>(Query.Instigator);
	const UCapsuleComponent* InstigatorCapsule = Instigator ? Instigator->GetCapsuleComponent() : nullptr;
	const double InstigatorHalfHeight = InstigatorCapsule ? InstigatorCapsule->GetScaledCapsuleHalfHeight() : 0.0;
	const double AttackHalfHeight = Query.Shape == EASCombatTargetShape::Box ? Query.BoxHalfExtent.Z : Query.SearchRadius;
	const double VerticalReach = FMath::Max(InstigatorHalfHeight, AttackHalfHeight);
	const double EndZ = Query.Shape == EASCombatTargetShape::Segment ? Query.EndLocation.Z : Query.SearchOrigin.Z;
	const double MinZ = FMath::Min(Query.SearchOrigin.Z, EndZ) - VerticalReach;
	const double MaxZ = FMath::Max(Query.SearchOrigin.Z, EndZ) + VerticalReach;

	for (const TWeakObjectPtr<AActor>& Target : PhysicsAssetTargets)
	{
		ACharacter* Character = Cast<ACharacter>(Target.Get());
		const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
		if (!Mesh || !Character->GetActorEnableCollision() || !Mesh->IsQueryCollisionEnabled()
			|| !PassesActorTargetFilters(Character, Query))
		{
			continue;
		}

		FVector HitLocation;
		if (ASPhysicsAssetHitZones::FindHit(*Mesh, Query, MinZ, MaxZ, HitLocation))
		{
			OutHits.Add(Character, HitLocation);
		}
	}
}

TArray<AActor*> UASCombatTargetSubsystem::FindActorTargetsInternal(const FASCombatTargetQuery& Query,
	const FASCombatTargetQuery* HitZoneQuery, TMap<AActor*, FVector>& OutHitZones) const
{
	TArray<AActor*> Targets;
	if (Query.Domain == EASCombatTargetDomain::MassOnly)
	{
		return Targets;
	}

	const UWorld* World = GetWorld();
	if (!World || Query.SearchRadius < 0.0f)
	{
		return Targets;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASCombatFindTargets), false,
		Query.bHitAllTeams ? nullptr : Query.Instigator);
	const FCollisionObjectQueryParams ObjectParams(ECC_Pawn);
	const bool bUseHitZones = HitZoneQuery && !Query.ExplicitActor && !PhysicsAssetTargets.IsEmpty();
	const auto IsLegacyActorTarget = [this, &Query, bUseHitZones](AActor* Actor)
	{
		return (!bUseHitZones || !PhysicsAssetTargets.Contains(Actor))
			&& PassesActorTargetFilters(Actor, Query);
	};
	FVector CollisionStart = Query.SearchOrigin, CollisionEnd = Query.EndLocation;
	if (const auto* TallInstigator = Query.bBroadphaseFromInstigatorFeet ? Cast<ACharacter>(Query.Instigator) : nullptr)
	{
		// Damage geometry is planar; broadphase must reach players' capsules even for a taller instigator.
		CollisionStart.Z -= TallInstigator->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		CollisionEnd.Z -= TallInstigator->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}

	if (Query.Shape == EASCombatTargetShape::Segment && !Query.SearchOrigin.Equals(Query.EndLocation))
	{
		TArray<FHitResult> Hits;
		World->SweepMultiByObjectType(Hits, CollisionStart, CollisionEnd, FQuat::Identity,
			ObjectParams, FCollisionShape::MakeSphere(Query.SearchRadius), Params);
		for (const FHitResult& Hit : Hits)
		{
			AActor* Actor = Hit.GetActor();
			if (IsLegacyActorTarget(Actor)
				// Segment Sweep은 이미 대상 Collision Shape을 포함해 검사하므로 반경을 중복 적용하지 않는다.
				&& MatchesQueryShape(Query, Actor->GetActorLocation(), 0.0f))
			{
				Targets.AddUnique(Actor);
			}
		}
	}
	else
	{
		TArray<FOverlapResult> Overlaps;
		const bool bIsBox = Query.Shape == EASCombatTargetShape::Box;
		const FQuat QueryRotation = bIsBox ? Query.Direction.GetSafeNormal2D().Rotation().Quaternion() : FQuat::Identity;
		const FCollisionShape QueryShape = bIsBox
			? FCollisionShape::MakeBox(Query.BoxHalfExtent)
			: FCollisionShape::MakeSphere(Query.SearchRadius);
		World->OverlapMultiByObjectType(Overlaps, CollisionStart, QueryRotation, ObjectParams, QueryShape, Params);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Actor = Overlap.GetActor();
			if (IsLegacyActorTarget(Actor)
				&& MatchesQueryShape(Query, Actor->GetActorLocation(), GetActorTargetHitRadius(Actor)))
			{
				Targets.AddUnique(Actor);
			}
		}
	}

	if (bUseHitZones)
	{
		FindPhysicsAssetHits(*HitZoneQuery, OutHitZones);
		for (const TPair<AActor*, FVector>& Hit : OutHitZones)
		{
			Targets.Add(Hit.Key);
		}
	}

	Targets.Sort([this, &Query, &OutHitZones](AActor& Left, AActor& Right)
	{
		const FVector* LeftHit = OutHitZones.Find(&Left);
		const FVector* RightHit = OutHitZones.Find(&Right);
		return GetQuerySortKey(Query, LeftHit ? *LeftHit : Left.GetActorLocation())
			< GetQuerySortKey(Query, RightHit ? *RightHit : Right.GetActorLocation());
	});
	return Targets;
}

AActor* UASCombatTargetSubsystem::FindFirstActorHitAlongSegment(const FASCombatTargetQuery& Query,
	FVector& OutImpactLocation) const
{
	const UWorld* World = GetWorld();
	if (!World || Query.Shape != EASCombatTargetShape::Segment || Query.SearchRadius < 0.0f
		|| Query.Domain == EASCombatTargetDomain::MassOnly)
	{
		return nullptr;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASCombatFirstActorHit), false,
		Query.bHitAllTeams ? nullptr : Query.Instigator);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, Query.SearchOrigin, Query.EndLocation, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Query.SearchRadius), Params);

	AActor* FirstTarget = nullptr;
	float FirstHitTime = TNumericLimits<float>::Max();
	for (const FHitResult& Hit : Hits)
	{
		AActor* Actor = Hit.GetActor();
		if (Hit.Time < FirstHitTime && (Query.ExplicitActor || !PhysicsAssetTargets.Contains(Actor))
			&& PassesActorTargetFilters(Actor, Query))
		{
			FirstTarget = Actor;
			FirstHitTime = Hit.Time;
			OutImpactLocation = FMath::Lerp(Query.SearchOrigin, Query.EndLocation, Hit.Time);
		}
	}

	TMap<AActor*, FVector> HitZones;
	FindPhysicsAssetHits(Query, HitZones);
	for (const TPair<AActor*, FVector>& Hit : HitZones)
	{
		const float HitTime = GetQuerySortKey(Query, Hit.Value);
		if (HitTime < FirstHitTime)
		{
			FirstTarget = Hit.Key;
			FirstHitTime = HitTime;
			OutImpactLocation = Hit.Value;
		}
	}
	return FirstTarget;
}

void UASCombatTargetSubsystem::FindTargetsAlongSegment(
	const FASCombatTargetQuery& Query, TArray<FASCombatTargetRef>& OutTargets) const
{
	OutTargets.Reset();
	if (Query.Shape != EASCombatTargetShape::Segment || Query.SearchRadius < 0.0f)
	{
		return;
	}

	if (Query.Domain != EASCombatTargetDomain::MassOnly)
	{
		TMap<AActor*, FVector> HitZones;
		for (AActor* Actor : FindActorTargetsInternal(Query, &Query, HitZones))
		{
			FASCombatTargetRef& Target = OutTargets.AddDefaulted_GetRef();
			Target.Actor = Actor;
			const FVector* HitLocation = HitZones.Find(Actor);
			Target.Location = HitLocation ? *HitLocation : Actor->GetActorLocation();
		}
	}

	if (Query.Domain != EASCombatTargetDomain::ActorOnly)
	{
		if (const UASMassMonsterSubsystem* MassMonsters = GetWorld()
			? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>() : nullptr)
		{
			TArray<FASMassMonsterTargetSnapshot> MassTargets;
			MassMonsters->FindAliveMonsterTargetsAlongSegment(
				Query.SearchOrigin, Query.EndLocation, Query.SearchRadius, MassTargets);
			for (const FASMassMonsterTargetSnapshot& MassTarget : MassTargets)
			{
				FASCombatTargetRef& Target = OutTargets.AddDefaulted_GetRef();
				Target.MassTargetId = MassTarget.TargetId;
				Target.MassNetworkId = MassTarget.NetworkId;
				Target.Location = MassTarget.Location;
				Target.HitRadius = MassTarget.HitRadius;
			}
		}
	}

	OutTargets.Sort([this, &Query](const FASCombatTargetRef& Left, const FASCombatTargetRef& Right)
	{
		return GetQuerySortKey(Query, Left.GetLocation()) < GetQuerySortKey(Query, Right.GetLocation());
	});
	if (Query.MaxTargets > 0 && OutTargets.Num() > Query.MaxTargets)
	{
		OutTargets.SetNum(Query.MaxTargets);
	}
}

bool UASCombatTargetSubsystem::FindBestTarget(
	const FASCombatTargetQuery& Query,
	FASCombatTargetRef& OutTarget) const
{
	OutTarget.Reset();
	const UWorld* World = GetWorld();
	if (!World || Query.SearchRadius < 0.0f)
	{
		return false;
	}

	const FVector& SortOrigin = Query.SortPolicy == EASCombatTargetSortPolicy::NearestToPriorityLocation
		? Query.PriorityLocation
		: Query.SearchOrigin;
	float BestSortDistanceSquared = TNumericLimits<float>::Max();
	float BestOriginDistanceSquared = TNumericLimits<float>::Max();
	auto IsBetterCandidate = [&Query, &SortOrigin, &BestSortDistanceSquared, &BestOriginDistanceSquared](const FVector& Location)
	{
		const float SortDistanceSquared = FVector::DistSquared2D(Location, SortOrigin);
		const float OriginDistanceSquared = FVector::DistSquared2D(Location, Query.SearchOrigin);
		return SortDistanceSquared < BestSortDistanceSquared
			|| (FMath::IsNearlyEqual(SortDistanceSquared, BestSortDistanceSquared)
				&& OriginDistanceSquared < BestOriginDistanceSquared);
	};

	if (Query.Domain != EASCombatTargetDomain::MassOnly)
	{
		FASCombatTargetQuery ActorQuery = Query;
		ActorQuery.Shape = EASCombatTargetShape::Radius;
		// Target selection keeps its radius search. Directional weapon queries must contact a hit zone.
		const FASCombatTargetQuery* HitZoneQuery = Query.Shape == EASCombatTargetShape::Segment ? &Query : nullptr;
		TMap<AActor*, FVector> HitZones;
		const TArray<AActor*> ActorTargets = FindActorTargetsInternal(ActorQuery, HitZoneQuery, HitZones);
		for (AActor* Actor : ActorTargets)
		{
			if (Query.bRequireAlive && !IsAliveActorTarget(Actor))
			{
				continue;
			}

			if (Query.bRequireVisibleToLocalTeam
				&& !UASVisionFunctionLibrary::IsActorVisibleToLocalTeam(Actor))
			{
				continue;
			}

			const FVector* HitLocation = HitZones.Find(Actor);
			const FVector Location = HitLocation ? *HitLocation : Actor->GetActorLocation();
			if (!IsBetterCandidate(Location))
			{
				continue;
			}

			OutTarget.Reset();
			OutTarget.Actor = Actor;
			OutTarget.Location = Location;
			BestSortDistanceSquared = FVector::DistSquared2D(Location, SortOrigin);
			BestOriginDistanceSquared = FVector::DistSquared2D(Location, Query.SearchOrigin);
		}
	}

	if (Query.Domain != EASCombatTargetDomain::ActorOnly)
	{
		const UASMassMonsterTargetQuerySubsystem* MassTargets =
			World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
		uint64 MassTargetId = 0;
		FVector MassLocation;
		float MassHitRadius = 0.0f;
		if (MassTargets && MassTargets->FindBestAliveMonsterTarget(
			Query.SearchOrigin, Query.SearchRadius, SortOrigin, Query.bRequireVisibleToLocalTeam,
			MassTargetId, MassLocation, MassHitRadius)
			&& IsBetterCandidate(MassLocation))
		{
			OutTarget.Reset();
			OutTarget.MassTargetId = MassTargetId;
			MassTargets->GetMassNetworkId(MassTargetId, OutTarget.MassNetworkId);
			OutTarget.Location = MassLocation;
			OutTarget.HitRadius = MassHitRadius;
		}
	}

	return OutTarget.IsValid();
}

bool UASCombatTargetSubsystem::GetMassTargetByNetworkId(
	const uint32 MassNetworkId,
	FASCombatTargetRef& OutTarget) const
{
	OutTarget.Reset();
	const UWorld* World = GetWorld();
	if (!World || MassNetworkId == 0)
	{
		return false;
	}

	const UASMassMonsterTargetQuerySubsystem* MassTargets =
		World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
	uint64 MassTargetId = 0;
	FVector Location;
	float HitRadius = 0.0f;
	if (!MassTargets || !MassTargets->GetAliveMonsterTargetByNetworkId(
		MassNetworkId, MassTargetId, Location, HitRadius))
	{
		return false;
	}

	OutTarget.MassTargetId = MassTargetId;
	OutTarget.MassNetworkId = MassNetworkId;
	OutTarget.Location = Location;
	OutTarget.HitRadius = HitRadius;
	return true;
}

bool UASCombatTargetSubsystem::RefreshTarget(
	const FASCombatTargetQuery& Query,
	FASCombatTargetRef& InOutTarget) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		InOutTarget.Reset();
		return false;
	}

	if (InOutTarget.IsActor())
	{
		AActor* Actor = InOutTarget.GetActor();
		if (Query.Domain != EASCombatTargetDomain::MassOnly
			&& IsActorTargetAllowed(Actor, Query)
			&& (!Query.bRequireAlive || IsAliveActorTarget(Actor))
			&& (!Query.bRequireVisibleToLocalTeam
				|| UASVisionFunctionLibrary::IsActorVisibleToLocalTeam(Actor)))
		{
			InOutTarget.Location = Actor->GetActorLocation();
			InOutTarget.HitRadius = 0.0f;
			return true;
		}
	}
	else if (InOutTarget.IsMass())
	{
		const UASMassMonsterTargetQuerySubsystem* MassTargets =
			World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
		if (Query.Domain != EASCombatTargetDomain::ActorOnly && MassTargets
			&& MassTargets->GetAliveMonsterTarget(InOutTarget.MassTargetId,
				Query.bRequireVisibleToLocalTeam, InOutTarget.Location, InOutTarget.HitRadius))
		{
			return true;
		}
	}

	InOutTarget.Reset();
	return false;
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApplyBestTarget(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs)
{
	return ResolveAndApplyBestTarget(Query, EffectSpecs, FASCombatImpactContext());
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApplyBestTarget(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatImpactContext& ImpactContext)
{
	const FASCombatApplyResult Result = ResolveAndApplyBestTargetInternal(Query, EffectSpecs, ImpactContext);
	ReportBasicAttackHits(EffectSpecs, Result);
	return Result;
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApplyBestTargetInternal(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatImpactContext& ImpactContext)
{
	FASCombatApplyResult Result;
	FASCombatTargetRef BestTarget;
	if (!FindBestTarget(Query, BestTarget))
	{
		return Result;
	}

	if (ImpactContext.HasAmmoSplash())
	{
		return ApplyEffectSpecsToTarget(BestTarget, EffectSpecs, const_cast<AActor*>(Query.Instigator), ImpactContext);
	}

	if (AActor* Actor = BestTarget.GetActor())
	{
		if (ApplyEffectSpecsToActor(EffectSpecs, Actor, ImpactContext) > 0)
		{
			Result.ActorTargets.Add(Actor);
		}
		return Result;
	}

	const float Damage = CalculateDamageMagnitude(EffectSpecs);
	UASMassMonsterSubsystem* MassMonsters = GetWorld()
		? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>()
		: nullptr;
	if (MassMonsters && Damage > 0.0f)
	{
		Result.NonActorHitCount = MassMonsters->ApplyDamageToTarget(
			BestTarget.GetMassTargetId(), Damage, const_cast<AActor*>(Query.Instigator), ImpactContext);
		if (Result.NonActorHitCount > 0)
		{
			MassMonsters->ApplyImpactKnockbackToTarget(BestTarget.GetMassTargetId(), ImpactContext);
		}
	}
	return Result;
}

FASCombatApplyResult UASCombatTargetSubsystem::ApplyEffectSpecsToTarget(
	const FASCombatTargetRef& Target,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator)
{
	return ApplyEffectSpecsToTarget(Target, EffectSpecs, Instigator, FASCombatImpactContext());
}

FASCombatApplyResult UASCombatTargetSubsystem::ApplyEffectSpecsToTarget(
	const FASCombatTargetRef& Target,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	const FASCombatImpactContext& ImpactContext)
{
	const FASCombatApplyResult Result = ApplyEffectSpecsToTargetInternal(Target, EffectSpecs, Instigator, ImpactContext);
	ReportBasicAttackHits(EffectSpecs, Result);
	return Result;
}

FASCombatApplyResult UASCombatTargetSubsystem::ApplyEffectSpecsToTargetInternal(
	const FASCombatTargetRef& Target,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	const FASCombatImpactContext& ImpactContext)
{
	ASCombatDiagnostics::Record(this, TEXT("Target.Apply"));
	FASCombatApplyResult Result;
	FASCombatTargetRef RefreshedTarget = Target;
	FASCombatTargetQuery ValidationQuery;
	ValidationQuery.Instigator = Instigator;
	ValidationQuery.MaxTargets = 1;
	if (!RefreshTarget(ValidationQuery, RefreshedTarget))
	{
		ASCombatDiagnostics::Record(this, TEXT("Target.Rejected RefreshFailed"));
		return Result;
	}

	if (AActor* Actor = RefreshedTarget.GetActor())
	{
		if (ApplyEffectSpecsToActor(EffectSpecs, Actor, ImpactContext) > 0)
		{
			Result.ActorTargets.Add(Actor);
			ApplyAmmoSplash(Target, EffectSpecs, Instigator, ImpactContext);
		}
		return Result;
	}

	const float Damage = CalculateDamageMagnitude(EffectSpecs);
	UASMassMonsterSubsystem* MassMonsters = GetWorld()
		? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>()
		: nullptr;
	if (MassMonsters && Damage > 0.0f)
	{
		Result.NonActorHitCount = MassMonsters->ApplyDamageToTarget(
			RefreshedTarget.GetMassTargetId(), Damage, Instigator, ImpactContext);
		if (Result.NonActorHitCount > 0)
		{
			MassMonsters->ApplyImpactKnockbackToTarget(
				RefreshedTarget.GetMassTargetId(), ImpactContext);
			ApplyAmmoSplash(Target, EffectSpecs, Instigator, ImpactContext);
		}
	}
	if (ASCombatDiagnostics::IsEnabled())
	{
		ASCombatDiagnostics::Record(this, FString::Printf(TEXT("Target.MassResult Damage=%.3f Hits=%d"), Damage, Result.NonActorHitCount));
	}
	return Result;
}

void UASCombatTargetSubsystem::ApplyAmmoSplash(const FASCombatTargetRef& DirectTarget,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs, AActor* Instigator,
	const FASCombatImpactContext& ImpactContext)
{
	if (!ImpactContext.HasAmmoSplash() || !IsValid(Instigator) || !Instigator->HasAuthority())
	{
		return;
	}

	TArray<FGameplayEffectSpecHandle> SplashSpecs;
	for (const FGameplayEffectSpecHandle& Spec : EffectSpecs)
	{
		if (Spec.IsValid())
		{
			const float Damage = Spec.Data->GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f);
			if (Damage < 0.0f)
			{
				FGameplayEffectSpecHandle Splash(new FGameplayEffectSpec(*Spec.Data.Get()));
				Splash.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, Damage * ImpactContext.AmmoSplashDamageMultiplier);
				SplashSpecs.Add(MoveTemp(Splash));
			}
		}
	}
	if (SplashSpecs.IsEmpty())
	{
		return;
	}

	FASCombatTargetQuery SplashQuery;
	SplashQuery.SearchOrigin = DirectTarget.GetLocation();
	SplashQuery.SearchRadius = ImpactContext.AmmoSplashRadius;
	SplashQuery.Instigator = Instigator;
	SplashQuery.ExcludedMassTargetId = DirectTarget.GetMassTargetId();
	FASCombatTargetHitSet DirectHit;
	DirectHit.AddActor(DirectTarget.GetActor());
	FASCombatImpactContext SplashImpact;
	SplashImpact.HitLocation = SplashQuery.SearchOrigin;
	ResolveAndApply(SplashQuery, SplashSpecs, SplashImpact, &DirectHit);
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApplyAmmoHits(const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs, const FASCombatImpactContext& ImpactContext,
	FASCombatTargetHitSet* InOutHitTargets)
{
	// Keep the actual direct contacts so that damage from the blast can't count as projectile hits.
	TArray<FASCombatTargetRef> Targets;
	const bool bAllowMass = Query.Domain != EASCombatTargetDomain::ActorOnly && !Query.ExplicitActor
		&& (!Query.bCanHitPlayers || Query.bHitAllTeams) && Query.Shape != EASCombatTargetShape::Box;
	if (Query.Shape == EASCombatTargetShape::Segment)
	{
		FASCombatTargetQuery Contacts = Query;
		Contacts.Domain = bAllowMass ? Query.Domain : EASCombatTargetDomain::ActorOnly;
		Contacts.MaxTargets = 0;
		FindTargetsAlongSegment(Contacts, Targets);
	}
	else
	{
		if (Query.Domain != EASCombatTargetDomain::MassOnly)
		{
			TMap<AActor*, FVector> HitZones;
			for (AActor* Actor : FindActorTargetsInternal(Query, &Query, HitZones))
			{
				FASCombatTargetRef& Target = Targets.AddDefaulted_GetRef();
				Target.Actor = Actor;
				const FVector* HitLocation = HitZones.Find(Actor);
				Target.Location = HitLocation ? *HitLocation : Actor->GetActorLocation();
			}
		}
		if (const auto* Monsters = bAllowMass ? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>() : nullptr)
		{
			TArray<FASMassMonsterTargetSnapshot> Nearby;
			Monsters->FindAliveMonsterTargetsAlongSegment(Query.SearchOrigin, Query.SearchOrigin, Query.SearchRadius, Nearby);
			for (const FASMassMonsterTargetSnapshot& Candidate : Nearby)
			{
				if (MatchesQueryShape(Query, Candidate.Location, Candidate.HitRadius))
				{
					FASCombatTargetRef& Target = Targets.AddDefaulted_GetRef();
					Target.MassTargetId = Candidate.TargetId;
					Target.Location = Candidate.Location;
				}
			}
		}
	}

	FASCombatApplyResult Result;
	for (const FASCombatTargetRef& Target : Targets)
	{
		const int32 MassIndex = Target.IsMass() ? FMassEntityHandle::FromNumber(Target.GetMassTargetId()).Index : INDEX_NONE;
		if (InOutHitTargets && (InOutHitTargets->ContainsActor(Target.GetActor()) ||
			InOutHitTargets->NonActorTargetIds.Contains(MassIndex)))
		{
			continue;
		}
		FASCombatImpactContext DirectImpact = ImpactContext;
		DirectImpact.HitLocation = Target.GetLocation();
		if (Query.Shape == EASCombatTargetShape::Segment)
		{
			DirectImpact.SetAmmoVisualTrace(Query.SearchOrigin, Query.EndLocation);
		}
		FASCombatApplyResult Hit = ApplyEffectSpecsToTarget(Target, EffectSpecs, const_cast<AActor*>(Query.Instigator), DirectImpact);
		if (!Hit.HasAnyHit())
		{
			continue;
		}
		Result.ActorTargets.Append(Hit.ActorTargets);
		Result.NonActorHitCount += Hit.NonActorHitCount;
		if (InOutHitTargets)
		{
			if (Target.IsMass()) InOutHitTargets->NonActorTargetIds.Add(MassIndex);
			else InOutHitTargets->AddActor(Target.GetActor());
		}
		if (Query.MaxTargets > 0 && Result.GetTotalHitCount() >= Query.MaxTargets)
		{
			break;
		}
	}
	return Result;
}

bool UASCombatTargetSubsystem::ApplyImpactKnockbackToTarget(
	const FASCombatTargetRef& Target, const FASCombatImpactContext& ImpactContext)
{
	if (ImpactContext.KnockbackDistance <= 0.0f)
	{
		return false;
	}

	FASCombatTargetRef RefreshedTarget = Target;
	FASCombatTargetQuery ValidationQuery;
	if (!RefreshTarget(ValidationQuery, RefreshedTarget))
	{
		return false;
	}

	if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(RefreshedTarget.GetActor()))
	{
		Monster->ApplyImpactKnockback(ImpactContext);
		return true;
	}

	if (!RefreshedTarget.IsMass())
	{
		return false;
	}
	if (UASMassMonsterSubsystem* MassMonsters = GetWorld()
		? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>() : nullptr)
	{
		return MassMonsters->ApplyImpactKnockbackToTarget(
			RefreshedTarget.GetMassTargetId(), ImpactContext);
	}
	return false;
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToActors(
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const TConstArrayView<AActor*> Targets) const
{
	int32 AppliedTargetCount = 0;
	for (AActor* Target : Targets)
	{
		AppliedTargetCount += ApplyEffectSpecsToActor(EffectSpecs, Target) > 0 ? 1 : 0;
	}
	return AppliedTargetCount;
}

FASCombatApplyResult UASCombatTargetSubsystem::ApplyEffectSpecsInRadius(
	const FVector& Center,
	const float Radius,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	const bool bCanHitPlayers)
{
	FASCombatTargetQuery Query;
	Query.SearchOrigin = Center;
	Query.SearchRadius = Radius;
	Query.Instigator = Instigator;
	Query.bCanHitPlayers = bCanHitPlayers;
	return ResolveAndApply(Query, EffectSpecs);
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToNonActorTargetsInRadius(
	const FVector& Center,
	const float Radius,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	const int32 MaxTargets)
{
	FASCombatTargetQuery Query;
	Query.SearchOrigin = Center;
	Query.SearchRadius = Radius;
	Query.Instigator = Instigator;
	Query.Domain = EASCombatTargetDomain::MassOnly;
	Query.MaxTargets = MaxTargets;
	return ResolveAndApply(Query, EffectSpecs).NonActorHitCount;
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToNonActorTargetsInCone(
	const FVector& Center,
	const FVector& AimDirection,
	const float Radius,
	const float AngleDegrees,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	const int32 MaxTargets)
{
	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Cone;
	Query.SearchOrigin = Center;
	Query.Direction = AimDirection;
	Query.SearchRadius = Radius;
	Query.AngleDegrees = AngleDegrees;
	Query.Instigator = Instigator;
	Query.Domain = EASCombatTargetDomain::MassOnly;
	Query.MaxTargets = MaxTargets;
	return ResolveAndApply(Query, EffectSpecs).NonActorHitCount;
}

int32 UASCombatTargetSubsystem::ApplyEffectSpecsToNonActorTargetsAlongSegmentUnique(
	const FVector& Start,
	const FVector& End,
	const float SweepRadius,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	AActor* Instigator,
	FASCombatTargetHitSet& InOutHitTargets,
	const int32 MaxTargets)
{
	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Segment;
	Query.SearchOrigin = Start;
	Query.EndLocation = End;
	Query.SearchRadius = SweepRadius;
	Query.Instigator = Instigator;
	Query.Domain = EASCombatTargetDomain::MassOnly;
	Query.MaxTargets = MaxTargets;
	return ResolveAndApply(Query, EffectSpecs, &InOutHitTargets).NonActorHitCount;
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApply(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	FASCombatTargetHitSet* InOutHitTargets)
{
	return ResolveAndApply(Query, EffectSpecs, FASCombatImpactContext(), InOutHitTargets);
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApply(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatImpactContext& ImpactContext,
	FASCombatTargetHitSet* InOutHitTargets)
{
	const FASCombatApplyResult Result = ResolveAndApplyInternal(Query, EffectSpecs, ImpactContext, InOutHitTargets);
	ReportBasicAttackHits(EffectSpecs, Result);
	return Result;
}

FASCombatApplyResult UASCombatTargetSubsystem::ResolveAndApplyInternal(
	const FASCombatTargetQuery& Query,
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatImpactContext& ImpactContext,
	FASCombatTargetHitSet* InOutHitTargets)
{
	if (ASCombatDiagnostics::IsEnabled())
	{
		ASCombatDiagnostics::Record(this, FString::Printf(TEXT("Query.Begin Shape=%d Domain=%d Origin=%s End=%s Aim=%s Radius=%.2f Angle=%.2f Specs=%d Damage=%.3f"),
			static_cast<int32>(Query.Shape), static_cast<int32>(Query.Domain), *Query.SearchOrigin.ToString(),
			*Query.EndLocation.ToString(), *Query.Direction.ToString(), Query.SearchRadius, Query.AngleDegrees,
			EffectSpecs.Num(), CalculateDamageMagnitude(EffectSpecs)));
	}
	FASCombatApplyResult Result;
	if (Query.SearchRadius < 0.0f)
	{
		return Result;
	}
	if (ImpactContext.HasAmmoSplash())
	{
		return ResolveAndApplyAmmoHits(Query, EffectSpecs, ImpactContext, InOutHitTargets);
	}

	FASCombatImpactContext QueryImpact = ImpactContext;
	if (Query.Shape == EASCombatTargetShape::Segment)
	{
		QueryImpact.SetAmmoVisualTrace(Query.SearchOrigin, Query.EndLocation);
	}

	if (Query.Domain != EASCombatTargetDomain::MassOnly)
	{
		TMap<AActor*, FVector> HitZones;
		for (AActor* Actor : FindActorTargetsInternal(Query, &Query, HitZones))
		{
			if (InOutHitTargets && InOutHitTargets->ContainsActor(Actor))
			{
				continue;
			}
			if (Query.MaxTargets > 0 && Result.GetTotalHitCount() >= Query.MaxTargets)
			{
				break;
			}

			FASCombatImpactContext TargetImpact = QueryImpact;
			if (const FVector* HitLocation = HitZones.Find(Actor))
			{
				TargetImpact.HitLocation = *HitLocation;
			}
			if (ApplyEffectSpecsToActor(EffectSpecs, Actor, TargetImpact) > 0)
			{
				Result.ActorTargets.Add(Actor);
				if (InOutHitTargets)
				{
					InOutHitTargets->AddActor(Actor);
				}
			}
		}
	}

	// 현재 Mass 몬스터는 플레이어의 적이다. 무차별 공격을 제외하면 기존 플레이어 공격 경로에는 포함하지 않는다.
	if (Query.Domain == EASCombatTargetDomain::ActorOnly || Query.ExplicitActor
		|| (Query.bCanHitPlayers && !Query.bHitAllTeams))
	{
		return Result;
	}

	const float Damage = CalculateDamageMagnitude(EffectSpecs);
	UASMassMonsterSubsystem* MassMonsters = GetWorld() ? GetWorld()->GetSubsystem<UASMassMonsterSubsystem>() : nullptr;
	if (!MassMonsters || Damage <= 0.0f)
	{
		ASCombatDiagnostics::Record(this, TEXT("Query.MassRejected MissingSubsystemOrDamage"));
		return Result;
	}

	const int32 RemainingTargets = Query.MaxTargets > 0
		? FMath::Max(0, Query.MaxTargets - Result.ActorTargets.Num())
		: 0;
	if (Query.MaxTargets > 0 && RemainingTargets <= 0)
	{
		return Result;
	}

	switch (Query.Shape)
	{
	case EASCombatTargetShape::Radius:
		Result.NonActorHitCount = MassMonsters->ApplyDamageInRadiusWithImpact(
			Query.SearchOrigin, Query.SearchRadius, Damage, const_cast<AActor*>(Query.Instigator), RemainingTargets,
			ImpactContext, Query.ExcludedMassTargetId);
		break;
	case EASCombatTargetShape::Cone:
		Result.NonActorHitCount = MassMonsters->ApplyDamageInConeWithImpact(
			Query.SearchOrigin, Query.Direction, Query.SearchRadius, Query.AngleDegrees,
			Damage, const_cast<AActor*>(Query.Instigator), RemainingTargets, ImpactContext);
		break;
	case EASCombatTargetShape::Segment:
		if (InOutHitTargets)
		{
			Result.NonActorHitCount = MassMonsters->ApplyDamageAlongSegmentUnique(
				Query.SearchOrigin, Query.EndLocation, Query.SearchRadius, Damage,
				const_cast<AActor*>(Query.Instigator), InOutHitTargets->NonActorTargetIds, RemainingTargets,
				QueryImpact);
		}
		else
		{
			Result.NonActorHitCount = MassMonsters->ApplyDamageAlongSegmentWithImpact(
				Query.SearchOrigin, Query.EndLocation, Query.SearchRadius, Damage,
				const_cast<AActor*>(Query.Instigator), RemainingTargets, QueryImpact);
		}
		break;
	default:
		break;
	}

	if (ASCombatDiagnostics::IsEnabled())
	{
		ASCombatDiagnostics::Record(this, FString::Printf(TEXT("Query.Result ActorHits=%d MassHits=%d"),
			Result.ActorTargets.Num(), Result.NonActorHitCount));
	}
	return Result;
}

bool UASCombatTargetSubsystem::MatchesQueryShape(
	const FASCombatTargetQuery& Query,
	const FVector& Location,
	const float HitRadius) const
{
	const float SafeRadius = FMath::Max(0.0f, Query.SearchRadius) + FMath::Max(0.0f, HitRadius);
	switch (Query.Shape)
	{
	case EASCombatTargetShape::Radius:
		return FVector::DistSquared2D(Query.SearchOrigin, Location) <= FMath::Square(SafeRadius);
	case EASCombatTargetShape::Cone:
	{
		const FVector Offset = Location - Query.SearchOrigin;
		if (Offset.SizeSquared2D() > FMath::Square(SafeRadius))
		{
			return false;
		}
		const float SafeAngle = FMath::Clamp(Query.AngleDegrees, 1.0f, 360.0f);
		const FVector SafeDirection = Query.Direction.GetSafeNormal2D();
		if (SafeAngle >= 360.0f || SafeDirection.IsNearlyZero())
		{
			return true;
		}
		const FVector ToTarget = Offset.GetSafeNormal2D();
		return ToTarget.IsNearlyZero()
			|| FVector::DotProduct(SafeDirection, ToTarget) >= FMath::Cos(FMath::DegreesToRadians(SafeAngle * 0.5f));
	}
	case EASCombatTargetShape::Segment:
	{
		const FVector Start2D(Query.SearchOrigin.X, Query.SearchOrigin.Y, 0.0f);
		const FVector End2D(Query.EndLocation.X, Query.EndLocation.Y, 0.0f);
		const FVector Location2D(Location.X, Location.Y, 0.0f);
		return FMath::PointDistToSegmentSquared(Location2D, Start2D, End2D) <= FMath::Square(SafeRadius);
	}
	case EASCombatTargetShape::Box:
	{
		const FVector Forward = Query.Direction.GetSafeNormal2D();
		if (Forward.IsNearlyZero())
		{
			return false;
		}

		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector Offset = Location - Query.SearchOrigin;
		const float SafeHalfLength = FMath::Max(0.0f, Query.BoxHalfExtent.X) + FMath::Max(0.0f, HitRadius);
		const float SafeHalfWidth = FMath::Max(0.0f, Query.BoxHalfExtent.Y) + FMath::Max(0.0f, HitRadius);
		return FMath::Abs(FVector::DotProduct(Offset, Forward)) <= SafeHalfLength
			&& FMath::Abs(FVector::DotProduct(Offset, Right)) <= SafeHalfWidth;
	}
	default:
		return false;
	}
}

float UASCombatTargetSubsystem::GetQuerySortKey(
	const FASCombatTargetQuery& Query,
	const FVector& Location) const
{
	if (Query.Shape == EASCombatTargetShape::Segment)
	{
		const FVector Start2D(Query.SearchOrigin.X, Query.SearchOrigin.Y, 0.0f);
		const FVector End2D(Query.EndLocation.X, Query.EndLocation.Y, 0.0f);
		const FVector Location2D(Location.X, Location.Y, 0.0f);
		const FVector Segment = End2D - Start2D;
		const float SegmentLengthSquared = Segment.SizeSquared();
		return SegmentLengthSquared > SMALL_NUMBER
			? FMath::Clamp(FVector::DotProduct(Location2D - Start2D, Segment) / SegmentLengthSquared, 0.0f, 1.0f)
			: 0.0f;
	}

	const FVector& SortOrigin = Query.SortPolicy == EASCombatTargetSortPolicy::NearestToPriorityLocation
		? Query.PriorityLocation
		: Query.SearchOrigin;
	return FVector::DistSquared2D(Location, SortOrigin);
}

void UASCombatTargetSubsystem::ReportBasicAttackHits(
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatApplyResult& Result)
{
	const int32 HitCount = Result.GetTotalHitCount();
	if (HitCount <= 0)
	{
		return;
	}

	// 평타 피해 GE(ASItemAbilityLibrary::MakeWeaponHitEffectSpecs가 Attack.Basic을 붙임)만 대상. 스킬 피해는 무시
	const FGameplayEffectSpec* BasicAttackSpec = nullptr;
	float BaseDamage = 0.0f;
	for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
	{
		if (!EffectSpec.IsValid() || !EffectSpec.Data->GetDynamicAssetTags().HasTagExact(ASGameplayTags::Attack_Basic))
		{
			continue;
		}
		BasicAttackSpec = BasicAttackSpec ? BasicAttackSpec : EffectSpec.Data.Get();
		BaseDamage += FMath::Max(0.0f, -EffectSpec.Data->GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f));
	}
	if (!BasicAttackSpec)
	{
		return;
	}

	UAbilitySystemComponent* SourceASC = BasicAttackSpec->GetEffectContext().GetOriginalInstigatorAbilitySystemComponent();
	const AActor* SourceOwner = SourceASC ? SourceASC->GetOwnerActor() : nullptr;
	if (!SourceOwner || !SourceOwner->HasAuthority())
	{
		return;
	}

	// 판정 1번당 이벤트 1번 (여러 마리를 맞혀도 1번, 크기만 맞힌 수만큼)
	FGameplayEventData Payload;
	Payload.EventTag = ASGameplayTags::Event_Hit_Dealt;
	Payload.Instigator = SourceASC->GetAvatarActor();
	Payload.Target = Result.ActorTargets.Num() > 0 ? Result.ActorTargets[0] : nullptr;
	Payload.EventMagnitude = BaseDamage * HitCount;
	Payload.InstigatorTags.AddTag(ASGameplayTags::Attack_Basic);
	SourceASC->HandleGameplayEvent(ASGameplayTags::Event_Hit_Dealt, &Payload);
}

float UASCombatTargetSubsystem::CalculateDamageMagnitude(
	const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs)
{
	float Damage = 0.0f;
	for (const FGameplayEffectSpecHandle& EffectSpec : EffectSpecs)
	{
		if (EffectSpec.IsValid())
		{
			float SpecDamage = FMath::Max(0.0f,
				-EffectSpec.Data->GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f));
			// Mass 대상은 GE 를 거치지 않으므로 공격자 유물의 상태 배율을 여기서 적용한다.
			// 거리 배율(8·9번)은 대상마다 다르므로 UASMassMonsterSubsystem 의 루프에서 적용한다.
			if (SpecDamage > 0.0f)
			{
				const UAbilitySystemComponent* SourceASC =
					EffectSpec.Data->GetEffectContext().GetOriginalInstigatorAbilitySystemComponent();
				if (const UASRelicComponent* Relics = SourceASC
					? UASRelicComponent::FindRelicComponent(SourceASC->GetOwnerActor()) : nullptr)
				{
					const bool bSkill = UASRelicComponent::IsSkillDamageSpec(*EffectSpec.Data.Get());
					FString Breakdown;
					const int32 DebugLevel = UASRelicComponent::GetDebugLevel();
					const float Multiplier = Relics->GetOutgoingStateMultiplier(bSkill, DebugLevel > 0 ? &Breakdown : nullptr);
					if (DebugLevel >= 2 || (DebugLevel >= 1 && !FMath::IsNearlyEqual(Multiplier, 1.0f)))
					{
						Relics->RelicLog(FString::Printf(TEXT("[피해-Mass] %s 기본 %.1f -> %.1f (x%.2f) [%s] (거리 보정은 대상별로 별도)"),
							bSkill ? TEXT("스킬") : TEXT("일반"), SpecDamage, SpecDamage * Multiplier, Multiplier,
							Breakdown.IsEmpty() ? TEXT("보정 없음") : *Breakdown), FColor::Yellow);
					}
					SpecDamage *= Multiplier;
				}
			}
			Damage += SpecDamage;
		}
	}
	return Damage;
}
