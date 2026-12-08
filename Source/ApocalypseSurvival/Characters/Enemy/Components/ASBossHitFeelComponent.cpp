#include "Characters/Enemy/Components/ASBossHitFeelComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterHitPresentationComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "Core/Settings/ASBossHitFeelSettings.h"
#include "TimerManager.h"

UASBossHitFeelComponent::UASBossHitFeelComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UASBossHitFeelComponent::OnBossDamaged(const float Damage)
{
	if (bShutdown || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const UASBossHitFeelSettings* Settings = GetDefault<UASBossHitFeelSettings>();
	const double Now = FPlatformTime::Seconds();
	if (!Settings || !Settings->ShouldTrigger(Damage, Now, LastTriggerTime))
	{
		return;
	}
	LastTriggerTime = Now;

	const AASMonsterCharacter* Boss = Cast<AASMonsterCharacter>(GetOwner());
	UASAbilitySystemComponent* AbilitySystem = Boss ? Cast<UASAbilitySystemComponent>(Boss->GetAbilitySystemComponent()) : nullptr;
	const bool bIsAttacking = AbilitySystem && AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Attacking);
	const bool bHasSuperArmor = Settings->bApplyDuringSuperArmor && AbilitySystem
		&& AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_SuperArmor);
	const bool bAttackingOrSuperArmor = bIsAttacking || bHasSuperArmor;

	const float HitStopDuration = Settings->ResolveHitStopDuration(bAttackingOrSuperArmor);
	const bool bHitStopStarted = HitStopDuration > 0.0f
		&& Now - LastHitStopTime >= FMath::Max(0.0f, Settings->HitStopMinInterval)
		&& StartOrExtendHitStop(HitStopDuration, *Settings);
	if (bHitStopStarted)
	{
		LastHitStopTime = Now;
	}

	const float FlickerPlayRate = Settings->ResolveFlickerPlayRate(bAttackingOrSuperArmor);
	if (FlickerPlayRate > 0.0f && Now - LastFlickerTime >= FMath::Max(0.0f, Settings->FlickerMinInterval))
	{
		PlayFlicker(FlickerPlayRate, *Settings);
		LastFlickerTime = Now;
	}

	const float FlashIntensity = Settings->ResolveFlashIntensity(bAttackingOrSuperArmor);
	if (FlashIntensity > 0.0f && bHitStopStarted)
	{
		if (AASMonsterCharacter* MutableBoss = Cast<AASMonsterCharacter>(GetOwner()))
		{
			if (UASMonsterHitPresentationComponent* HitPresentation = MutableBoss->FindComponentByClass<UASMonsterHitPresentationComponent>())
			{
				HitPresentation->PlayDamageFlash(Settings->HitStopFlashDuration, FlashIntensity);
			}
		}
	}
}

bool UASBossHitFeelComponent::StartOrExtendHitStop(const float Duration, const UASBossHitFeelSettings& Settings)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!IsValid(Owner) || !World)
	{
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	if (!bHitStopActive)
	{
		OriginalTimeDilation = Owner->CustomTimeDilation;
		AppliedTimeDilation = Settings.HitStopTimeDilation;
		Owner->CustomTimeDilation = AppliedTimeDilation;
		HitStopStartTime = Now;
		bHitStopActive = true;
	}

	HitStopEndTime = FMath::Min(FMath::Max(HitStopEndTime, Now + Duration),
		HitStopStartTime + FMath::Max(0.0f, Settings.HitStopMaxDuration));
	const float RemainingDuration = static_cast<float>(FMath::Max(0.0, HitStopEndTime - Now));

	World->GetTimerManager().ClearTimer(HitStopTimerHandle);
	// World timers use world time and are not slowed by the boss actor's CustomTimeDilation.
	World->GetTimerManager().SetTimer(HitStopTimerHandle, this, &UASBossHitFeelComponent::RestoreHitStop, RemainingDuration, false);
	return true;
}

void UASBossHitFeelComponent::RestoreHitStop()
{
	AActor* Owner = GetOwner();
	if (bHitStopActive && IsValid(Owner) && Owner->CustomTimeDilation == AppliedTimeDilation)
	{
		Owner->CustomTimeDilation = OriginalTimeDilation;
	}
	bHitStopActive = false;
	HitStopEndTime = 0.0;
}

