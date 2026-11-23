#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "Data/EmployeeTypes.h"
#include "Data/SideSkylineAce.h"
#include "SkylineAceCardWidget.generated.h"

class UCommonTextBlock;
class UImage;

/**
 * 스카이라인 등반 장면 아래 출전 카드 한 장 (WBP: UIE_SkylineAceCard) — 세로 초상 · 분야 · 파워.
 * 콜라보 타워는 같은 카드의 빌딩 모드(업종 아이콘 · 업종 · 합산 파워).
 * 이번 층 조건 대상이면 위로 올라오고 블루 링 + 배율 칩이 붙는다(색만이 아니라 위치·칩 글자로도 구분).
 * 로비 에이스 행(USkylineCrewRowWidget)과 데이터는 같지만 모양(세로 카드 · 들림 연출)이 달라 따로 둔다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineAceCardWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	/** 에이스 모드. Employee == nullptr 이면 빈 슬롯. */
	void SetAce(const FSkylineAce& Ace, const FEmployeeInstance* Employee);

	/** 빌딩 모드 — 초상 자리에 보유 빌딩 목록과 같은 업종 아이콘(DT_CompanyInfo.PanelIcon). */
	void SetBuilding(const FSkylineAce& Building);

	/** 조건 대상 표시. MulLabel = "×1.5". bInstant 면 들림 연출 없이 바로 최종 자세. */
	void SetHot(bool bHot, const FText& MulLabel, bool bInstant = false);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

	/** 들림(위로 이동)이 걸리는 판 — 카드 슬롯 자리는 그대로 두고 그리는 위치만 민다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> CardLift = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> PortraitImage = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> EmptyPortrait = nullptr;

	/** 빌딩 모드 아이콘 밑 한 단 어두운 판 — 남색 게임 아이콘이 다크 우물에 묻히지 않게(업종 공통, 모양은 WBP, 밝은 빛은 대비를 낮춰 기각). 에이스 모드·빈 칸은 접는다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> BuildingIconPlate = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> DisciplineText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PowerText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> HotRing = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> MulChip = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> MulText = nullptr;

	/** 조건 대상 카드가 올라오는 높이(시안 34). */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float HotLift = 34.f;

	/** 들림 연출 길이(초). UI 모션 0.3초 이내 규칙(시안 B 용수철 0.26초 cubic-bezier(.3,1.8,.5,1)). */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float LiftSeconds = 0.26f;

	UPROPERTY(EditAnywhere, Category = "Portrait")
	FVector2D PortraitLoadSize = FVector2D(200.f, 250.f);

	/** 빌딩 모드 아이콘 크기 — 초상 칸(200x250)의 글자 받침 위 영역에 정사각으로. */
	UPROPERTY(EditAnywhere, Category = "Portrait")
	FVector2D BuildingIconSize = FVector2D(176.f, 176.f);

private:
	void ApplyPortrait();
	void HandlePortraitUpdated(int32 EmployeeID, int64 Revision);
	/** 0 = 제자리 · 1 = HotLift 만큼 들림(용수철 곡선은 1 을 살짝 넘는다). */
	void ApplyLift(float Position);

	int32 CurrentEmployeeID = INDEX_NONE;
	/** WBP 에 구운 초상 브러시 크기 — 빌딩 모드에서 바꾼 크기를 에이스 모드로 돌아올 때 되돌린다. */
	FVector2D PortraitImageSize = FVector2D::ZeroVector;
	/** CSS transition 처럼 지금 위치에서 목표까지 — 진행도·출발 위치·목표. */
	float LiftProgress = 1.f;
	float LiftFrom = 0.f;
	float LiftPosition = 0.f;
	float LiftTarget = 0.f;
};
