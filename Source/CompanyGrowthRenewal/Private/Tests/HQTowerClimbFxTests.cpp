#include "Misc/AutomationTest.h"
#include "Utils/HQTowerClimbFxMath.h"
#include "Engine/Texture2D.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "UI/Element/HQ/HQCelebrationRewardText.h"

#if WITH_DEV_AUTOMATION_TESTS

// 유니티 빌드에서 이름이 이웃 파일로 새지 않도록 테스트를 수학 네임스페이스 안에 둔다.
namespace HQTowerClimbFx
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationTimelineDefaultTest,
	"CGR.HQCelebration.Timeline.Default",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationTimelineDefaultTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	TestNearlyEqual(TEXT("ClimbStart"), TL.ClimbStart, 0.18f, 1e-3f);
	TestNearlyEqual(TEXT("ClimbEnd"), TL.ClimbEnd, 0.63f, 1e-3f);
	TestNearlyEqual(TEXT("Impact"), TL.Impact, 0.87f, 1e-3f);
	TestNearlyEqual(TEXT("PullStart"), TL.PullStart, 1.03f, 1e-3f);
	TestNearlyEqual(TEXT("PullEnd"), TL.PullEnd, 1.67f, 1e-3f);
	TestNearlyEqual(TEXT("TitleStart"), TL.TitleStart, 1.11f, 1e-3f);
	TestNearlyEqual(TEXT("LastLand"), TL.LastLand, 1.67f, 1e-3f);
	TestNearlyEqual(TEXT("PlaqueIn"), TL.PlaqueIn, 1.37f, 1e-3f);
	TestNearlyEqual(TEXT("Roll"), TL.Roll, 1.67f, 1e-3f);
	TestNearlyEqual(TEXT("RewardsStart"), TL.RewardsStart, 1.79f, 1e-3f);
	TestNearlyEqual(TEXT("TouchAt"), TL.TouchAt, 2.67f, 1e-3f);
	TestNearlyEqual(TEXT("빈 칸 높이 SlotY"), SlotY, -1042.f, 1e-3f);
	TestNearlyEqual(TEXT("카메라 꼭대기 CamTop"), CamTop, 1662.f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationTimelineRankAndClimbTest,
	"CGR.HQCelebration.Timeline.RankAndClimb",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationTimelineRankAndClimbTest::RunTest(const FString& Parameters)
{
	TestNearlyEqual(TEXT("RANK UP! 8글자"), MakeTimeline(0.45f, 8, true).LastLand, 1.625f, 1e-3f);
	TestNearlyEqual(TEXT("한 글자씩 끔"), MakeTimeline(0.45f, 9, false).LastLand, 1.31f, 1e-3f);
	TestNearlyEqual(TEXT("올라가기 0.25초"), MakeTimeline(0.25f, 9, true).Impact, 0.67f, 1e-3f);
	TestNearlyEqual(TEXT("올라가기 0.9초"), MakeTimeline(0.9f, 9, true).Impact, 1.32f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationCameraEndpointsTest,
	"CGR.HQCelebration.Camera.Endpoints",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationCameraEndpointsTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	const FCameraPose Lobby = CameraAt(TL, 0.f);
	TestNearlyEqual(TEXT("시작 = 로비 이동 0"), Lobby.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("시작 배율 1"), Lobby.Scale, 1.f, 1e-3f);
	const FCameraPose Top = CameraAt(TL, TL.ClimbEnd);
	TestNearlyEqual(TEXT("올라가기 끝 = 꼭대기 1662"), Top.OffsetY, 1662.f, 1e-3f);
	TestNearlyEqual(TEXT("올라가는 동안 배율 1"), Top.Scale, 1.f, 1e-3f);
	const FCameraPose Pulled = CameraAt(TL, TL.PullEnd);
	TestNearlyEqual(TEXT("뒤로 빠진 끝 이동 0"), Pulled.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("뒤로 빠진 끝 배율 0.30"), Pulled.Scale, 0.30f, 1e-3f);
	const FCameraPose Late = CameraAt(TL, 10.f);
	TestNearlyEqual(TEXT("끝난 뒤 이동 0"), Late.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("끝난 뒤 배율 0.30"), Late.Scale, 0.30f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationSquashTest,
	"CGR.HQCelebration.Squash.NeverAboveOne",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationSquashTest::RunTest(const FString& Parameters)
{
	for (const float Amp : { TowerSquashAmp, LetterSquashAmp })
	{
		bool bInRange = true;
		for (int32 Step = 0; Step <= 1000; ++Step)
		{
			const float Value = Squash(Step * 0.001f, Amp);
			bInRange &= Value <= 1.f && Value >= 1.f - Amp;
		}
		TestTrue(TEXT("눌림은 1 이하, 1-Amp 이상"), bInRange);
		TestEqual(TEXT("착지 전에는 1"), Squash(-0.1f, Amp), 1.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationLettersTest,
	"CGR.HQCelebration.Letters",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationLettersTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	TestFalse(TEXT("제목 시작 전에는 숨김"), LetterAt(TL, TL.TitleStart - 0.01f, 0, true).bVisible);
	for (int32 Letter = 0; Letter < 9; ++Letter)
	{
		const float Land = TL.TitleStart + Letter * LetterGap + LetterFall;
		TestNearlyEqual(TEXT("착지 순간 제자리"), LetterAt(TL, Land, Letter, true).OffsetY, 0.f, 1e-3f);
		TestNearlyEqual(TEXT("착지 0.2초 전 = 위 밖 -430"), LetterAt(TL, Land - LetterFall, Letter, true).OffsetY, -430.f, 1e-3f);
	}
	bool bSameOffset = true;
	bool bNeverAboveOne = true;
	for (int32 Step = 0; Step <= 400; ++Step)
	{
		const float T = Step * 0.01f;
		const float FirstOffset = LetterAt(TL, T, 0, false).OffsetY;
		for (int32 Letter = 0; Letter < 9; ++Letter)
		{
			bSameOffset &= LetterAt(TL, T, Letter, false).OffsetY == FirstOffset;
			bNeverAboveOne &= LetterAt(TL, T, Letter, true).ScaleY <= 1.f && LetterAt(TL, T, Letter, false).ScaleY <= 1.f;
		}
	}
	TestTrue(TEXT("한꺼번에 떨어지면 모든 글자 높이가 같다"), bSameOffset);
	TestTrue(TEXT("글자 세로 배율은 1 이하"), bNeverAboveOne);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationRollTest,
	"CGR.HQCelebration.Roll.EndState",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationRollTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	const FRoll Done = RollAt(TL, TL.Roll + 0.24f);
	TestNearlyEqual(TEXT("옛 숫자 사라짐"), Done.OldOpacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("새 숫자 제자리"), Done.NewOffsetY, 0.f, 1e-3f);
	TestTrue(TEXT("새 숫자 보임"), Done.bNewVisible);
	TestFalse(TEXT("넘기기 전에는 새 숫자 숨김"), RollAt(TL, TL.Roll - 0.01f).bNewVisible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationBurstTest,
	"CGR.HQCelebration.Burst.Window",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationBurstTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	const FBurst After = BurstAt(TL, TL.LastLand + 0.5f);
	TestNearlyEqual(TEXT("0.5초 뒤 빛 번짐 정리"), After.BloomOpacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("0.5초 뒤 고리 정리"), After.RingOpacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("0.06초에 빛 번짐 최고 0.85"), BurstAt(TL, TL.LastLand + 0.06f).BloomOpacity, 0.85f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationParticlesTest,
	"CGR.HQCelebration.Particles",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationParticlesTest::RunTest(const FString& Parameters)
{
	const FVector2D Origin(1280.f, SlotY);
	const float ContactW = TowerFrontW + SideDepth;
	constexpr float Strength = 1.9f;
	constexpr int32 Seed = 71;
	auto SamePose = [](const FParticlePose& A, const FParticlePose& B)
	{
		return A.Position == B.Position && A.Scale == B.Scale && A.Opacity == B.Opacity
			&& A.AngleDeg == B.AngleDeg && A.LengthScale == B.LengthScale;
	};
	for (int32 Index = 0; Index < 10; ++Index)
	{
		TestTrue(TEXT("먼지: 같은 인자 = 같은 결과"), SamePose(DustAt(Index, 0.2f, Origin, ContactW, Strength, Seed),
			DustAt(Index, 0.2f, Origin, ContactW, Strength, Seed)));
		TestTrue(TEXT("먼지: 수명 중에는 보임"), DustAt(Index, 0.3f, Origin, ContactW, Strength, Seed).Opacity > 0.f);
		TestEqual(TEXT("먼지: 0.6초 수명 뒤 사라짐"), DustAt(Index, 0.61f, Origin, ContactW, Strength, Seed).Opacity, 0.f);
		TestEqual(TEXT("먼지: 착지 전에는 없음"), DustAt(Index, -0.01f, Origin, ContactW, Strength, Seed).Opacity, 0.f);
	}
	for (int32 Index = 0; Index < 16; ++Index)
	{
		const FParticlePose Spark = SparkAt(Index, 0.2f, Origin, ContactW, Strength, Seed);
		TestTrue(TEXT("불꽃: 같은 인자 = 같은 결과"), SamePose(Spark, SparkAt(Index, 0.2f, Origin, ContactW, Strength, Seed)));
		TestTrue(TEXT("불꽃: 수명 중에는 보임"), Spark.Opacity > 0.f);
		TestTrue(TEXT("불꽃: 위쪽 -170~-10도"), Spark.AngleDeg >= -170.f && Spark.AngleDeg <= -10.f);
		TestEqual(TEXT("불꽃: 0.42초 수명 뒤 사라짐"), SparkAt(Index, 0.43f, Origin, ContactW, Strength, Seed).Opacity, 0.f);
		TestEqual(TEXT("불꽃: 착지 전에는 없음"), SparkAt(Index, -0.01f, Origin, ContactW, Strength, Seed).Opacity, 0.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationParticleSpreadTest,
	"CGR.HQCelebration.ParticleSpread",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationParticleSpreadTest::RunTest(const FString& Parameters)
{
	const FVector2D Origin(0.f, SlotY);
	const float ContactW = TowerFrontW + SideDepth;
	constexpr float Strength = 1.9f;
	// 출발 지연 = 처음 보이는 시각(진행도 0 에서 바로 보인다)
	auto FirstVisible = [](auto&& PoseAtAge)
	{
		for (float Age = 0.f; Age < 0.1f; Age += 0.0005f)
		{
			if (PoseAtAge(Age).Opacity > 0.f) return Age;
		}
		return 1.f;
	};
	for (const int32 Seed : { 71, 404 })
	{
		float MinAngle = 0.f, MaxAngle = -180.f;
		float MinSparkDelay = 1.f, MaxSparkDelay = 0.f;
		for (int32 Index = 0; Index < 16; ++Index)
		{
			const float Angle = SparkAt(Index, 0.2f, Origin, ContactW, Strength, Seed).AngleDeg;
			MinAngle = FMath::Min(MinAngle, Angle);
			MaxAngle = FMath::Max(MaxAngle, Angle);
			const float Delay = FirstVisible([&](float Age) { return SparkAt(Index, Age, Origin, ContactW, Strength, Seed); });
			MinSparkDelay = FMath::Min(MinSparkDelay, Delay);
			MaxSparkDelay = FMath::Max(MaxSparkDelay, Delay);
		}
		TestTrue(*FString::Printf(TEXT("시드 %d 불꽃 각도가 왼쪽 끝까지 퍼짐 (최소 %.1f)"), Seed, MinAngle), MinAngle < -130.f);
		TestTrue(*FString::Printf(TEXT("시드 %d 불꽃 각도가 오른쪽 끝까지 퍼짐 (최대 %.1f)"), Seed, MaxAngle), MaxAngle > -50.f);
		TestTrue(*FString::Printf(TEXT("시드 %d 불꽃 출발 지연이 흩어짐"), Seed), MaxSparkDelay - MinSparkDelay > 0.02f);

		float MinDustDelay = 1.f, MaxDustDelay = 0.f;
		bool bSizeAscending = true;
		float PrevSize = 0.f;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			const float Delay = FirstVisible([&](float Age) { return DustAt(Index, Age, Origin, ContactW, Strength, Seed); });
			MinDustDelay = FMath::Min(MinDustDelay, Delay);
			MaxDustDelay = FMath::Max(MaxDustDelay, Delay);
			// 수명 끝 직전엔 진행 곡선이 1 에 붙어 Scale = 지름/기준
			const float Size = DustAt(Index, 0.59f, Origin, ContactW, Strength, Seed).Scale;
			TestTrue(*FString::Printf(TEXT("시드 %d 먼지 %d 렌더 배율 1 이하"), Seed, Index), Size > 0.f && Size <= 1.f);
			bSizeAscending &= Index == 0 || Size >= PrevSize;
			PrevSize = Size;
		}
		TestTrue(*FString::Printf(TEXT("시드 %d 먼지 출발 지연이 흩어짐"), Seed), MaxDustDelay - MinDustDelay > 0.03f);
		TestFalse(*FString::Printf(TEXT("시드 %d 먼지 크기가 번호 순으로 커지지 않음"), Seed), bSizeAscending);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationIntroCompleteTest,
	"CGR.HQCelebration.IntroComplete",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationIntroCompleteTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	TestNearlyEqual(TEXT("완료 시각 2.67초"), TL.TouchAt, 2.67f, 1e-3f);
	TestFalse(TEXT("완료 직전은 아직 연출 중"), IsIntroComplete(TL, TL.TouchAt - 1e-4f));
	TestTrue(TEXT("완료 시각부터 완료"), IsIntroComplete(TL, TL.TouchAt));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationRestEndpointsTest,
	"CGR.HQCelebration.Rest.Endpoints",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationRestEndpointsTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	TestFalse(TEXT("새 층은 올라가기 끝까지 숨김"), IsTopPieceVisible(TL, TL.ClimbEnd));
	TestTrue(TEXT("새 층은 착지 때 보임"), IsTopPieceVisible(TL, TL.Impact));
	TestNearlyEqual(TEXT("새 층 낙하 시작 = 위 밖 -1500"), TopPieceOffsetY(TL, TL.ClimbEnd + 0.02f), TopPieceDropFrom, 1e-3f);
	TestNearlyEqual(TEXT("새 층 착지 = 제자리"), TopPieceOffsetY(TL, TL.Impact), 0.f, 1e-3f);
	TestNearlyEqual(TEXT("창문은 착지 전 꺼짐"), WindowAlpha(TL, TL.Impact, 0), 0.f, 1e-3f);
	TestNearlyEqual(TEXT("마지막 창문은 착지 0.46초 뒤 켜짐"), WindowAlpha(TL, TL.Impact + 0.46f, 7), 1.f, 1e-3f);
	TestTrue(TEXT("흔들림은 착지 전 0"), Shake(-0.01f, ImpactShake).IsZero());
	TestTrue(TEXT("흔들림은 0.45초 뒤 0"), Shake(0.46f, ImpactShake).IsZero());
	TestFalse(TEXT("흔들림은 착지 직후 움직임"), Shake(0.02f, ImpactShake).IsZero());
	const FFade Plaque = PlaqueAt(TL, TL.Roll + 0.3f);
	TestNearlyEqual(TEXT("명판 끝 불투명"), Plaque.Opacity, 1.f, 1e-3f);
	TestNearlyEqual(TEXT("명판 끝 제자리"), Plaque.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("명판 등장 전 투명"), PlaqueAt(TL, TL.PlaqueIn).Opacity, 0.f, 1e-3f);
	const FFade LastCard = RewardCardAt(TL, TL.RewardsStart + 3 * 0.08f + 0.3f, 3);
	TestNearlyEqual(TEXT("보상 카드 끝 불투명"), LastCard.Opacity, 1.f, 1e-3f);
	TestNearlyEqual(TEXT("보상 카드 끝 제자리"), LastCard.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("보상 카드 시작 = 아래 90"), RewardCardAt(TL, TL.RewardsStart, 0).OffsetY, RewardRise, 1e-3f);
	const FFade Eyebrow = EyebrowAt(TL, TL.LastLand + 0.3f);
	TestNearlyEqual(TEXT("위 작은 글 끝 불투명"), Eyebrow.Opacity, 1.f, 1e-3f);
	TestNearlyEqual(TEXT("위 작은 글 끝 제자리"), Eyebrow.OffsetY, 0.f, 1e-3f);
	TestFalse(TEXT("광택은 착지 직후 아직"), GlossActive(TL, TL.LastLand + 0.1f));
	TestTrue(TEXT("광택 지나가는 중"), GlossActive(TL, TL.LastLand + 0.3f));
	TestFalse(TEXT("광택 한 번으로 끝"), GlossActive(TL, TL.LastLand + 0.6f));
	TestNearlyEqual(TEXT("광택 시작 -0.25"), GlossSweep01(TL, TL.LastLand + 0.12f), -0.25f, 1e-3f);
	TestNearlyEqual(TEXT("광택 끝 1.25"), GlossSweep01(TL, TL.LastLand + 0.55f), 1.25f, 1e-3f);
	bool bStarWithinOne = true;
	for (int32 Step = 0; Step <= 300; ++Step)
	{
		for (int32 Star = 0; Star < 3; ++Star)
		{
			const FStarPose Pose = StarAt(TL, TL.LastLand + Step * 0.005f, Star);
			bStarWithinOne &= Pose.Scale <= 1.f && Pose.Opacity <= 1.f;
		}
	}
	TestTrue(TEXT("별 배율은 1 이하"), bStarWithinOne);
	TestNearlyEqual(TEXT("첫 별은 착지 0.3초 전 없음"), StarAt(TL, TL.LastLand + 0.29f, 0).Opacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("마지막 별은 1.2초 뒤 정리"), StarAt(TL, TL.LastLand + 1.21f, 2).Opacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("밤하늘 시작 투명"), SkyOpacity(0.f), 0.f, 1e-3f);
	TestNearlyEqual(TEXT("밤하늘 0.25초에 0.96"), SkyOpacity(0.25f), SkyMaxOpacity, 1e-3f);
	TestNearlyEqual(TEXT("도시 0.35초에 불투명"), CityOpacity(0.35f), 1.f, 1e-3f);
	TestNearlyEqual(TEXT("닫기 안내는 완료 전 투명"), TouchOpacity(TL, TL.TouchAt), 0.f, 1e-3f);
	TestTrue(TEXT("닫기 안내는 완료 뒤 나타남"), TouchOpacity(TL, TL.TouchAt + 0.5f) > 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationRewardCardTextTest,
	"CGR.HQCelebration.RewardCardText",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationRewardCardTextTest::RunTest(const FString& Parameters)
{
	using HQCelebrationReward::FCardText;
	using HQCelebrationReward::MakeCardText;
	auto MakeReward = [](EHQRewardSlotStyle Style, const TCHAR* Caption, const TCHAR* Count)
	{
		FHQRewardSlot Reward;
		Reward.Style = Style;
		Reward.Caption = FText::FromString(Caption);
		Reward.Count = FText::FromString(Count);
		return Reward;
	};

	const FCardText Industry = MakeCardText(MakeReward(EHQRewardSlotStyle::Industry, TEXT("전자"), TEXT("")));
	TestTrue(TEXT("업종 = 해금 카드"), Industry.bUnlock);
	TestEqual(TEXT("업종 작은 줄"), Industry.Small.ToString(), TEXT("새 업종"));
	TestEqual(TEXT("업종 큰 줄 = 이름"), Industry.Large.ToString(), TEXT("전자"));

	const FCardText FeatureCard = MakeCardText(MakeReward(EHQRewardSlotStyle::Feature, TEXT("월드맵"), TEXT("")));
	TestTrue(TEXT("기능 = 해금 카드"), FeatureCard.bUnlock);
	TestEqual(TEXT("기능 작은 줄"), FeatureCard.Small.ToString(), TEXT("새 기능"));
	TestEqual(TEXT("기능 큰 줄 = 이름"), FeatureCard.Large.ToString(), TEXT("월드맵"));

	const FCardText MenuCard = MakeCardText(MakeReward(EHQRewardSlotStyle::Menu, TEXT("스카이라인"), TEXT("")));
	TestTrue(TEXT("메뉴 = 해금 카드"), MenuCard.bUnlock);
	TestEqual(TEXT("메뉴 작은 줄"), MenuCard.Small.ToString(), TEXT("새 메뉴"));
	TestEqual(TEXT("메뉴 큰 줄 = 이름"), MenuCard.Large.ToString(), TEXT("스카이라인"));

	const FCardText Building = MakeCardText(MakeReward(EHQRewardSlotStyle::Building, TEXT("3칸 빌딩"), TEXT("2종")));
	TestTrue(TEXT("빌딩 = 해금 카드"), Building.bUnlock);
	TestEqual(TEXT("빌딩 작은 줄"), Building.Small.ToString(), TEXT("새 빌딩"));
	TestEqual(TEXT("빌딩 수량이 있으면 가운뎃점으로 잇는다"), Building.Large.ToString(), TEXT("3칸 빌딩 · 2종"));
	TestEqual(TEXT("빌딩 수량이 없으면 이름만"),
		MakeCardText(MakeReward(EHQRewardSlotStyle::Building, TEXT("3칸 빌딩"), TEXT(""))).Large.ToString(), TEXT("3칸 빌딩"));

	const FCardText Plain = MakeCardText(MakeReward(EHQRewardSlotStyle::Plain, TEXT("프리미엄 채용권"), TEXT("x1")));
	TestFalse(TEXT("아이템 = 어두운 카드"), Plain.bUnlock);
	TestEqual(TEXT("아이템 작은 줄 = 이름"), Plain.Small.ToString(), TEXT("프리미엄 채용권"));
	TestEqual(TEXT("아이템 큰 줄 = 수량"), Plain.Large.ToString(), TEXT("x1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationRewardCardIconFitTest,
	"CGR.HQCelebration.RewardCardIconFit",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationRewardCardIconFitTest::RunTest(const FString& Parameters)
{
	const FVector2D IconBox(96.f, 96.f);
	auto ExpectSize = [this](const TCHAR* What, const FVector2D& Actual, const FVector2D& Expected)
	{
		TestTrue(*FString::Printf(TEXT("%s (%.2f×%.2f)"), What, Actual.X, Actual.Y), Actual.Equals(Expected, 1e-3));
	};
	ExpectSize(TEXT("가로로 긴 그림은 폭을 칸에"), CGIconBrush::FitSizeInBox(FVector2D(200.f, 100.f), IconBox), FVector2D(96.f, 48.f));
	ExpectSize(TEXT("세로로 긴 그림은 높이를 칸에"), CGIconBrush::FitSizeInBox(FVector2D(100.f, 200.f), IconBox), FVector2D(48.f, 96.f));
	ExpectSize(TEXT("정사각은 칸 그대로"), CGIconBrush::FitSizeInBox(FVector2D(512.f, 512.f), IconBox), IconBox);
	ExpectSize(TEXT("원본 크기 0 이면 칸 그대로"), CGIconBrush::FitSizeInBox(FVector2D::ZeroVector, IconBox), IconBox);
	ExpectSize(TEXT("아이콘 없음 = 칸 그대로"), CGIconBrush::FitInBox(nullptr, IconBox), IconBox);
	const UTexture2D* WideTexture = UTexture2D::CreateTransient(200, 100);
	ExpectSize(TEXT("텍스처 실제 크기로 맞춤"), CGIconBrush::FitInBox(WideTexture, IconBox), FVector2D(96.f, 48.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationSkipThenCloseTest,
	"CGR.HQCelebration.SkipThenClose",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationSkipThenCloseTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("연출 중 첫 탭 → 끝 장면으로"), ResolveTap(0.5f, 2.67f, -1.f) == ETapResult::SkipToEnd);
	TestTrue(TEXT("건너뛴 직후(시계가 TouchAt 으로 점프) 연타 → 무시"), ResolveTap(2.67f, 2.67f, 0.5f) == ETapResult::Ignore);
	TestTrue(TEXT("건너뛴 시각을 TouchAt 으로 넘겨도 같은 프레임 연타 → 무시"), ResolveTap(2.67f, 2.67f, 2.67f) == ETapResult::Ignore);
	TestTrue(TEXT("건너뛰고 0.25초 지나면 → 닫기"), ResolveTap(2.95f, 2.67f, 2.67f) == ETapResult::Close);
	TestTrue(TEXT("끝까지 본 뒤 탭 → 닫기"), ResolveTap(3.0f, 2.67f, -1.f) == ETapResult::Close);
	TestTrue(TEXT("건너뛰지 않았으면 끝나는 순간부터 닫기"), ResolveTap(2.67f, 2.67f, -1.f) == ETapResult::Close);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationReduceMotionTest,
	"CGR.HQCelebration.ReduceMotion",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationReduceMotionTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline RT = MakeReducedTimeline();
	TestNearlyEqual(TEXT("TouchAt = 페이드 0.3초"), RT.TouchAt, 0.3f, 1e-3f);
	TestNearlyEqual(TEXT("닫기 안내 0초 = 0"), ReducedTouchOpacity(RT, 0.f), 0.f, 1e-4f);
	TestNearlyEqual(TEXT("닫기 안내 0.15초 = 절반(다른 요소와 같은 페이드)"), ReducedTouchOpacity(RT, 0.15f), ReducedFade(0.15f), 1e-4f);
	TestNearlyEqual(TEXT("닫기 안내 0.3초 = 1"), ReducedTouchOpacity(RT, 0.3f), 1.f, 1e-4f);
	TestNearlyEqual(TEXT("닫기 안내 끝 장면 맥동 = TouchOpacity"), ReducedTouchOpacity(RT, 1.3f), TouchOpacity(RT, 1.3f), 1e-4f);

	const FCameraPose Cam = CameraAt(RT, 0.f);
	TestNearlyEqual(TEXT("카메라 Y = 0"), Cam.OffsetY, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("카메라 배율 = 0.30"), Cam.Scale, 0.30f, 1e-3f);

	for (int32 LetterIndex = 0; LetterIndex < 9; ++LetterIndex)
	{
		const FLetterPose Flat = LetterAt(RT, 0.f, LetterIndex, false);
		const FLetterPose Staggered = LetterAt(RT, 0.f, LetterIndex, true);
		TestTrue(*FString::Printf(TEXT("글자 %d 보임"), LetterIndex), Flat.bVisible && Staggered.bVisible);
		TestNearlyEqual(*FString::Printf(TEXT("글자 %d 낙하 없음"), LetterIndex), Flat.OffsetY, 0.f, 1e-3f);
		TestNearlyEqual(*FString::Printf(TEXT("글자 %d 한 글자씩이어도 낙하 없음"), LetterIndex), Staggered.OffsetY, 0.f, 1e-3f);
		TestNearlyEqual(*FString::Printf(TEXT("글자 %d 눌림 없음"), LetterIndex), Staggered.ScaleY, 1.f, 1e-3f);
	}

	const FRoll Roll0 = RollAt(RT, 0.f);
	TestTrue(TEXT("명판 숫자 = 새 값"), Roll0.bNewVisible);
	TestNearlyEqual(TEXT("옛 숫자 숨김"), Roll0.OldOpacity, 0.f, 1e-3f);
	TestNearlyEqual(TEXT("새 숫자 제자리"), Roll0.NewOffsetY, 0.f, 1e-3f);

	TestTrue(TEXT("새 층 보임"), IsTopPieceVisible(RT, 0.f));
	TestNearlyEqual(TEXT("새 층 제자리"), TopPieceOffsetY(RT, 0.f), 0.f, 1e-3f);

	for (const float T : { 0.f, 0.1f, 0.3f, 1.f })
	{
		const FBurst Burst = BurstAt(RT, T);
		TestNearlyEqual(*FString::Printf(TEXT("착지 펑 빛 번짐 0 (t=%.2f)"), T), Burst.BloomOpacity, 0.f, 1e-4f);
		TestNearlyEqual(*FString::Printf(TEXT("착지 펑 고리 0 (t=%.2f)"), T), Burst.RingOpacity, 0.f, 1e-4f);
		for (int32 StarIndex = 0; StarIndex < 3; ++StarIndex)
		{
			TestNearlyEqual(*FString::Printf(TEXT("별 %d 없음 (t=%.2f)"), StarIndex, T), StarAt(RT, T, StarIndex).Opacity, 0.f, 1e-4f);
		}
		TestTrue(*FString::Printf(TEXT("흔들림 없음 (t=%.2f)"), T), Shake(T - RT.Impact, ImpactShake).IsNearlyZero(1e-3));
		TestNearlyEqual(*FString::Printf(TEXT("빌딩 눌림 없음 (t=%.2f)"), T), Squash(T - RT.Impact, TowerSquashAmp), 1.f, 1e-4f);
		TestFalse(*FString::Printf(TEXT("광택 없음 (t=%.2f)"), T), GlossActive(RT, T));
		for (int32 ParticleIndex = 0; ParticleIndex < 16; ++ParticleIndex)
		{
			TestNearlyEqual(*FString::Printf(TEXT("불꽃 %d 없음 (t=%.2f)"), ParticleIndex, T),
				SparkAt(ParticleIndex, T - RT.Impact, FVector2D::ZeroVector, 1066.f, 1.9f, 71).Opacity, 0.f, 1e-4f);
		}
		for (int32 ParticleIndex = 0; ParticleIndex < 10; ++ParticleIndex)
		{
			TestNearlyEqual(*FString::Printf(TEXT("먼지 %d 없음 (t=%.2f)"), ParticleIndex, T),
				DustAt(ParticleIndex, T - RT.Impact, FVector2D::ZeroVector, 1066.f, 1.9f, 71).Opacity, 0.f, 1e-4f);
		}
	}

	TestNearlyEqual(TEXT("페이드 시작 0"), ReducedFade(0.f), 0.f, 1e-4f);
	TestNearlyEqual(TEXT("페이드 0.3초에 끝"), ReducedFade(0.3f), 1.f, 1e-4f);
	TestFalse(TEXT("0.29초엔 아직 못 닫음"), IsIntroComplete(RT, 0.29f));
	TestTrue(TEXT("0.3초부터 닫기"), IsIntroComplete(RT, 0.3f));
	TestNearlyEqual(TEXT("정착 = 닫기 가능 시각"), SettleAt(RT), 0.3f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationBeaconTest,
	"CGR.HQCelebration.Beacon",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationBeaconTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline TL = MakeTimeline(DefaultClimbDur, 9, true);
	TestFalse(TEXT("착지 0.1초 뒤엔 아직 꺼짐"), BeaconAt(TL, TL.Impact + 0.1f).bOn);
	TestNearlyEqual(TEXT("꺼진 동안 빛 없음"), BeaconAt(TL, TL.Impact).GlowOpacity, 0.f, 1e-4f);
	const FBeaconPose JustOn = BeaconAt(TL, TL.Impact + 0.13f);
	TestTrue(TEXT("착지 0.12초 뒤 켜짐"), JustOn.bOn);
	TestTrue(TEXT("켜진 직후 빛이 가장 크다"), JustOn.GlowScale > 0.95f && JustOn.GlowScale <= 1.f);
	TestNearlyEqual(TEXT("맥동 끝 크기"), BeaconAt(TL, TL.Impact + 0.6f).GlowScale, BeaconGlowRestScale, 1e-3f);
	TestNearlyEqual(TEXT("맥동 뒤에도 켜진 빛 유지"), BeaconAt(TL, 10.f).GlowOpacity, BeaconGlowOpacity, 1e-4f);
	for (float T = 0.f; T <= 4.f; T += 0.01f)
	{
		if (BeaconAt(TL, T).GlowScale > 1.f)
		{
			AddError(FString::Printf(TEXT("신호등 빛이 1 을 넘음 t=%.2f"), T));
			break;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationSettleAtTest,
	"CGR.HQCelebration.SettleAt",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationSettleAtTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline Cases[] = {
		MakeTimeline(0.45f, 9, true), MakeTimeline(0.45f, 8, true),
		MakeTimeline(0.25f, 9, true), MakeTimeline(0.9f, 9, true), MakeTimeline(0.45f, 9, false) };
	int32 CaseIndex = -1;
	for (const FClimbTimeline& TL : Cases)
	{
		++CaseIndex;
		const float Settle = SettleAt(TL);
		TestTrue(*FString::Printf(TEXT("[%d] 정착 >= 닫기 가능"), CaseIndex), Settle >= TL.TouchAt);
		for (int32 StarIndex = 0; StarIndex < 3; ++StarIndex)
		{
			TestNearlyEqual(*FString::Printf(TEXT("[%d] 별 %d 끝남"), CaseIndex, StarIndex), StarAt(TL, Settle, StarIndex).Opacity, 0.f, 1e-4f);
		}
		const FBurst Burst = BurstAt(TL, Settle);
		TestNearlyEqual(*FString::Printf(TEXT("[%d] 착지 펑 끝남"), CaseIndex), Burst.BloomOpacity + Burst.RingOpacity, 0.f, 1e-4f);
		TestFalse(*FString::Printf(TEXT("[%d] 광택 끝남"), CaseIndex), GlossActive(TL, Settle));
		for (int32 ParticleIndex = 0; ParticleIndex < 16; ++ParticleIndex)
		{
			TestNearlyEqual(*FString::Printf(TEXT("[%d] 제목 불꽃 %d 끝남"), CaseIndex, ParticleIndex),
				SparkAt(ParticleIndex, Settle - TL.LastLand, FVector2D::ZeroVector, 900.f, 1.1f, 404).Opacity, 0.f, 1e-4f);
		}
		for (int32 CardIndex = 0; CardIndex < 8; ++CardIndex)
		{
			const FFade Card = RewardCardAt(TL, Settle, CardIndex);
			TestNearlyEqual(*FString::Printf(TEXT("[%d] 카드 %d 다 올라옴"), CaseIndex, CardIndex), Card.Opacity, 1.f, 1e-3f);
			TestNearlyEqual(*FString::Printf(TEXT("[%d] 카드 %d 제자리"), CaseIndex, CardIndex), Card.OffsetY, 0.f, 1e-3f);
		}
		// 정착 직전엔 마지막 별이 아직 보여야 정착 시각이 너무 이르지 않다
		if (Settle > TL.TouchAt)
		{
			TestTrue(*FString::Printf(TEXT("[%d] 정착 0.1초 전엔 별이 남아 있음"), CaseIndex), StarAt(TL, Settle - 0.1f, 2).Opacity > 0.f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRHQCelebrationResumeAfterCoverTest,
	"CGR.HQCelebration.ResumeAfterCover",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRHQCelebrationResumeAfterCoverTest::RunTest(const FString& Parameters)
{
	const FClimbTimeline Cases[] = { MakeTimeline(DefaultClimbDur, 9, true), MakeTimeline(DefaultClimbDur, 8, true), MakeReducedTimeline() };
	int32 CaseIndex = -1;
	for (const FClimbTimeline& TL : Cases)
	{
		++CaseIndex;
		const float Settle = SettleAt(TL);
		for (const float CoveredAt : { 0.f, TL.ClimbStart + 0.1f, TL.Impact, TL.TouchAt - 0.05f })
		{
			const float Resumed = ResumeTimeAfterCover(TL, CoveredAt);
			TestNearlyEqual(*FString::Printf(TEXT("[%d] 연출 중 %.2f초에 덮임 = 끝 장면에서 이어 감"), CaseIndex, CoveredAt), Resumed, FMath::Max(CoveredAt, Settle), 1e-4f);
			TestTrue(*FString::Printf(TEXT("[%d] %.2f초 덮임 뒤 닫기 안내가 짚힘"), CaseIndex, CoveredAt), IsIntroComplete(TL, Resumed));
			TestTrue(*FString::Printf(TEXT("[%d] %.2f초 덮임 뒤 첫 탭 = 닫기"), CaseIndex, CoveredAt), ResolveTap(Resumed, TL.TouchAt, -1.f) == ETapResult::Close);
		}
		const float Late = Settle + 7.5f;
		TestNearlyEqual(*FString::Printf(TEXT("[%d] 정착 뒤 덮임 = 그 시각 유지(맥동 이어짐)"), CaseIndex), ResumeTimeAfterCover(TL, Late), Late, 1e-4f);
	}
	return true;
}

} // namespace HQTowerClimbFx

#endif
