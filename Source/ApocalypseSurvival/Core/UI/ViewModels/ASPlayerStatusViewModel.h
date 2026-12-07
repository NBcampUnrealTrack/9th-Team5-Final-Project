#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Engine/TimerHandle.h"
#include "GameplayTagContainer.h"
#include "ASPlayerStatusViewModel.generated.h"

class AActor;
class UTexture2D;
class UAbilitySystemComponent;
class UASProgressionComponent;
struct FOnAttributeChangeData;
struct FStreamableHandle;
class AASPlayerState;

/** 플레이어 초상화, 레벨, 체력, 마나 및 스태미나 표시용 MVVM 데이터 모델이다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASPlayerStatusViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** 지정한 ASC의 Health/MaxHealth/Mana/MaxMana/Stamina/MaxStamina 변화를 구독하고 현재값을 즉시 반영한다. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void Initialize(UAbilitySystemComponent* InAbilitySystemComponent);

	/** AbilitySystemInterface를 구현한 액터(Pawn 또는 PlayerState)로 초기화하는 편의 함수다. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void InitializeFromActor(AActor* InAbilitySystemOwner);

	/** 등록한 GAS 델리게이트를 해제한다. 위젯 또는 플레이어가 사라질 때 호출한다. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void Deinitialize();
	virtual void BeginDestroy() override;

	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetHealth(float InCurrentHealth, float InMaxHealth);

	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetMana(float InCurrentMana, float InMaxMana);

	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetStamina(float InCurrentStamina, float InMaxStamina);

	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetPlayerLevel(int32 InPlayerLevel);

	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetPortraitTexture(UTexture2D* InPortraitTexture);
	
	UFUNCTION(BlueprintCallable, Category = "HUD|Player Status")
	void SetExperience(int32 InCurrentExp, int32 InExpToNextLevel);

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	float GetHealthPercent() const { return HealthPercent; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	FText GetHealthText() const { return HealthText; }
	
	/** 체력바 채움 색. 체력을 깎는 상태이상(독, 화상 등) 태그가 붙어 있으면 그 색, 없으면 기본색이다. */
	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	FLinearColor GetHealthFillColor() const { return HealthFillColor; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	float GetDamageTrailPercent() const { return DamageTrailPercent; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	float GetManaPercent() const { return ManaPercent; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	FText GetManaText() const { return ManaText; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	float GetStaminaPercent() const { return StaminaPercent; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	FText GetStaminaText() const { return StaminaText; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	int32 GetPlayerLevel() const { return PlayerLevel; }

	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	UTexture2D* GetPortraitTexture() const { return PortraitTexture; }
	
	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	float GetExpPercent() const { return ExpPercent; }
	
	UFUNCTION(BlueprintPure, Category = "HUD|Player Status")
	FText GetExpText() const { return ExpText; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	float HealthPercent = 1.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	FText HealthText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	FLinearColor HealthFillColor = FLinearColor::White;
	
	/** 맞은 직후 잠깐 남아 있다가 천천히 따라 내려오는 잔상 바 비율 */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	float DamageTrailPercent = 1.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	float ManaPercent = 1.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	FText ManaText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	float StaminaPercent = 1.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	FText StaminaText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true", ClampMin = "1"))
	int32 PlayerLevel = 1;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTexture2D> PortraitTexture = nullptr;
	
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	float ExpPercent = 0.0f;
	
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Player Status", meta = (AllowPrivateAccess = "true"))
	FText ExpText;

	void HandleHealthChanged(const FOnAttributeChangeData& ChangeData);
	void HandleMaxHealthChanged(const FOnAttributeChangeData& ChangeData);
	void HandleManaChanged(const FOnAttributeChangeData& ChangeData);
	void HandleMaxManaChanged(const FOnAttributeChangeData& ChangeData);
	void HandleStaminaChanged(const FOnAttributeChangeData& ChangeData);
	void HandleMaxStaminaChanged(const FOnAttributeChangeData& ChangeData);
	void RefreshHealth();
	/** 머리 위 체력바와 같은 설정(ASOverheadHealthBarSettings)으로 상태이상 태그에 맞는 체력바 색을 정한다. */
	void RefreshHealthColor();
	void HandleStatusTagChanged(const FGameplayTag Tag, int32 NewCount);
	void RefreshMana();
	void RefreshStamina();
	void BindProgression(UASProgressionComponent* InProgressionComponent);
	
	/** 맞았을 때 잔상 바를 시작한다. 이미 내려오는 중이면 그 자리에서 이어서 내려간다. */
	void StartDamageTrail();
	/** 잔상 바를 현재 체력 쪽으로 내린다. 타이머로 불린다. */
	void TickDamageTrail();
	void StopDamageTrail();
	
	UFUNCTION()
	void HandleLevelChanged(int32 NewLevel);
	
	UFUNCTION()
	void HandleExpChanged(int32 CurrentExp, int32 ExpToNextLevel);

	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystemComponent;
	void RefreshPortrait();
	TWeakObjectPtr<AASPlayerState> PortraitPlayerState;
	FDelegateHandle CharacterDefinitionChangedHandle;
	TSharedPtr<FStreamableHandle> PortraitLoadHandle;
	TWeakObjectPtr<UASProgressionComponent> ProgressionComponent;
	TMap<FGameplayTag, FDelegateHandle> StatusTagHandles;
	FDelegateHandle HealthChangedHandle;
	FDelegateHandle MaxHealthChangedHandle;
	FDelegateHandle ManaChangedHandle;
	FDelegateHandle MaxManaChangedHandle;
	FDelegateHandle StaminaChangedHandle;
	FDelegateHandle MaxStaminaChangedHandle;
	
	/** 맞았을 때 잔상 바가 멈춰 있는 시간 (임시값) */
	float DamageTrailHoldSeconds = 0.4f;
	/** 잔상 바가 현재 체력까지 내려오는 시간 (임시값) */
	float DamageTrailCatchUpSeconds = 0.5f;

	FTimerHandle DamageTrailTimerHandle;
	float DamageTrailFrom = 1.0f;
	double DamageTrailBeginTime = 0.0;
	float LastHealthValue = 0.0f;
	bool bDamageTrailActive = false;
	bool bHealthTrailInitialized = false;
};
