#pragma once

#include "CoreMinimal.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "CommonButtonBase.h"
#include "CityMapRowWidget.generated.h"

class UCommonTextBlock;
class UImage;
class UTexture2D;
class UWidget;

UCLASS()
class COMPANYGROWTHRENEWAL_API UCityMapRowItem : public UObject
{
	GENERATED_BODY()

public:
	bool bCompany = false;
	FName PlotId = NAME_None;
	int32 CompanyKey = 0;
	FText Name;
	FText Subtitle;
	FText Status;
	FText Price;
	FText IconLetter;
	FLinearColor PriceInk = FLinearColor::White;
	FLinearColor StateInk = FLinearColor::White;
	FLinearColor IconFill = FLinearColor::White;
	FLinearColor IconInk = FLinearColor::White;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> IconTexture = nullptr;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnCityMapRowClicked, UCityMapRowItem*);

UCLASS(meta=(DisableNativeTick))
class COMPANYGROWTHRENEWAL_API UCityMapRowWidget : public UCommonButtonBase, public IUserObjectListEntry
{
	GENERATED_BODY()

public:
	FOnCityMapRowClicked OnRowClicked;
	void RefreshFromItem();

protected:
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnItemSelectionChanged(bool bIsSelected) override;
	virtual void NativeOnClicked() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> NameText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> SubtitleText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> StatusText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> PriceText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> IconText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> IconImage = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> IconPlate = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> IconRoot = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> SelectRing = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> SelectedRowSurface = nullptr;

private:
	UPROPERTY(Transient)
	TObjectPtr<UCityMapRowItem> Item = nullptr;
};
