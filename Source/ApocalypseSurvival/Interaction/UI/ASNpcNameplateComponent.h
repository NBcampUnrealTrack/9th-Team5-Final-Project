#pragma once
#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "ASNpcNameplateComponent.generated.h"

class UASNpcNameplateWidget;

/** Camera-facing screen label, positioned above the attached mesh's actual bounds. */
UCLASS(ClassGroup = (UI), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASNpcNameplateComponent : public UWidgetComponent
{
	GENERATED_BODY()
public:
	UASNpcNameplateComponent();
	UFUNCTION(BlueprintCallable, Category = "NPC|Nameplate")
	void SetNpcText(const FText& Name, const FText& Role);
	UFUNCTION(BlueprintCallable, Category = "NPC|Nameplate")
	void RefreshAnchor();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NPC|Nameplate", meta = (ClampMin = "0", Units = "cm"))
	float HeightAboveMesh = 28.f;
protected:
	virtual void BeginPlay() override;
private:
	UPROPERTY() TSoftClassPtr<UASNpcNameplateWidget> DefaultNameplateClass;
	FText NpcName;
	FText NpcRole;
	void RefreshWidget();
};
