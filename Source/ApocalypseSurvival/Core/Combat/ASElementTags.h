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
}