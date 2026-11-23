#include "CoreMinimal.h"

#if WITH_EDITOR

// 라이브옵스 창(미션·소식·우편함) 여백 리듬 + 공용 레일 — 기존 WBP 를 통째로 다시 만들지 않고 이름으로 찾은 슬롯만 고친다.
// 레일 창(미션·소식)은 본사 운영 창과 같은 구조로 맞춘다: 제목 줄 바로 아래부터 왼쪽 레일(세로 그라데이션, 왼쪽 아래만 둥긂) +
// 오른쪽 남색 보드(#151E30→#0E1524, 오른쪽 아래만 둥긂). 공용 레일 선택 면(CUI_Style2_TabButton_PanelRail)의 오른쪽 끝이
// 보드 윗색이라 선택 탭이 보드와 한 장으로 이어진다. 보드 안쪽 여백 44·40, 목록↔아래 줄 24, 탭 168 · 글자 35 · 탭 사이 12.
// 우편함은 레일이 없어 여백만 맞춘다. 공용 창 틀(UIE_ModalFrame)·공용 탭(UIE_RailTab)은 건드리지 않는다. 재실행해도 같은 결과가 된다.
// 에디터 콘솔: CGR.UI.ApplyLiveOpsSpacing

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Styling/SlateColor.h"
#include "UI/Element/Buttons/IconWithButtonWidget.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

namespace CGRLiveOpsSpacing
{
	// 레일 창 보드 안쪽 여백 = 본사 HQSpace::PageX/PageY
	constexpr float BoardX = 44.f;
	constexpr float BoardY = 40.f;
	// 레일 탭 왼쪽 들여쓰기 = 본사 HQRail::InsetLeft
	constexpr float RailInsetLeft = 14.f;
	// 우편함(레일·보드 없음): 창 틀 본문 위 16(기존) + 24 = 제목 줄 아래 40, 창 틀 안쪽 여백(약 27) 위에 더하는 좌우·아래
	constexpr float ContentTop = 24.f;
	constexpr float ContentSide = 16.f;
	constexpr float ContentBottom = 12.f;
	// 목록 ↔ 아래 줄(안내·모두 받기) = 묶음 사이
	constexpr float ListToFooter = 24.f;
	// 공용 레일 탭 (본사 레일과 같은 크기)
	constexpr float TabHeight = 168.f;
	constexpr float TabGap = 12.f;
	constexpr float TabLabel = 35.f;
	static const TCHAR* PanelRailStyle = TEXT("/Game/CompanyGrowth/UI/CommonStyle/Button/CUI_Style2_TabButton_PanelRail.CUI_Style2_TabButton_PanelRail_C");
	// 탭 글자 = 본사·설정 레일과 같은 잉크(선택 #DCEBFA, 비선택 #8C97AA). 비선택 아이콘도 비선택 글자색
	static const FLinearColor RailInkSelected = FLinearColor(FColor(0xDC, 0xEB, 0xFA));
	static const FLinearColor RailInkNormal = FLinearColor(FColor(0x8C, 0x97, 0xAA));
	// 본사 보드·레일과 같은 색·텍스처 (HQPanelAuthoring HQPal::Board/BoardTop, PageShell, ReorderRailTabs)
	static const FLinearColor BoardBottom = FLinearColor(FColor(0x0E, 0x15, 0x24));
	static const FLinearColor BoardTop = FLinearColor(FColor(0x15, 0x1E, 0x30));
	static const FLinearColor BoardGlow = FLinearColor(FColor(0x56, 0x80, 0xC4)).CopyWithNewOpacity(0.20f);
	static const TCHAR* SheenPath = TEXT("/Game/CompanyGrowth/UI/Textures/HQ/T_HQ_SheenV.T_HQ_SheenV");
	static const TCHAR* GlowPath = TEXT("/Game/CompanyGrowth/UI/Textures/Gradation/Glow_Oval.Glow_Oval");
	static const TCHAR* RailGradPath = TEXT("/Game/CompanyGrowth/UI/Textures/HQ/T_HQ_RailGradV.T_HQ_RailGradV");

