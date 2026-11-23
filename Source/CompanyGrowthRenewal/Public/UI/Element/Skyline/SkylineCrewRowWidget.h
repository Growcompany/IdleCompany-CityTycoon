#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "Data/EmployeeTypes.h"
#include "Data/SideSkylineAce.h"
#include "SkylineCrewRowWidget.generated.h"

class UCommonTextBlock;
class UImage;
class USizeBox;

/**
 * 스카이라인 로비 오른쪽 판의 출전 1행 (WBP: UIE_SkylineCrewRow). 두 모드가 같은 행 모양을 쓴다.
 * 에이스 모드(업종 탑) = 초상화 · 분야 + "N위" · 이름 · 파워. 빌딩 모드(콜라보 타워) = 업종 아이콘 · "업종 · 직원 N명" · 회사 이름 · 합산.
 *
 * 로스터 카드(UEmployeeRosterCardWidget)를 상속하지 않는다 — 저 카드는 CommonButtonBase 라 선택·클릭 계약을 끌고 오는데,
 * 이 행은 "누가 오르는지"만 보여 주는 표시용이다. 초상 로드만 그 클래스의 static 공유 루틴을 쓴다.
 * 빈 칸(후보 없음)도 같은 행 모양을 유지한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineCrewRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	/** 에이스 모드. Employee == nullptr 이면 빈 슬롯. SlotCount = 그 산업의 분야 슬롯 수(제조 3분야의 아이콘 재사용 매핑에 쓴다). */
	void SetAce(const FSkylineAce& Ace, const FEmployeeInstance* Employee, int32 SlotCount);

	/** 빌딩 모드. 빈 칸이면 "{업종} 빌딩 없음". 아이콘 = 보유 빌딩 목록과 같은 DT_CompanyInfo.PanelIcon. */
	void SetBuilding(const FSkylineAce& Building);

	/** 행 높이 — 탑마다 슬롯 수가 달라(6/3/최대4) 판 높이 예산을 슬롯 수로 나눈다. 초상은 정사각으로 함께 맞춘다. */
	void SetRowHeight(float Height);

protected:
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<USizeBox> RowSize = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<USizeBox> PortraitSize = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> PortraitImage = nullptr;

	/** 초상이 없거나(아직 촬영 전) 빈 슬롯일 때의 실루엣. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> EmptyPortrait = nullptr;

	/** 빌딩 모드 아이콘 밑 한 단 어두운 판 — 남색 게임 아이콘이 다크 우물에 묻히지 않게(업종 공통, 모양은 WBP, 밝은 빛은 대비를 낮춰 기각). 에이스 모드·빈 칸은 접는다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> BuildingIconPlate = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> DisciplineIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> DisciplineText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> NameText = nullptr;

	/** 파워 숫자 + "파워" 캡션 묶음 — 빈 슬롯이면 접고 EmptyHintText 를 보인다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> PowerBox = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PowerText = nullptr;

	/** "파워"(에이스) / "합산"(빌딩). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PowerCaption = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> EmptyHintText = nullptr;

	/** 초상 다운스케일 예산 — 가장 큰 행(정사각 194) 기준. */
	UPROPERTY(EditAnywhere, Category = "Portrait")
	FVector2D PortraitLoadSize = FVector2D(200.f, 250.f);

	/** 초상 위쪽 여백 비율(폭 대비) — 머리 위를 조금 잘라 얼굴을 정사각 칸 가운데로 올린다(시안 top -4%). */
	UPROPERTY(EditAnywhere, Category = "Portrait")
	float PortraitTopCrop = 0.04f;

	/** 행 높이 − 이 값 = 초상 한 변(시안 위아래 8 여백). */
	UPROPERTY(EditAnywhere, Category = "Portrait")
	float PortraitInset = 16.f;

private:
	void ApplyPortrait();
	void HandlePortraitUpdated(int32 EmployeeID, int64 Revision);

	int32 CurrentEmployeeID = INDEX_NONE;
};
