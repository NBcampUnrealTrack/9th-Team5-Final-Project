#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "ASLocalSettingsSubsystem.generated.h"

class UInputMappingContext;
class UASLocalSettingsSaveGame;
class USoundMix;

DECLARE_MULTICAST_DELEGATE(FASKeyMappingsChanged);

UCLASS()
class APOCALYPSESURVIVAL_API UASLocalSettingsSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;
	UInputMappingContext* GetRuntimeMappingContext(UInputMappingContext* Source);
	FKey GetMappedKey(const UInputMappingContext* Source, int32 MappingIndex) const;
	bool SetMappedKey(UInputMappingContext* Source, int32 MappingIndex, FKey Key, FText& Error);
	float GetMasterVolume() const;
	void SetMasterVolume(float Volume);
	float GetBGMVolume() const;
	void SetBGMVolume(float Volume);
	float GetSFXVolume() const;
	void SetSFXVolume(float Volume);
	UFUNCTION(BlueprintPure, Category = "Settings|Gameplay")
	bool IsRightClickAttackEnabled() const;

	UFUNCTION(BlueprintCallable, Category = "Settings|Gameplay")
	void SetRightClickAttackEnabled(bool bEnabled);

	/** 화면 스크롤 속도 배율. 1 이 기본 속도, MinCameraScrollSpeed..MaxCameraScrollSpeed 사이다. */
	UFUNCTION(BlueprintPure, Category = "Settings|Camera")
	float GetCameraScrollSpeed() const;

	UFUNCTION(BlueprintCallable, Category = "Settings|Camera")
	void SetCameraScrollSpeed(float Speed);

	static constexpr float MinCameraScrollSpeed = 0.25f;
	static constexpr float MaxCameraScrollSpeed = 2.0f;
	void ResetMappedKeys(UInputMappingContext* Source);
	UFUNCTION(BlueprintPure, Category="Settings|Input") FKey GetMenuShortcutKey(EASMenuShortcut Shortcut) const;
	UFUNCTION(BlueprintCallable, Category="Settings|Input") bool SetMenuShortcutKey(EASMenuShortcut Shortcut, FKey Key, FText& Error);
	UFUNCTION(BlueprintCallable, Category="Settings|Input") void ResetMenuShortcutKeys();
	FASKeyMappingsChanged OnKeyMappingsChanged;

private:
	FString GetMappingId(const UInputMappingContext* Source, int32 MappingIndex) const;
	void RebuildMappingContext(UInputMappingContext* Source, UInputMappingContext* Runtime);
	void ApplyMasterVolume();
	void HandleMapLoaded(UWorld* World);
	void SaveSettings();
	FString GetSaveSlot() const;

	UPROPERTY(Transient)
	TObjectPtr<UASLocalSettingsSaveGame> Settings;
	UPROPERTY(Transient)
	TMap<TObjectPtr<UInputMappingContext>, TObjectPtr<UInputMappingContext>> RuntimeContexts;
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> VolumeMix;
	TWeakObjectPtr<UWorld> AudioWorld;
};
