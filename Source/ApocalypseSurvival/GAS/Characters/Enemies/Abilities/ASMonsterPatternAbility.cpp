#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "GameFramework/Character.h"
#include "GameplayEffectTypes.h"
#include "Skills/ASSkillEventNotify.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

UASMonsterPatternAbility::UASMonsterPatternAbility()
{
	bCanHitPlayers = true;
	bAimAtCursor = false;
	bFaceAimDirection = true;
	ImpactPreset = EASImpactPreset::Standard;
	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	SetAssetTags(AssetTagsToSet);
	ActivationOwnedTags.AddTag(ASGameplayTags::State_Monster_Attacking);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_Dead);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_HitReact);
}

void UASMonsterPatternAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!HasSkillAuthority() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	BeginPatternWindup();
	// 바닥/타깃 검사에서 취소했다면 종료된 Ability의 실행 타이머를 다시 예약하지 않는다.
	if (!IsActive()) return;
	if (WindupDuration <= 0.0f)
	{
		BeginPatternEffect();
		return;
	}

	ACharacter* Character = GetOwnerCharacter();
	if (!IsValid(Character) || !Character->GetWorld())
	{
		FinishPattern(true);
		return;
	}

	Character->GetWorldTimerManager().SetTimer(WindupTimerHandle, this,
		&UASMonsterPatternAbility::BeginPatternEffect, WindupDuration, false);
}

void UASMonsterPatternAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility, bool bWasCancelled)
{
	if (ACharacter* Character = GetOwnerCharacter())
	{
		Character->GetWorldTimerManager().ClearTimer(WindupTimerHandle);
	}
	EndPattern(bWasCancelled);
	CleanupPresentation();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASMonsterPatternAbility::BeginPatternWindup()
{
}

bool UASMonsterPatternAbility::IsInPatternWindup() const
{
	const ACharacter* Character = GetOwnerCharacter();
	return IsActive() && Character && Character->GetWorldTimerManager().IsTimerActive(WindupTimerHandle);
}

bool UASMonsterPatternAbility::ExecutePatternEffect()
{
	OnSkillEffect();
	return true;
}

void UASMonsterPatternAbility::EndPattern(bool bWasCancelled)
{
}

void UASMonsterPatternAbility::StartWindupPresentation()
{
}

void UASMonsterPatternAbility::StartActionPresentation()
{
}

void UASMonsterPatternAbility::StartRecoveryPresentation()
{
}

bool UASMonsterPatternAbility::PlayPresentationMontage(const FName StartSectionName)
{
	return PlayPresentationMontage(AnimMontage, MontagePlayRate, StartSectionName);
}

bool UASMonsterPatternAbility::PlayPresentationMontage(
	const FASMonsterPresentationMontage& PresentationMontage)
{
	return PlayPresentationMontage(PresentationMontage.Montage.Get(), PresentationMontage.PlayRate,
		PresentationMontage.StartSection);
}

bool UASMonsterPatternAbility::PlayPresentationMontage(UAnimMontage* Montage, const float PlayRate,
	const FName StartSectionName)
{
	if (!HasSkillAuthority() || !Montage)
	{
		return false;
	}

	if (!StartSectionName.IsNone() && Montage->GetSectionIndex(StartSectionName) == INDEX_NONE)
	{
		return false;
	}

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return false;
	}

	const float MontageDuration = ASC->PlayMontage(
		this, GetCurrentActivationInfo(), Montage, FMath::Max(0.01f, PlayRate), StartSectionName);
	if (MontageDuration <= 0.0f)
	{
		return false;
	}

	bPresentationMontageStarted = true;
	ActivePresentationMontage = Montage;
	return true;
}

