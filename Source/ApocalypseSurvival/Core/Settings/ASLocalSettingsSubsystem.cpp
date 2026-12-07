#include "Core/Settings/ASLocalSettingsSubsystem.h"

#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASDisplayDefaultsSettings.h"
#include "Core/Audio/ASAmbientAudioSettings.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"

namespace
{
 FString MenuShortcutId(EASMenuShortcut Shortcut)
 {
  for (const auto& Definition : UASFrontendSettings::GetMenuShortcuts())
   if (Definition.Shortcut == Shortcut) return Definition.SaveId;
  return FString();
 }
}

bool UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(const ULocalPlayer* Player)
{
 const UASLocalSettingsSubsystem* Settings = Player ? Player->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
 return Settings && Settings->IsCapturingKey();
}

FKey UASLocalSettingsSubsystem::GetMenuShortcutKey(EASMenuShortcut Shortcut) const
{
 if (Settings)
  if (const FKey* Key = Settings->KeyOverrides.Find(MenuShortcutId(Shortcut)); Key && Key->IsValid()) return *Key;
 return GetDefault<UASFrontendSettings>()->GetShortcutDefault(Shortcut);
}

bool UASLocalSettingsSubsystem::SetMenuShortcutKey(EASMenuShortcut Shortcut, FKey Key, FText& Error)
{
 Error = FText::GetEmpty();
 if (!Settings || MenuShortcutId(Shortcut).IsEmpty() || !Key.IsValid() || Key.IsGamepadKey() || Key.IsMouseButton() || Key.IsAnalog() || Key.IsModifierKey() || Key == EKeys::Escape)
 {
  Error = NSLOCTEXT("MenuInput", "KeyboardOnly", "Esc와 보조키를 제외한 키보드 키를 선택해 주세요.");
  return false;
 }
 for (const auto& Other : UASFrontendSettings::GetMenuShortcuts())
  if (UASFrontendSettings::ShortcutsConflict(Other.Shortcut, Shortcut) && GetMenuShortcutKey(Other.Shortcut) == Key)
  {
   Error = FText::Format(NSLOCTEXT("MenuInput", "ConflictingShortcut", "{0}에 사용 중인 키입니다. 다른 키를 지정해 주세요."), Other.Label);
   return false;
  }
 Settings->KeyOverrides.Add(MenuShortcutId(Shortcut), Key);
 SaveSettings();
 OnKeyMappingsChanged.Broadcast();
 return true;
}

void UASLocalSettingsSubsystem::ResetMenuShortcutKeys()
{
 if (!Settings) return;
 for (const auto& Definition : UASFrontendSettings::GetMenuShortcuts()) Settings->KeyOverrides.Remove(Definition.SaveId);
 SaveSettings();
 OnKeyMappingsChanged.Broadcast();
}

void UASLocalSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const bool bHadSaveGame = UGameplayStatics::DoesSaveGameExist(GetSaveSlot(), 0);
	if (bHadSaveGame)
	{
		Settings = Cast<UASLocalSettingsSaveGame>(UGameplayStatics::LoadGameFromSlot(GetSaveSlot(), 0));
	}
	if (!Settings) Settings = NewObject<UASLocalSettingsSaveGame>(this);
	InitializeAmbientVolume(Settings->AmbientVolume, Settings->bAmbientVolumeInitialized,
		GetDefault<UASAmbientAudioSettings>()->DefaultAmbientVolume);
	if (bHadSaveGame)
	{
		Settings->bDisplayDefaultsApplied = true;
		SaveSettings();
	}
	else
	{
		const UASDisplayDefaultsSettings* DisplayDefaults = GetDefault<UASDisplayDefaultsSettings>();
		if (DisplayDefaults->bApplyOnFirstRun && !GIsEditor && FSlateApplication::IsInitialized())
		{
			UGameUserSettings* GameSettings = UGameUserSettings::GetGameUserSettings();
			if (GameSettings)
			{
				FIntPoint DesiredResolution = DisplayDefaults->FirstRunResolution;
				if (DisplayDefaults->bUseMonitorNativeResolution)
				{
					FDisplayMetrics Metrics;
					FSlateApplication::Get().GetDisplayMetrics(Metrics);
					bool bFoundPrimaryMonitor = false;
					for (const FMonitorInfo& Monitor : Metrics.MonitorInfo)
					{
						if (!Monitor.bIsPrimary) continue;
						DesiredResolution = FIntPoint(
							Monitor.DisplayRect.Right - Monitor.DisplayRect.Left,
							Monitor.DisplayRect.Bottom - Monitor.DisplayRect.Top);
						bFoundPrimaryMonitor = true;
						break;
					}
					if (!bFoundPrimaryMonitor || DesiredResolution.X <= 0 || DesiredResolution.Y <= 0)
						DesiredResolution = GameSettings->GetDesktopResolution();
				}

				TArray<FIntPoint> SupportedResolutions;
				UKismetSystemLibrary::GetSupportedFullscreenResolutions(SupportedResolutions);
				const FIntPoint Resolution = UASDisplayDefaultsSettings::PickSupportedResolution(DesiredResolution, SupportedResolutions);
				GameSettings->SetFullscreenMode(DisplayDefaults->FirstRunWindowMode);
				GameSettings->SetScreenResolution(Resolution);
				GameSettings->ApplySettings(false);
				GameSettings->SaveSettings();
			}
		}
		Settings->bDisplayDefaultsApplied = true;
		SaveSettings();
	}
	FKey LegacyEncyclopediaKey;
	if (Settings->KeyOverrides.RemoveAndCopyValue(TEXT("Menu.ToggleCodex"), LegacyEncyclopediaKey))
		Settings->KeyOverrides.FindOrAdd(MenuShortcutId(EASMenuShortcut::ToggleEncyclopedia), LegacyEncyclopediaKey);
	FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandleMapLoaded);
	OriginalDisplayGamma = GEngine ? GEngine->DisplayGamma : DefaultDisplayGamma;
	OriginalUnfocusedVolume = FApp::GetUnfocusedVolumeMultiplier();
	ApplyEngineSettings();
}

void UASLocalSettingsSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	if (GIsEditor)
	{
		// PIE에서 바꾼 감마·음소거가 에디터 화면에 남지 않게 한다.
		if (GEngine) GEngine->DisplayGamma = OriginalDisplayGamma;
		FApp::SetUnfocusedVolumeMultiplier(OriginalUnfocusedVolume);
	}
	Super::Deinitialize();
}

FString UASLocalSettingsSubsystem::GetSaveSlot() const
{
	return FString::Printf(TEXT("LocalSettings_%d"), FMath::Max(0, GetLocalPlayer()->GetControllerId()));
}

EASDamageNumberMode UASLocalSettingsSubsystem::GetDamageNumberMode() const
{
	if (Settings && IsValidDamageNumberMode(Settings->DamageNumberMode))
	{
		return Settings->DamageNumberMode;
	}
	return EASDamageNumberMode::OwnOnly;
}

void UASLocalSettingsSubsystem::SetDamageNumberMode(const EASDamageNumberMode Mode)
{
	if (!Settings || !IsValidDamageNumberMode(Mode) || Settings->DamageNumberMode == Mode) return;
	Settings->DamageNumberMode = Mode;
	SaveSettings();
	OnDamageNumberModeChanged.Broadcast(Mode);
}

void UASLocalSettingsSubsystem::SaveSettings()
{
	if (!UGameplayStatics::SaveGameToSlot(Settings, GetSaveSlot(), 0))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Settings] Failed to save local settings."));
	}
}

bool UASLocalSettingsSubsystem::IsDeveloperModeEnabled() const
{
#if UE_BUILD_SHIPPING
	const ULocalPlayer* Local = GetLocalPlayer();
	const UWorld* World = Local ? Local->GetWorld() : nullptr;
	return World && ASDeveloperAccess::CanUseGameplayCommands(Local->GetPlayerController(World));
#else
	return Settings && Settings->bDeveloperModeEnabled;
#endif
}

void UASLocalSettingsSubsystem::SetDeveloperModeEnabled(bool bEnabled)
{
#if !UE_BUILD_SHIPPING
	if (!Settings || Settings->bDeveloperModeEnabled == bEnabled) return;
	Settings->bDeveloperModeEnabled = bEnabled;
	SaveSettings();
	OnDeveloperModeChanged.Broadcast();
#endif
}

void UASLocalSettingsSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	ApplyMasterVolume();
}

