#pragma once

#include "CoreMinimal.h"
#include "Data/SideSkylineAce.h"
#include "Data/SideSkylineTypes.h"

class USideContentSubsystem;
struct FSkylineTowerRow;

/** 로비 판정 띠의 3상태. 색만으로 전하지 않는다 — 아이콘·문구가 같이 바뀐다. */
enum class ESkylineLobbyVerdict : uint8
{
	Pass,    // 팀 파워만으로 다음 층을 넘는다
	Lucky,   // 조건(에이스 ×ConditionMul)이 맞아야 넘는다 — 도전은 가능
	Blocked  // ESkylineBlockReason 으로 막힘
};

/**
 * 스카이라인 로비 한 화면의 값 묶음. 위젯은 이것만 그린다 — 판정을 다시 계산하지 않는다.
 * 3상태 결정은 USideContentSubsystem::GetSkylineBlockReason(가장 유리한 조건 기준 PowerShort)을 그대로 따르고,
 * 막히지 않았는데 팀 파워가 요구치에 못 미치면 Lucky 다.
 */
struct COMPANYGROWTHRENEWAL_API FSkylineLobbyView
{
	FName Tower;
	int32 BestFloor = 0;
	int32 MaxFloor = 0;
	/** 다음에 도전할 층(= BestFloor + 1). 최고 층이면 MaxFloor + 1 이고 요구치는 0. */
	int32 NextFloor = 0;
	/** 가장 가까운 미돌파 보스 층. 없으면 0. */
	int32 NextGate = 0;
	bool bNextFloorBoss = false;
	ESkylineBlockReason Block = ESkylineBlockReason::None;
	ESkylineLobbyVerdict Verdict = ESkylineLobbyVerdict::Blocked;
	float TeamPower = 0.0f;
	float NextRequirement = 0.0f;
	/** max(0, NextRequirement - TeamPower). */
	float Shortfall = 0.0f;
	/** 빈 칸 포함 — 길이 = 산업 탑의 분야 슬롯 수(콜라보 타워는 출시 업종 수, 칸 = 빌딩). */
	TArray<FSkylineAce> Aces;
	int32 AceCount = 0;
	/** HQLocked 문구의 레벨 — 판정과 같은 값(USideContentSubsystem::GetSkylineTowerRequiredHQLevel: 스카이라인 전체·탑 중 큰 쪽). */
	int32 RequiredHQLevel = 0;

	static FSkylineLobbyView Build(const USideContentSubsystem& Side, FName InTower);

	static ESkylineLobbyVerdict DecideVerdict(ESkylineBlockReason Block, float TeamPower, float Requirement);

	/** 최고 층까지 다 올랐다 — 막힘이지만 빨간 경고가 아니라 초록 「정상 정복」 띠로 그린다. */
	bool IsSummit() const { return Block == ESkylineBlockReason::MaxFloor; }

	/** 판정 띠 제목. 막힘이면 사유별 문구(MakeBlockTitle), 아니면 「N층 돌파 가능」/「N층 · 조건부 돌파」. */
	static FText MakeVerdictTitle(const FSkylineLobbyView& View, const FSkylineTowerRow* Tower);

	/** 막힘 사유 → 띠 문구. 막힘이 없으면 빈 텍스트. 탑 이름은 탑 DT DisplayName. */
	static FText MakeBlockTitle(const FSkylineLobbyView& View, const FSkylineTowerRow* Tower);

	/** 주간 초기화 남은 시간 한 줄 — 「초기화까지 3일 4시간」 / 하루 미만 「5시간 12분」 / 한 시간 미만 「40분」(보이는 단위로 올림). */
	static FText MakeWeeklyResetText(int64 SecondsLeft);

	/**
	 * 스카이라인 파워 숫자 표기 단일 출처(팀·칸·행) — 게임 공용 줄임(UGlobalUtilFunctions::AbbreviateNumber, 서양식 K/M/B, 내림).
	 * 줄임 문턱(1,000) 아래는 정확한 정수라 작은 값의 칸 합 = 팀 숫자가 그대로 보인다. 판정은 줄이지 않은 정수로 한다.
	 */
	static FText MakePowerText(float Value);

	/**
	 * 요구 파워 표기 — 실제 팀 ≥ 요구면 내림, 아니면 올림 줄임. 팀은 내림이라 보이는 두 숫자의 대소가 판정과 어긋나지 않는다
	 * (늘 올림이면 팀 6,251,000 · 요구 6,250,001 이 통과인데 「6.25M / 6.26M」으로 보였다).
	 */
	static FText MakeRequirementText(float Requirement, float TeamPower);

	/** 부족 파워 표기 — 올림 줄임(부족분을 실제보다 작게 보이지 않는다). */
	static FText MakeShortfallText(float Shortfall);
};
