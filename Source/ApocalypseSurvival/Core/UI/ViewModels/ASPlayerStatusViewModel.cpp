#include "Core/UI/ViewModels/ASPlayerStatusViewModel.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Characters/Player/ASOverheadHealthBarComponent.h"
#include "Characters/Player/ASOverheadHealthBarSettings.h"
#include "Characters/Player/Components/ASProgressionComponent.h"
#include "Core/Framework/ASPlayerState.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace ASPlayerStatusViewModelPrivate
{
	FText MakeResourceText(float CurrentValue, float MaxValue, int32 MaximumFractionalDigits = 0)
	{
		FNumberFormattingOptions Format;
		Format.SetMaximumFractionalDigits(MaximumFractionalDigits);
		return FText::Format(
			NSLOCTEXT("PlayerStatusViewModel", "ResourceText", "{0} / {1}"),
			FText::AsNumber(CurrentValue, &Format),
			FText::AsNumber(MaxValue, &Format));
	}
}

void UASPlayerStatusViewModel::Initialize(UAbilitySystemComponent* InAbilitySystemComponent)
{
	Deinitialize();

	if (!IsValid(InAbilitySystemComponent))
	{
		return;
	}

	AbilitySystemComponent = InAbilitySystemComponent;
	HealthChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
		.AddUObject(this, &ThisClass::HandleHealthChanged);
	MaxHealthChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute())
		.AddUObject(this, &ThisClass::HandleMaxHealthChanged);
	ManaChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetManaAttribute())
		.AddUObject(this, &ThisClass::HandleManaChanged);
	MaxManaChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxManaAttribute())
		.AddUObject(this, &ThisClass::HandleMaxManaChanged);
	StaminaChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetStaminaAttribute())
		.AddUObject(this, &ThisClass::HandleStaminaChanged);
	MaxStaminaChangedHandle = InAbilitySystemComponent
		->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxStaminaAttribute())
		.AddUObject(this, &ThisClass::HandleMaxStaminaChanged);

	if (const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>())
	{
		for (const FASOverheadHealthStatusColor& Row : Settings->StatusColors)
		{
			if (Row.StatusTag.IsValid() && !StatusTagHandles.Contains(Row.StatusTag))
			{
				StatusTagHandles.Add(Row.StatusTag, InAbilitySystemComponent
					->RegisterGameplayTagEvent(Row.StatusTag, EGameplayTagEventType::NewOrRemoved)
					.AddUObject(this, &ThisClass::HandleStatusTagChanged));
			}
		}
	}

	// 델리게이트는 값이 바뀔 때만 실행되므로, 구독 직후 현재값을 별도로 반영한다.
	RefreshHealthColor();
	RefreshHealth();
	RefreshMana();
	RefreshStamina();
}

void UASPlayerStatusViewModel::InitializeFromActor(AActor* InAbilitySystemOwner)
{
	Initialize(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InAbilitySystemOwner));
	
	// 레벨, 경험치는 PlayerState의 성장 컴포넌트에 있다. 폰으로 들어오면 폰의 PlayerState를 찾는다
	const AASPlayerState* PlayerState = Cast<AASPlayerState>(InAbilitySystemOwner);
	if (!PlayerState)
	{
		if (const APawn* Pawn = Cast<APawn>(InAbilitySystemOwner))
		{
			PlayerState = Pawn->GetPlayerState<AASPlayerState>();
		}
	}
	
	BindProgression(PlayerState ? PlayerState->GetProgressionComponent() : nullptr);
	PortraitPlayerState = const_cast<AASPlayerState*>(PlayerState);
	if (AASPlayerState* State = PortraitPlayerState.Get())
	{
		CharacterDefinitionChangedHandle = State->OnCharacterDefinitionChanged.AddUObject(this, &ThisClass::RefreshPortrait);
	}
	RefreshPortrait();
}

void UASPlayerStatusViewModel::RefreshPortrait()
{
	if (PortraitLoadHandle) PortraitLoadHandle->CancelHandle();
	PortraitLoadHandle.Reset();
	SetPortraitTexture(nullptr);
	const AASPlayerState* State = PortraitPlayerState.Get();
	const UASCharacterDefinition* Definition = State ? State->GetCharacterDefinition() : nullptr;
	if (!Definition || Definition->Icon.IsNull()) return;
	if (UTexture2D* Texture = Definition->Icon.Get())
	{
		SetPortraitTexture(Texture);
		return;
	}
	const TSoftObjectPtr<UTexture2D> Icon = Definition->Icon;
	PortraitLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Icon.ToSoftObjectPath(),
		FStreamableDelegate::CreateWeakLambda(this, [this, Icon]()
		{
			const AASPlayerState* CurrentState = PortraitPlayerState.Get();
			const UASCharacterDefinition* Current = CurrentState ? CurrentState->GetCharacterDefinition() : nullptr;
			if (Current && Current->Icon == Icon) SetPortraitTexture(Icon.Get());
		}));
}