bool UASMonsterPatternAbility::ResolvePresentationHitDelay(const UAnimMontage* Montage,
	const FName StartSection, const float PlayRate, float& OutDelay)
{
	OutDelay = 0.0f;
	if (!Montage)
	{
		return false;
	}

	float StartTime = 0.0f;
	if (!StartSection.IsNone())
	{
		const int32 SectionIndex = Montage->GetSectionIndex(StartSection);
		if (SectionIndex == INDEX_NONE)
		{
			return false;
		}
		float EndTime = 0.0f;
		Montage->GetSectionStartAndEndTime(SectionIndex, StartTime, EndTime);
	}

	float HitTime = MAX_flt;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const UASSkillEventNotify* Notify = Cast<UASSkillEventNotify>(Event.Notify);
		const float TriggerTime = Event.GetTriggerTime();
		if (Notify && Notify->GetEventTag().MatchesTagExact(ASGameplayTags::Event_Skill_Hit)
			&& TriggerTime + KINDA_SMALL_NUMBER >= StartTime)
		{
			HitTime = FMath::Min(HitTime, TriggerTime);
		}
	}

	if (HitTime == MAX_flt)
	{
		return false;
	}

	OutDelay = (HitTime - StartTime) / FMath::Max(0.01f, FMath::Abs(PlayRate * Montage->RateScale));
	return OutDelay > KINDA_SMALL_NUMBER;
}

bool UASMonsterPatternAbility::JumpPresentationMontageSection(const FName SectionName)
{
	UAnimMontage* Montage = ActivePresentationMontage.Get();
	if (!bPresentationMontageStarted || SectionName.IsNone() || !Montage
		|| Montage->GetSectionIndex(SectionName) == INDEX_NONE)
	{
		return false;
	}

	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !ASC->IsAnimatingAbility(this) || ASC->GetCurrentMontage() != Montage)
	{
		return false;
	}

	ASC->CurrentMontageJumpToSection(SectionName);
	return true;
}

void UASMonsterPatternAbility::StopPresentationMontage(const float OverrideBlendOutTime)
{
	if (!bPresentationMontageStarted)
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
		ASC && ASC->IsAnimatingAbility(this))
	{
		ASC->CurrentMontageStop(OverrideBlendOutTime);
	}

	bPresentationMontageStarted = false;
	ActivePresentationMontage.Reset();
}

void UASMonsterPatternAbility::ExecutePresentationCue(const FGameplayTag& CueTag,
	const FGameplayCueParameters& CueParameters, const TOptional<double> EndServerTime)
{
	if (!HasSkillAuthority() || !CueTag.IsValid())
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		FGameplayCueParameters ResolvedParameters = CueParameters;
		InitializePresentationCueParameters(ResolvedParameters);
		AASMonsterCharacter* Monster = EndServerTime.IsSet()
			? Cast<AASMonsterCharacter>(GetAvatarActorFromActorInfo()) : nullptr;
		if (Monster)
		{
			Monster->MulticastExecuteMonsterCueUntil(CueTag, ResolvedParameters, EndServerTime.GetValue());
		}
		else
		{
			ASC->ExecuteGameplayCue(CueTag, ResolvedParameters);
		}
		SendPresentationAudio(CueTag, EASMonsterAudioCueKind::Play, ResolvedParameters.Location,
			ResolvedParameters.RawMagnitude, ResolvedParameters.GameplayEffectLevel);
	}
}

void UASMonsterPatternAbility::AddPresentationCue(const FGameplayTag& CueTag,
	const FGameplayCueParameters& CueParameters)
{
	if (!HasSkillAuthority() || !CueTag.IsValid() || ActivePresentationCueTags.Contains(CueTag))
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		FGameplayCueParameters ResolvedParameters = CueParameters;
		InitializePresentationCueParameters(ResolvedParameters);
		ASC->AddGameplayCue(CueTag, ResolvedParameters);
		ActivePresentationCueTags.Add(CueTag);
		SendPresentationAudio(CueTag, EASMonsterAudioCueKind::LoopStart, ResolvedParameters.Location, 0.0f, 0);
	}
}

