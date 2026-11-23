#pragma once

#include "CoreMinimal.h"
#include "Data/SideSkylineTypes.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "SkylineTowerTabWidget.generated.h"

class UBorder;
class UCommonTextBlock;
class UImage;
class UProgressBar;
class UTexture2D;
struct FCompanyInfoTable;
struct FSkylineTowerRow;

/** 탑 탭 한 칸에 들어갈 값. 산업 탑은 DT_CompanyInfo, 콜라보 타워는 DT_SkylineTower 의 글리프·면 색을 넣는다. */
struct FSkylineTowerTabData
{
	FName TowerKey;
	FText DisplayName;
	/** 콜라보 타워 탭의 둘째 줄("업종별 빌딩 N곳"), 본사 레벨 잠금이면 「본사 Lv.N부터」. 산업 탑은 비운다 = 접힘. */
	FText Tagline;
	TSoftObjectPtr<UTexture2D> Glyph;
	FLinearColor FaceColor = FLinearColor::Transparent;
	int32 BestFloor = 0;
	int32 MaxFloor = 0;
	bool bLocked = false;

	/**
	 * 층 수를 뺀 탭 값. 글리프·면 색은 잠금과 무관하게 탑 종류로만 정한다(산업 탑 = IndustryInfo, 콜라보 타워 = 탑 DT).
	 * IndustryInfo 는 산업 탑일 때만 본다 — 없으면 nullptr(호출부가 경고). 본사 레벨 잠금은 둘째 줄만 바꾼다.
	 */
	static FSkylineTowerTabData Make(FName InTowerKey, const FSkylineTowerRow& Tower, const FCompanyInfoTable* IndustryInfo,
		ESkylineBlockReason Block, int32 RequiredHQLevel, int32 IndustryTowerCount);
};

/**
 * 스카이라인 로비 왼쪽 레일의 탑 탭 (WBP: UIE_SkylineTowerTab). CommonButtonGroupBase 로 배타 선택한다.
 *
 * UIndustryButtonWidget 을 상속하지 않는다 — 그 타일은 ECompanyType 하나로 DT_CompanyInfo 를 직접 읽어 라벨·면을 칠하는데,
 * 콜라보 타워는 산업이 없고(None) 탭에는 최고 층·진행 막대 줄이 더 있다. 면 색 + 기울인 글리프 웰 문법만 그대로 따른다.
 * 정적 모양(판·링·자물쇠)은 WBP 소유, 여기서는 탑 데이터와 선택/잠금 표시만 바꾼다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineTowerTabWidget : public UButtonWidget
{
	GENERATED_BODY()

public:
	void ConfigureTower(const FSkylineTowerTabData& Data);

	FName GetTowerKey() const { return TowerKey; }
	bool IsTowerLocked() const { return bTowerLocked; }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;

	/** 글리프 웰 면 — 탑 면 색을 받는다(산업 시그니처색). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> GlyphWell = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> GlyphImage = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BestFloorText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UProgressBar> FloorProgress = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TaglineText = nullptr;

	/** 선택 링(#4A83DA, 폭 4) — 선택일 때만 보인다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> SelectRing = nullptr;

	/** 선택 면(밝은 판) — 선택일 때만 보인다. 기본 면은 WBP 가 늘 깔아 둔다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> SelectedFace = nullptr;

	/** 잠금 때 딤 처리할 내용 묶음(링·자물쇠는 밖에 둔다 — 같이 흐려지면 잠금 표시가 안 읽힌다). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> TabContent = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> LockIcon = nullptr;

	/** 잠긴 탭 내용 불투명도(스펙 §2.1 잠금 딤). */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float LockedContentOpacity = 0.45f;

private:
	void UpdateSelectionVisuals(bool bInSelected);

	FName TowerKey;
	bool bTowerLocked = false;
};