void UASPlayerStatusViewModel::BeginDestroy()
{
	Deinitialize();
	Super::BeginDestroy();
}

void UASPlayerStatusViewModel::Deinitialize()
{
	StopDamageTrail();
	bHealthTrailInitialized = false;
	LastHealthValue = 0.0f;
	if (AASPlayerState* State = PortraitPlayerState.Get())
	{
		State->OnCharacterDefinitionChanged.Remove(CharacterDefinitionChangedHandle);
	}
	CharacterDefinitionChangedHandle.Reset();
	PortraitPlayerState.Reset();
	if (PortraitLoadHandle) PortraitLoadHandle->CancelHandle();
	PortraitLoadHandle.Reset();
	SetPortraitTexture(nullptr);
	if (ProgressionComponent.IsValid())
	{
		ProgressionComponent->OnLevelChanged.RemoveDynamic(this, &ThisClass::HandleLevelChanged);
		ProgressionComponent->OnExpChanged.RemoveDynamic(this, &ThisClass::HandleExpChanged);
	}
	ProgressionComponent.Reset();
	
	if (AbilitySystemComponent.IsValid())
	{
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
			.Remove(HealthChangedHandle);
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute())
			.Remove(MaxHealthChangedHandle);
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetManaAttribute())
			.Remove(ManaChangedHandle);
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxManaAttribute())
			.Remove(MaxManaChangedHandle);
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetStaminaAttribute())
			.Remove(StaminaChangedHandle);
		AbilitySystemComponent
			->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxStaminaAttribute())
			.Remove(MaxStaminaChangedHandle);
	}

	if (AbilitySystemComponent.IsValid())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : StatusTagHandles)
		{
			AbilitySystemComponent->RegisterGameplayTagEvent(Pair.Key, EGameplayTagEventType::NewOrRemoved).Remove(Pair.Value);
		}
	}
	StatusTagHandles.Reset();
	UE_MVVM_SET_PROPERTY_VALUE(HealthFillColor, FLinearColor::White);

	AbilitySystemComponent.Reset();
	HealthChangedHandle.Reset();
	MaxHealthChangedHandle.Reset();
	ManaChangedHandle.Reset();
	MaxManaChangedHandle.Reset();
	StaminaChangedHandle.Reset();
	MaxStaminaChangedHandle.Reset();
}

void UASPlayerStatusViewModel::SetHealth(float InCurrentHealth, float InMaxHealth)
{
	const float SafeMaxHealth = FMath::Max(InMaxHealth, 0.0f);
	const float SafeCurrentHealth = FMath::Clamp(InCurrentHealth, 0.0f, SafeMaxHealth);
	const float NewPercent = SafeMaxHealth > 0.0f ? SafeCurrentHealth / SafeMaxHealth : 0.0f;

	// 체력 값이 실제로 줄었을 때만 잔상을 낸다. 최대 체력이 늘어서 비율만 줄어든 경우는 제외.
	const bool bTookDamage = bHealthTrailInitialized && SafeCurrentHealth < LastHealthValue && NewPercent < HealthPercent;
	LastHealthValue = SafeCurrentHealth;

	UE_MVVM_SET_PROPERTY_VALUE(HealthPercent, NewPercent);
	UE_MVVM_SET_PROPERTY_VALUE(HealthText, ASPlayerStatusViewModelPrivate::MakeResourceText(SafeCurrentHealth, SafeMaxHealth, 0));

	if (bTookDamage)
	{
		StartDamageTrail();
	}
	else if (!bHealthTrailInitialized || NewPercent >= DamageTrailPercent)
	{
		// 처음 표시하거나 잔상보다 위로 회복하면 잔상을 바로 맞춘다.
		StopDamageTrail();
		UE_MVVM_SET_PROPERTY_VALUE(DamageTrailPercent, NewPercent);
	}
	bHealthTrailInitialized = true;
}

