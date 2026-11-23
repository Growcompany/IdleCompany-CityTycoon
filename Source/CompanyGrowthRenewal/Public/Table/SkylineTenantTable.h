#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Enum/CompanyType.h"
#include "SkylineTenantTable.generated.h"

/**
 * 스카이라인 일반 층 입주사 1행 (DT_SkylineTenant). 등반 시작 때 층마다 이 풀에서 하나를 굴린다.
 * 보스 층은 여기서 뽑지 않고 DT_SkylineFloor.TenantName 을 보스 이름으로 쓴다.
 */
USTRUCT(BlueprintType)
struct COMPANYGROWTHRENEWAL_API FSkylineTenantRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText DisplayName;

	/** "게임 · 중견 개발사" 같은 한 줄. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText Subtitle;

	/** 선형. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FLinearColor LogoColor = FLinearColor::White;

	/** 라틴 대문자 1글자(Bungee 로 그린다). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FString LogoLetter;

	/** None = 모든 탑 공용. 산업이 있는 행은 그 산업 탑과 콜라보 타워(AllStar)에만 나온다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	ECompanyType Industry = ECompanyType::None;
};