void UASLocalSettingsSubsystem::HandleMapLoaded(UWorld* World)
{
	if (World && World == GetLocalPlayer()->GetWorld())
	{
		bResultAudioDucked = false;
		ApplyMasterVolume();
	}
}

float UASLocalSettingsSubsystem::ComputeEffectsVolume(const float Master, const float SFX, const bool bDucked, const float DuckScale)
{
	return Master * SFX * (bDucked ? FMath::Clamp(DuckScale, 0.0f, 1.0f) : 1.0f);
}

float UASLocalSettingsSubsystem::ComputeAmbientVolume(const float Master, const float Ambient, const bool bDucked, const float DuckScale)
{
	return Master * Ambient * (bDucked ? FMath::Clamp(DuckScale, 0.0f, 1.0f) : 1.0f);
}

void UASLocalSettingsSubsystem::InitializeAmbientVolume(float& Ambient, bool& bInitialized, const float DefaultAmbient)
{
	if (bInitialized) return;
	Ambient = FMath::Clamp(DefaultAmbient, 0.0f, 1.0f);
	bInitialized = true;
}

void UASLocalSettingsSubsystem::SetResultAudioDucked(const bool bDucked)
{
	if (bResultAudioDucked == bDucked) return;
	bResultAudioDucked = bDucked;
	ApplyMasterVolume(bDucked ? FMath::Max(0.0f, GetDefault<UASFrontendSettings>()->ResultSfxFadeSeconds) : 0.0f);
}

float UASLocalSettingsSubsystem::GetMasterVolume() const
{
	return Settings ? Settings->MasterVolume : 1.0f;
}

void UASLocalSettingsSubsystem::SetMasterVolume(const float Volume)
{
	Settings->MasterVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
	ApplyMasterVolume();
	SaveSettings();
}

float UASLocalSettingsSubsystem::GetBGMVolume() const
{
	return Settings ? Settings->BGMVolume : 1.0f;
}

void UASLocalSettingsSubsystem::SetBGMVolume(const float Volume)
{
	Settings->BGMVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
	ApplyMasterVolume();
	SaveSettings();
}

float UASLocalSettingsSubsystem::GetSFXVolume() const
{
	return Settings ? Settings->SFXVolume : 1.0f;
}

void UASLocalSettingsSubsystem::SetSFXVolume(const float Volume)
{
	Settings->SFXVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
	ApplyMasterVolume();
	SaveSettings();
}

float UASLocalSettingsSubsystem::GetAmbientVolume() const
{
	return Settings ? Settings->AmbientVolume : 1.0f;
}

void UASLocalSettingsSubsystem::SetAmbientVolume(const float Volume)
{
	if (!Settings) return;
	Settings->AmbientVolume = FMath::Clamp(Volume, 0.0f, 1.0f);
	Settings->bAmbientVolumeInitialized = true;
	ApplyMasterVolume();
	SaveSettings();
}

bool UASLocalSettingsSubsystem::IsRightClickAttackEnabled() const
{
	return Settings ? Settings->bRightClickAttackEnabled : false;
}

void UASLocalSettingsSubsystem::SetRightClickAttackEnabled(const bool bEnabled)
{
	if (!Settings) return;
	Settings->bRightClickAttackEnabled = bEnabled;
	SaveSettings();
}

float UASLocalSettingsSubsystem::GetCameraScrollSpeed() const
{
	return Settings ? FMath::Clamp(Settings->CameraScrollSpeed, MinCameraScrollSpeed, MaxCameraScrollSpeed) : 1.0f;
}

void UASLocalSettingsSubsystem::SetCameraScrollSpeed(const float Speed)
{
	if (!Settings) return;
	Settings->CameraScrollSpeed = FMath::Clamp(Speed, MinCameraScrollSpeed, MaxCameraScrollSpeed);
	SaveSettings();
}

int32 UASLocalSettingsSubsystem::FindMonitorIndexForPoint(const TArray<FMonitorInfo>& Monitors, const FIntPoint Point)
{
	int32 PrimaryIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Monitors.Num(); ++Index)
	{
		const FPlatformRect& Rect = Monitors[Index].DisplayRect;
		if (Point.X >= Rect.Left && Point.X < Rect.Right && Point.Y >= Rect.Top && Point.Y < Rect.Bottom) return Index;
		if (PrimaryIndex == INDEX_NONE && Monitors[Index].bIsPrimary) PrimaryIndex = Index;
	}
	return PrimaryIndex;
}

