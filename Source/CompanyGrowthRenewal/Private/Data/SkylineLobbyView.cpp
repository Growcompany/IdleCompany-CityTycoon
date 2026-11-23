#include "Data/SkylineLobbyView.h"

#include "Global/GlobalUtilFunctions.h"
#include "Manager/SideContentSubsystem.h"
#include "Table/SkylineTowerTable.h"

ESkylineLobbyVerdict FSkylineLobbyView::DecideVerdict(ESkylineBlockReason Block, float TeamPower, float Requirement)
{
	if (Block != ESkylineBlockReason::None) return ESkylineLobbyVerdict::Blocked;
	return TeamPower >= Requirement ? ESkylineLobbyVerdict::Pass : ESkylineLobbyVerdict::Lucky;
}

FSkylineLobbyView FSkylineLobbyView::Build(const USideContentSubsystem& Side, FName InTower)
{
	FSkylineLobbyView View;
	View.Tower = InTower;
	View.BestFloor = Side.GetSkylineBestFloor(InTower);
	View.MaxFloor = Side.GetSkylineMaxFloor();
	View.NextFloor = View.BestFloor + 1;
	View.NextGate = Side.GetSkylineNextBossFloor(InTower);
	View.bNextFloorBoss = Side.IsSkylineBossFloor(InTower, View.NextFloor);
	View.Block = Side.GetSkylineBlockReason(InTower);
	View.RequiredHQLevel = Side.GetSkylineTowerRequiredHQLevel(InTower);
	View.Aces = Side.GetSkylineAces(InTower);

	View.TeamPower = Side.GetSkylineTeamPower(InTower);
	for (const FSkylineAce& Ace : View.Aces)
	{
		if (!Ace.IsEmpty()) ++View.AceCount;
	}

	View.NextRequirement = Side.GetSkylineRequirement(InTower, View.NextFloor);
	View.Shortfall = FMath::Max(View.NextRequirement - View.TeamPower, 0.0f);
	View.Verdict = DecideVerdict(View.Block, View.TeamPower, View.NextRequirement);
	return View;
}

// 파워 숫자 칸은 Bungee(한글 글리프 0)라 「만」이 박스로 그려진다 — 사무실 점수 줄(FormatStripScore)과 같은 서양식 K/M/B
FText FSkylineLobbyView::MakePowerText(float Value)
{
	return UGlobalUtilFunctions::AbbreviateNumber(FMath::RoundToInt64(Value), ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Floor);
}

FText FSkylineLobbyView::MakeRequirementText(float Requirement, float TeamPower)
{
	return UGlobalUtilFunctions::AbbreviateNumber(FMath::RoundToInt64(Requirement), ENumberAbbrevStyle::WesternSuffix,
		TeamPower >= Requirement ? ENumberRoundMode::Floor : ENumberRoundMode::Ceil);
}

FText FSkylineLobbyView::MakeShortfallText(float Shortfall)
{
	return UGlobalUtilFunctions::AbbreviateNumber(FMath::RoundToInt64(Shortfall), ENumberAbbrevStyle::WesternSuffix, ENumberRoundMode::Ceil);
}

FText FSkylineLobbyView::MakeBlockTitle(const FSkylineLobbyView& View, const FSkylineTowerRow* Tower)
{
	switch (View.Block)
	{
	case ESkylineBlockReason::PowerShort:
		return View.bNextFloorBoss
			? FText::Format(NSLOCTEXT("Skyline", "VerdictShortBoss", "{0}층 랜드마크 · 파워 {1} 부족"), FText::AsNumber(View.NextFloor), MakeShortfallText(View.Shortfall))
			: FText::Format(NSLOCTEXT("Skyline", "VerdictShort", "{0}층 · 파워 {1} 부족"), FText::AsNumber(View.NextFloor), MakeShortfallText(View.Shortfall));
	case ESkylineBlockReason::NoEntry:  return NSLOCTEXT("Skyline", "VerdictNoEntry", "입장권이 부족합니다");
	case ESkylineBlockReason::NoAce:    return NSLOCTEXT("Skyline", "VerdictNoAce", "출전할 에이스가 없습니다");
	case ESkylineBlockReason::MaxFloor: return NSLOCTEXT("Skyline", "VerdictSummit", "정상 정복");
	case ESkylineBlockReason::HQLocked:
		return FText::Format(NSLOCTEXT("Skyline", "VerdictHQLocked", "본사 Lv.{0}에 열립니다"), FText::AsNumber(View.RequiredHQLevel));
	case ESkylineBlockReason::IndustryLocked:
		return (Tower && Tower->bAllStar)
			? FText::Format(NSLOCTEXT("Skyline", "VerdictAllStarLocked", "{0}|hpp(은,는) 두 업종 이상의 빌딩이 필요합니다"), Tower->DisplayName)
			: NSLOCTEXT("Skyline", "VerdictIndustryLocked", "아직 열리지 않은 산업입니다");
	default: return FText::GetEmpty();
	}
}

FText FSkylineLobbyView::MakeVerdictTitle(const FSkylineLobbyView& View, const FSkylineTowerRow* Tower)
{
	switch (View.Verdict)
	{
	case ESkylineLobbyVerdict::Pass:
		return FText::Format(NSLOCTEXT("Skyline", "VerdictPass", "{0}층 돌파 가능"), FText::AsNumber(View.NextFloor));
	case ESkylineLobbyVerdict::Lucky:
		// 띠 폭(약 488) 한 줄에 들어가는 길이 — 줄을 코드로 나누지 않는다
		return FText::Format(NSLOCTEXT("Skyline", "VerdictLuckyShort", "{0}층 · 조건부 돌파"), FText::AsNumber(View.NextFloor));
	default:
		return MakeBlockTitle(View, Tower);
	}
}

FText FSkylineLobbyView::MakeWeeklyResetText(int64 SecondsLeft)
{
	if (SecondsLeft <= 0) return NSLOCTEXT("Skyline", "WeeklyResetSoon", "곧 초기화됩니다");

	// 보이는 가장 작은 단위로 올림 — 남은 시간을 실제보다 짧게 약속하지 않는다
	const int64 TotalMinutes = (SecondsLeft + 59) / 60;
	if (TotalMinutes >= 24 * 60)
	{
		const int64 TotalHours = (SecondsLeft + 3599) / 3600;
		const FText Days = FText::AsNumber(TotalHours / 24);
		const int64 Hours = TotalHours % 24;
		return Hours > 0
			? FText::Format(NSLOCTEXT("Skyline", "WeeklyResetDaysHours", "초기화까지 {0}일 {1}시간"), Days, FText::AsNumber(Hours))
			: FText::Format(NSLOCTEXT("Skyline", "WeeklyResetDays", "초기화까지 {0}일"), Days);
	}
	const int64 Hours = TotalMinutes / 60;
	const int64 Minutes = TotalMinutes % 60;
	if (Hours > 0)
	{
		return Minutes > 0
			? FText::Format(NSLOCTEXT("Skyline", "WeeklyResetHoursMinutes", "초기화까지 {0}시간 {1}분"), FText::AsNumber(Hours), FText::AsNumber(Minutes))
			: FText::Format(NSLOCTEXT("Skyline", "WeeklyResetHours", "초기화까지 {0}시간"), FText::AsNumber(Hours));
	}
	return FText::Format(NSLOCTEXT("Skyline", "WeeklyResetMinutes", "초기화까지 {0}분"), FText::AsNumber(Minutes));
}
