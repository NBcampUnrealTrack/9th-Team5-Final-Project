#include "Core/UI/ViewModels/ASSkillBarViewModel.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Core/Input/ASInputTags.h"
#include "Core/UI/ViewModels/ASSkillSlotViewModel.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Skills/ASSkillAbility.h"
#include "GAS/Abilities/ASGameplayAbility_Dodge.h"
#include "GAS/ASAbilityTags.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "GameFramework/PlayerController.h"
#include "Core/Framework/ASPlayerController.h"
#include "TimerManager.h"

namespace ASSkillBarViewModelPrivate
{
	constexpr float CooldownUpdateInterval = 0.05f;
	constexpr float RebindInterval = 0.5f;

	//ASC 입력 처리와 같은 기준 (스펙에 붙인 태그 또는 어빌리티 에셋 태그)
	bool DoesSpecMatchInputTag(const FGameplayAbilitySpec& Spec, const FGameplayTag& InputTag)
	{
		if (Spec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
		{
			return true;
		}

		return Spec.Ability != nullptr && Spec.Ability->GetAssetTags().HasTagExact(InputTag);
	}
	
	//관전 중인 다른 플레이어용. 스펙은 본인에게만 복제되므로 캐릭터 데이터의 어빌리티 세트에서 입력 태그로 찾는다
	const UGameplayAbility* FindAbilityFromData(const UAbilitySystemComponent* ASC, const FGameplayTag& InputTag)
	{
		//ASC는 PlayerState가 가지고 있다
		const AASPlayerState* PlayerState = ASC ? Cast<AASPlayerState>(ASC->GetOwner()) : nullptr;
		if (!PlayerState)
		{
			return nullptr;
		}

		//내 PlayerState면 스펙이 곧 복제되므로 데이터로 대신하지 않는다
		const APlayerController* OwnerController = PlayerState->GetPlayerController();
		if (OwnerController && OwnerController->IsLocalController())
		{
			return nullptr;
		}

		//스킬(QWER)은 캐릭터 전용 세트, 회피는 캐릭터 BP의 기본 세트에 있다
		const UASCharacterDefinition* Definition = PlayerState->GetCharacterDefinition();
		const AASPlayerCharacter* Character = PlayerState->GetPawn<AASPlayerCharacter>();
		const UASAbilitySet* AbilitySets[] = {
			Definition ? Definition->CharacterAbilitySet.Get() : nullptr,
			Character ? Character->GetDefaultAbilitySet() : nullptr };

		for (const UASAbilitySet* AbilitySet : AbilitySets)
		{
			if (!AbilitySet) continue;
			for (const FASAbilitySet_GameplayAbility& Entry : AbilitySet->GetGrantedAbilities())
			{
				if (Entry.Ability && Entry.InputTag.MatchesTagExact(InputTag))
				{
					return Entry.Ability.GetDefaultObject();
				}
			}
		}
		return nullptr;
	}
}

void UASSkillBarViewModel::InitializeSlots()
{
	if (QSlot && WSlot && ESlot && RSlot && ShiftSlot)
	{
		return;
	}

	UASSkillSlotViewModel* NewQSlot = NewObject<UASSkillSlotViewModel>(this);
	UASSkillSlotViewModel* NewWSlot = NewObject<UASSkillSlotViewModel>(this);
	UASSkillSlotViewModel* NewESlot = NewObject<UASSkillSlotViewModel>(this);
	UASSkillSlotViewModel* NewRSlot = NewObject<UASSkillSlotViewModel>(this);
	UASSkillSlotViewModel* NewShiftSlot = NewObject<UASSkillSlotViewModel>(this);

	NewQSlot->InitializeSlot(FText::FromString(TEXT("Q")));
	NewWSlot->InitializeSlot(FText::FromString(TEXT("W")));
	NewESlot->InitializeSlot(FText::FromString(TEXT("E")));
	NewRSlot->InitializeSlot(FText::FromString(TEXT("R")));
	NewShiftSlot->InitializeSlot(FText::FromString(TEXT("Shift")));

	UE_MVVM_SET_PROPERTY_VALUE(QSlot, NewQSlot);
	UE_MVVM_SET_PROPERTY_VALUE(WSlot, NewWSlot);
	UE_MVVM_SET_PROPERTY_VALUE(ESlot, NewESlot);
	UE_MVVM_SET_PROPERTY_VALUE(RSlot, NewRSlot);
	UE_MVVM_SET_PROPERTY_VALUE(ShiftSlot, NewShiftSlot);
}

void UASSkillBarViewModel::Initialize(UAbilitySystemComponent* InAbilitySystemComponent)
{
	//리스폰이나 폰 교체로 다시 불려도 안전하도록 이전 구독부터 정리
	Deinitialize();
	InitializeSlots();

	if (!IsValid(InAbilitySystemComponent))
	{
		return;
	}

	AbilitySystemComponent = InAbilitySystemComponent;
	CachedWorld = InAbilitySystemComponent->GetWorld();

	SlotBindings.SetNum(5);
	SlotBindings[0].InputTag = ASGameplayTags::InputTag_Skill_Q;
	SlotBindings[1].InputTag = ASGameplayTags::InputTag_Skill_W;
	SlotBindings[2].InputTag = ASGameplayTags::InputTag_Skill_E;
	SlotBindings[3].InputTag = ASGameplayTags::InputTag_Skill_R;
	SlotBindings[4].InputTag = ASGameplayTags::InputTag_Dodge;

	RefreshSkillSlots();
	RefreshAvailability();
	if (UWorld* World = CachedWorld.Get())
	{
		World->GetTimerManager().SetTimer(AvailabilityTimerHandle, this, &ThisClass::RefreshAvailability, 0.1f, true);
	}
}

void UASSkillBarViewModel::InitializeFromActor(AActor* InAbilitySystemOwner)
{
	Initialize(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InAbilitySystemOwner));
}