FString UASLocalSettingsSubsystem::MakeMonitorLabel(const FMonitorInfo& Monitor, const int32 MonitorIndex)
{
	const int32 Width = Monitor.DisplayRect.Right - Monitor.DisplayRect.Left;
	const int32 Height = Monitor.DisplayRect.Bottom - Monitor.DisplayRect.Top;
	return FString::Printf(TEXT("모니터 %d%s (%d x %d)"), MonitorIndex + 1, Monitor.bIsPrimary ? TEXT(" (주)") : TEXT(""), Width, Height);
}

float UASLocalSettingsSubsystem::GetBrightness() const
{
	return Settings ? FMath::Clamp(Settings->Brightness, MinBrightness, MaxBrightness) : 1.0f;
}

void UASLocalSettingsSubsystem::SetBrightness(const float Brightness)
{
	if (!Settings) return;
	Settings->Brightness = FMath::Clamp(Brightness, MinBrightness, MaxBrightness);
	ApplyEngineSettings();
	SaveSettings();
}

float UASLocalSettingsSubsystem::BrightnessToDisplayGamma(const float Brightness)
{
	return DefaultDisplayGamma + (FMath::Clamp(Brightness, MinBrightness, MaxBrightness) - 1.0f);
}

bool UASLocalSettingsSubsystem::IsMuteWhenUnfocused() const
{
	return Settings ? Settings->bMuteWhenUnfocused : true;
}

void UASLocalSettingsSubsystem::SetMuteWhenUnfocused(const bool bMute)
{
	if (!Settings) return;
	Settings->bMuteWhenUnfocused = bMute;
	ApplyEngineSettings();
	SaveSettings();
}

FSoftObjectPath UASLocalSettingsSubsystem::GetLastSelectedCharacter() const
{
	return Settings ? Settings->LastSelectedCharacter : FSoftObjectPath();
}

void UASLocalSettingsSubsystem::SetLastSelectedCharacter(const UASCharacterDefinition* Definition)
{
	if (!Settings || !Definition) return;
	const FSoftObjectPath Path(Definition);
	if (Settings->LastSelectedCharacter == Path) return;
	Settings->LastSelectedCharacter = Path;
	SaveSettings();
}

void UASLocalSettingsSubsystem::ApplyEngineSettings() const
{
	// 데디케이티드 서버나 nullrhi 테스트처럼 화면이 없는 실행에서는 건드리지 않는다.
	if (!Settings || IsRunningDedicatedServer() || IsRunningCommandlet()) return;
	if (GEngine) GEngine->DisplayGamma = BrightnessToDisplayGamma(GetBrightness());
	FApp::SetUnfocusedVolumeMultiplier(Settings->bMuteWhenUnfocused ? 0.0f : 1.0f);
}

void UASLocalSettingsSubsystem::ApplyMasterVolume(const float FadeTime)
{
	UWorld* World = GetLocalPlayer()->GetWorld();
	if (!World || !Settings) return;
	USoundClass* MasterClass = Cast<USoundClass>(GetDefault<UAudioSettings>()->DefaultSoundClassName.TryLoad());
	if (!MasterClass) return;
	if (!VolumeMix)
	{
		VolumeMix = NewObject<USoundMix>(this);
		VolumeMix->Duration = -1.0f;
		VolumeMix->FadeInTime = 0.0f;
	}
	UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, MasterClass, Settings->MasterVolume, 1.0f, 0.0f, true);
	if (UASSoundSubsystem* Audio = GetLocalPlayer()->GetGameInstance()->GetSubsystem<UASSoundSubsystem>())
	{
		if (USoundClass* MusicClass = Audio->GetMusicSoundClass())
		{
			// BGM has its own root class so engine assets remain untouched. Include master volume explicitly.
			UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, MusicClass,
				Settings->MasterVolume * Settings->BGMVolume, 1.0f, 0.0f, true);
		}
		if (USoundClass* EffectsClass = Audio->GetEffectsSoundClass())
		{
			UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, EffectsClass,
				ComputeEffectsVolume(Settings->MasterVolume, Settings->SFXVolume, bResultAudioDucked,
					GetDefault<UASFrontendSettings>()->ResultSfxVolumeScale), 1.0f, FadeTime, true);
		}
	}
	const UASAmbientAudioSettings* AmbientSettings = GetDefault<UASAmbientAudioSettings>();
	if (USoundClass* AmbientClass = AmbientSettings->AmbientSoundClass.LoadSynchronous())
	{
		const bool bDuckAmbient = bResultAudioDucked && AmbientSettings->bDuckOnResult;
		UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, AmbientClass,
			ComputeAmbientVolume(Settings->MasterVolume, Settings->AmbientVolume, bDuckAmbient,
				GetDefault<UASFrontendSettings>()->ResultSfxVolumeScale), 1.0f, FadeTime, true);
	}
	if (AudioWorld != World)
	{
		UGameplayStatics::PushSoundMixModifier(World, VolumeMix);
		AudioWorld = World;
	}
}

