// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Enum/CostCurveType.h"
// 아래 switch 들이 EFactoryUpgradeType 의 '열거자'를 쓴다 — 전방 선언만으로는 부족하다.
// (지금까지는 모든 includer 가 우연히 이 헤더를 먼저 끌어와 컴파일됐을 뿐이다.)
#include "Data/FactorySaveData.h"

/**
 * 비용 곡선 파라미터 묶음 (DT 행 · 폴백 공용)
 *
 * 호출부가 BaseCost/GrowthRate 를 낱개로 들고 다니면 곡선 노브가 늘 때마다 인자가 번식하고,
 * DT 경로와 폴백 경로가 서로 다른 값을 쓰는 사고가 난다. 정수화 정책도 여기 한 곳에만 둔다.
 */
struct FFactoryCostCurve
{
	int64 BaseCost = 100;
	ECostCurveType CurveType = ECostCurveType::Power;
	float GrowthRate = 1.15f;   // Geometric 전용
	float LevelScale = 11.0f;   // Power 전용 — 작을수록 초반이 가파르다
	float Exponent = 3.0f;      // Power 전용
	float EarlyCostMultiplier = 1.0f;
	int32 FullCostFromLevel = 1;
	// [L-1] = 레벨 L 에서 다음 레벨로 가는 비용. 비어 있지 않은 칸은 곡선보다 우선한다
	TArray<int64> LevelCosts;

	int64 CostAtLevel(int32 Level) const
	{
		const int32 NormalizedLevel = FMath::Max(Level, 0);
		if (LevelCosts.IsValidIndex(NormalizedLevel - 1))
		{
			return FMath::Max<int64>(LevelCosts[NormalizedLevel - 1], 0);
		}
		double Raw = 0.0;
		if (CurveType == ECostCurveType::Power)
		{
			// Scale 0 은 0 나눗셈 → Inf. 하한을 둬야 오염된 DT 행이 곡선을 죽이지 않는다.
			const double Scale = FMath::Max(static_cast<double>(LevelScale), 0.01);
			Raw = static_cast<double>(BaseCost)
				* FMath::Pow(1.0 + static_cast<double>(NormalizedLevel) / Scale, static_cast<double>(Exponent));
		}
		else
		{
			Raw = static_cast<double>(BaseCost)
				* FMath::Pow(static_cast<double>(GrowthRate), static_cast<double>(NormalizedLevel));
		}

		// 처음 몇 레벨의 진입 비용을 낮추고 지정 레벨부터 원래 곡선을 그대로 사용한다.
		if (FullCostFromLevel > 1 && NormalizedLevel < FullCostFromLevel)
		{
			const double Progress = FMath::Clamp(
				static_cast<double>(NormalizedLevel - 1) / static_cast<double>(FullCostFromLevel - 1), 0.0, 1.0);
			Raw *= FMath::Lerp(FMath::Clamp(static_cast<double>(EarlyCostMultiplier), 0.0, 1.0),
				1.0, FMath::Square(Progress));
		}

		// double→int64 캐스트는 범위 초과 시 UB(음수 비용) — 캐스트 전에 유한성/상한을 검사한다
		if (!FMath::IsFinite(Raw) || Raw >= static_cast<double>(MAX_int64))
		{
			return MAX_int64;
		}
		return FMath::Clamp(FMath::RoundToInt64(Raw), 0LL, MAX_int64);
	}

	// 벌크 = 레벨별 단건 비용의 정확한 합. Count=1 이면 단건과 정확히 일치해야 한다(표시=청구 계약).
	int64 BulkCost(int32 StartLevel, int32 Count) const
	{
		if (Count <= 0)
		{
			return 0;
		}

		const int32 NormalizedStart = FMath::Max(StartLevel, 0);
		int64 Total = 0;
		for (int32 Offset = 0; Offset < Count; ++Offset)
		{
			const int64 TargetLevel = static_cast<int64>(NormalizedStart) + static_cast<int64>(Offset);
			if (TargetLevel > MAX_int32)
			{
				return MAX_int64;
			}

			const int64 LevelCost = CostAtLevel(static_cast<int32>(TargetLevel));
			if (LevelCost == MAX_int64 || Total > MAX_int64 - LevelCost)
			{
				return MAX_int64;
			}
			Total += LevelCost;
		}
		return Total;
	}
};

/**
 * Factory 업그레이드 계산 로직 관리
 * 모든 업그레이드 값 계산과 비용 계산을 담당
 */
