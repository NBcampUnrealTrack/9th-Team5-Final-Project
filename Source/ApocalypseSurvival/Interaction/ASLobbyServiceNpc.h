#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/ASInteractable.h"
#include "ASLobbyServiceNpc.generated.h"

class UStaticMeshComponent;
class UUserWidget;
class UASNpcNameplateComponent;

UENUM(BlueprintType)
enum class EASLobbyService : uint8 { Modules, Characters, Matchmaking };

/** Uses the same click-to-approach interaction path as quest NPCs. */
UCLASS()
class APOCALYPSESURVIVAL_API AASLobbyServiceNpc : public AActor, public IASInteractable
{
	GENERATED_BODY()
public:
	AASLobbyServiceNpc();
	virtual void OnConstruction(const FTransform& Transform) override;
	UFUNCTION(BlueprintPure, Category = "Lobby")
	FText GetServiceLabel() const;
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void RefreshNameplate();
	virtual bool CanInteract_Implementation(AActor* Interactor) const override;
	virtual void Interact_Implementation(AActor* Interactor) override;
	virtual FVector GetInteractionLocation_Implementation() const override { return GetActorLocation(); }
	virtual float GetInteractionRange_Implementation() const override { return InteractionRange; }
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lobby")
	EASLobbyService Service = EASLobbyService::Matchmaking;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lobby")
	FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lobby", meta = (ClampMin = "1"))
	float InteractionRange = 250.f;
	/** Overrides the default window configured on the private lobby GameMode. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lobby|UI")
	TSubclassOf<UUserWidget> WidgetClass;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lobby")
	TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lobby|Nameplate")
	TObjectPtr<UASNpcNameplateComponent> Nameplate;
protected:
	virtual void BeginPlay() override;
};