FString UASLocalSettingsSubsystem::GetMappingId(const UInputMappingContext* Source, const int32 MappingIndex) const
{
	if (!Source || !Source->GetMappings().IsValidIndex(MappingIndex)) return FString();
	const FEnhancedActionKeyMapping& Mapping = Source->GetMappings()[MappingIndex];
	return Source->GetPathName() + TEXT("|") + GetPathNameSafe(Mapping.Action) + TEXT("|") + Mapping.Key.GetFName().ToString();
}

FKey UASLocalSettingsSubsystem::GetMappedKey(const UInputMappingContext* Source, const int32 MappingIndex) const
{
	if (!Source || !Source->GetMappings().IsValidIndex(MappingIndex)) return FKey();
	const FKey* Override = Settings->KeyOverrides.Find(GetMappingId(Source, MappingIndex));
	return Override ? *Override : Source->GetMappings()[MappingIndex].Key;
}

void UASLocalSettingsSubsystem::RebuildMappingContext(UInputMappingContext* Source, UInputMappingContext* Runtime)
{
	Runtime->UnmapAll();
	for (int32 Index = 0; Index < Source->GetMappings().Num(); ++Index)
	{
		const FEnhancedActionKeyMapping& Original = Source->GetMappings()[Index];
		FEnhancedActionKeyMapping& Mapping = Runtime->MapKey(Original.Action, GetMappedKey(Source, Index));
		Mapping = Original;
		Mapping.Key = GetMappedKey(Source, Index);
	}
}

UInputMappingContext* UASLocalSettingsSubsystem::GetRuntimeMappingContext(UInputMappingContext* Source)
{
	if (!Source) return nullptr;
	if (const TObjectPtr<UInputMappingContext>* Existing = RuntimeContexts.Find(Source)) return Existing->Get();
	UInputMappingContext* Runtime = DuplicateObject<UInputMappingContext>(Source, this);
	RuntimeContexts.Add(Source, Runtime);
	RebuildMappingContext(Source, Runtime);
	return Runtime;
}

bool UASLocalSettingsSubsystem::SetMappedKey(UInputMappingContext* Source, const int32 MappingIndex, const FKey Key, FText& Error)
{
	if (!Source || !Source->GetMappings().IsValidIndex(MappingIndex) || !Key.IsValid() || Key.IsGamepadKey())
	{
		Error = FText::FromString(TEXT("유효한 키보드 또는 마우스 입력을 선택해 주세요."));
		return false;
	}
	Settings->KeyOverrides.Add(GetMappingId(Source, MappingIndex), Key);
	if (const TObjectPtr<UInputMappingContext>* Runtime = RuntimeContexts.Find(Source)) RebuildMappingContext(Source, Runtime->Get());
	if (UEnhancedInputLocalPlayerSubsystem* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
	{
		Input->RequestRebuildControlMappings();
	}
	SaveSettings();
	OnKeyMappingsChanged.Broadcast();
	return true;
}

void UASLocalSettingsSubsystem::ResetMappedKeys(UInputMappingContext* Source)
{
	if (!Source) return;
	for (int32 Index = 0; Index < Source->GetMappings().Num(); ++Index) Settings->KeyOverrides.Remove(GetMappingId(Source, Index));
	if (const TObjectPtr<UInputMappingContext>* Runtime = RuntimeContexts.Find(Source)) RebuildMappingContext(Source, Runtime->Get());
	if (UEnhancedInputLocalPlayerSubsystem* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()) Input->RequestRebuildControlMappings();
	SaveSettings();
	OnKeyMappingsChanged.Broadcast();
}
