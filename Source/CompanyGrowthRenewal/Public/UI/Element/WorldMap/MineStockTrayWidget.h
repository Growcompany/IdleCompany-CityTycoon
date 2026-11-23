#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "CommonUserWidget.h"
#include "Enum/CountryType.h"
#include "Enum/ResourceType.h"
#include "MineStockTrayWidget.generated.h"

class UImage;
class UCommonTextBlock;
class UPanelWidget;
class UGameInstance;
class UTexture2D;

/** 지도 원자재 줄 한 칸 = 라인이 있는 자원 1종의 창고 상태. */
struct COMPANYGROWTHRENEWAL_API FMineStockTrayEntry
{
	EResourceType Resource = EResourceType::None;
	// 칸을 누르면 열 서랍 = 그 자원을 캐는 나라(여럿이면 한도가 가장 큰 라인의 나라)
	ECountryType Country = ECountryType::None;
	int64 Stock = 0;
	int64 Cap = 0;
	float RatePerMinute = 0.0f;
	bool bFull = false;
};

namespace MineStockTray
{
	// 라인이 있는 자원만, EResourceType 순서.
	COMPANYGROWTHRENEWAL_API TArray<FMineStockTrayEntry> BuildEntries(const UGameInstance* GI);
	// 「1,240 / 2,000」
	COMPANYGROWTHRENEWAL_API FText AmountText(int64 Stock, int64 Cap);
	// 「+3/분」, 가득이면 「가득 참」
	COMPANYGROWTHRENEWAL_API FText RateText(const FMineStockTrayEntry& Entry);
}

DECLARE_DELEGATE_OneParam(FOnMineStockCountryRequested, ECountryType /*Country*/);

/** 원자재 줄의 한 칸(UIE_MineStockTrayEntry). 외형은 WBP, 값은 ApplyEntry 가 싣는다. */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UMineStockTrayEntryWidget : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	void ApplyEntry(const FMineStockTrayEntry& Entry, UTexture2D* Icon);
	// 마지막으로 실은 창고 값과 같은지 — 같으면 문구·아이콘을 다시 만들 필요가 없다(아이콘은 자원별 고정)
	bool IsShowing(const FMineStockTrayEntry& Entry) const;
	ECountryType GetCountry() const { return Country; }
	EResourceType GetResource() const { return Resource; }

	FOnMineStockCountryRequested OnCountryRequested;

protected:
	virtual void NativeOnClicked() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> AmountText;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> RateText;

	UPROPERTY(EditAnywhere, Category = "Tray")
	FLinearColor RateInk = FLinearColor::FromSRGBColor(FColor(0xB5, 0xE9, 0x4F));

	UPROPERTY(EditAnywhere, Category = "Tray")
	FLinearColor FullInk = FLinearColor::FromSRGBColor(FColor(0xF0, 0xA2, 0x3A));

private:
	ECountryType Country = ECountryType::None;
	EResourceType Resource = EResourceType::None;
	FMineStockTrayEntry AppliedEntry;
	bool bHasAppliedEntry = false;
};

/**
 * 월드맵 왼쪽 위(재화 줄 아래) 원자재 줄(UIE_MineStockTray). 라인이 있는 자원만 칸으로 보여 주고,
 * 칸을 누르면 그 자원을 캐는 나라의 서랍을 열어 달라고 알린다. 값은 짧은 주기로 매니저에서 읽는다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UMineStockTrayWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void Refresh();
	int32 GetEntryCount() const { return Entries.Num(); }

	FOnMineStockCountryRequested OnCountryRequested;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UPanelWidget> EntryBox;

private:
	void HandleEntryClicked(ECountryType Country);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMineStockTrayEntryWidget>> Entries;

	float RefreshElapsed = 0.f;
	bool bMissingClassWarned = false;
};
