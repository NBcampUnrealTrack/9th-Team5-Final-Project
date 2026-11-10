#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleMenuWidget.generated.h"

class SVerticalBox;
class UASModuleCollectionSubsystem;
class UASModuleComponent;
class AASLobbyGameState;
class UASModuleLoadoutWidget;

/** Editable local collection in the waiting lobby; replicated equipment overview during a run. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASModuleMenuWidget(const FObjectInitializer& Initializer);
	UFUNCTION(BlueprintPure, Category = "Modules|UI")
	UASModuleLoadoutWidget* GetLoadoutWidget() const { return LoadoutWidget; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
	void ObserveSources();
	UFUNCTION() void Refresh();
	void Equip(FGuid InstanceId);
	void Close();
	FText Describe(const FASModuleInstanceData& Instance) const;
	TSharedPtr<SVerticalBox> Content;
	UPROPERTY(Transient) TObjectPtr<UASModuleLoadoutWidget> LoadoutWidget;
	TWeakObjectPtr<UASModuleCollectionSubsystem> Collection;
	TWeakObjectPtr<UASModuleComponent> Modules;
	TWeakObjectPtr<AASLobbyGameState> Lobby;
	int32 SelectedSlot = 0;
	FText Error;
};
