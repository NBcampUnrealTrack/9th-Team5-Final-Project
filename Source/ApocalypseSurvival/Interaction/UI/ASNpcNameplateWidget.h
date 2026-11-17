#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASNpcNameplateWidget.generated.h"

class UTextBlock;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASNpcNameplateWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetNpcText(const FText& Name, const FText& Role);
	void SetNpcActor(AActor* Npc);
protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> RoleText;
private:
	TWeakObjectPtr<AActor> NpcActor;
};
