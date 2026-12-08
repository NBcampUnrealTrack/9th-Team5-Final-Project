#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "GenericPlatform/GenericApplication.h"
#include "InputCoreTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "ASLocalSettingsSubsystem.generated.h"

class UInputMappingContext;
class UASCharacterDefinition;
class UASLocalSettingsSaveGame;
class USoundMix;

DECLARE_MULTICAST_DELEGATE(FASKeyMappingsChanged);
DECLARE_MULTICAST_DELEGATE_OneParam(FASDamageNumberModeChanged, EASDamageNumberMode);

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
	void ResetMappedKey(UInputMappingContext* Source, int32 MappingIndex);
	float GetMasterVolume() const;
	void SetMasterVolume(float Volume, bool bSave = true);
	float GetBGMVolume() const;
	void SetBGMVolume(float Volume, bool bSave = true);
	float GetSFXVolume() const;
	void SetSFXVolume(float Volume, bool bSave = true);
	float GetAmbientVolume() const;
	void SetAmbientVolume(float Volume, bool bSave = true);
	void FlushSettings();
	UFUNCTION(BlueprintPure, Category = "Settings|Gameplay")
	bool IsRightClickAttackEnabled() const;

	UFUNCTION(BlueprintCallable, Category = "Settings|Gameplay")
	void SetRightClickAttackEnabled(bool bEnabled);
	UFUNCTION(BlueprintPure, Category = "Settings|Gameplay")
	EASDamageNumberMode GetDamageNumberMode() const;
	UFUNCTION(BlueprintCallable, Category = "Settings|Gameplay")
	void SetDamageNumberMode(EASDamageNumberMode Mode);
	FASDamageNumberModeChanged OnDamageNumberModeChanged;

	bool IsDeveloperModeEnabled() const;

	/** 화면 스크롤 속도 배율. 1 이 기본 속도, MinCameraScrollSpeed..MaxCameraScrollSpeed 사이다. */
	UFUNCTION(BlueprintPure, Category = "Settings|Camera")
	float GetCameraScrollSpeed() const;

	UFUNCTION(BlueprintCallable, Category = "Settings|Camera")
	void SetCameraScrollSpeed(float Speed, bool bSave = true);

	static constexpr float MinCameraScrollSpeed = 0.25f;
	static constexpr float MaxCameraScrollSpeed = 2.0f;

	/** 화면 밝기 배율. 1 이 기본 밝기, MinBrightness..MaxBrightness 사이다. */
	UFUNCTION(BlueprintPure, Category = "Settings|Display")
	float GetBrightness() const;

	/** 디스플레이 감마에 바로 적용하고, bSave가 true면 저장한다. */
	UFUNCTION(BlueprintCallable, Category = "Settings|Display")
	void SetBrightness(float Brightness, bool bSave = true);

	static constexpr float MinBrightness = 0.5f;
	static constexpr float MaxBrightness = 1.5f;
	static constexpr float DefaultDisplayGamma = 2.2f;

	/** 밝기 배율을 엔진 디스플레이 감마로 바꾼다. 1 → 2.2, 범위 밖 값은 잘라낸다. */
	static float BrightnessToDisplayGamma(float Brightness);

	/** 점이 들어 있는 모니터 번호. 어디에도 없으면 주 모니터 번호, 주 모니터도 없으면 INDEX_NONE. */
	static int32 FindMonitorIndexForPoint(const TArray<FMonitorInfo>& Monitors, FIntPoint Point);

	/** 드롭다운에 보일 모니터 이름. 예: "모니터 2 (주) (1920 x 1080)". 주 모니터에만 "(주)"가 붙는다. MonitorIndex 는 0 부터 센다. */
	static FString MakeMonitorLabel(const FMonitorInfo& Monitor, int32 MonitorIndex);

	/** 게임 창이 포커스를 잃었을 때 소리를 끄는지. */
	UFUNCTION(BlueprintPure, Category = "Settings|Audio")
	bool IsMuteWhenUnfocused() const;

	/** 창 밖 음소거 여부를 저장하고 바로 적용한다. */
	UFUNCTION(BlueprintCallable, Category = "Settings|Audio")
	void SetMuteWhenUnfocused(bool bMute);
	/** 마지막으로 직접 고른 캐릭터 정의 경로. 기록이 없으면 빈 경로. */
	FSoftObjectPath GetLastSelectedCharacter() const;
	/** 캐릭터를 직접 골랐을 때 저장한다. nullptr 이면 무시. 값이 같으면 저장하지 않는다. */
	void SetLastSelectedCharacter(const UASCharacterDefinition* Definition);
	void ResetMappedKeys(UInputMappingContext* Source);
	UFUNCTION(BlueprintPure, Category="Settings|Input") FKey GetMenuShortcutKey(EASMenuShortcut Shortcut) const;
	UFUNCTION(BlueprintCallable, Category="Settings|Input") bool SetMenuShortcutKey(EASMenuShortcut Shortcut, FKey Key, FText& Error);
	void ResetMenuShortcutKey(EASMenuShortcut Shortcut);
	UFUNCTION(BlueprintCallable, Category="Settings|Input") void ResetMenuShortcutKeys();
	FASKeyMappingsChanged OnKeyMappingsChanged;

	/** 키 바인딩 화면이 키 입력을 기다리는 중인지. 메뉴가 Esc 로 닫히지 않고 입력 취소로 쓰이게 한다. 저장하지 않는다. */
	bool IsCapturingKey() const { return bCapturingKey; }
	void SetCapturingKey(const bool bCapturing) { bCapturingKey = bCapturing; }
	/** 메뉴 위젯이 Esc 를 가로채기 전에 호출한다. 플레이어가 없으면 false. */
	static bool IsLocalPlayerCapturingKey(const ULocalPlayer* Player);

	/** 결과창이 떠 있는 동안 게임 효과음 클래스를 줄인다. 맵이 바뀌면 자동으로 풀린다. 로컬 재생에만 영향. */
	void SetResultAudioDucked(bool bDucked);
	/** 마스터·SFX 슬라이더와 결과창 감쇠를 합친 효과음 클래스 볼륨. */
	static float ComputeEffectsVolume(float Master, float SFX, bool bDucked, float DuckScale);
	/** 마스터, 환경음, 결과창 감쇠를 곱한다. */
	static float ComputeAmbientVolume(float Master, float Ambient, bool bDucked, float DuckScale);
	/** 이전 세이브 또는 새 세이브에 환경음 기본값을 한 번 적용한다. */
	static void InitializeAmbientVolume(float& Ambient, bool& bInitialized, float DefaultAmbient);

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FASDeveloperModePolicyTest;
	friend class FASLocalSettingsDeferredSaveTest;
#endif
	FString GetMappingId(const UInputMappingContext* Source, int32 MappingIndex) const;
	void RebuildMappingContext(UInputMappingContext* Source, UInputMappingContext* Runtime);
	void ApplyMappingOverrides(UInputMappingContext* Source);
	void ApplyMasterVolume(float FadeTime = 0.0f);
	/** 밝기와 창 밖 음소거처럼 프로세스 전체에 걸리는 값을 엔진에 적용한다. */
	void ApplyEngineSettings() const;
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
	/** Initialize 직전의 엔진 값. PIE가 끝나면 에디터 화면과 소리를 원래대로 돌린다. */
	float OriginalDisplayGamma = DefaultDisplayGamma;
	float OriginalUnfocusedVolume = 0.0f;
	bool bCapturingKey = false;
	bool bResultAudioDucked = false;
};