void UASPlayerStatusViewModel::SetMana(float InCurrentMana, float InMaxMana)
{
	const float SafeMaxMana = FMath::Max(InMaxMana, 0.0f);
	const float SafeCurrentMana = FMath::Clamp(InCurrentMana, 0.0f, SafeMaxMana);
	const float NewPercent = SafeMaxMana > 0.0f ? SafeCurrentMana / SafeMaxMana : 0.0f;

	UE_MVVM_SET_PROPERTY_VALUE(ManaPercent, NewPercent);
	UE_MVVM_SET_PROPERTY_VALUE(ManaText, ASPlayerStatusViewModelPrivate::MakeResourceText(SafeCurrentMana, SafeMaxMana));
}

void UASPlayerStatusViewModel::SetStamina(float InCurrentStamina, float InMaxStamina)
{
	const float SafeMaxStamina = FMath::Max(InMaxStamina, 0.0f);
	const float SafeCurrentStamina = FMath::Clamp(InCurrentStamina, 0.0f, SafeMaxStamina);
	const float NewPercent = SafeMaxStamina > 0.0f ? SafeCurrentStamina / SafeMaxStamina : 0.0f;

	UE_MVVM_SET_PROPERTY_VALUE(StaminaPercent, NewPercent);
	UE_MVVM_SET_PROPERTY_VALUE(StaminaText, ASPlayerStatusViewModelPrivate::MakeResourceText(SafeCurrentStamina, SafeMaxStamina));
}

void UASPlayerStatusViewModel::SetPlayerLevel(int32 InPlayerLevel)
{
	UE_MVVM_SET_PROPERTY_VALUE(PlayerLevel, FMath::Max(InPlayerLevel, 1));
}

void UASPlayerStatusViewModel::SetPortraitTexture(UTexture2D* InPortraitTexture)
{
	UE_MVVM_SET_PROPERTY_VALUE(PortraitTexture, InPortraitTexture);
}

void UASPlayerStatusViewModel::SetExperience(int32 InCurrentExp, int32 InExpToNextLevel)
{
	// 최대 레벨이면 다음 레벨 필요량이 0
	if (InExpToNextLevel <= 0)
	{
		UE_MVVM_SET_PROPERTY_VALUE(ExpPercent, 1.0f);
		UE_MVVM_SET_PROPERTY_VALUE(ExpText, NSLOCTEXT("PlayerStatusViewModel", "ExpMax", "Max"));;
		return;
	}
	
	const int32 SafeCurrentExp = FMath::Clamp(InCurrentExp, 0, InExpToNextLevel);
	UE_MVVM_SET_PROPERTY_VALUE(ExpPercent, static_cast<float>(SafeCurrentExp) / InExpToNextLevel);
	UE_MVVM_SET_PROPERTY_VALUE(ExpText, ASPlayerStatusViewModelPrivate::MakeResourceText(SafeCurrentExp, InExpToNextLevel));
}

void UASPlayerStatusViewModel::HandleHealthChanged(const FOnAttributeChangeData&)
{
	RefreshHealth();
}

void UASPlayerStatusViewModel::HandleMaxHealthChanged(const FOnAttributeChangeData&)
{
	RefreshHealth();
}

void UASPlayerStatusViewModel::HandleManaChanged(const FOnAttributeChangeData&)
{
	RefreshMana();
}

void UASPlayerStatusViewModel::HandleMaxManaChanged(const FOnAttributeChangeData&)
{
	RefreshMana();
}

void UASPlayerStatusViewModel::HandleStaminaChanged(const FOnAttributeChangeData&)
{
	RefreshStamina();
}

void UASPlayerStatusViewModel::HandleMaxStaminaChanged(const FOnAttributeChangeData&)
{
	RefreshStamina();
}

void UASPlayerStatusViewModel::HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	RefreshHealthColor();
}

void UASPlayerStatusViewModel::RefreshHealthColor()
{
	const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>();
	FGameplayTagContainer OwnedTags;
	if (AbilitySystemComponent.IsValid())
	{
		AbilitySystemComponent->GetOwnedGameplayTags(OwnedTags);
	}
	UE_MVVM_SET_PROPERTY_VALUE(HealthFillColor, UASOverheadHealthBarComponent::ResolveFillColor(
		Settings->StatusColors, OwnedTags, Settings->BaseFillColor));
}

void UASPlayerStatusViewModel::RefreshHealth()
{
	if (!AbilitySystemComponent.IsValid())
	{
		return;
	}

	SetHealth(
		AbilitySystemComponent->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()),
		AbilitySystemComponent->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute()));
}

