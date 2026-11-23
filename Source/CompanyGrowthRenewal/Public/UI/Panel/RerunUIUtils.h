#pragma once

#include "CoreMinimal.h"

class UGameInstance;
class UImage;
class UBorder;
class UCommonTextBlock;
struct FBestLaunchRecord;

// 재출시 창 · 관리 창 · 회사 줄 · 사무실 카드가 같은 표기를 쓰도록 모은 표시 함수
namespace CGRerunUI
{
	// 60분 미만 「N분」, 이상 「N시간 M분」
	FText FormatDuration(double Seconds);
	// 남은 시간 「MM:SS」(1시간 이상이면 「H:MM:SS」)
	FText FormatCountdown(double Seconds);
	// 한국식 축약(만/억/조)
	FText FormatMoney(double Amount);
	// 「회사 이름 · 작품 이름」의 회사 이름 ― 건물 표시 이름(「{업종}회사 N」)
	FText CompanyName(const UGameInstance* GI, int32 BuildingID);
	// 표지 그림(DT_Project_* Icon). 없으면 이미지를 숨긴다.
	void ApplyCover(UImage* Target, const UGameInstance* GI, const FBestLaunchRecord& Record);
	// 등급 메달(출시·결산과 같은 DT 재질)
	void ApplyGrade(UGameInstance* GI, int32 BuildingID, const FBestLaunchRecord& Record, UBorder* Box, UCommonTextBlock* Text);
}
