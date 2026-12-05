#pragma once

#include "CoreMinimal.h"

class UBlueprint;
class UASMonsterDefinition;
class UASHumanoidBossPatternSet;

int32 AuthorHumanoidGiant(const FString& Base, UBlueprint* Boss, UASMonsterDefinition* Definition, UASHumanoidBossPatternSet* Patterns);
int32 AuthorHumanoidPhases(const FString& Base, UBlueprint* Boss, UASMonsterDefinition* Definition, UASHumanoidBossPatternSet* Patterns);
int32 AuthorHumanoidSpecials(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns);
int32 RepairHumanoidMontageSlots(const FString& Base);
int32 ConfigureHumanoidJumpCurve(const FString& Base, UASHumanoidBossPatternSet* Patterns);
int32 ConfigureHumanoidFacingAndCharge(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidSpiderCharge(const FString& Base, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidChargeRange(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidChargePlayback(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidUppercutCircle(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidChargedLeap(const FString& Base, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidPhaseOneTuning(const FString& Base, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidMeleePressure(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidBasicCenterRange(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidPending(const FString& Base, UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidFrameTiming(const FString& Base, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidLeapApproach(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidBasicTempo(UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidLowLeap(const FString& Base, UASHumanoidBossPatternSet* Patterns);

/** 돌진이 벽에 막혔을 때 쓰는 기절 몽타주(AM_Giant_WallStun)를 Hurt 시퀀스로 만든다. 이미 있으면 그대로 둔다. */
int32 AuthorHumanoidWallStunMontage(const FString& Base);

/** BP_HumanoidBoss의 HumanoidPhases에 AM_Giant_Death를 넣고, 몽타주가 끝까지 재생되도록 Death Despawn Delay를 늘린다. */
int32 ApplyHumanoidDeathMontage(const FString& Base);

int32 ConfigureHumanoidDistanceTuning(const FString& Base, UASHumanoidBossPatternSet* Patterns);

int32 PrepareHumanoidMechatitanSkeleton();
int32 ApplyHumanoidMechatitanRetarget(const FString& Base);

int32 RestoreHumanoidMechatitanFingerAnimation();

/** Mechatitan retarget sequence hand and finger rotations are aligned to Manny. Tolerance is in degrees. */
int32 AlignHumanoidMechatitanHands(float ToleranceDeg = 3.0f);

/** Fixes every Mechatitan finger bone to a constant fist pose built from the 2H idle grip. CurlScale multiplies the grip curl (1 = grip, valid 0 < scale <= 2). bLockWrist also fixes hand_l/hand_r to the mesh reference-pose rotation. Originals go to Saved/MechatitanFistBackup. */
int32 SetHumanoidMechatitanFistPose(float CurlScale = 1.0f, bool bLockWrist = false);

/** Puts every Mechatitan retarget sequence back to the state saved in Saved/MechatitanHandAlignBackup (before hand alignment, fist and wrist lock). */
int32 RestoreHumanoidMechatitanOriginalHands();

int32 ConfigureHumanoidCombatTuning(UBlueprint* Boss, UASHumanoidBossPatternSet* Patterns);

int32 ConfigureHumanoidCastRanges(UASHumanoidBossPatternSet* Patterns);