void UASSkillBarViewModel::Deinitialize()
{
	StopCooldownTimer();

	if (UWorld* World = CachedWorld.Get())
	{
		World->GetTimerManager().ClearTimer(RebindTimerHandle);
		World->GetTimerManager().ClearTimer(AvailabilityTimerHandle);
	}

	for (int32 SlotIndex = 0; SlotIndex < SlotBindings.Num(); ++SlotIndex)
	{
		UnbindSlot(SlotIndex);
	}

	SlotBindings.Reset();
	AbilitySystemComponent.Reset();
	CachedWorld.Reset();
}

void UASSkillBarViewModel::BeginDestroy()
{
	Deinitialize();
	Super::BeginDestroy();
}

void UASSkillBarViewModel::RefreshAvailability()
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	const AASGameState* State = CachedWorld.IsValid() ? CachedWorld->GetGameState<AASGameState>() : nullptr;
	const bool bBlocked = !ASC || (State && State->IsGameEnded())
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Staggered)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_WebBound)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_ItemUseLocked)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_HitLocked);
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UASSkillSlotViewModel* Slot = GetSlotByIndex(Index);
		if (!Slot) continue;
		bool bEnabled = false;
		if (!bBlocked && SlotBindings.IsValidIndex(Index))
		{
			if (SlotBindings[Index].bFromData)
			{
				//관전 대상: 스펙이 없어 발동 가능 여부를 모르므로 쿨타임이 아니면 활성으로 표시
				bEnabled = SlotBindings[Index].bBound && !SlotBindings[Index].bOnCooldown;
			}
			else
			{
				for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
				{
					if (!Spec.Ability || !ASSkillBarViewModelPrivate::DoesSpecMatchInputTag(Spec, SlotBindings[Index].InputTag)) continue;
					const UGameplayAbility* Ability = Spec.GetPrimaryInstance() ? Spec.GetPrimaryInstance() : Spec.Ability.Get();
					// Active abilities receive repeated input through AbilitySpecInputPressed.
					bEnabled = Spec.IsActive() || Ability->CanActivateAbility(Spec.Handle, ASC->AbilityActorInfo.Get());
					break;
				}
			}
		}
		Slot->SetEnabled(bEnabled);
	}
}

void UASSkillBarViewModel::RefreshSkillSlots()
{
	if (!AbilitySystemComponent.IsValid())
	{
		return;
	}

	bool bAllBound = true;
	for (int32 SlotIndex = 0; SlotIndex < SlotBindings.Num(); ++SlotIndex)
	{
		if (!SlotBindings[SlotIndex].bBound)
		{
			BindSlot(SlotIndex);
		}

		bAllBound &= SlotBindings[SlotIndex].bBound;
	}

	UWorld* World = CachedWorld.Get();
	if (!World)
	{
		return;
	}

	//어빌리티는 서버에서 부여된 뒤 복제되므로 HUD가 먼저 뜨면 스펙이 아직 없을 수 있음
	//빈 슬롯이 있는 동안만 주기적으로 다시 찾음
	FTimerManager& TimerManager = World->GetTimerManager();
	if (bAllBound)
	{
		TimerManager.ClearTimer(RebindTimerHandle);
	}
	else if (!TimerManager.IsTimerActive(RebindTimerHandle))
	{
		TimerManager.SetTimer(RebindTimerHandle,
			FTimerDelegate::CreateUObject(this, &ThisClass::RefreshSkillSlots),
			ASSkillBarViewModelPrivate::RebindInterval, true);
	}
}

