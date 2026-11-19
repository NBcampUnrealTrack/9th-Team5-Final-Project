#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Quests/Data/ASQuestNpcIndicator.h"
#include "ASNpcNameplateWidget.generated.h"

class UTextBlock;
class UASQuestComponent;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASNpcNameplateWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetNpcText(const FText& Name, const FText& Role);
	void SetNpcActor(AActor* Npc);
	EASQuestNpcIndicator GetQuestIndicator() const { return QuestIndicator; }
protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> RoleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> QuestIndicatorText;
private:
	void BindLocalQuests();
	UFUNCTION() void RefreshQuestIndicator();
	TWeakObjectPtr<AActor> NpcActor;
	TWeakObjectPtr<UASQuestComponent> LocalQuests;
	FTimerHandle BindRetryTimer;
	EASQuestNpcIndicator QuestIndicator = EASQuestNpcIndicator::None;
};