bool UASBossHitFeelComponent::PlayFlicker(const float PlayRate, const UASBossHitFeelSettings& Settings)
{
	AASMonsterCharacter* Boss = Cast<AASMonsterCharacter>(GetOwner());
	USkeletalMeshComponent* BodyMesh = Boss ? Boss->GetMesh() : nullptr;
	UAnimInstance* AnimInstance = BodyMesh ? BodyMesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}

	const int32 EntryIndex = UASBossHitFeelSettings::PickFlickerEntry(Settings.FlickerEntries, FMath::FRand());
	if (!Settings.FlickerEntries.IsValidIndex(EntryIndex))
	{
		return false;
	}

	const TSoftObjectPtr<UAnimMontage>& SoftMontage = Settings.FlickerEntries[EntryIndex].Montage;
	UAnimMontage* Montage = SoftMontage.Get();
	if (!Montage)
	{
		if (!PendingFlickerLoad.IsValid() && !SoftMontage.IsNull())
		{
			PendingFlickerLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				SoftMontage.ToSoftObjectPath(), FStreamableDelegate::CreateUObject(this, &UASBossHitFeelComponent::HandleFlickerLoadComplete));
		}
		return false;
	}

	int32 CopyIndex = SourceMontages.IndexOfByKey(Montage);
	if (CopyIndex == INDEX_NONE)
	{
		CopyIndex = SourceMontages.Add(Montage);
		RuntimeMontageCopies.Add(nullptr);
	}

	TObjectPtr<UAnimMontage>& RuntimeCopy = RuntimeMontageCopies[CopyIndex];
	if (!IsValid(RuntimeCopy))
	{
		RuntimeCopy = DuplicateObject<UAnimMontage>(Montage, this);
	}
	UAnimMontage* RuntimeMontage = RuntimeCopy.Get();
	if (!IsValid(RuntimeMontage))
	{
		return false;
	}

	RuntimeMontage->BlendIn.SetBlendTime(FMath::Max(0.0f, Settings.FlickerBlendInTime));
	RuntimeMontage->BlendOut.SetBlendTime(FMath::Max(0.0f, Settings.FlickerBlendOutTime));
	const float EffectivePlayRate = FMath::Max(0.0f, PlayRate);
	if (EffectivePlayRate <= 0.0f)
	{
		return false;
	}

	if (AnimInstance->Montage_IsPlaying(RuntimeMontage))
	{
		AnimInstance->Montage_Stop(0.0f, RuntimeMontage);
	}
	if (AnimInstance->Montage_Play(RuntimeMontage, EffectivePlayRate) <= 0.0f)
	{
		return false;
	}
	ActiveAnimInstance = AnimInstance;
	ActiveMontages.AddUnique(RuntimeMontage);
	return true;
}

void UASBossHitFeelComponent::HandleFlickerLoadComplete()
{
	if (PendingFlickerLoad.IsValid())
	{
		LoadedFlickerHandles.Add(PendingFlickerLoad);
	}
	PendingFlickerLoad.Reset();
}

void UASBossHitFeelComponent::ShutdownHitFeel()
{
	if (bShutdown)
	{
		return;
	}
	bShutdown = true;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitStopTimerHandle);
	}
	RestoreHitStop();
	if (UAnimInstance* AnimInstance = ActiveAnimInstance.Get())
	{
		for (const TWeakObjectPtr<UAnimMontage>& Montage : ActiveMontages)
		{
			if (Montage.IsValid())
			{
				AnimInstance->Montage_Stop(0.0f, Montage.Get());
			}
		}
	}
	ActiveAnimInstance.Reset();
	ActiveMontages.Reset();
	if (PendingFlickerLoad.IsValid())
	{
		PendingFlickerLoad->CancelHandle();
		PendingFlickerLoad.Reset();
	}
	LoadedFlickerHandles.Reset();
}

void UASBossHitFeelComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ShutdownHitFeel();
	Super::EndPlay(EndPlayReason);
}
