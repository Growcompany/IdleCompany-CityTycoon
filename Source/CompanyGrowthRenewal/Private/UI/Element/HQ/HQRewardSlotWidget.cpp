// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/HQ/HQRewardSlotWidget.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Enum/WidgetType.h"
#include "InputCoreTypes.h"
#include "Manager/TableManagerSubsystem.h"
#include "UI/Element/Common/IconBrushUtils.h"
#include "UI/Element/Common/ItemTooltipWidget.h"

void UHQRewardSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 칸 전체가 누름 영역 — 안쪽 그림·배지는 저작에서 HitTestInvisible 이다
	SetVisibility(ESlateVisibility::Visible);
}

void UHQRewardSlotWidget::NativeDestruct()
{
	if (ActiveTooltip)
	{
		ActiveTooltip->RemoveFromParent();
		ActiveTooltip = nullptr;
	}
	Super::NativeDestruct();
}

FReply UHQRewardSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 터치는 손을 뗄 때 툴팁을 띄운다 — 누르는 순간 처리해 두어야 뗌 이벤트가 이 칸으로 온다
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton || InMouseEvent.IsTouchEvent())
	{
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UHQRewardSlotWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton || InMouseEvent.IsTouchEvent())
	{
		ShowTooltip();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UHQRewardSlotWidget::ShowTooltip()
{
	if (TooltipName.IsEmpty()) return;

	if (!ActiveTooltip)
	{
		UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		const TSubclassOf<UUserWidget> TooltipClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::ItemTooltip) : nullptr;
		if (!TooltipClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("[HQRewardSlot] EWidgetType::ItemTooltip 미등록"));
			return;
		}
		ActiveTooltip = CreateWidget<UItemTooltipWidget>(this, TooltipClass);
	}
	if (!ActiveTooltip) return;

	// 보상 칸 묶음 바로 아래(레벨업 버튼 위 빈칸)에 묶음 왼쪽을 맞춰 띄운다 — 반투명 툴팁이 다른 칸을 덮지 않는다.
	// 묶음(부모 패널)을 못 찾으면 이 칸 아래로 떨어뜨린다
	const UPanelWidget* Block = GetParent();
	const FGeometry& AnchorGeometry = Block ? Block->GetCachedGeometry() : GetCachedGeometry();
	const FVector2D Anchor = AnchorGeometry.LocalToAbsolute(FVector2D(0.f, AnchorGeometry.GetLocalSize().Y));
	ActiveTooltip->ShowAt(Anchor, TooltipName, TooltipIcon, TooltipDesc, 0, TooltipDuration, ETooltipAnchor::BelowAnchor);
}

void UHQRewardSlotWidget::SetReward(const FHQRewardSlot& Reward, int32 RewardCountInCard)
{
	const bool bSingle = RewardCountInCard <= 1;
	const float Side = bSingle ? SingleTileSize : RewardCountInCard <= 3 ? FewTileSize : ManyTileSize;
	if (TileSize)
	{
		TileSize->SetWidthOverride(Side);
		TileSize->SetHeightOverride(Side + LipHeight);
		// 칸 둘레 투명 여백도 이 위젯의 누름 영역이다 — 작은 칸도 141 을 누를 수 있게
		if (UVerticalBoxSlot* TileSlot = Cast<UVerticalBoxSlot>(TileSize->Slot))
		{
			const float PadX = FMath::Max(0.f, (MinTouchSize - Side) * 0.5f);
			const float PadY = FMath::Max(0.f, (MinTouchSize - Side - LipHeight) * 0.5f);
			TileSlot->SetPadding(FMargin(PadX, PadY));
		}
	}

	switch (Reward.Style)
	{
	case EHQRewardSlotStyle::Feature:
		ApplyTileBrushes(PlainFace, PlainSheen, FeatureRim, FeatureRimWidth, FeatureLip);
		break;
	case EHQRewardSlotStyle::Menu:
		ApplyTileBrushes(MenuFace, MenuSheen, MenuRim, PlainRimWidth, MenuLip);
		break;
	default:
		ApplyTileBrushes(PlainFace, PlainSheen, PlainRim, PlainRimWidth, PlainLip);
		break;
	}
	if (TileGlow)
	{
		TileGlow->SetVisibility(Reward.Style == EHQRewardSlotStyle::Feature ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	const bool bPhoto = Reward.Style == EHQRewardSlotStyle::Building;
	if (PhotoImage)
	{
		PhotoImage->SetVisibility(bPhoto && Reward.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bPhoto && Reward.Icon)
		{
			const float Inner = Side - 2.f * PlainRimWidth;
			CGIconBrush::ApplyResource(PhotoImage, Reward.Icon, FVector2D(Inner, Inner));
		}
	}
	if (IconImage)
	{
		IconImage->SetVisibility(!bPhoto && Reward.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (!bPhoto && Reward.Icon)
		{
			ApplyIcon(Reward.Icon, Side * (Reward.Style == EHQRewardSlotStyle::Menu ? MenuIconFill : IconFill));
		}
	}
	if (!Reward.Icon)
	{
		UE_LOG(LogTemp, Warning, TEXT("[HQRewardSlot] Icon missing for reward '%s'"), *Reward.Caption.ToString());
	}

	if (CountBadge) CountBadge->SetVisibility(Reward.Count.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (CountText) CountText->SetText(Reward.Count);

	// 툴팁 이름 = 보상 이름 + 수량(있을 때)
	TooltipName = Reward.Count.IsEmpty() ? Reward.Caption
		: FText::Format(NSLOCTEXT("HQ", "RewardTooltipNameWithCount", "{0} {1}"), Reward.Caption, Reward.Count);
	TooltipDesc = Reward.Description;
	TooltipIcon = Reward.Icon;
}

void UHQRewardSlotWidget::ApplyTileBrushes(const FLinearColor& Face, const FLinearColor& Sheen, const FLinearColor& Rim, float RimWidth, const FLinearColor& Lip)
{
	// 모서리 반경은 WBP 저작값 그대로 두고 브러시 색만 바꾼다 (BrushColor 는 저작 색에 곱해진다)
	if (TileLip)
	{
		FSlateBrush LipBrush = TileLip->Background;
		LipBrush.TintColor = FSlateColor(Lip);
		TileLip->SetBrush(LipBrush);
	}
	if (TileFace)
	{
		// 안쪽 여백 = 테 두께라 빌딩 사진이 테를 덮지 않는다
		FSlateBrush FaceBrush = TileFace->Background;
		FaceBrush.TintColor = FSlateColor(Face);
		FaceBrush.OutlineSettings.Color = FSlateColor(Rim);
		FaceBrush.OutlineSettings.Width = RimWidth;
		TileFace->SetBrush(FaceBrush);
		TileFace->SetPadding(FMargin(RimWidth));
	}
	if (TileSheen) TileSheen->SetColorAndOpacity(Sheen);
}

void UHQRewardSlotWidget::ApplyIcon(UObject* Icon, float BoxSize)
{
	CGIconBrush::ApplyResource(IconImage, Icon, CGIconBrush::FitInBox(Icon, FVector2D(BoxSize, BoxSize)));
}
