#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"

#include "Animation/AnimSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterPresentationTypes)

UAnimSequence* FASMassMonsterPresentationConfigFragment::GetAnimation(const EASMassMonsterVATClip Clip) const
{
	switch (Clip)
	{
	case EASMassMonsterVATClip::Idle: return IdleAnimation.Get();
	case EASMassMonsterVATClip::Walk: return WalkAnimation.Get();
	case EASMassMonsterVATClip::Attack: return AttackAnimation.Get();
	case EASMassMonsterVATClip::Death: return DeathAnimation.Get();
	case EASMassMonsterVATClip::Run: return RunAnimation.Get();
	case EASMassMonsterVATClip::DownedLoop: return DownedLoopAnimation.Get();
	case EASMassMonsterVATClip::GetUp: return GetUpAnimation.Get();
	case EASMassMonsterVATClip::Cast: return CastAnimation.Get();
	}
	return nullptr;
}

int32 FASMassMonsterPresentationConfigFragment::GetVATAnimationIndex(const EASMassMonsterVATClip Clip) const
{
	if (Clip <= EASMassMonsterVATClip::Death)
	{
		return static_cast<int32>(Clip);
	}
	if (!GetAnimation(Clip))
	{
		return INDEX_NONE;
	}
	int32 Index = static_cast<int32>(EASMassMonsterVATClip::Run);
	for (int32 Value = Index; Value < static_cast<int32>(Clip); ++Value)
	{
		Index += GetAnimation(static_cast<EASMassMonsterVATClip>(Value)) != nullptr;
	}
	return Index;
}