	static FSlateBrush Rounded(const FLinearColor& Fill, const FVector4& Radii, UObject* Resource = nullptr, const FVector2D& Size = FVector2D::ZeroVector)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radii, FSlateColor(FLinearColor::Transparent), 0.f);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		Brush.Margin = FMargin(0.f);
		if (Resource)
		{
			Brush.SetResourceObject(Resource);
			Brush.ImageSize = Size;
		}
		return Brush;
	}

	static bool CanAuthor()
	{
		if (!GEditor || GEditor->PlayWorld || !IsInGameThread())
		{
			UE_LOG(LogTemp, Error, TEXT("[LiveOpsSpacing] Requires the editor game thread with PIE stopped"));
			return false;
		}
		return true;
	}

	static bool CompileAndSave(UWidgetBlueprint* Blueprint)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FCompilerResultsLog Log;
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Log);
		const bool bCompiled = Log.NumErrors == 0 && Blueprint->Status != BS_Error;
		UPackage* Package = Blueprint->GetOutermost();
		Package->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		const bool bSaved = bCompiled && UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs);
		UE_LOG(LogTemp, Display, TEXT("[LiveOpsSpacing] %s compile %s (errors %d, warnings %d) save %s"), *Blueprint->GetName(),
			bCompiled ? TEXT("OK") : TEXT("FAILED"), Log.NumErrors, Log.NumWarnings, bSaved ? TEXT("OK") : TEXT("FAILED"));
		return bSaved;
	}

	struct FEdit
	{
		UWidgetBlueprint* Blueprint = nullptr;
		int32 Missing = 0;

		template <typename T>
		T* Find(const TCHAR* Name)
		{
			T* Widget = Blueprint ? Cast<T>(Blueprint->WidgetTree->FindWidget(FName(Name))) : nullptr;
			if (!Widget)
			{
				++Missing;
				UE_LOG(LogTemp, Error, TEXT("[LiveOpsSpacing] %s: widget %s missing"), Blueprint ? *Blueprint->GetName() : TEXT("?"), Name);
			}
			return Widget;
		}

		// 세로/가로 상자 슬롯 여백 — 이름 있는 위젯의 부모 슬롯에 그대로 싣는다
		void Pad(const TCHAR* Name, const FMargin& Padding)
		{
			UWidget* Widget = Find<UWidget>(Name);
			if (!Widget) return;
			if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Widget->Slot)) { VSlot->SetPadding(Padding); return; }
			if (UHorizontalBoxSlot* HSlot = Cast<UHorizontalBoxSlot>(Widget->Slot)) { HSlot->SetPadding(Padding); return; }
			if (UOverlaySlot* OSlot = Cast<UOverlaySlot>(Widget->Slot)) { OSlot->SetPadding(Padding); return; }
			++Missing;
			UE_LOG(LogTemp, Error, TEXT("[LiveOpsSpacing] %s: %s has an unsupported slot"), *Blueprint->GetName(), Name);
		}

		// 탭 묶음(탭 + 알림 점 오버레이)을 높이 상자에 담는다 — 이미 담겨 있으면 그 상자를 쓴다
		USizeBox* HeightBox(const TCHAR* ItemName, const TCHAR* BoxName)
		{
			UWidget* Item = Find<UWidget>(ItemName);
			if (!Item) return nullptr;
			USizeBox* Box = Cast<USizeBox>(Item->GetParent());
			if (!Box || Box->GetFName() != FName(BoxName))
			{
				UPanelWidget* Parent = Item->GetParent();
				const int32 Index = Parent ? Parent->GetChildIndex(Item) : INDEX_NONE;
				if (!Parent || Index == INDEX_NONE)
				{
					++Missing;
					return nullptr;
				}
				Box = Blueprint->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), FName(BoxName));
				Box->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
				Parent->RemoveChildAt(Index);
				Parent->InsertChildAt(Index, Box);
				Box->AddChild(Item);
			}
			Box->SetHeightOverride(TabHeight);
			return Box;
		}

		// 이름 있는 이미지를 찾거나(재실행) 오버레이에 새로 만든다
		UImage* Layer(UOverlay* Parent, const TCHAR* Name, const FSlateBrush& Brush, const FMargin& Padding, EHorizontalAlignment H, EVerticalAlignment V)
		{
			UImage* Img = Cast<UImage>(Blueprint->WidgetTree->FindWidget(FName(Name)));
			if (!Img)
			{
				Img = Blueprint->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), FName(Name));
				Parent->AddChild(Img);
			}
			Img->SetBrush(Brush);
			Img->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (UOverlaySlot* OSlot = Cast<UOverlaySlot>(Img->Slot))
			{
				OSlot->SetPadding(Padding);
				OSlot->SetHorizontalAlignment(H);
				OSlot->SetVerticalAlignment(V);
			}
			return Img;
		}

		// 본문(ContentVBox)을 본사와 같은 남색 보드 위에 올린다 — 보드 = 아래색 면 + 위색 세로 시트 + 왼쪽 위 빛, 위쪽 직각·오른쪽 아래만 둥긂
		void Board(UTexture2D* Sheen, UTexture2D* Glow)
		{
			UWidget* Content = Find<UWidget>(TEXT("ContentVBox"));
			if (!Content) return;
			UOverlay* BoardLayer = Cast<UOverlay>(Content->GetParent());
			const bool bFresh = !BoardLayer || BoardLayer->GetFName() != FName(TEXT("ContentBoard"));
			if (bFresh)
			{
				UPanelWidget* Parent = Content->GetParent();
				const int32 Index = Parent ? Parent->GetChildIndex(Content) : INDEX_NONE;
				if (!Parent || Index == INDEX_NONE) { ++Missing; return; }
				BoardLayer = Blueprint->WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), FName(TEXT("ContentBoard")));
				Parent->RemoveChildAt(Index);
				Parent->InsertChildAt(Index, BoardLayer);
				if (UHorizontalBoxSlot* BoardSlot = Cast<UHorizontalBoxSlot>(BoardLayer->Slot))
				{
					BoardSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
					BoardSlot->SetHorizontalAlignment(HAlign_Fill);
					BoardSlot->SetVerticalAlignment(VAlign_Fill);
					BoardSlot->SetPadding(FMargin(0.f));
				}
			}
			// 판 그림이 본문 아래에 깔리도록 그림을 먼저(새로 만들 때) 넣고 본문을 맨 위에 둔다
			const FVector4 Radii(0.f, 0.f, 14.f, 0.f);
			Layer(BoardLayer, TEXT("ContentBoardPlate"), Rounded(BoardBottom, Radii), FMargin(0.f), HAlign_Fill, VAlign_Fill);
			Layer(BoardLayer, TEXT("ContentBoardSheen"), Rounded(BoardTop, Radii, Sheen, FVector2D(8.f, 900.f)), FMargin(0.f), HAlign_Fill, VAlign_Fill);
			FSlateBrush GlowBrush;
			GlowBrush.SetResourceObject(Glow);
			GlowBrush.ImageSize = FVector2D(1300.f, 620.f);
			GlowBrush.DrawAs = ESlateBrushDrawType::Image;
			GlowBrush.TintColor = FSlateColor(BoardGlow);
			Layer(BoardLayer, TEXT("ContentBoardGlow"), GlowBrush, FMargin(-260.f, -330.f, 0.f, 0.f), HAlign_Left, VAlign_Top);
			if (bFresh) BoardLayer->AddChild(Content);
			BoardLayer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			BoardLayer->SetClipping(EWidgetClipping::ClipToBounds);
			if (UOverlaySlot* ContentSlot = Cast<UOverlaySlot>(Content->Slot))
			{
				ContentSlot->SetPadding(FMargin(BoardX, BoardY));
				ContentSlot->SetHorizontalAlignment(HAlign_Fill);
				ContentSlot->SetVerticalAlignment(VAlign_Fill);
			}
		}

		// 레일 판 = 본사 레일과 같은 세로 그라데이션(위쪽 직각, 왼쪽 아래만 둥긂). 남색 둥근 판의 테·시트는 접는다
		void RailPlate(UTexture2D* RailGrad)
		{
			if (UImage* Plate = Find<UImage>(TEXT("RailPlateBG")))
			{
				Plate->SetBrush(Rounded(FLinearColor::White, FVector4(0.f, 0.f, 0.f, 18.f), RailGrad, FVector2D(8.f, 1100.f)));
			}
			for (const TCHAR* Name : { TEXT("RailPlateLine"), TEXT("RailPlateSheet") })
			{
				if (UWidget* Extra = Find<UWidget>(Name)) Extra->SetVisibility(ESlateVisibility::Collapsed);
			}
		}

		void RailTab(const TCHAR* TabName, UClass* Style)
		{
			UIconWithButtonWidget* Tab = Find<UIconWithButtonWidget>(TabName);
			if (!Tab) return;
			if (Style) Tab->SetStyle(Style);
			Tab->SetTextSize(TabLabel);
		}

		void Inks()
		{
			UObject* Defaults = Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
			if (!Defaults) { ++Missing; return; }
			Defaults->Modify();
			if (FStructProperty* SelectedProp = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("RailInkSelected")))
			{
				*SelectedProp->ContainerPtrToValuePtr<FSlateColor>(Defaults) = FSlateColor(RailInkSelected);
			}
			else ++Missing;
			if (FStructProperty* InkProp = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("RailInkNormal")))
			{
				*InkProp->ContainerPtrToValuePtr<FSlateColor>(Defaults) = FSlateColor(RailInkNormal);
			}
			else ++Missing;
			if (FStructProperty* IconProp = FindFProperty<FStructProperty>(Defaults->GetClass(), TEXT("RailIconNormal")))
			{
				*IconProp->ContainerPtrToValuePtr<FLinearColor>(Defaults) = RailInkNormal;
			}
			else ++Missing;
		}
	};

	static void RailTabs(FEdit& E, UClass* Style, const TArray<TPair<const TCHAR*, const TCHAR*>>& BoxAndTab, const TArray<const TCHAR*>& BoxNames)
	{
		for (int32 Index = 0; Index < BoxAndTab.Num(); ++Index)
		{
			if (USizeBox* Box = E.HeightBox(BoxAndTab[Index].Key, BoxNames[Index]))
			{
				if (UVerticalBoxSlot* RailSlot = Cast<UVerticalBoxSlot>(Box->Slot))
				{
					RailSlot->SetPadding(FMargin(RailInsetLeft, Index == 0 ? 0.f : TabGap, 0.f, 0.f));
				}
			}
			E.RailTab(BoxAndTab[Index].Value, Style);
		}
	}

	// 레일 창 공통 — 제목 줄 바로 아래부터 레일 + 보드(사이 간격 없음), 첫 탭 윗변 = 보드 안 첫 줄 윗변
	static void RailAndBoard(FEdit& E, UTexture2D* Sheen, UTexture2D* Glow, UTexture2D* RailGrad)
	{
		E.Pad(TEXT("BodyHBox"), FMargin(0.f));
		E.Pad(TEXT("RailSize"), FMargin(0.f));
		E.Pad(TEXT("RailVBox"), FMargin(0.f, BoardY, 0.f, 0.f));
		E.RailPlate(RailGrad);
		E.Board(Sheen, Glow);
	}

	static bool Quest(UClass* Style, UTexture2D* Sheen, UTexture2D* Glow, UTexture2D* RailGrad)
	{
		FEdit E{ LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_QuestPanel.UI_QuestPanel")) };
		if (!E.Blueprint) return false;
		E.Blueprint->Modify();
		// 미션 탭은 이미 높이 상자(…TabSize) 안에 있다 — 상자 자체를 항목으로 넘긴다
		for (const TCHAR* BoxName : { TEXT("DailyTabSize"), TEXT("WeeklyTabSize"), TEXT("LifetimeTabSize") })
		{
			if (USizeBox* Box = E.Find<USizeBox>(BoxName)) Box->SetHeightOverride(TabHeight);
		}
		E.Pad(TEXT("DailyTabSize"), FMargin(RailInsetLeft, 0.f, 0.f, 0.f));
		E.Pad(TEXT("WeeklyTabSize"), FMargin(RailInsetLeft, TabGap, 0.f, 0.f));
		E.Pad(TEXT("LifetimeTabSize"), FMargin(RailInsetLeft, TabGap, 0.f, 0.f));
		for (const TCHAR* Tab : { TEXT("DailyTab"), TEXT("WeeklyTab"), TEXT("LifetimeTab") }) E.RailTab(Tab, Style);
		RailAndBoard(E, Sheen, Glow, RailGrad);
		E.Pad(TEXT("FooterSize"), FMargin(0.f, ListToFooter, 0.f, 0.f));
		E.Pad(TEXT("LifetimeFooterSize"), FMargin(0.f, ListToFooter, 0.f, 0.f));
		if (E.Missing > 0) return false;
		if (!CompileAndSave(E.Blueprint)) return false;
		E.Inks();
		return E.Missing == 0 && CompileAndSave(E.Blueprint);
	}

	static bool News(UClass* Style, UTexture2D* Sheen, UTexture2D* Glow, UTexture2D* RailGrad)
	{
		FEdit E{ LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_NewsPanel.UI_NewsPanel")) };
		if (!E.Blueprint) return false;
		E.Blueprint->Modify();
		RailTabs(E, Style, { { TEXT("EventTabBox"), TEXT("EventTab") }, { TEXT("NoticeTabBox"), TEXT("NoticeTab") } },
			{ TEXT("EventTabSize"), TEXT("NoticeTabSize") });
		RailAndBoard(E, Sheen, Glow, RailGrad);
		// 목록 ↔ 상세 = 카드 사이 간격
		E.Pad(TEXT("EventDetailSurface"), FMargin(32.f, 0.f, 0.f, 0.f));
		// 창 높이 = 미션·우편함과 같은 1180(가운데) — 위 220·아래 176 에 맞춘 이전 높이(1044)는 상세 칸이 눌렸다
		if (USizeBox* Appear = E.Find<USizeBox>(TEXT("AppearSlideTarget")))
		{
			Appear->SetMinDesiredHeight(1180.f);
			Appear->SetMaxDesiredHeight(1180.f);
			if (UOverlaySlot* AppearSlot = Cast<UOverlaySlot>(Appear->Slot))
			{
				AppearSlot->SetPadding(FMargin(0.f));
				AppearSlot->SetVerticalAlignment(VAlign_Center);
			}
		}
		if (E.Missing > 0) return false;
		if (!CompileAndSave(E.Blueprint)) return false;
		E.Inks();
		return E.Missing == 0 && CompileAndSave(E.Blueprint);
	}

	static bool Mailbox()
	{
		FEdit E{ LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_MailboxPanel.UI_MailboxPanel")) };
		if (!E.Blueprint) return false;
		E.Blueprint->Modify();
		// 레일이 없어 왼쪽도 오른쪽과 같이 띄운다
		E.Pad(TEXT("ContentVBox"), FMargin(ContentSide, ContentTop, ContentSide, ContentBottom));
		E.Pad(TEXT("FooterSize"), FMargin(0.f, ListToFooter, 0.f, 0.f));
		return E.Missing == 0 && CompileAndSave(E.Blueprint);
	}

	static void Apply(const TArray<FString>& /*Arguments*/)
	{
		if (!CanAuthor()) return;
		UClass* Style = LoadObject<UClass>(nullptr, PanelRailStyle);
		if (!Style)
		{
			UE_LOG(LogTemp, Error, TEXT("[LiveOpsSpacing] shared rail style missing — run CGR.UI.BuildPanelRail first"));
			return;
		}
		UTexture2D* Sheen = LoadObject<UTexture2D>(nullptr, SheenPath);
		UTexture2D* Glow = LoadObject<UTexture2D>(nullptr, GlowPath);
		UTexture2D* RailGrad = LoadObject<UTexture2D>(nullptr, RailGradPath);
		if (!Sheen || !Glow || !RailGrad)
		{
			UE_LOG(LogTemp, Error, TEXT("[LiveOpsSpacing] board/rail textures missing (T_HQ_SheenV, Glow_Oval, T_HQ_RailGradV)"));
			return;
		}
		const bool bQuest = Quest(Style, Sheen, Glow, RailGrad);
		const bool bNews = News(Style, Sheen, Glow, RailGrad);
		const bool bMail = Mailbox();
		UE_LOG(LogTemp, Display, TEXT("[LiveOpsSpacing] quest %d news %d mailbox %d -> %s"), bQuest, bNews, bMail,
			bQuest && bNews && bMail ? TEXT("SUCCESS") : TEXT("FAILED"));
	}

	static FAutoConsoleCommand ApplyCommand(TEXT("CGR.UI.ApplyLiveOpsSpacing"),
		TEXT("Put UI_QuestPanel/UI_NewsPanel on the HQ rail + navy board layout with the shared rail tab, and apply the spacing rhythm to UI_MailboxPanel, in place"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Apply));
}

#endif
