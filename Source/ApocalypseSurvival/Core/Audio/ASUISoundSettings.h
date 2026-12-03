#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASUISoundSettings.generated.h"

class USoundBase;

/** 한 기능에 할당된 효과음 묶음. 재생할 때마다 목록에서 하나를 무작위로 고르고 피치를 흔든다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASSoundVariationSet
{
	GENERATED_BODY()

	/** 후보 사운드. 둘 이상이면 재생할 때마다 무작위로 하나를 고른다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound")
	TArray<TSoftObjectPtr<USoundBase>> Sounds;

	/** 재생 볼륨 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound",
		meta = (ClampMin = "0.0", ClampMax = "4.0", UIMin = "0.0", UIMax = "2.0",
			ToolTip = "재생 볼륨 배율 (1.0 = 원본)."))
	float Volume = 1.0f;

	/** 피치 하한 배율. 1.0이 원음, 0.95는 약 5% 낮은 음. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound",
		meta = (ClampMin = "0.1", ClampMax = "4.0", UIMin = "0.5", UIMax = "2.0",
			ToolTip = "재생할 때마다 피치를 이 값과 PitchMax 사이에서 무작위로 정한다. 같은 값을 넣으면 고정."))
	float PitchMin = 0.95f;

	/** 피치 상한 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound",
		meta = (ClampMin = "0.1", ClampMax = "4.0", UIMin = "0.5", UIMax = "2.0",
			ToolTip = "피치 무작위 범위의 상한 (1.05 = 약 5% 높은 음)."))
	float PitchMax = 1.05f;
};

/** 인벤토리·제작창 등 UI 효과음 설정. Project Settings > Game > UI Sound에서 에디터로 조절한다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "UI Sound"))
class APOCALYPSESURVIVAL_API UASUISoundSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASUISoundSettings();

	UPROPERTY(Config, EditAnywhere, Category = "Inventory")
	FASSoundVariationSet InventoryOpen;

	UPROPERTY(Config, EditAnywhere, Category = "Inventory")
	FASSoundVariationSet InventoryClose;

	UPROPERTY(Config, EditAnywhere, Category = "Crafting")
	FASSoundVariationSet CraftingOpen;

	UPROPERTY(Config, EditAnywhere, Category = "Crafting")
	FASSoundVariationSet CraftingClose;

	/** 제작에 성공했을 때. */
	UPROPERTY(Config, EditAnywhere, Category = "Crafting")
	FASSoundVariationSet CraftingSuccess;
};
