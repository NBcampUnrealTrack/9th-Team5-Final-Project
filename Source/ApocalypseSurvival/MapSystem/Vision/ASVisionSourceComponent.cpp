#include "MapSystem/Vision/ASVisionSourceComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Vision/ASVisionAttributeSet.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "Net/UnrealNetwork.h"

UASVisionSourceComponent::UASVisionSourceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

float UASVisionSourceComponent::GetVisionRadius(const FASVisionSettings& Settings, float NightAlpha) const
{
	const float DayRadius = DayVisionRadius > 0.0f ? DayVisionRadius : Settings.DayVisionRadius;
	const float NightRadius = NightVisionRadius > 0.0f ? NightVisionRadius : Settings.NightVisionRadius;
	// 구역 효과(예: 모래바람)가 바꾼 배율. 능력치 세트가 아직 없으면 1이다.
	const UAbilitySystemComponent* AbilitySystem = ASMapAbilityUtils::FindAbilitySystemComponent(GetOwner());
	const UASVisionAttributeSet* VisionAttributes = AbilitySystem ? AbilitySystem->GetSet<UASVisionAttributeSet>() : nullptr;
	const float TargetMultiplier = VisionAttributes
		? FMath::Clamp(VisionAttributes->GetVisionRadiusMultiplier(), UASVisionAttributeSet::MinVisionRadiusMultiplier,
			UASVisionAttributeSet::MaxVisionRadiusMultiplier)
		: 1.0f;
	const float Multiplier = GetBlendedVisionMultiplier(TargetMultiplier, Settings.VisionMultiplierBlendSeconds);
	return FMath::Lerp(DayRadius, NightRadius, FMath::Clamp(NightAlpha, 0.0f, 1.0f)) * Multiplier;
}

float UASVisionSourceComponent::GetMaxVisionRadius(const FASVisionSettings& Settings) const
{
	const float DayRadius = DayVisionRadius > 0.0f ? DayVisionRadius : Settings.DayVisionRadius;
	const float NightRadius = NightVisionRadius > 0.0f ? NightVisionRadius : Settings.NightVisionRadius;
	return FMath::Max(DayRadius, NightRadius) * UASVisionAttributeSet::MaxVisionRadiusMultiplier;
}

float UASVisionSourceComponent::GetBlendedVisionMultiplier(float TargetMultiplier, float BlendSeconds) const
{
	const UWorld* World = GetWorld();
	if (!World || BlendSeconds <= 0.0f || !bHasVisionMultiplier)
	{
		bHasVisionMultiplier = World != nullptr;
		VisionMultiplierBlendFrom = TargetMultiplier;
		VisionMultiplierBlendTarget = TargetMultiplier;
		return TargetMultiplier;
	}

	const double Now = World->GetTimeSeconds();
	const float Alpha = static_cast<float>(FMath::Clamp((Now - VisionMultiplierBlendStartTime) / BlendSeconds, 0.0, 1.0));
	const float Multiplier = FMath::Lerp(VisionMultiplierBlendFrom, VisionMultiplierBlendTarget, Alpha);
	if (TargetMultiplier != VisionMultiplierBlendTarget)
	{
		// 보간 중 새 배율이 들어오면 현재 값에서 다시 시작한다.
		VisionMultiplierBlendFrom = Multiplier;
		VisionMultiplierBlendTarget = TargetMultiplier;
		VisionMultiplierBlendStartTime = Now;
	}
	return Multiplier;
}

void UASVisionSourceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UASVisionSourceComponent, bVisionActive);
}

void UASVisionSourceComponent::SetVisionActive(bool bActive)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		bVisionActive = bActive;
	}
}

void UASVisionSourceComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->RegisterVisionSource(this);
	}

	// 팀 시야 공유에는 모든 팀원의 머신에 모든 소스가 필요하다.
	AActor* Owner = GetOwner();
	if (bMakeOwnerAlwaysRelevant && Owner && Owner->HasAuthority())
	{
		Owner->bAlwaysRelevant = true;
	}
}

void UASVisionSourceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->UnregisterVisionSource(this);
	}

	Super::EndPlay(EndPlayReason);
}

bool UASVisionSourceComponent::IsProvidingVision() const
{
	const AActor* Owner = GetOwner();
	if (!bVisionActive || !IsValid(Owner) || Owner->IsActorBeingDestroyed() || Owner->IsHidden())
	{
		return false;
	}

	const UAbilitySystemComponent* AbilitySystem = ASMapAbilityUtils::FindAbilitySystemComponent(Owner);

	// ASC가 준비되기 전에는 사망 여부를 알 수 없으므로 GAS 액터의 시야를 보류한다.
	if (!AbilitySystem && Owner->Implements<UAbilitySystemInterface>())
	{
		return false;
	}

	return !ASMapAbilityUtils::HasDeadTag(Owner);
}
