#include "UI/Element/Skyline/SkylineTowerTabWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Engine/Texture2D.h"
#include "Manager/SideContentSubsystem.h"
#include "Table/CompanyInfoTable.h"
#include "Table/SkylineTowerTable.h"

FSkylineTowerTabData FSkylineTowerTabData::Make(FName InTowerKey, const FSkylineTowerRow& Tower, const FCompanyInfoTable* IndustryInfo,
	ESkylineBlockReason Block, int32 RequiredHQLevel, int32 IndustryTowerCount)
{
	FSkylineTowerTabData Data;
	Data.TowerKey = InTowerKey;
	Data.DisplayName = Tower.DisplayName;
	Data.bLocked = USideContentSubsystem::IsSkylineTowerLockReason(Block);
	if (Tower.bAllStar)
	{
		// 콜라보 타워만 탑 DT 의 글리프·면 색을 쓴다 — 산업이 없다
		Data.Glyph = Tower.GlyphIcon;
		Data.FaceColor = Tower.FaceColor;
		Data.Tagline = FText::Format(NSLOCTEXT("Skyline", "AllStarTaglineBuilding", "업종별 빌딩 {0}곳"), FText::AsNumber(IndustryTowerCount));
	}
	else if (IndustryInfo)
	{
		Data.Glyph = IndustryInfo->GlyphIcon;
		Data.FaceColor = IndustryInfo->ButtonFaceColor;
	}
	// 본사 레벨 잠금은 자물쇠만으로는 언제 열리는지 모른다 — 둘째 줄에 레벨(띠 문구 「본사 Lv.N에 열립니다」의 짧은 꼴)
	if (Block == ESkylineBlockReason::HQLocked)
	{
		Data.Tagline = FText::Format(NSLOCTEXT("Skyline", "TowerTaglineHQLocked", "본사 Lv.{0}부터"), FText::AsNumber(RequiredHQLevel));
	}
	return Data;
}

void USkylineTowerTabWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	UpdateSelectionVisuals(GetSelected());
}

void USkylineTowerTabWidget::ConfigureTower(const FSkylineTowerTabData& Data)
{
	TowerKey = Data.TowerKey;
	bTowerLocked = Data.bLocked;

	SetButtonText(Data.DisplayName);

	if (TaglineText)
	{
		TaglineText->SetText(Data.Tagline);
		TaglineText->SetVisibility(Data.Tagline.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	if (GlyphWell)
	{
		if (Data.FaceColor.A > 0.0f)
		{
			GlyphWell->SetBrushColor(Data.FaceColor);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineTowerTab] '%s' 면 색 미지정(알파 0) — WBP 기본 면 유지"), *TowerKey.ToString());
		}
	}
	if (GlyphImage)
	{
		UTexture2D* Glyph = Data.Glyph.IsNull() ? nullptr : Data.Glyph.LoadSynchronous();
		if (Glyph) GlyphImage->SetBrushFromTexture(Glyph);
		GlyphImage->SetVisibility(Glyph ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}

	if (BestFloorText) BestFloorText->SetText(FText::AsNumber(Data.BestFloor));
	if (FloorProgress)
	{
		FloorProgress->SetPercent(Data.MaxFloor > 0 ? FMath::Clamp(static_cast<float>(Data.BestFloor) / Data.MaxFloor, 0.0f, 1.0f) : 0.0f);
	}

	if (TabContent) TabContent->SetRenderOpacity(bTowerLocked ? LockedContentOpacity : 1.0f);
	if (LockIcon) LockIcon->SetVisibility(bTowerLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void USkylineTowerTabWidget::NativeOnSelected(bool bBroadcast)
{
	Super::NativeOnSelected(bBroadcast);
	UpdateSelectionVisuals(true);
}

void USkylineTowerTabWidget::NativeOnDeselected(bool bBroadcast)
{
	Super::NativeOnDeselected(bBroadcast);
	UpdateSelectionVisuals(false);
}

void USkylineTowerTabWidget::UpdateSelectionVisuals(bool bInSelected)
{
	const ESlateVisibility Shown = bInSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (SelectRing) SelectRing->SetVisibility(Shown);
	if (SelectedFace) SelectedFace->SetVisibility(Shown);
}
