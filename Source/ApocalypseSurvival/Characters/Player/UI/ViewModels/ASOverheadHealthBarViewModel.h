#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASOverheadHealthBarViewModel.generated.h"

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASOverheadHealthBarViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void SetHealth(float Health, float MaxHealth);
	void SetStatusColor(const FLinearColor& Color);
	void SetBaseColor(const FLinearColor& Color);
	void SetHealthAnimationDuration(float Duration);
	void AdvanceHealthAnimation(float DeltaSeconds);
	void SetVisible(bool bVisible);
	void SetPlayerName(const FText& Name);

	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") float GetHealthPercent() const { return HealthPercent; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") float GetDisplayHealthPercent() const { return DisplayHealthPercent; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") FLinearColor GetFillColor() const { return FillColor; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") FText GetPlayerName() const { return PlayerName; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") bool GetIsVisible() const { return bIsVisible; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") float GetCurrentHealth() const { return CurrentHealth; }
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Health Bar") float GetMaxHealth() const { return MaxHealth; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true", ClampMin = "0", ClampMax = "1"))
	float HealthPercent = 0.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true", ClampMin = "0", ClampMax = "1"))
	float DisplayHealthPercent = 0.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true"))
	FLinearColor FillColor = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true"))
	bool bIsVisible = true;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true"))
	float CurrentHealth = 0.f;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true"))
	float MaxHealth = 0.f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Health Bar", meta = (AllowPrivateAccess = "true"))
	FText PlayerName;

	float AnimationStartPercent = 0.f;
	float AnimationElapsed = 0.f;
	float AnimationDuration = 0.f;
};
