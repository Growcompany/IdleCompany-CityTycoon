#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Enum/CompanyType.h"
#include "Data/SideSkylineTypes.h"
#include "SkylineTowerTable.generated.h"

class UTexture2D;

/**
 * 스카이라인 탑 1행 (DT_SkylineTower). RowName = TowerKey — Game · IT · Electronics · Automobile · AllStar.
 * 콜라보 타워의 식별자는 AllStar 다. 표시명은 DT DisplayName.
 *
 * 레일 글리프·면 색: 산업 행은 DT_CompanyInfo(GlyphIcon · ButtonFaceColor)를 쓰고 여기 칸은 비운다.
 * 산업이 없는 AllStar 만 이 DT 의 GlyphIcon · FaceColor 를 쓴다.
 */
USTRUCT(BlueprintType)
struct COMPANYGROWTHRENEWAL_API FSkylineTowerRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 콜라보 타워 = None. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	ECompanyType Industry = ECompanyType::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bAllStar = false;

	/** 레일 순서(오름차순). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 SortOrder = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText DisplayName;

	/** 이 탑만의 본사 레벨 잠금. 0 = 스카이라인 전체 잠금(DT_MenuUnlock SkylineTile)만 따른다. 전체 잠금보다 낮으면 전체 잠금이 이긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 RequiredHQLevel = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float RequiredBase = 68.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float RequiredMul = 1.05f;

	/** 이 수의 배수 층이 보스. 0 = 보스 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 BossEvery = 10;

	/** 1 보다 크면 보스 다음 층이 보스보다 싸다 — 관문 리듬은 확정된 의도다(DECISION_RECORDS §13.3). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float BossMul = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float ConditionMul = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName LootKey;

	/** 비면 보스 층도 일반 표만 굴린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName BossLootKey;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName MilestoneLootKey;

	/** 3D 빌딩 외형 = BuildingDataTable 행 이름(B1~B40). 탑마다 다른 건물. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName BuildingRow;

	/** AllStar 전용. 산업 행은 비운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSoftObjectPtr<UTexture2D> GlyphIcon;

	/** AllStar 전용(선형). 산업 행은 알파 0 = 미지정. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FLinearColor FaceColor = FLinearColor::Transparent;

	/** 최고 층은 탑이 아니라 DT_SkylineFloor 마지막 밴드가 정한다 — 호출자가 넘긴다. */
	FSkylineCurve ToCurve(int32 MaxFloor) const
	{
		FSkylineCurve Curve;
		Curve.Base = RequiredBase;
		Curve.Mul = RequiredMul;
		Curve.BossEvery = BossEvery;
		Curve.BossMul = BossMul;
		Curve.ConditionMul = ConditionMul;
		Curve.MaxFloor = MaxFloor;
		return Curve;
	}
};
