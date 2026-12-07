#pragma once

#include "NativeGameplayTags.h"

/** 속성 상태이상이 대상 ASC에 붙이는 태그. */
namespace ASGameplayTags
{
	/** 화상(불). 일정 시간 주기 피해. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Debuff_Element_Burn);

	/** 빙결(얼음). 이동·공격 정지. 엘리트·보스는 받지 않는다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Debuff_Element_Frozen);

	/** 표식(빛). 받는 피해 증가. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Debuff_Element_Marked);

	/** 약화(어둠). 주는 피해 감소. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Debuff_Element_Weakened);
	
	
	/** 독. 원거리 몬스터 투사체 등이 거는 지속 체력 피해 상태. 기존 GE_SpiderPoison에 에디터 커맨드렛으로 부여한다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Debuff_Poison);

	/** 빙결이 끝난 뒤 다시 빙결되지 않는 대기 상태. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_Element_Freeze);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_AmmoSlowMultiplier);

	/** 상태이상 이펙트용 GameplayCue. GCN 에셋은 에디터 작업 때 만든다. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Element_Burn);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Element_Frozen);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Element_Marked);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Element_Weakened);
}
