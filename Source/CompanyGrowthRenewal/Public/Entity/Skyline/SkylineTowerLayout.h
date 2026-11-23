#pragma once

#include "CoreMinimal.h"

/**
 * 스카이라인 탑의 층 배치 계산(액터 없이 테스트 가능한 순수 함수).
 * 층 번호는 1부터, 인스턴스 인덱스는 0부터다. Z 는 탑 몸통 시작면(받침 위) 기준 cm.
 */
struct COMPANYGROWTHRENEWAL_API FSkylineTowerLayout
{
	static constexpr int32 FloorsPerSection = 10;

	/** 층 한가운데 높이. */
	static float FloorZ(int32 Floor, float FloorHeightCm);

	/** 층 바닥면 높이. */
	static float FloorBaseZ(int32 Floor, float FloorHeightCm);

	/** 0 = 1~10층. */
	static int32 SectionIndex(int32 Floor);

	/** 섹션마다 폭이 SetbackPerSection 만큼 줄어든 배율(1 = 맨 아래 섹션). */
	static float SectionScale(int32 Floor, float SetbackPerSection);

	/** 10의 배수 층 = 구간 띠가 붙는 층. */
	static bool IsBandFloor(int32 Floor);

	/** 불 켜진 층 수 → 켜진 인스턴스 인덱스 / 꺼진 인스턴스 인덱스(둘 다 오름차순). */
	static void SplitLit(int32 LitFloors, int32 TotalFloors, TArray<int32>& OutLit, TArray<int32>& OutDark);
};
