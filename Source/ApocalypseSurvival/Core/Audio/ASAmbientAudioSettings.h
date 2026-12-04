#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASAmbientAudioSettings.generated.h"

class USoundClass;

/** 환경음 볼륨과 전용 SoundClass 설정. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Ambient Audio"))
class APOCALYPSESURVIVAL_API UASAmbientAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** 환경음 전용 SoundClass(루트, 마스터는 코드에서 곱함). 비어 있으면 환경음 분리가 꺼지고 기존처럼 SC_SFX로 나간다. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient", meta = (ToolTip = "환경음 전용 루트 SoundClass입니다. 비어 있으면 환경음 분리가 꺼집니다."))
	TSoftObjectPtr<USoundClass> AmbientSoundClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/Audio/SC_Ambient.SC_Ambient")));

	/** 처음(또는 이 기능 이전 세이브)의 환경음 슬라이더 값. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0", ToolTip = "처음 또는 기존 세이브에 적용할 환경음 볼륨입니다."))
	float DefaultAmbientVolume = 1.0f;

	/** 결과창이 떠 있는 동안 환경음도 ResultSfxVolumeScale 만큼 줄인다. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient", meta = (ToolTip = "결과창이 떠 있는 동안 환경음에도 효과음 감쇠를 적용합니다."))
	bool bDuckOnResult = true;
};
