#include "Skills/KangTaeo/ASSkillShockTime.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "Skills/ASSkillTags.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

UASSkillShockTime::UASSkillShockTime()
{
	//누르면 바로 제자리 킥 (조준 없음), 판정은 태오 중심 원
	bShowRangeIndicator = false;
	bAimAtCursor = false;
	bFaceAimDirection = false;
	TargetingType = EASSkillTargetingType::Self;
	Radius = 300.0f;
	ForwardOffset = 0.0f;
	Angle = 360.0f;

	//1타 1배, 2타 1배, 3타 1.2배
	StageDamageScales = { 1.0f, 1.0f, 1.2f };

	ComboWindowTag = ASGameplayTags::State_Taeo_ShockTime;
}

void UASSkillShockTime::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	//이번에 나갈 단계와 그 단계의 몽타주 (부모가 AnimMontage를 재생)
	CurrentStage = GetPendingStage();
	bCommittedThisActivation = false;

	UAnimMontage* StageMontage = StageMontages.IsValidIndex(CurrentStage) ? StageMontages[CurrentStage].Get() : nullptr;
	AnimMontage = StageMontage ? StageMontage : GetClass()->GetDefaultObject<UASSkillShockTime>()->AnimMontage.Get();

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void UASSkillShockTime::CommitExecute(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	//이번 단계 사용 확정 → 대기 해제 (쿨타임·비용은 Super에서 단계에 맞게 적용)
	CloseComboWindow();
	bCommittedThisActivation = true;

	Super::CommitExecute(Handle, ActorInfo, ActivationInfo);
}

void UASSkillShockTime::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility,
	bool bWasCancelled)
{
	const bool bOpenNext = bCommittedThisActivation && !IsLastStage(CurrentStage);
	bCommittedThisActivation = false;

	//엔진 EndAbility가 이 어빌리티의 타이머를 전부 지우므로, 대기 타이머는 그 뒤에 시작
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);

	//킥이 끝난 시점부터 다음 입력 대기
	if (bOpenNext)
	{
		NextStage = CurrentStage + 1;
		OpenComboWindow();
	}
}

void UASSkillShockTime::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	CloseComboWindow();

	Super::OnRemoveAbility(ActorInfo, Spec);
}

void UASSkillShockTime::ApplyCooldown(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	//중간 단계는 쿨타임 없음 (다시 누를 수 있어야 함)
	if (!bForceCooldown && !IsLastStage(CurrentStage))
	{
		return;
	}

	Super::ApplyCooldown(Handle, ActorInfo, ActivationInfo);
}

bool UASSkillShockTime::CheckCost(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	//1타에만 소모하는 설정이면 2·3타는 비용 없음 (발동 전이라 아직 CurrentStage가 아님 → 지금 누르면 나갈 단계로 판단)
	if (!bChargeCostEveryKick && GetPendingStage() > 0)
	{
		return true;
	}

	return Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags);
}

void UASSkillShockTime::ApplyCost(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	if (!bChargeCostEveryKick && CurrentStage > 0)
	{
		return;
	}

	Super::ApplyCost(Handle, ActorInfo, ActivationInfo);
}

float UASSkillShockTime::CalculateDamage_Implementation() const
{
	const float Scale = StageDamageScales.IsValidIndex(CurrentStage) ? StageDamageScales[CurrentStage] : 1.0f;
	return Super::CalculateDamage_Implementation() * Scale;
}

USoundBase* UASSkillShockTime::GetHitSound() const
{
	if (StageHitSounds.IsValidIndex(CurrentStage) && StageHitSounds[CurrentStage])
	{
		return StageHitSounds[CurrentStage];
	}
	return Super::GetHitSound();
}

void UASSkillShockTime::AddTooltipArguments(FFormatNamedArguments& Args, const FASSkillStatsRow& Stats, const float TotalDamage) const
{
	Super::AddTooltipArguments(Args, Stats, TotalDamage);

	//단계별 피해 = 피해 × 단계 배율
	for (int32 Index = 0; Index < StageDamageScales.Num(); ++Index)
	{
		Args.Add(FString::Printf(TEXT("Stage%dDamage"), Index + 1), FormatTooltipNumber(TotalDamage * StageDamageScales[Index]));
	}
	Args.Add(TEXT("RecastWindow"), FormatTooltipNumber(RecastWindow));
}

int32 UASSkillShockTime::GetStageCount() const
{
	return FMath::Max(1, FMath::Max(StageDamageScales.Num(), StageMontages.Num()));
}

bool UASSkillShockTime::IsLastStage(const int32 Stage) const
{
	return Stage >= GetStageCount() - 1;
}

int32 UASSkillShockTime::GetPendingStage() const
{
	const UWorld* World = GetWorld();
	if (!bComboOpen || !World || World->GetTimeSeconds() >= ComboExpireTime)
	{
		return 0;
	}
	return FMath::Clamp(NextStage, 0, GetStageCount() - 1);
}

void UASSkillShockTime::OpenComboWindow()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bComboOpen = true;
	ComboExpireTime = World->GetTimeSeconds() + RecastWindow;
	World->GetTimerManager().SetTimer(ComboWindowTimer,
		FTimerDelegate::CreateUObject(this, &UASSkillShockTime::OnComboWindowExpired), RecastWindow, false);
	SetComboWindowTag(true);
}

void UASSkillShockTime::CloseComboWindow()
{
	bComboOpen = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ComboWindowTimer);
	}
	SetComboWindowTag(false);
}

void UASSkillShockTime::OnComboWindowExpired()
{
	CloseComboWindow();
	NextStage = 0;

	//다시 누르지 않고 끝남 → 이때부터 쿨타임 (서버에서 걸면 클라이언트로 복제)
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	if (ActorInfo && ActorInfo->IsNetAuthority())
	{
		TGuardValue<bool> ForceGuard(bForceCooldown, true);
		ApplyCooldown(CurrentSpecHandle, ActorInfo, CurrentActivationInfo);
	}
}

void UASSkillShockTime::SetComboWindowTag(const bool bEnable)
{
	if (bComboWindowTagAdded == bEnable || !ComboWindowTag.IsValid())
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (bEnable)
		{
			ASC->AddLooseGameplayTag(ComboWindowTag);
		}
		else
		{
			ASC->RemoveLooseGameplayTag(ComboWindowTag);
		}
		bComboWindowTagAdded = bEnable;
	}
}