void UASMonsterPatternAbility::RemovePresentationCue(const FGameplayTag& CueTag)
{
	if (!CueTag.IsValid() || ActivePresentationCueTags.Remove(CueTag) == 0)
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->RemoveGameplayCue(CueTag);
	}
	SendPresentationAudio(CueTag, EASMonsterAudioCueKind::LoopStop, FVector::ZeroVector, 0.0f, 0);
}

void UASMonsterPatternAbility::PlayPresentationAudio(const FGameplayTag& AudioTag, const FVector& Location,
	const float Magnitude, const int32 Index)
{
	if (HasSkillAuthority())
	{
		SendPresentationAudio(AudioTag, EASMonsterAudioCueKind::Play, Location, Magnitude, Index);
	}
}

void UASMonsterPatternAbility::StartPresentationAudioLoop(const FGameplayTag& AudioTag)
{
	if (HasSkillAuthority() && AudioTag.IsValid() && !ActivePresentationAudioLoops.Contains(AudioTag))
	{
		ActivePresentationAudioLoops.Add(AudioTag);
		SendPresentationAudio(AudioTag, EASMonsterAudioCueKind::LoopStart, FVector::ZeroVector, 0.0f, 0);
	}
}

void UASMonsterPatternAbility::StopPresentationAudioLoop(const FGameplayTag& AudioTag)
{
	if (ActivePresentationAudioLoops.Remove(AudioTag) > 0)
	{
		SendPresentationAudio(AudioTag, EASMonsterAudioCueKind::LoopStop, FVector::ZeroVector, 0.0f, 0);
	}
}

void UASMonsterPatternAbility::SendPresentationAudio(const FGameplayTag& Tag, const EASMonsterAudioCueKind Kind,
	const FVector& Location, const float Magnitude, const int32 Index) const
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetAvatarActorFromActorInfo());
	if (!Monster || !Tag.IsValid() || !HasSkillAuthority())
	{
		return;
	}
	const FVector SoundLocation = Location.IsNearlyZero() ? Monster->GetActorLocation() : Location;
	Monster->SendMonsterAudioCue(Tag, Kind, SoundLocation, Magnitude, Index);
}

void UASMonsterPatternAbility::CleanupPresentation()
{
	StopPresentationMontage();

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		for (const FGameplayTag& CueTag : ActivePresentationCueTags)
		{
			ASC->RemoveGameplayCue(CueTag);
		}
	}
	for (const FGameplayTag& CueTag : ActivePresentationCueTags)
	{
		SendPresentationAudio(CueTag, EASMonsterAudioCueKind::LoopStop, FVector::ZeroVector, 0.0f, 0);
	}
	for (const FGameplayTag& AudioTag : ActivePresentationAudioLoops)
	{
		SendPresentationAudio(AudioTag, EASMonsterAudioCueKind::LoopStop, FVector::ZeroVector, 0.0f, 0);
	}

	ActivePresentationCueTags.Reset();
	ActivePresentationAudioLoops.Reset();
}

void UASMonsterPatternAbility::InitializePresentationCueParameters(
	FGameplayCueParameters& CueParameters) const
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!CueParameters.Instigator.IsValid())
	{
		CueParameters.Instigator = Avatar;
	}
	if (!CueParameters.EffectCauser.IsValid())
	{
		CueParameters.EffectCauser = Avatar;
	}
	if (!CueParameters.SourceObject.IsValid())
	{
		// Ability instances are not network-supported objects for replicated Gameplay Cues.
		CueParameters.SourceObject = Avatar;
	}
	CueParameters.AbilityLevel = GetAbilityLevel();
}

void UASMonsterPatternAbility::FinishPattern(bool bWasCancelled)
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bWasCancelled);
	}
}

void UASMonsterPatternAbility::BeginPatternEffect()
{
	if (IsActive() && ExecutePatternEffect())
	{
		FinishPattern(false);
	}
}
