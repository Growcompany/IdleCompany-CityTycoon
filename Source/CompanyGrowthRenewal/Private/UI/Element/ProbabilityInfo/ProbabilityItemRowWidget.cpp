#include "UI/Element/ProbabilityInfo/ProbabilityItemRowWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Global/GlobalUtilFunctions.h"

namespace ProbabilityItemRowLocal
{
	void ShowIf(UWidget* Widget, bool bShow)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}
	}
}

void UProbabilityItemRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	NameColor = NameText->GetColorAndOpacity();
}

FText UProbabilityItemRowWidget::BuildNameText(const FProbabilityItem& Item)
{
	if (Item.MoreCount > 0)
	{
		return FText::Format(NSLOCTEXT("ProbabilityInfo", "MoreItems", "외 {0}종"), FText::AsNumber(Item.MoreCount));
	}
	return Item.Name;
}

FText UProbabilityItemRowWidget::BuildPercentText(const FProbabilityItem& Item)
{
	const FText Percent = UGlobalUtilFunctions::FormatProbabilityPercent(Item.Percent);
	if (Item.MoreCount > 0)
	{
		return FText::Format(NSLOCTEXT("ProbabilityInfo", "EachPercent", "각 {0}"), Percent);
	}
	return Percent;
}

void UProbabilityItemRowWidget::SetItem(const FProbabilityItem& Item, FLinearColor GroupColor)
{
	const bool bLocked = !Item.LockedText.IsEmpty();

	NameText->SetText(BuildNameText(Item));
	NameText->SetColorAndOpacity(bLocked ? FSlateColor(LockedNameColor)
		: Item.MoreCount > 0 ? FSlateColor(MoreNameColor) : NameColor);

	if (TagText)
	{
		TagText->SetText(Item.Tag);
		ProbabilityItemRowLocal::ShowIf(TagText, !Item.Tag.IsEmpty());
	}
	else if (!Item.Tag.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityItemRow] %s 에 TagText 가 없어 태그 「%s」를 못 그립니다"), *GetClass()->GetName(), *Item.Tag.ToString());
	}

	if (AmountText)
	{
		AmountText->SetText(Item.AmountText);
		ProbabilityItemRowLocal::ShowIf(AmountText, !Item.AmountText.IsEmpty());
	}
	else if (!Item.AmountText.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityItemRow] %s 에 AmountText 가 없어 장수 「%s」를 못 그립니다"), *GetClass()->GetName(), *Item.AmountText.ToString());
	}

	// 아이콘 칸이 있는 WBP 만 텍스처를 읽는다. 탭을 바꿀 때마다 행 수백 개가 다시 그려지므로 경고는 원인별로 한 번만 남긴다
	if (IconImage)
	{
		UTexture2D* IconTexture = Item.Icon.IsNull() ? nullptr : Item.Icon.LoadSynchronous();
		if (IconTexture)
		{
			// 크기는 WBP 의 칸이 정한다 ― 텍스처 원본 크기로 브러시를 키우지 않는다
			IconImage->SetBrushFromTexture(IconTexture, false);
		}
		ProbabilityItemRowLocal::ShowIf(IconImage, IconTexture != nullptr);
		IconImage->SetRenderOpacity(bLocked ? LockedIconOpacity : 1.f);
		if (!Item.Icon.IsNull() && !IconTexture)
		{
			static TSet<FSoftObjectPath> WarnedFailedIcons;
			bool bAlreadyWarned = false;
			WarnedFailedIcons.Add(Item.Icon.ToSoftObjectPath(), &bAlreadyWarned);
			if (!bAlreadyWarned)
			{
				UE_LOG(LogTemp, Warning, TEXT("[ProbabilityItemRow] 아이콘 로드 실패: %s"), *Item.Icon.ToString());
			}
		}
	}
	else if (!Item.Icon.IsNull())
	{
		static TSet<FName> WarnedIconlessClasses;
		bool bAlreadyWarned = false;
		WarnedIconlessClasses.Add(GetClass()->GetFName(), &bAlreadyWarned);
		if (!bAlreadyWarned)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ProbabilityItemRow] %s 에 IconImage 가 없어 아이콘을 못 그립니다 (같은 경고는 다시 남기지 않습니다)"), *GetClass()->GetName());
		}
	}

	PercentText->SetText(BuildPercentText(Item));
	ProbabilityItemRowLocal::ShowIf(PercentText, !bLocked);
	if (LockedText)
	{
		LockedText->SetText(Item.LockedText);
		ProbabilityItemRowLocal::ShowIf(LockedText, bLocked);
	}
	else if (bLocked)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ProbabilityItemRow] %s 에 LockedText 가 없어 잠금 글 「%s」를 못 그립니다"), *GetClass()->GetName(), *Item.LockedText.ToString());
	}

	ProbabilityItemRowLocal::ShowIf(NormalPlate, !bLocked);
	ProbabilityItemRowLocal::ShowIf(LockedPlate, bLocked);

	if (GlowImage)
	{
		GlowImage->SetColorAndOpacity(FLinearColor(GroupColor.R, GroupColor.G, GroupColor.B, 1.f));
	}
}