struct COMPANYGROWTHRENEWAL_API FFactoryUpgradeConfig
{
public:
	/**
	 * 특정 레벨에서의 업그레이드 값을 계산
	 * @param Type 업그레이드 타입
	 * @param Level 레벨 (1부터 시작)
	 * @return 해당 레벨의 값
	 */
	static float CalculateUpgradeValue(EFactoryUpgradeType Type, int32 Level)
	{
		switch (Type)
		{
		case EFactoryUpgradeType::HoldProductionSpeed:
		{
			// 일반 생산 속도: 레벨1=1초 → 레벨351+=0.2초(바닥/만렙)
			if (Level == 1)
			{
				return 1.0f;
			}
			else if (Level <= 51)
			{
				// 레벨 2~51: 1초 → 0.5초 (0.01초씩 감소, 50단계)
				return 1.0f - ((Level - 1) * 0.01f);
			}
			else if (Level <= 351)
			{
				// 레벨 52~351: 0.5초 → 0.2초 (0.001초씩 감소, 300단계)
				return 0.5f - ((Level - 51) * 0.001f);
			}
			else
			{
				// 레벨 352+ : 0.2초 바닥 (만렙값). 트레일러 라이브 튜닝(FactoryMax -1 0.2)으로 확정.
				// 2026-08-13: MaxLevel 을 곡선 수렴점인 351 로 내렸으므로 이 분기는 오염 레벨 방어용 클램프다.
				// (구 등비 곡선에선 도달 불가라 방치됐지만, 멱함수 전환 후엔 "돈만 먹고 효과 0"인 구간이 됐다)
				return 0.2f;
			}
		}

		case EFactoryUpgradeType::HoldProductionAmount:
			// 1인당 생산능력: 레벨 = 인부 1명이 한 번에 만드는 벽돌 수
			return static_cast<float>(Level);

		case EFactoryUpgradeType::LaborerCount:
			// 인부 수는 고용한 인원이며, 공장 단계의 정원은 사용처에서 제한한다.
			return static_cast<float>(FMath::Max(0, Level));


		case EFactoryUpgradeType::AutoCollectionCapacity:
			// 오프라인 누적 시간(분): 1레벨 = 10분치, 레벨당 +1분. 벽돌 개수 상한은 이 시간 × 방치 생산율로 공장이 계산한다.
			return static_cast<float>(9 + FMath::Max(1, Level));
		case EFactoryUpgradeType::FactoryExpansion:
			// 공장 전체 생산 배율은 ABrickFactory가 DT_FactoryAppearance에서 조회한다.
			return 0.f;
		}

		return 0.0f;
	}

	// DT(FFactoryUpgradeDefinition) 미로드 시 폴백 곡선. 정상 경로는 DT 행의 GetCostCurve().
	// ⚠ 값은 DT_FactoryUpgradeDefinition 과 일치시킬 것 — 어긋나면 DT 로드 실패 시에만 다른 가격이 나와 재현이 어렵다.
	static FFactoryCostCurve GetFallbackCostCurve(EFactoryUpgradeType Type)
	{
		FFactoryCostCurve Curve;
		Curve.CurveType = ECostCurveType::Power;
		Curve.Exponent = 3.0f;

		// LevelScale 은 "유효 만렙(효과 곡선이 수렴하는 레벨) 도달 누적"을 앵커로 역산한 값이다.
		// 생산속도 Lv351=10억 · 생산량 Lv10000≈376조(2026-10-28 척도 34→10, 초반 벽돌 과잉 조정) · 자동생산 Lv1000=1조 · 용량 Lv10000=5조.
		switch (Type)
		{
		case EFactoryUpgradeType::HoldProductionSpeed:
			Curve.BaseCost = 100;
			Curve.LevelScale = 7.5f;
			break;
		case EFactoryUpgradeType::HoldProductionAmount:
			Curve.BaseCost = 150;
			Curve.LevelScale = 10.0f;
			break;
		case EFactoryUpgradeType::LaborerCount:
			Curve.BaseCost = 500;
			Curve.LevelScale = 5.0f;
			break;
		case EFactoryUpgradeType::AutoCollectionCapacity:
			Curve.BaseCost = 300;
			Curve.LevelScale = 53.5f;
			break;
		default:
			break;
		}
		return Curve;
	}

	static int64 CalculateUpgradeCost(EFactoryUpgradeType Type, int32 CurrentLevel)
	{
		return GetFallbackCostCurve(Type).CostAtLevel(CurrentLevel);
	}

	/**
	 * 초기 레벨 값 반환 (고용 전 인부는 레벨 0)
	 */
	static float GetInitialValue(EFactoryUpgradeType Type)
	{
		return CalculateUpgradeValue(Type, Type == EFactoryUpgradeType::LaborerCount ? 0 : 1);
	}

	// DT(FFactoryUpgradeDefinition) 미로드 시 폴백. 정상 경로는 DT.MaxLevel.
	static int32 GetMaxLevel(EFactoryUpgradeType Type)
	{
		switch (Type)
		{
		case EFactoryUpgradeType::HoldProductionSpeed:
			return 351;  // 효과 곡선이 0.2초로 수렴하는 지점 = 상한
		case EFactoryUpgradeType::HoldProductionAmount:
			return 10000;  // 10000개까지
		case EFactoryUpgradeType::LaborerCount:
			return 0;  // 공장 단계의 DT 정원이 구매 상한을 결정한다.
		case EFactoryUpgradeType::AutoCollectionCapacity:
			return 471;  // 480분(8시간)까지
		}
		return 1;
	}
};
