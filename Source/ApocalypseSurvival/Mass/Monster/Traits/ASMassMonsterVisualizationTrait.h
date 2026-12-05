#pragma once

#include "CoreMinimal.h"
#include "MassMovableVisualizationTrait.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "ASMassMonsterVisualizationTrait.generated.h"

/** 일반 Mass 몬스터를 Movable ISM으로 표시하는 프로젝트 전용 Visualization Trait. */
UCLASS(meta = (DisplayName = "AS Mass Monster Visualization"))
class APOCALYPSESURVIVAL_API UASMassMonsterVisualizationTrait : public UMassMovableVisualizationTrait
{
	GENERATED_BODY()

public:
	UASMassMonsterVisualizationTrait();

protected:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	/** 종류별 Skeletal 리소스와 VAT 데이터. 원거리 메시와 머티리얼은 Static Mesh Instance Desc에 설정한다. */
	UPROPERTY(EditAnywhere, Category = "Mass|Visual")
	FASMassMonsterPresentationConfigFragment SkeletalPresentation;

	mutable bool bWarnedAboutActorRepresentation = false;
};
