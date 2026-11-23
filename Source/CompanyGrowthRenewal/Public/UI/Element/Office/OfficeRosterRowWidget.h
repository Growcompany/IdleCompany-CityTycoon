#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "OfficeRosterRowWidget.generated.h"

class UCommonTextBlock;
class UImage;
class UTexture2D;

/** 사무실 직무 능력 한 줄. */
UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UOfficeRosterRowWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	void SetLine(UTexture2D* Icon, const FText& PowerLabel);

#if WITH_DEV_AUTOMATION_TESTS
	const UImage* GetIconForTest() const { return DisciplineIcon; }
	const UCommonTextBlock* GetPowerTextForTest() const { return PowerText; }
#endif

protected:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> DisciplineIcon = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PowerText = nullptr;

};
