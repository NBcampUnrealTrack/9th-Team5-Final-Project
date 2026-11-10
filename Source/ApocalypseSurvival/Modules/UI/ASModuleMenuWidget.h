#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleMenuWidget.generated.h"

class SVerticalBox;
class SScrollBox;
class UTexture2D;
struct FSlateBrush;
class UASModuleCollectionSubsystem;
class UASModuleComponent;
class AASLobbyGameState;
class UASModuleLoadoutWidget;
class UASPlayerProfileComponent;

/** Editable local collection in the waiting lobby; replicated equipment overview during a run. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASModuleMenuWidget(const FObjectInitializer& Initializer);
	UFUNCTION(BlueprintPure, Category = "Modules|UI")
	UASModuleLoadoutWidget* GetLoadoutWidget() const { return LoadoutWidget; }
	UFUNCTION(BlueprintCallable, Category = "Modules|UI")
	void SelectModule(FGuid InstanceId);
	UFUNCTION(BlueprintPure, Category = "Modules|UI")
	FGuid GetSelectedModuleId() const { return SelectedModuleId; }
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
	void SelectSlot(int32 SlotIndex);
	bool CanEquipSelectedModule() const;
	void EquipSelectedModule();
	void Equip(FGuid InstanceId);
	void Close();
	FText Describe(const FASModuleInstanceData& Instance) const;
	TArray<FASModuleInstanceData> GetDisplayedLoadout() const;
	const FSlateBrush* GetModuleIcon(FName ModuleId);
	TSharedPtr<SVerticalBox> Content;
	TSharedPtr<SScrollBox> InventoryScroll;
	TMap<FName, TSharedPtr<FSlateBrush>> IconBrushes;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> IconTextures;
	UPROPERTY(Transient) TObjectPtr<UASModuleLoadoutWidget> LoadoutWidget;
	TWeakObjectPtr<UASModuleCollectionSubsystem> Collection;
	TWeakObjectPtr<UASModuleComponent> Modules;
	TWeakObjectPtr<AASLobbyGameState> Lobby;
	TWeakObjectPtr<UASPlayerProfileComponent> Profile;
	int32 SelectedSlot = 0;
	FGuid SelectedModuleId;
	FText Error;
};
