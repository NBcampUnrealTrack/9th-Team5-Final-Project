#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASIndicatorBuildingDepthSubsystem.generated.h"

class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

/** Supplies environment occluder depth to ground telegraphs without modifying the character stencil buffer. */
UCLASS()
class UASIndicatorBuildingDepthSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void BindIndicator(UPrimitiveComponent& Indicator, UMaterialInstanceDynamic& Material);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual bool IsTickable() const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	bool EnsureCapture();
	void UpdateCapture();
	void SetDepthEnabled(bool bEnabled);

	UPROPERTY(Transient)
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> DepthTarget;

	TMap<TWeakObjectPtr<UPrimitiveComponent>, TWeakObjectPtr<UMaterialInstanceDynamic>> Indicators;
	TOptional<uint64> LastBindingFrame;
	bool bDepthEnabled = false;
};