UASSkillSlotViewModel* UASSkillBarViewModel::GetSlotByIndex(int32 SlotIndex) const
{
	switch (SlotIndex)
	{
	case 0: return QSlot;
	case 1: return WSlot;
	case 2: return ESlot;
	case 3: return RSlot;
	case 4: return ShiftSlot;
	default: return nullptr;
	}
}

void UASSkillBarViewModel::BindSlot(int32 SlotIndex)
{
	UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	UASSkillSlotViewModel* SlotViewModel = GetSlotByIndex(SlotIndex);
	if (!ASC || !SlotViewModel || !SlotBindings.IsValidIndex(SlotIndex))
	{
		return;
	}

	FASSkillSlotBinding& Binding = SlotBindings[SlotIndex];

	const FGameplayAbilitySpec* FoundSpec = nullptr;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (ASSkillBarViewModelPrivate::DoesSpecMatchInputTag(Spec, Binding.InputTag))
		{
			FoundSpec = &Spec;
			break;
		}
	}

	//내 스킬은 스펙에서, 관전 중인 다른 플레이어 스킬은 캐릭터 데이터에서 찾는다 (스펙은 본인에게만 복제됨)
	const UGameplayAbility* Ability = FoundSpec ? FoundSpec->Ability.Get() : nullptr;
	Binding.bFromData = false;
	if (!Ability)
	{
		Ability = ASSkillBarViewModelPrivate::FindAbilityFromData(ASC, Binding.InputTag);
		Binding.bFromData = Ability != nullptr;
	}
	if (!Ability)
	{
		return;
	}

	Binding.bBound = true;

	//스킬은 스킬 아이콘, 회피는 회피 아이콘을 표시. 그 외 어빌리티는 아이콘 없이 표시
	UTexture2D* Icon = nullptr;
	const UASSkillAbility* SkillAbility = Cast<UASSkillAbility>(Ability);
	if (SkillAbility)
	{
		Icon = SkillAbility->GetSkillIcon();
	}
	else if (const UASGameplayAbility_Dodge* DodgeAbility = Cast<UASGameplayAbility_Dodge>(Ability))
	{
		Icon = DodgeAbility->GetDodgeIcon();
	}
	SlotViewModel->SetSkillIcon(Icon);
	//툴팁은 스킬만 (회피 등은 nullptr)
	SlotViewModel->SetTooltipSource(SkillAbility, ASC);
	SlotViewModel->SetHasSkill(true);

	if (const FGameplayTagContainer* CooldownTags = Ability->GetCooldownTags())
	{
		Binding.CooldownTags = *CooldownTags;
	}

	for (const FGameplayTag& CooldownTag : Binding.CooldownTags)
	{
		const FDelegateHandle Handle = ASC->RegisterGameplayTagEvent(CooldownTag, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleCooldownTagChanged, SlotIndex);
		Binding.CooldownTagHandles.Emplace(CooldownTag, Handle);
	}

	//리스폰 등으로 연결 시점에 이미 쿨타임 중일 수 있음
	if (!Binding.CooldownTags.IsEmpty() && ASC->HasAnyMatchingGameplayTags(Binding.CooldownTags))
	{
		Binding.bOnCooldown = true;
		SlotViewModel->SetOnCooldown(true);
		StartCooldownTimer();
		UpdateCooldowns();
	}
}

void UASSkillBarViewModel::UnbindSlot(int32 SlotIndex)
{
	if (!SlotBindings.IsValidIndex(SlotIndex))
	{
		return;
	}

	FASSkillSlotBinding& Binding = SlotBindings[SlotIndex];

	if (UAbilitySystemComponent* ASC = AbilitySystemComponent.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& TagHandle : Binding.CooldownTagHandles)
		{
			ASC->UnregisterGameplayTagEvent(TagHandle.Value, TagHandle.Key, EGameplayTagEventType::NewOrRemoved);
		}
	}

	Binding.CooldownTagHandles.Reset();
	Binding.CooldownTags.Reset();
	Binding.bBound = false;
	Binding.bOnCooldown = false;

	if (UASSkillSlotViewModel* SlotViewModel = GetSlotByIndex(SlotIndex))
	{
		SlotViewModel->SetSkillIcon(nullptr);
		SlotViewModel->SetTooltipSource(nullptr, nullptr);
		SlotViewModel->SetHasSkill(false);
		SlotViewModel->SetOnCooldown(false);
		SlotViewModel->SetCooldownPercent(0.0f);
		SlotViewModel->SetEnabled(false);
	}
}

