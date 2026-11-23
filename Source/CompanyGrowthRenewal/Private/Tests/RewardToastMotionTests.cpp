#include "Misc/AutomationTest.h"
#include "Utils/RewardToastMotionMath.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Core/CGGameInstance.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif
#include "Enum/ItemType.h"
#include "Enum/ResourceType.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/MissionTable.h"

// 유니티 빌드에서 이름이 이웃 파일로 새지 않도록 수학 네임스페이스 안에 둔다.
namespace RewardToastMotion
{

#if WITH_DEV_AUTOMATION_TESTS

// 기대값 = 시안 reward_toast_motion.html 의 planA() 를 node 로 돌린 값 (보상 3개 · 띠 높이 348 · 추천값)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRewardToastMotionTimelineTest,
	"CGR.RewardToast.Motion.Timeline",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRewardToastMotionTimelineTest::RunTest(const FString& Parameters)
{
	const FTimeline TL = MakeTimeline(FParams(), 3);
	TestNearlyEqual(TEXT("등장 끝"), TL.EnterEnd, 0.80f, 1e-4f);
	TestNearlyEqual(TEXT("퇴장 시작"), TL.HoldEnd, 3.00f, 1e-4f);
	TestNearlyEqual(TEXT("전체"), TL.Total, 3.44f, 1e-4f);
	TestNearlyEqual(TEXT("소리"), TL.SoundAt, 0.48f, 1e-4f);

	FParams Mid;
	Mid.bCenterOut = true;
	const FTimeline MidTL = MakeTimeline(Mid, 4);
	TestNearlyEqual(TEXT("가운데부터 4개 등장 끝"), MidTL.EnterEnd, 0.73f, 1e-4f);
	TestNearlyEqual(TEXT("가운데부터 4개 전체"), MidTL.Total, 3.37f, 1e-4f);

	FParams Fast;
	Fast.Speed = 1.25f;
	Fast.Stagger = 0.1f;
	const FTimeline FastTL = MakeTimeline(Fast, 5);
	TestNearlyEqual(TEXT("1.25배 5개 등장 끝"), FastTL.EnterEnd, 0.928f, 1e-4f);
	TestNearlyEqual(TEXT("1.25배 5개 퇴장 시작"), FastTL.HoldEnd, 3.128f, 1e-4f);
	TestNearlyEqual(TEXT("1.25배 5개 전체"), FastTL.Total, 3.48f, 1e-4f);
	TestNearlyEqual(TEXT("1.25배 소리"), FastTL.SoundAt, 0.384f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRewardToastMotionMockupParityTest,
	"CGR.RewardToast.Motion.MockupParity",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRewardToastMotionMockupParityTest::RunTest(const FString& Parameters)
{
	const FParams P;
	const FTimeline TL = MakeTimeline(P, 3);
	auto At = [&](float T) { return Sample(T, P, 3, 348.f, TL); };

	const FFrame F012 = At(0.12f);
	TestNearlyEqual(TEXT("0.12 띠 세로"), F012.BandBG.Scale.Y, 0.28056f, 1e-3f);
	TestNearlyEqual(TEXT("0.12 띠 투명도"), F012.BandBG.Opacity, 0.16667f, 1e-3f);
	TestNearlyEqual(TEXT("0.12 위 선 높이"), F012.RuleTop.Offset.Y, 124.10301f, 2e-2f);
	TestNearlyEqual(TEXT("0.12 아래 선 높이"), F012.RuleBottom.Offset.Y, -124.10301f, 2e-2f);
	TestNearlyEqual(TEXT("0.12 선 길이"), F012.RuleTop.Scale.X, 0.96875f, 1e-3f);

	const FFrame F020 = At(0.20f);
	TestNearlyEqual(TEXT("0.20 띠 세로"), F020.BandBG.Scale.Y, 0.86672f, 1e-3f);
	TestNearlyEqual(TEXT("0.20 위 선 높이"), F020.RuleTop.Offset.Y, 22.99101f, 2e-2f);

	const FFrame F030 = At(0.30f);
	TestNearlyEqual(TEXT("0.30 제목 투명도"), F030.Title.Opacity, 0.52949f, 1e-3f);
	TestNearlyEqual(TEXT("0.30 제목 높이"), F030.Title.Offset.Y, 6.90477f, 1e-2f);

	const FFrame F038 = At(0.38f);
	TestNearlyEqual(TEXT("0.38 왼쪽 장식 위치"), F038.DividerL.Offset.X, 7.82435f, 1e-2f);
	TestNearlyEqual(TEXT("0.38 오른쪽 장식 위치"), F038.DividerR.Offset.X, -7.82435f, 1e-2f);
	TestNearlyEqual(TEXT("0.38 장식 투명도"), F038.DividerL.Opacity, 0.70370f, 1e-3f);
	TestNearlyEqual(TEXT("0.38 첫 칸 투명도"), F038.Cards[0].Opacity, 0.92128f, 1e-3f);
	TestNearlyEqual(TEXT("0.38 첫 칸 높이"), F038.Cards[0].Offset.Y, 10.16296f, 1e-2f);
	TestNearlyEqual(TEXT("0.38 첫 칸 크기"), F038.Cards[0].Scale.X, 0.95295f, 1e-3f);
	TestNearlyEqual(TEXT("0.38 둘째 칸 높이"), F038.Cards[1].Offset.Y, 31.75926f, 1e-2f);
	TestNearlyEqual(TEXT("0.38 셋째 칸 투명도"), F038.Cards[2].Opacity, 0.f, 1e-4f);

	const FFrame F060 = At(0.60f);
	TestNearlyEqual(TEXT("0.60 첫 칸 지나침"), F060.Cards[0].Offset.Y, -1.0f, 1e-2f);
	TestNearlyEqual(TEXT("0.60 첫 칸 눌림"), F060.Cards[0].Scale.X, 0.96923f, 1e-3f);
	TestNearlyEqual(TEXT("0.60 둘째 칸 지나침"), F060.Cards[1].Offset.Y, -2.50370f, 1e-2f);

	const FFrame F310 = At(3.10f);
	TestNearlyEqual(TEXT("3.10 제목 투명도"), F310.Title.Opacity, 0.44444f, 1e-3f);
	TestNearlyEqual(TEXT("3.10 제목 높이"), F310.Title.Offset.Y, -8.21554f, 1e-2f);
	TestNearlyEqual(TEXT("3.10 셋째 칸 투명도"), F310.Cards[2].Opacity, 0.72222f, 1e-3f);
	TestNearlyEqual(TEXT("3.10 셋째 칸 높이"), F310.Cards[2].Offset.Y, -2.50049f, 1e-2f);

	const FFrame F320 = At(3.20f);
	TestNearlyEqual(TEXT("3.20 띠 접힘"), F320.BandBG.Scale.Y, 0.62434f, 1e-3f);
	TestNearlyEqual(TEXT("3.20 위 선 높이"), F320.RuleTop.Offset.Y, 64.80090f, 2e-2f);

	const FFrame F336 = At(3.36f);
	TestNearlyEqual(TEXT("3.36 선 길이"), F336.RuleTop.Scale.X, 0.5f, 1e-3f);
	TestNearlyEqual(TEXT("3.36 선 투명도"), F336.RuleTop.Opacity, 0.83333f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRRewardToastMotionBoundsTest,
	"CGR.RewardToast.Motion.Bounds",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRRewardToastMotionBoundsTest::RunTest(const FString& Parameters)
{
	FParams Squashy;
	Squashy.CardStartScale = 1.f;
	Squashy.CardLandSquash = 0.08f;
	FParams Wide;
	Wide.bCenterOut = true;
	Wide.Speed = 0.6f;

	struct FCase { FParams Params; int32 Num; };
	const FCase Cases[] = { { FParams(), 3 }, { Squashy, 1 }, { Wide, 6 } };
	for (const FCase& Case : Cases)
	{
		const FTimeline TL = MakeTimeline(Case.Params, Case.Num);
		float MaxScale = 0.f;
		for (float T = 0.f; T <= TL.Total; T += 0.002f)
		{
			const FFrame F = Sample(T, Case.Params, Case.Num, 348.f, TL);
			MaxScale = FMath::Max3(MaxScale, F.BandBG.Scale.Y, F.RuleTop.Scale.X);
			for (const FPose& Card : F.Cards)
			{
				MaxScale = FMath::Max(MaxScale, Card.Scale.X);
			}
		}
		TestTrue(*FString::Printf(TEXT("보상 %d개 — 어떤 순간에도 원래 크기를 넘지 않는다 (최대 %.6f)"), Case.Num, MaxScale), MaxScale <= 1.f + 1e-5f);

		const FFrame Start = Sample(0.f, Case.Params, Case.Num, 348.f, TL);
		TestTrue(TEXT("시작 장면은 비어 있다"), Start.BandBG.Opacity <= 0.f && Start.RuleTop.Opacity <= 0.f && Start.Title.Opacity <= 0.f && Start.Cards[0].Opacity <= 0.f);

		const FFrame End = Sample(TL.Total, Case.Params, Case.Num, 348.f, TL);
		TestTrue(TEXT("끝 장면은 비어 있다"), End.BandBG.Scale.Y <= MinScale + 1e-6f && End.RuleTop.Opacity <= 1e-4f && End.Title.Opacity <= 1e-4f && End.Cards.Last().Opacity <= 1e-4f);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

#if !UE_BUILD_SHIPPING
// 실제 지급 없이 띠만 띄운다. 느리게 = cg.RewardToast.TimeScale 0.25, 장면 고정 = cg.RewardToast.FreezeAt <초>
static void RunPreview(const TArray<FString>& Args, UWorld* World)
{
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	if (!UIMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[RewardToast] Preview 는 게임 월드(PIE / -game)에서만 동작한다"));
		return;
	}
	const int32 Count = Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 6) : 3;
	const bool bShowTitle = Args.Num() > 1 ? FCString::Atoi(*Args[1]) != 0 : true;

	TArray<FMissionReward> Rewards;
	auto AddResource = [&Rewards](EResourceType Type, int64 Amount)
	{
		FMissionReward& R = Rewards.AddDefaulted_GetRef();
		R.ResourceType = Type;
		R.Amount = Amount;
	};
	auto AddItem = [&Rewards](EItemType Type, int32 Amount)
	{
		FMissionReward& R = Rewards.AddDefaulted_GetRef();
		R.ItemType = Type;
		R.ItemAmount = Amount;
	};
	AddResource(EResourceType::Money, 1200000000);
	AddResource(EResourceType::Diamond, 50);
	AddItem(EItemType::RecruitTicketNormal, 1);
	AddItem(EItemType::RecruitTicketAdvanced, 2);
	AddResource(EResourceType::Brick, 3000);
	AddItem(EItemType::BuildingTraitTicketNormal, 5);
	Rewards.SetNum(Count);

	UIMgr->ShowRewardToast(Rewards, NSLOCTEXT("Reward", "PreviewTitle", "보상 획득"), bShowTitle);
}

static FAutoConsoleCommandWithWorldAndArgs PreviewCommand(
	TEXT("CGR.RewardToast.Preview"),
	TEXT("보상 토스트를 지급 없이 띄운다. Args: [보상 개수 1~6=3] [제목 1/0=1]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunPreview));

// 시안 장면 번호와 같은 시각에 멈춰 뷰포트를 찍는다 — 판정이 아니라 눈으로 볼 그림을 만드는 하네스
static void RunCapture(const TArray<FString>& Args, UWorld* World)
{
	IConsoleVariable* Freeze = IConsoleManager::Get().FindConsoleVariable(TEXT("cg.RewardToast.FreezeAt"));
	if (!Freeze)
	{
		return;
	}
	const FString OutDir = Args.Num() > 0 ? Args[0] : FPaths::ProjectSavedDir() / TEXT("RewardToastMotion");
	const FString Count = Args.Num() > 1 ? Args[1] : TEXT("3");
	const bool bQuit = Args.Num() > 2 && Args[2] == TEXT("quit");
	IFileManager::Get().MakeDirectory(*OutDir, true);

	static const float Times[] = { 0.08f, 0.20f, 0.34f, 0.45f, 0.60f, 1.50f, 3.10f, 3.20f, 3.36f };
	Freeze->Set(Times[0], ECVF_SetByConsole);

	struct FShotState
	{
		bool bSpawned = false;
		double SettledSince = -1.0;
		int32 Index = 0;
		uint64 ReadyFrame = 0;
		bool bRequested = false;
		bool bProcessed = false;
		double StartedAt = 0.0;
		FDelegateHandle Processed;
	};
	TSharedRef<FShotState> State = MakeShared<FShotState>();
	State->StartedAt = FPlatformTime::Seconds();
	State->Processed = FScreenshotRequest::OnScreenshotRequestProcessed().AddLambda([State]() { State->bProcessed = true; });

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State, Freeze, OutDir, Count, bQuit](float)
	{
		const bool bTimedOut = FPlatformTime::Seconds() - State->StartedAt > 150.0;
		if (!bTimedOut && !State->bSpawned)
		{
			// 실행 직후엔 맵 이동 막이 띠를 덮는다 — 막이 걷히고 3초 뒤 그때의 게임 월드에 띄운다
			UWorld* GameWorld = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			const UCGGameInstance* GI = GameWorld ? Cast<UCGGameInstance>(GameWorld->GetGameInstance()) : nullptr;
			if (!GI || GI->IsLevelTransitionActive())
			{
				State->SettledSince = -1.0;
				return true;
			}
			if (State->SettledSince < 0.0)
			{
				State->SettledSince = FPlatformTime::Seconds();
			}
			if (FPlatformTime::Seconds() - State->SettledSince < 3.0)
			{
				return true;
			}
			RunPreview({ Count, TEXT("1") }, GameWorld);
			State->bSpawned = true;
			State->ReadyFrame = GFrameCounter + 8;
			return true;
		}
		if (!bTimedOut && !State->bRequested)
		{
			bool bBusy = GFrameCounter < State->ReadyFrame;
#if WITH_EDITOR
			bBusy |= GShaderCompilingManager && GShaderCompilingManager->IsCompiling();
#endif
			if (!bBusy)
			{
				const FString Path = OutDir / FString::Printf(TEXT("toast_%d_%.2f.png"), State->Index, Times[State->Index]);
				State->bProcessed = false;
				State->bRequested = true;
				FScreenshotRequest::RequestScreenshot(Path, true, false);
			}
			return true;
		}
		if (!bTimedOut && !State->bProcessed)
		{
			return true;
		}
		if (!bTimedOut && ++State->Index < static_cast<int32>(UE_ARRAY_COUNT(Times)))
		{
			Freeze->Set(Times[State->Index], ECVF_SetByConsole);
			State->ReadyFrame = GFrameCounter + 3;
			State->bRequested = false;
			return true;
		}
		UE_CLOG(bTimedOut, LogTemp, Warning, TEXT("[RewardToast] Capture 시간 초과 — %d 장에서 멈춤"), State->Index);
		Freeze->Set(-1.f, ECVF_SetByConsole);
		FScreenshotRequest::OnScreenshotRequestProcessed().Remove(State->Processed);
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
		return false;
	}));
}

static FAutoConsoleCommandWithWorldAndArgs CaptureCommand(
	TEXT("CGR.RewardToast.Capture"),
	TEXT("보상 토스트를 장면별로 멈춰 PNG 로 찍는다. Args: [출력 폴더] [보상 개수=3] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunCapture));
#endif

}
