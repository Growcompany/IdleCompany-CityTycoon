#include "UI/Element/CityMap/CityMapRowWidget.h"

#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/Widget.h"

namespace
{
	FLinearColor CityMapReadableIconInk(const FLinearColor& Ink, const FLinearColor& Fill)
	{
		const auto Luminance = [](const FLinearColor& Color)
		{
			return Color.R * 0.2126f + Color.G * 0.7152f + Color.B * 0.0722f;
		};
		const float InkLuma = Luminance(Ink);
		const float FillLuma = Luminance(Fill);
		constexpr float MinimumContrast = 3.f;
		if ((FMath::Max(InkLuma, FillLuma) + 0.05f) / (FMath::Min(InkLuma, FillLuma) + 0.05f) >= MinimumContrast)
			return Ink;

		// 업종 색조를 유지하며 상태판과 구분되는 쪽으로 최소한의 명도만 보정한다.
		const float DarkLuma = (FillLuma + 0.05f) / MinimumContrast - 0.05f;
		const float LightLuma = (FillLuma + 0.05f) * MinimumContrast - 0.05f;
		const float DarkBlend = DarkLuma >= 0.f && InkLuma > UE_SMALL_NUMBER
			? FMath::Clamp(1.f - DarkLuma / InkLuma, 0.f, 1.f) : 1.f;
		const float LightBlend = LightLuma <= 1.f && InkLuma < 1.f - UE_SMALL_NUMBER
			? FMath::Clamp((LightLuma - InkLuma) / (1.f - InkLuma), 0.f, 1.f) : 1.f;
		FLinearColor Result = DarkBlend <= LightBlend
			? FMath::Lerp(Ink, FLinearColor::Black, DarkBlend)
			: FMath::Lerp(Ink, FLinearColor::White, LightBlend);
		Result.A = Ink.A;
		return Result;
	}

	void SetCityMapRowTextOrCollapse(UCommonTextBlock* TextWidget, const FText& Value)
	{
		if (!TextWidget) return;
		TextWidget->SetText(Value);
		TextWidget->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UCityMapRowWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	Item = Cast<UCityMapRowItem>(ListItemObject);
	RefreshFromItem();
}

void UCityMapRowWidget::RefreshFromItem()
{
	if (!Item)
	{
		if (SelectRing) SelectRing->SetVisibility(ESlateVisibility::Collapsed);
		if (SelectedRowSurface) SelectedRowSurface->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	SetCityMapRowTextOrCollapse(NameText, Item->Name);
	SetCityMapRowTextOrCollapse(SubtitleText, Item->Subtitle);
	SetCityMapRowTextOrCollapse(StatusText, Item->Status);
	if (StatusText) StatusText->SetColorAndOpacity(FSlateColor(Item->StateInk));
	if (IconPlate)
	{
		FSlateBrush PlateBrush = IconPlate->GetBrush();
		PlateBrush.TintColor = FSlateColor(Item->IconFill);
		IconPlate->SetBrush(PlateBrush);
	}
	if (PriceText)
	{
		SetCityMapRowTextOrCollapse(PriceText, Item->Price);
		PriceText->SetColorAndOpacity(FSlateColor(Item->PriceInk));
	}
	const bool bHasIcon = Item->IconTexture || !Item->IconLetter.IsEmpty();
	if (IconRoot) IconRoot->SetVisibility(bHasIcon ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (IconImage)
	{
		IconImage->SetVisibility(Item->IconTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Item->IconTexture) IconImage->SetBrushFromTexture(Item->IconTexture, true);
		IconImage->SetColorAndOpacity(CityMapReadableIconInk(Item->IconInk, Item->IconFill));
	}
	if (IconText)
	{
		SetCityMapRowTextOrCollapse(IconText, Item->IconLetter);
		if (Item->IconTexture) IconText->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (SelectRing)
	{
		SelectRing->SetVisibility(IsListItemSelected() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (SelectedRowSurface)
	{
		SelectedRowSurface->SetVisibility(IsListItemSelected() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UCityMapRowWidget::NativeOnItemSelectionChanged(bool bIsSelected)
{
	IUserListEntry::NativeOnItemSelectionChanged(bIsSelected);
	const ESlateVisibility SelectionVisibility = bIsSelected && Item ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (SelectRing) SelectRing->SetVisibility(SelectionVisibility);
	if (SelectedRowSurface) SelectedRowSurface->SetVisibility(SelectionVisibility);
}

void UCityMapRowWidget::NativeOnClicked()
{
	Super::NativeOnClicked();
	if (Item) OnRowClicked.Broadcast(Item);
}