void UASSkillBarViewModel::HandleCooldownTagChanged(const FGameplayTag CooldownTag, int32 NewCount, int32 SlotIndex)
{
	UASSkillSlotViewModel* SlotViewModel = GetSlotByIndex(SlotIndex);
	if (!SlotViewModel || !SlotBindings.IsValidIndex(SlotIndex))
	{
		return;
	}

	FASSkillSlotBinding& Binding = SlotBindings[SlotIndex];

	//쿨타임 태그가 여러 개일 수 있어서 하나라도 남아 있으면 쿨타임 중
	const UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	const bool bNowOnCooldown = ASC && ASC->HasAnyMatchingGameplayTags(Binding.CooldownTags);

	Binding.bOnCooldown = bNowOnCooldown;
	SlotViewModel->SetOnCooldown(bNowOnCooldown);

	if (bNowOnCooldown)
	{
		StartCooldownTimer();
		UpdateCooldowns();
	}
	else
	{
		SlotViewModel->SetCooldownPercent(0.0f);
	}
}

void UASSkillBarViewModel::UpdateCooldowns()
{
	bool bAnyOnCooldown = false;

	for (int32 SlotIndex = 0; SlotIndex < SlotBindings.Num(); ++SlotIndex)
	{
		const FASSkillSlotBinding& Binding = SlotBindings[SlotIndex];
		if (!Binding.bOnCooldown)
		{
			continue;
		}

		if (UASSkillSlotViewModel* SlotViewModel = GetSlotByIndex(SlotIndex))
		{
			float Percent = GetCooldownRemainingPercent(Binding.CooldownTags);
			if (Binding.bFromData)
			{
				//관전 대상은 쿨타임 GE 가 복제되지 않으므로 서버가 관전자에게만 보낸 시각으로 계산
				const AASPlayerController* LocalController = CachedWorld.IsValid()
					? CachedWorld->GetFirstPlayerController<AASPlayerController>() : nullptr;
				Percent = LocalController ? LocalController->GetSpectateCooldownPercent(Binding.CooldownTags) : 0.0f;
			}
			SlotViewModel->SetCooldownPercent(Percent);
		}

		bAnyOnCooldown = true;
	}

	//쿨타임 중인 슬롯이 없으면 타이머를 멈춰서 평소에는 연산하지 않음
	if (!bAnyOnCooldown)
	{
		StopCooldownTimer();
	}
}

float UASSkillBarViewModel::GetCooldownRemainingPercent(const FGameplayTagContainer& CooldownTags) const
{
	const UAbilitySystemComponent* ASC = AbilitySystemComponent.Get();
	if (!ASC || CooldownTags.IsEmpty())
	{
		return 0.0f;
	}

	//쿨타임 GE가 부여하는 태그로 GE를 찾아 가장 오래 남은 것을 기준으로 함
	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(CooldownTags);

	float LongestRemaining = 0.0f;
	float LongestDuration = 0.0f;
	for (const TPair<float, float>& RemainingAndDuration : ASC->GetActiveEffectsTimeRemainingAndDuration(Query))
	{
		if (RemainingAndDuration.Key > LongestRemaining)
		{
			LongestRemaining = RemainingAndDuration.Key;
			LongestDuration = RemainingAndDuration.Value;
		}
	}

	return LongestDuration > 0.0f ? FMath::Clamp(LongestRemaining / LongestDuration, 0.0f, 1.0f) : 0.0f;
}

void UASSkillBarViewModel::StartCooldownTimer()
{
	UWorld* World = CachedWorld.Get();
	if (!World)
	{
		return;
	}

	FTimerManager& TimerManager = World->GetTimerManager();
	if (!TimerManager.IsTimerActive(CooldownTimerHandle))
	{
		TimerManager.SetTimer(CooldownTimerHandle,
			FTimerDelegate::CreateUObject(this, &ThisClass::UpdateCooldowns),
			ASSkillBarViewModelPrivate::CooldownUpdateInterval, true);
	}
}

void UASSkillBarViewModel::StopCooldownTimer()
{
	if (UWorld* World = CachedWorld.Get())
	{
		World->GetTimerManager().ClearTimer(CooldownTimerHandle);
	}
}
