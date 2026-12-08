#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "GameFramework/SaveGame.h"
#include "InputCoreTypes.h"
#include "ASLocalSettingsSaveGame.generated.h"

UCLASS()
class APOCALYPSESURVIVAL_API UASLocalSettingsSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float MasterVolume = 1.0f;

	UPROPERTY()
	float BGMVolume = 1.0f;

	UPROPERTY()
	float SFXVolume = 1.0f;

	UPROPERTY()
	float AmbientVolume = 1.0f;

	UPROPERTY()
	bool bAmbientVolumeInitialized = false;

	UPROPERTY()
	TMap<FString, FKey> KeyOverrides;
	
	/** 몬스터 우클릭 시 공격 여부. false면 우클릭은 항상 이동만 한다. */
	UPROPERTY()
	bool bRightClickAttackEnabled = false;

	UPROPERTY()
	EASDamageNumberMode DamageNumberMode = EASDamageNumberMode::OwnOnly;

	/** 이전 세이브와의 호환을 위해 보존한다. 개발자 UI 정책에서 읽지 않는다. */
	UPROPERTY()
	bool bDeveloperModeEnabled = false;

	/** 화면 스크롤(마우스 가장자리, 방향키) 속도 배율. 1 이 기본 속도다. */
	UPROPERTY()
	float CameraScrollSpeed = 1.0f;

	/** 화면 밝기 배율. 1 이 기본 밝기(디스플레이 감마 2.2)다. */
	UPROPERTY()
	float Brightness = 1.0f;

	/** 게임 창이 포커스를 잃으면 소리를 끈다. 엔진 기본값(UnfocusedVolumeMultiplier=0)과 같게 켜 둔다. */
	UPROPERTY()
	bool bMuteWhenUnfocused = true;

	/** 마지막으로 직접 고른 캐릭터 정의 경로. 비어 있으면 기록 없음. */
	UPROPERTY()
	FSoftObjectPath LastSelectedCharacter;

	UPROPERTY()
	bool bDisplayDefaultsApplied = false;
};
