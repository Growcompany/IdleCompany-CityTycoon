// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "RecruitmentData.generated.h"

/**
 * 오피스별 채용 데이터
 */
USTRUCT(BlueprintType)
struct FOfficeRecruitmentData
{
	GENERATED_BODY()

	// 건물 인덱스
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "OfficeRecruitment|Identity")
	int32 BuildingIndex = INDEX_NONE;

	// 이 건물 누적 채용 수 — 사원증 사번(뽑힌 순서) 표기용. 해고돼도 줄지 않는 단조 증가 카운터.
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "OfficeRecruitment|Identity")
	int32 TotalHiredCount = 0;

	FOfficeRecruitmentData()
		: BuildingIndex(INDEX_NONE)
	{
	}

	explicit FOfficeRecruitmentData(int32 InBuildingIndex)
		: BuildingIndex(InBuildingIndex)
	{
	}
};
