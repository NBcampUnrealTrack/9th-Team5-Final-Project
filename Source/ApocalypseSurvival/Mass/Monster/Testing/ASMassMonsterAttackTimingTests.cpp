#include "Misc/AutomationTest.h"

#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterAttackTimingRequestTest,
	"AS.Mass.Monster.AttackTiming.RequestLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterAttackTimingRequestTest::RunTest(const FString& Parameters)
{
	const FMassEntityHandle Entity(12, 1);
	FASTargetHandle FirstTarget;
	FirstTarget.Id = 1;
	FirstTarget.Generation = 1;
	FASTargetHandle SecondTarget = FirstTarget;
	SecondTarget.Id = 2;
	FASMassMonsterAttackTimingFragment Timing;

	Timing.Request(Entity, FirstTarget, 10.0, 0.16f, 0.55f);
	const double FirstReadyAt = Timing.EligibleAt;
	TestTrue(TEXT("첫 공격 요청은 초기 지연 범위 안에 있다."), FirstReadyAt >= 10.0 && FirstReadyAt <= 10.16);
	Timing.Request(Entity, FirstTarget, 10.25, 0.16f, 0.55f);
	TestEqual(TEXT("같은 타깃의 재요청은 대기 순서를 유지한다."), Timing.EligibleAt, FirstReadyAt);

	Timing.Request(Entity, SecondTarget, 10.5, 0.16f, 0.55f);
	TestEqual(TEXT("타깃을 바꾸면 새 요청의 대기 시각을 기록한다."), Timing.EligibleAt, 10.5);
	Timing.ClearRequest();
	TestFalse(TEXT("자격을 잃은 요청은 남아 있지 않다."), Timing.Target.IsValid() || Timing.bRequested);
	Timing.Request(Entity, FirstTarget, 10.75, 0.16f, 0.55f);
	TestEqual(TEXT("초기 지연은 개체에 한 번만 적용한다."), Timing.EligibleAt, 10.75);

	bool bHasDifferentCooldown = false;
	const float FirstCooldown = ASMassMonsterAttackTiming::GetCooldown(Entity, 0, 1.0f, 0.12f);
	for (uint8 Sequence = 1; Sequence < 16; ++Sequence)
	{
		const float Cooldown = ASMassMonsterAttackTiming::GetCooldown(Entity, Sequence, 1.0f, 0.12f);
		TestTrue(TEXT("쿨다운 편차는 설정한 범위에 머문다."), Cooldown >= 0.88f && Cooldown <= 1.12f);
		bHasDifferentCooldown |= !FMath::IsNearlyEqual(Cooldown, FirstCooldown);
	}
	TestTrue(TEXT("연속 공격에 동일한 쿨다운만 적용되지 않는다."), bHasDifferentCooldown);
	TestEqual(TEXT("편차를 0으로 설정하면 기본 쿨다운이다."),
		ASMassMonsterAttackTiming::GetCooldown(Entity, 8, 1.0f, 0.0f), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FASMassMonsterAttackTimingBurstTest,
	"AS.Mass.Monster.AttackTiming.BurstDeferral",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterAttackTimingBurstTest::RunTest(const FString& Parameters)
{
	using namespace ASMassMonsterAttackTiming;
	constexpr int32 BaselinePerFrame = 12;
	constexpr double TestMaxDeferralSeconds = 0.16;
	constexpr float FrameSeconds = 1.0f / 60.0f;

	TArray<FStartRequest> Requests;
	for (int32 Index = 200; Index > 0; --Index)
	{
		Requests.Add({FMassEntityHandle(Index, Index), 10.0});
	}
	Requests.Last().EligibleAt = 9.95;
	const int32 InitialStarts = GetStartCount(Requests, 10.0, FrameSeconds, BaselinePerFrame, TestMaxDeferralSeconds);
	TestTrue(TEXT("200개 동시 요청은 여러 프레임에 분산한다."), InitialStarts > BaselinePerFrame && InitialStarts < 200);
	TestEqual(TEXT("먼저 기다린 요청을 우선한다."), Requests[0].Entity.Index, 1);

	for (int32 Frame = 0; !Requests.IsEmpty() && Frame <= 9; ++Frame)
	{
		const double Now = 10.0 + static_cast<double>(Frame) * FrameSeconds;
		const int32 Starts = GetStartCount(Requests, Now, FrameSeconds, BaselinePerFrame, TestMaxDeferralSeconds);
		Requests.RemoveAt(0, Starts, EAllowShrinking::No);
	}
	TestTrue(TEXT("동시 요청 200개가 0.16초 이내에 모두 시작한다."), Requests.IsEmpty());

	Requests.SetNum(40);
	TestEqual(TEXT("긴 프레임 지연 후 만료된 요청을 계속 대기시키지 않는다."),
		GetStartCount(Requests, 0.20, FrameSeconds, BaselinePerFrame, TestMaxDeferralSeconds), 40);
	return true;
}

#endif
