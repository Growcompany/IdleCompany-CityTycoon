#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Table/MissionTable.h"
#include "Enum/ResourceType.h"
#include "Enum/ItemType.h"
#include "LaunchLootManagerSubsystem.generated.h"

struct FLaunchLootTable;

// 출시 보상 미리보기 1종 — 같은 보상은 테이블 전체에서 병합, 확률은 테이블별 슬롯 1회당 %
struct FLaunchLootPreviewEntry
{
	EResourceType ResourceType = EResourceType::None;
	EItemType ItemType = EItemType::None;
	// 인덱스 0=Low / 1=Mid / 2=High. 현재 티어 후보 기준 슬롯당 등장 확률(%), 미등장=0
	int32 ChancePercent[3] = { 0, 0, 0 };
	// 밴드별 1회 지급 수량 범위 — 뭉치 엔트리(x2~3) 표기용. "상위 등급인데 %가 낮다" 오독 방지
	int32 BandAmountMin[3] = { 0, 0, 0 };
	int32 BandAmountMax[3] = { 0, 0, 0 };
	int32 MinScore = 0;   // 등장 최저 평점 (0 = 모든 평점)
	int32 MaxTier = 0;    // 이 티어를 넘으면 퇴장 (0 = 무제한) — 미리보기 안내용
};

/**
 * 출시 전리품 드랍 — 평점 등급별 DT_LaunchLoot 가중 롤 + 즉시 지급.
 * 자체 세이브 상태 없음(즉시 지급). 훅: 출시 확정 / 회사 인수 / HQ 산업 해금.
 * 스펙 = docs/superpowers/specs/2026-08-02-launch-loot-drop-design.md
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API ULaunchLootManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 평점 등급 임계 SOT — ReviewScoreToTableKey 와 UI 안내 문구가 같은 값을 본다 (32 = 명예의 전당 임계 재사용)
	static constexpr int32 MidScoreThreshold = 24;
	static constexpr int32 HighScoreThreshold = 32;

	// 평점 총점(4~40) -> 드랍 테이블 키. 임계 SOT: <24 Low / 24~31 Mid / >=32 High(명예의 전당 임계와 동일)
	static FName ReviewScoreToTableKey(int32 ReviewScore);

	// 평점 구간 표시 라벨 (0=Low/1=Mid/2=High) — 임계 상수 파생, 확률표/툴팁 공용
	static FString GetScoreBandLabel(int32 BandIndex);

	// 티어 기준 등장 가능 보상 목록 (메인 보상 우선 정렬, 상태 없음) — 기획 보드 미리보기/확률표 UI 전용
	TArray<FLaunchLootPreviewEntry> GetLootPreview(int32 Tier) const;

	// 이 티어의 롤 후보인가(티어 구간·가중치). 롤·미리보기·확률 창이 같은 판정으로 분모를 만든다
	static bool IsEntryRollable(const FLaunchLootTable& Entry, int32 Tier);

	// 비례(bScaleWithProject) 행은 스케일 기준이 있을 때만 후보. RollLoot 와 확률 창이 같은 판정을 쓴다
	static bool IsEntryScaleUsable(const FLaunchLootTable& Entry, int64 ScaleBasis);

	// 출시 확정 롤의 스케일 기준 ― 출시 전리품은 티켓 고정수량 테이블이라 0(비례 행 제외)
	static constexpr int64 LaunchLootScaleBasis = 0;

	// 티어 구간 롤 보너스: T1~3=0 / T4~6=+1 / T7~10=+2
	static int32 GetTierRollBonus(int32 Tier);

	// RollLoot 가 이 티어에서 굴리는 횟수 = 기본 롤 + 티어 보너스(Low 제외) + ExtraRolls
	static int32 GetRollCount(FName TableKey, int32 Tier, int32 ExtraRolls = 0);

	// RollLoot 한 번이 지급할 수 있는 아이템 총 개수 범위(롤 전부 합). 롤과 같은 후보 판정·롤 수와 DT 의 AmountMin/Max 를 쓴다.
	// 후보가 없거나, 개수로 셀 수 없는 후보(재화·프로젝트 비례 행)가 섞이면 false
	static bool ComputeItemQuantityRange(const TArray<FLaunchLootTable>& Entries, FName TableKey, int32 Tier, int64 ScaleBasis,
		int64& OutMin, int64& OutMax);

	// 위 범위를 DT_LaunchLoot 의 그 테이블에서 계산한다 (본사 보상 카드의 「랜덤 보상」 수량)
	bool GetItemQuantityRange(FName TableKey, int32 Tier, int64& OutMin, int64& OutMax) const;

	// TableKey 테이블을 (기본 롤 수 + ExtraRolls)회 롤한 병합 결과. 지급하지 않는다 ― 지급은 출처와 함께 GrantLoot
	TArray<FMissionReward> RollLoot(FName TableKey, int32 Tier, int64 ScaleBasis, int32 ExtraRolls = 0) const;

	// 굴린 보상을 지급한다. ServerSource = 서버 경제의 수령 출처(출시 = LaunchLoot, 인수 = Acquisition) ― 서버가 드랍 표 상한으로 검증한다.
	// bSave=false 는 호출부가 직후에 저장할 때 — 켜두면 전체 세이브가 한 액션에 2회 이상 돈다
	void GrantLoot(const TArray<FMissionReward>& Rewards, const FString& ServerSource, bool bSave);

	// 인수/HQ 훅용 티어 컨텍스트 = 오피스 진행 티어 (미확보 시 1)
	int32 GetProgressionTierContext() const;

private:
	// 테이블별 기본 롤 수: Low/Mid 2, High 3
	static int32 GetBaseRolls(FName TableKey);
};