void UASPlayerStatusViewModel::StartDamageTrail()
{
	UWorld* World = AbilitySystemComponent.IsValid() ? AbilitySystemComponent->GetWorld() : nullptr;
	if (!World)
	{
		StopDamageTrail();
		UE_MVVM_SET_PROPERTY_VALUE(DamageTrailPercent, HealthPercent);
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (!bDamageTrailActive)
	{
		// 처음 맞음: 지금 자리에서 잠깐 멈췄다가 내려간다.
		DamageTrailFrom = DamageTrailPercent;
		DamageTrailBeginTime = Now + DamageTrailHoldSeconds;
		bDamageTrailActive = true;
		World->GetTimerManager().SetTimer(DamageTrailTimerHandle, this, &ThisClass::TickDamageTrail, 0.02f, true);
	}
	else if (Now >= DamageTrailBeginTime)
	{
		// 내려오는 중에 또 맞음: 멈추지 않고 지금 자리에서 새 체력까지 이어서 내려간다.
		DamageTrailFrom = DamageTrailPercent;
		DamageTrailBeginTime = Now;
	}
}

void UASPlayerStatusViewModel::TickDamageTrail()
{
	UWorld* World = AbilitySystemComponent.IsValid() ? AbilitySystemComponent->GetWorld() : nullptr;
	if (!World)
	{
		StopDamageTrail();
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (Now < DamageTrailBeginTime)
	{
		return;
	}
	const float Alpha = DamageTrailCatchUpSeconds > 0.0f
		? static_cast<float>(FMath::Clamp((Now - DamageTrailBeginTime) / DamageTrailCatchUpSeconds, 0.0, 1.0))
		: 1.0f;
	UE_MVVM_SET_PROPERTY_VALUE(DamageTrailPercent, FMath::Lerp(DamageTrailFrom, HealthPercent, Alpha));
	if (Alpha >= 1.0f)
	{
		StopDamageTrail();
	}
}

void UASPlayerStatusViewModel::StopDamageTrail()
{
	bDamageTrailActive = false;
	if (AbilitySystemComponent.IsValid())
	{
		if (UWorld* World = AbilitySystemComponent->GetWorld())
		{
			World->GetTimerManager().ClearTimer(DamageTrailTimerHandle);
		}
	}
}

void UASPlayerStatusViewModel::RefreshMana()
{
	if (!AbilitySystemComponent.IsValid())
	{
		return;
	}

	SetMana(
		AbilitySystemComponent->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute()),
		AbilitySystemComponent->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute()));
}

void UASPlayerStatusViewModel::RefreshStamina()
{
	if (!AbilitySystemComponent.IsValid())
	{
		return;
	}

	SetStamina(
		AbilitySystemComponent->GetNumericAttribute(UASPlayerAttributeSet::GetStaminaAttribute()),
		AbilitySystemComponent->GetNumericAttribute(UASPlayerAttributeSet::GetMaxStaminaAttribute()));
}

void UASPlayerStatusViewModel::BindProgression(UASProgressionComponent* InProgressionComponent)
{
	if (!IsValid(InProgressionComponent))
	{
		return;
	}
	
	ProgressionComponent = InProgressionComponent;
	InProgressionComponent->OnLevelChanged.AddUniqueDynamic(this, &ThisClass::HandleLevelChanged);
	InProgressionComponent->OnExpChanged.AddUniqueDynamic(this, &ThisClass::HandleExpChanged);
	
	// 이벤트는 바뀔 때만 오므로 지금 값을 한 번 넣는다 (리스폰 후 HUD 재생성 때도 레벨 유지)
	SetPlayerLevel(InProgressionComponent->GetLevel());
	SetExperience(InProgressionComponent->GetCurrentExp(), InProgressionComponent->GetExpToNextLevel());
}

void UASPlayerStatusViewModel::HandleLevelChanged(int32 NewLevel)
{
	SetPlayerLevel(NewLevel);
	
	// 클라이언트는 레벨과 경험치가 따로 복제되므로, 레벨이 바뀌면 필요량도 다시 계산한다
	if (ProgressionComponent.IsValid())
	{
		SetExperience(ProgressionComponent->GetCurrentExp(), ProgressionComponent->GetExpToNextLevel());
	}
}

void UASPlayerStatusViewModel::HandleExpChanged(int32 CurrentExp, int32 ExpToNextLevel)
{
	SetExperience(CurrentExp, ExpToNextLevel);
}
