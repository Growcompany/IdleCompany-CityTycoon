#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "UI/Panel/PitchBoardWidget.h"
#include "UI/Element/Office/PitchTileWidget.h"
#include "UI/Element/Common/ItemTooltipWidget.h"
#include "UI/UIBase.h"
#include "Enum/WidgetType.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/WidgetPath.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Slate/WidgetRenderer.h"
#include "Types/ReflectionMetadata.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"

// 프로젝트형 기획 보드 정돈 ― 시안 대조용 측정·캡처. 세이브 사본을 쓰는 격리 -game 에서 한 프레임에 한 단계씩 돈다.
namespace PitchBoardProjectTidyCapture
{
// PitchBoardManufacturingCapture.cpp 에서 복사.
static bool IsIsolatedProcess()
{
	return FPaths::GetCleanFilename(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()).LeftChop(1))
		.StartsWith(TEXT("Saved_OfficeExteriorCapture"));
}

// PitchBoardManufacturingCapture.cpp 의 IsShown + 꺼진 스위처 칸 제외 ― 그 칸은 Visible 이어도 안 그려져 크기 0 의 낡은 기하가 남는다.
static bool IsShown(const UWidget* Item)
{
	for (const UWidget* Ancestor = Item; Ancestor; Ancestor = Ancestor->GetParent())
	{
		if (!Ancestor->IsVisible()) return false;
		const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Ancestor->GetParent());
		if (Switcher && Switcher->GetActiveWidget() != Ancestor) return false;
	}
	return Item != nullptr;
}

// PitchBoardManufacturingCapture.cpp 에서 복사.
static UPitchBoardWidget* FindBoard(const UWorld* CommandWorld)
{
	for (TObjectIterator<UPitchBoardWidget> It; It; ++It)
	{
		if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->GetWorld() == CommandWorld && It->IsActivated()) return *It;
	}
	return nullptr;
}

// PitchBoardManufacturingCapture.cpp 의 Draw 루프 ― 툴팁을 얹으려고 파일 대신 이미지로 돌려준다.
static bool RenderImage(UUserWidget& Widget, const FVector2D& DrawSize, FImage& OutPixels)
{
	FWidgetRenderer Renderer(true);
	TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false));
	if (!Target.IsValid()) return false;
	const TSharedRef<SWidget> SlateWidget = Widget.TakeWidget();
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		Renderer.DrawWidget(Target.Get(), SlateWidget, 1.f, DrawSize, 0.f);
		FlushRenderingCommands();
	}
	if (!FImageUtils::GetRenderTargetImage(Target.Get(), OutPixels) || OutPixels.Format != ERawImageFormat::BGRA8) return false;
	OutPixels.GammaSpace = EGammaSpace::sRGB;
	return true;
}

// Slate 는 투명 타깃에 미리 곱한 색을 쓴다 ― 그대로 over 합성한다.
static void CompositeOver(FImage& Base, const FImage& Over, const FIntPoint& At)
{
	TArrayView64<FColor> Dst = Base.AsBGRA8();
	const TArrayView64<const FColor> Src = Over.AsBGRA8();
	for (int32 Y = 0; Y < Over.SizeY; ++Y)
	{
		for (int32 X = 0; X < Over.SizeX; ++X)
		{
			const int32 BaseX = At.X + X;
			const int32 BaseY = At.Y + Y;
			if (BaseX < 0 || BaseY < 0 || BaseX >= Base.SizeX || BaseY >= Base.SizeY) continue;
			const FColor& From = Src[int64(Y) * Over.SizeX + X];
			FColor& To = Dst[int64(BaseY) * Base.SizeX + BaseX];
			const int32 Keep = 255 - From.A;
			To.R = uint8(FMath::Min(255, From.R + To.R * Keep / 255));
			To.G = uint8(FMath::Min(255, From.G + To.G * Keep / 255));
			To.B = uint8(FMath::Min(255, From.B + To.B * Keep / 255));
			To.A = uint8(FMath::Min(255, From.A + To.A * Keep / 255));
		}
	}
}

// 직전 칠이 가상 캡처였으면 캐시 기하가 가상 좌표다 ― 실제 창에서 배치를 다시 따라간 기하를 쓴다.
static bool LiveGeometry(const UWidget* Item, FGeometry& OutGeometry)
{
	const TSharedPtr<SWidget> SlateWidget = Item ? Item->GetCachedWidget() : nullptr;
	FWidgetPath Path;
	if (!SlateWidget.IsValid() || !FSlateApplication::Get().FindPathToWidget(SlateWidget.ToSharedRef(), Path)) return false;
	const TOptional<FArrangedWidget> Arranged = Path.FindArrangedWidget(SlateWidget.ToSharedRef());
	if (!Arranged.IsSet()) return false;
	OutGeometry = Arranged->Geometry;
	return true;
}

// 카드 전환 = 퇴장 0.10초 + 등장 0.16초(PitchBoardWidget.cpp). 전환은 다음 틱부터 움직여 고른 직후엔 멈춰 보인다.
constexpr double SettleSeconds = 0.3;
// HandleDevPlateClicked 가 ShowAt 에 넘기는 자동 닫힘 시간.
constexpr double TipLifeSeconds = 5.0;

struct FSession
{
	int32 SelectedProject = INDEX_NONE;
	double SelectedAt = 0.0;
	bool bTipRequested = false;
	TWeakObjectPtr<UWidget> TipPlate;
	FVector2D TipPoint = FVector2D::ZeroVector;
	TWeakObjectPtr<UItemTooltipWidget> TipWidget;
	double TipOpenedAt = 0.0;
	int32 TipClicks = 0;
};
static FSession Session;

static UItemTooltipWidget* FindTip(const UUserWidget* Card)
{
	for (TObjectIterator<UItemTooltipWidget> It; Card && It; ++It)
	{
		if (It->IsIn(Card) && It->IsInViewport() && It->IsVisible()) return *It;
	}
	return nullptr;
}

// Hide() 는 퇴장 애니 동안 보임을 유지한다 ― 타이머·애니를 끊고 바로 접는다.
static void CloseTip(UItemTooltipWidget* Tip)
{
	if (!Tip) return;
	Tip->Hide();
	Tip->StopAllAnimations();
	Tip->SetVisibility(ESlateVisibility::Collapsed);
}

struct FTipPlacement
{
	UItemTooltipWidget* Widget = nullptr;
	FVector2D Offset = FVector2D::ZeroVector;
	FVector2D Size = FVector2D::ZeroVector;
};

// 툴팁은 보드 밖 뷰포트에 뜬다 ― 실제 화면의 「누른 점→툴팁」 거리(뷰포트 단위)로 가상 캡처에 같은 자리를 잡는다.
static bool ResolveTip(const UUserWidget* Card, FTipPlacement& Out)
{
	FGeometry PlateGeometry;
	FGeometry TipGeometry;
	UItemTooltipWidget* Tip = Session.TipWidget.Get();
	if (!Tip || FindTip(Card) != Tip || !LiveGeometry(Session.TipPlate.Get(), PlateGeometry) || !LiveGeometry(Tip, TipGeometry)) return false;
	const float ViewportScale = TipGeometry.GetAccumulatedLayoutTransform().GetScale();
	if (ViewportScale <= 0.f) return false;
	const FVector2D Click = PlateGeometry.LocalToAbsolute(Session.TipPoint);
	Out.Widget = Tip;
	Out.Offset = (FVector2D(TipGeometry.GetAbsolutePosition()) - Click) / ViewportScale;
	Out.Size = FVector2D(TipGeometry.GetLocalSize());
	return true;
}

static TSharedPtr<FJsonObject> JsonRect(const FVector2D& Position, const FVector2D& Extent)
{
	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("x"), Position.X);
	Result->SetNumberField(TEXT("y"), Position.Y);
	Result->SetNumberField(TEXT("w"), Extent.X);
	Result->SetNumberField(TEXT("h"), Extent.Y);
	return Result;
}

// x·y·w·h = 기준 부품 로컬 × UnitScale(= 보드 설계 단위, compare.py 가 시안 px÷1.1 과 빼는 값), abs = 캡처 픽셀.
static TSharedPtr<FJsonObject> JsonBox(const FGeometry& RefGeometry, const UWidget& Item, const FVector2D& AbsOffset, double UnitScale)
{
	const FGeometry& Geometry = Item.GetCachedGeometry();
	const FVector2D TopLeft = RefGeometry.AbsoluteToLocal(Geometry.LocalToAbsolute(FVector2D::ZeroVector));
	const FVector2D BottomRight = RefGeometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize()));
	TSharedPtr<FJsonObject> Result = JsonRect(TopLeft * UnitScale, (BottomRight - TopLeft) * UnitScale);
	Result->SetObjectField(TEXT("abs"), JsonRect(FVector2D(Geometry.GetAbsolutePosition()) + AbsOffset, Geometry.GetAbsoluteSize()));
	if (const UTextBlock* Text = Cast<UTextBlock>(&Item))
	{
		const FSlateFontInfo& Font = Text->GetFont();
		Result->SetNumberField(TEXT("font"), Font.Size);
		Result->SetStringField(TEXT("typeface"), Font.TypefaceFontName.ToString());
		Result->SetStringField(TEXT("family"), Font.FontObject ? Font.FontObject->GetName() : FString());
		Result->SetStringField(TEXT("text"), Text->GetText().ToString().Left(40));
	}
	return Result;
}

// 참조·const 멤버는 C4610(오류 승격)을 부른다 ― 포인터와 기본값으로 둔다.
struct FWalk
{
	FGeometry Ref;
	FVector2D AbsOffset = FVector2D::ZeroVector;
	double UnitScale = 1.0;
	int32 MaxDepth = 0;
	FString GroupName;
	FJsonObject* Group = nullptr;
	TArray<TSharedPtr<FJsonValue>>* Overflow = nullptr;
};

// 보이는 부품을 이름 그대로 전부 잰다 ― 중첩 유저 위젯 안은 「부모.자식」 이름으로 내려간다.
static void WalkTree(const FWalk& Ctx, UUserWidget& Owner, const FString& Prefix, int32 Depth)
{
	if (!Owner.WidgetTree) return;
	Owner.WidgetTree->ForEachWidget([&](UWidget* Item)
	{
		if (!IsShown(Item)) return;
		const FString Key = Prefix + Item->GetName();
		Ctx.Group->SetObjectField(Key, JsonBox(Ctx.Ref, *Item, Ctx.AbsOffset, Ctx.UnitScale));
		// 넘침 판정은 PitchBoardManufacturingCapture.cpp FindOverflow 와 같다 ― 원하는 크기 > 받은 크기.
		if (const UTextBlock* Text = Cast<UTextBlock>(Item); Text && !Text->GetText().IsEmpty())
		{
			const FVector2D Desired = Text->GetDesiredSize();
			const FVector2D Allocated = Text->GetCachedGeometry().GetLocalSize();
			if (Allocated.X > 0.f && (Desired.X > Allocated.X + 0.5f || Desired.Y > Allocated.Y + 0.5f))
			{
				TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("widget"), Ctx.GroupName + TEXT(".") + Key);
				Entry->SetStringField(TEXT("text"), Text->GetText().ToString());
				Entry->SetNumberField(TEXT("desired_w"), Desired.X);
				Entry->SetNumberField(TEXT("allocated_w"), Allocated.X);
				Entry->SetNumberField(TEXT("desired_h"), Desired.Y);
				Entry->SetNumberField(TEXT("allocated_h"), Allocated.Y);
				Ctx.Overflow->Add(MakeShared<FJsonValueObject>(Entry));
			}
		}
		if (UUserWidget* Nested = Cast<UUserWidget>(Item); Nested && Depth < Ctx.MaxDepth)
		{
			WalkTree(Ctx, *Nested, Key + TEXT("."), Depth + 1);
		}
	});
}

static TSharedPtr<FJsonObject> MakeGroup(UWidget& Ref, UUserWidget& Owner, int32 MaxDepth, const FVector2D& AbsOffset,
	double UnitScale, const FString& GroupName, TArray<TSharedPtr<FJsonValue>>& Overflow)
{
	TSharedPtr<FJsonObject> Group = MakeShared<FJsonObject>();
	const FWalk Ctx{Ref.GetCachedGeometry(), AbsOffset, UnitScale, MaxDepth, GroupName, Group.Get(), &Overflow};
	Group->SetObjectField(TEXT("__ref"), JsonBox(Ctx.Ref, Ref, AbsOffset, UnitScale));
	WalkTree(Ctx, Owner, FString(), 0);
	return Group;
}

// 격리 실행마다 Saved 접미사가 바뀐다 ― 결과는 프로젝트 Saved 아래 고정 경로에 모은다.
static FString OutputDirectory(const TCHAR* Kind)
{
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Saved/PitchProjectTidy20261028") / Kind);
	IFileManager::Get().MakeDirectory(*Directory, true);
	return Directory;
}

static bool SaveJson(const TSharedPtr<FJsonObject>& Object, const FString& File)
{
	FString Json;
	FJsonSerializer::Serialize(Object.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
	return FFileHelper::SaveStringToFile(Json, *File, FFileHelper::EEncodingOptions::ForceUTF8);
}

static bool CaptureBoard(UPitchBoardWidget& Board, int32 Width, const FString& Name, bool bShoot, FString& OutDetail)
{
	UUserWidget* Card = Cast<UUserWidget>(Board.GetWidgetFromName(TEXT("Card")));
	const UPanelWidget* Grid = Cast<UPanelWidget>(Board.GetWidgetFromName(TEXT("TileGrid")));
	const UWidget* CardOverlay = Board.GetWidgetFromName(TEXT("CardOverlay"));
	// 타일을 고르면 카드가 0.26초 동안 내려갔다 올라온다 ― 움직이는 중에 재면 위치가 틀린다.
	const bool bSettled = !CardOverlay || (FMath::IsNearlyEqual(CardOverlay->GetRenderOpacity(), 1.f)
		&& CardOverlay->GetRenderTransform().Translation.IsNearlyZero());
	const double Now = FPlatformTime::Seconds();
	const bool bSelected = Session.SelectedProject != INDEX_NONE;
	const UWidget* SelectedTile = bSelected ? Board.GetProjectTileWidget(Session.SelectedProject) : nullptr;
	const bool bSelectionReady = !bSelected
		|| (Now - Session.SelectedAt >= SettleSeconds && SelectedTile && SelectedTile->GetIsEnabled());
	const bool bTipExpected = Session.bTipRequested;
	const double TipAge = Session.TipWidget.IsValid() ? Now - Session.TipOpenedAt : -1.0;
	FTipPlacement Tip;
	const bool bTip = bTipExpected && TipAge >= 0.0 && TipAge < TipLifeSeconds && ResolveTip(Card, Tip);
	const FString Base = OutputDirectory(bShoot ? TEXT("shoot") : TEXT("measure")) / FString::Printf(TEXT("%s_%d"), *Name, Width);
	FImage Pixels;
	bool bSaved = RenderImage(Board, FVector2D(Width, 1440), Pixels);
	FVector2D TipTopLeft = FVector2D::ZeroVector;
	bool bTipDrawn = false;
	if (bSaved && bTip)
	{
		TipTopLeft = FVector2D(Session.TipPlate->GetCachedGeometry().LocalToAbsolute(Session.TipPoint)) + Tip.Offset;
		FImage TipPixels;
		bTipDrawn = RenderImage(*Tip.Widget, FVector2D(FMath::CeilToInt32(Tip.Size.X), FMath::CeilToInt32(Tip.Size.Y)), TipPixels);
		if (bTipDrawn) CompositeOver(Pixels, TipPixels, FIntPoint(FMath::RoundToInt32(TipTopLeft.X), FMath::RoundToInt32(TipTopLeft.Y)));
	}
	TArray64<uint8> Png;
	bSaved = bSaved && (!bTip || bTipDrawn) && FImageUtils::CompressImage(Png, TEXT("png"), Pixels)
		&& FFileHelper::SaveArrayToFile(Png, *(Base + TEXT(".png")));

	TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Overflow;
	int32 Measured = 0;
	// 보드 루트는 BoardScaleFit(ScaleBox) 바깥이라 배율·가운데 여백이 섞인다 ― 그 안의 RootSizeBox 로컬이 설계 단위다.
	UWidget* BoardRef = Board.GetWidgetFromName(TEXT("RootSizeBox"));
	const bool bDesignUnits = BoardRef != nullptr;
	if (!BoardRef) BoardRef = Board.GetRootWidget();
	const float BoardScale = BoardRef ? BoardRef->GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale() : 1.f;
	if (BoardRef)
	{
		TSharedPtr<FJsonObject> Group = MakeGroup(*BoardRef, Board, 0, FVector2D::ZeroVector, 1.0, TEXT("board"), Overflow);
		for (int32 Index = 0; Grid && Index < FMath::Min(4, Grid->GetChildrenCount()); ++Index)
		{
			UUserWidget* Tile = Cast<UUserWidget>(Grid->GetChildAt(Index));
			if (!Tile || !IsShown(Tile)) continue;
			const FString Key = FString::Printf(TEXT("tile%d"), Index);
			Group->SetObjectField(FString::Printf(TEXT("Tile%d"), Index), JsonBox(BoardRef->GetCachedGeometry(), *Tile, FVector2D::ZeroVector, 1.0));
			Report->SetObjectField(Key, MakeGroup(*Tile, *Tile, 3, FVector2D::ZeroVector, 1.0, Key, Overflow));
			++Measured;
		}
		Report->SetObjectField(TEXT("board"), Group);
	}
	const bool bDetail = Card && IsShown(Card);
	if (bDetail) Report->SetObjectField(TEXT("detail"), MakeGroup(*Card, *Card, 3, FVector2D::ZeroVector, 1.0, TEXT("detail"), Overflow));
	if (bTipDrawn && BoardScale > 0.f)
	{
		// 툴팁은 ScaleBox 밖(배율 1)이다 ― 캡처 픽셀을 보드 배율로 나눠 다른 그룹과 같은 설계 단위로 맞춘다.
		const double TipUnit = Tip.Widget->GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale() / BoardScale;
		Report->SetObjectField(TEXT("tip"), MakeGroup(*Tip.Widget, *Tip.Widget, 2, TipTopLeft, TipUnit, TEXT("tip"), Overflow));
	}

	// 툴팁은 5초 뒤 저절로 닫히고 등장 애니 중엔 반투명이다 ― 그 상태로 찍힌 그림은 실패로 돌려 다시 찍게 한다.
	const bool bAnimating = bTip && Tip.Widget->IsAnyAnimationPlaying();
	const bool bPassed = bSaved && bSettled && bSelectionReady && bDesignUnits && bDetail && Measured > 0
		&& (!bTipExpected || (bTipDrawn && !bAnimating)) && (!bShoot || Overflow.IsEmpty());
	Report->SetStringField(TEXT("name"), Name);
	Report->SetNumberField(TEXT("width"), Width);
	Report->SetNumberField(TEXT("height"), 1440);
	Report->SetStringField(TEXT("unit"), bDesignUnits ? TEXT("design") : TEXT("board_root_local"));
	Report->SetNumberField(TEXT("board_scale"), BoardScale);
	Report->SetStringField(TEXT("image"), Base + TEXT(".png"));
	Report->SetBoolField(TEXT("saved"), bSaved);
	Report->SetBoolField(TEXT("settled"), bSettled);
	Report->SetNumberField(TEXT("selected_project"), Session.SelectedProject);
	Report->SetNumberField(TEXT("since_select"), bSelected ? Now - Session.SelectedAt : -1.0);
	Report->SetBoolField(TEXT("selection_ready"), bSelectionReady);
	Report->SetBoolField(TEXT("selected_cta_visible"), bSelected && Board.GetProjectCardCtaWidget(Session.SelectedProject) != nullptr);
	Report->SetNumberField(TEXT("tile_count"), Grid ? Grid->GetChildrenCount() : 0);
	Report->SetBoolField(TEXT("tip_expected"), bTipExpected);
	Report->SetNumberField(TEXT("tip_click"), Session.TipClicks);
	Report->SetNumberField(TEXT("tip_age"), TipAge);
	Report->SetBoolField(TEXT("tip_open"), bTipDrawn);
	Report->SetBoolField(TEXT("tip_animating"), bAnimating);
	Report->SetArrayField(TEXT("overflow"), Overflow);
	Report->SetBoolField(TEXT("passed"), bPassed);
	const bool bJsonSaved = SaveJson(Report, Base + TEXT(".json"));
	OutDetail = FString::Printf(TEXT("file=%s.json unit=%s scale=%.4f tiles=%d settled=%d select_ready=%d tip=%d overflow=%d"), *Base,
		bDesignUnits ? TEXT("design") : TEXT("board_root_local"), BoardScale, Measured, bSettled, bSelectionReady, bTipDrawn, Overflow.Num());
	return bPassed && bJsonSaved;
}

static void TidyStep(const TArray<FString>& Args, UWorld* CommandWorld)
{
	const FString Action = Args.Num() > 0 ? Args[0] : FString();
	const FString Arg = Args.Num() > 1 ? Args[1] : FString();
	if (!CommandWorld || (CommandWorld->WorldType != EWorldType::Game && CommandWorld->WorldType != EWorldType::PIE) || !IsIsolatedProcess())
	{
		UE_LOG(LogTemp, Error, TEXT("PitchBoardUI.TidyStep %s passed=0: isolated -game process (save copy) required"), *Action);
		return;
	}
	UPitchBoardWidget* Board = FindBoard(CommandWorld);
	UUserWidget* Card = Board ? Cast<UUserWidget>(Board->GetWidgetFromName(TEXT("Card"))) : nullptr;
	bool bPassed = false;
	FString Detail;
	if (Action == TEXT("open"))
	{
		UGameInstance* GI = CommandWorld->GetGameInstance();
		UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		UUIBase* UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr;
		const TSubclassOf<UUserWidget> BoardClass = Tables ? Tables->GetWidgetClass(EWidgetType::PitchBoard) : nullptr;
		if (!Board && UIBase && BoardClass)
		{
			Session = FSession();
			Board = Cast<UPitchBoardWidget>(UIBase->PushPromptClass(BoardClass.Get()));
		}
		const UPanelWidget* Grid = Board ? Cast<UPanelWidget>(Board->GetWidgetFromName(TEXT("TileGrid"))) : nullptr;
		const bool bManufacturing = Board && IsShown(Board->GetWidgetFromName(TEXT("ManufacturingDetailRoot")));
		bPassed = Grid && Grid->GetChildrenCount() > 0 && !bManufacturing;
		Detail = FString::Printf(TEXT("tiles=%d manufacturing=%d"), Grid ? Grid->GetChildrenCount() : 0, bManufacturing);
	}
	else if (Action == TEXT("select") && Board && Arg.IsNumeric())
	{
		// 타일 클릭이 쏘는 그 델리게이트 ― 보드의 선택 처리(HandleTileClicked)와 카드 전환을 그대로 탄다.
		const int32 ProjectIndex = FCString::Atoi(*Arg);
		UPitchTileWidget* Tile = Cast<UPitchTileWidget>(Board->GetProjectTileWidget(ProjectIndex));
		// 고르기 = 툴팁 없는 기본 상태에서 다시 시작한다.
		CloseTip(FindTip(Card));
		Session = FSession();
		// 잠긴 타일은 보드가 조용히 무시한다 ― 타일이 스스로 꺼 둔 상태(SetIsEnabled)로 먼저 거른다.
		bPassed = Tile && Tile->GetIsEnabled();
		if (bPassed)
		{
			Session.SelectedProject = ProjectIndex;
			Session.SelectedAt = FPlatformTime::Seconds();
			Tile->OnTileClicked.Broadcast(ProjectIndex);
		}
		Detail = Tile ? FString::Printf(TEXT("%s enabled=%d"), *Tile->GetName(), Tile->GetIsEnabled())
			: FString(TEXT("no tile for this project in the current tier"));
	}
	else if (Action == TEXT("tip") && Card)
	{
		UWidget* Plate = Card->GetWidgetFromName(Args.Contains(TEXT("rows")) ? TEXT("RowsPanel") : TEXT("DevPlate"));
		const TSharedPtr<SWidget> PlateSlate = Plate ? Plate->GetCachedWidget() : nullptr;
		FGeometry PlateGeometry;
		// 실패한 tip 뒤의 캡처도 「툴팁 없음」으로 통과하지 못하게 요청부터 기록한다.
		Session.bTipRequested = true;
		Session.TipWidget.Reset();
		if (PlateSlate.IsValid() && IsShown(Plate) && LiveGeometry(Plate, PlateGeometry))
		{
			// 앞 툴팁이 떠 있으면 이번 클릭이 막혀도 통과한다 ― 먼저 접고, 이번 클릭이 다시 띄웠는지만 본다.
			CloseTip(FindTip(Card));
			const bool bClearBefore = FindTip(Card) == nullptr;
			Session.TipPlate = Plate;
			Session.TipPoint = FVector2D(PlateGeometry.GetLocalSize()) * 0.5;
			const FVector2D Point = PlateGeometry.LocalToAbsolute(Session.TipPoint);
			// FPointerEvent 는 눌린 버튼 집합을 포인터로 든다 ― 집합을 이벤트보다 먼저 만들어 오래 살린다.
			const TSet<FKey> Held = {EKeys::LeftMouseButton};
			const TSet<FKey> Released;
			const FPointerEvent Down(FSlateApplicationBase::CursorPointerIndex, Point, Point, Held, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
			const FPointerEvent Up(FSlateApplicationBase::CursorPointerIndex, Point, Point, Released, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
			FSlateApplication& App = FSlateApplication::Get();
			const FWidgetPath Hit = App.LocateWindowUnderMouse(Point, App.GetInteractiveTopLevelWindows());
			const bool bReaches = Hit.IsValid() && Hit.ContainsWidget(PlateSlate.Get());
			const bool bDirect = Args.Contains(TEXT("direct"));
			// 기본은 실제 입력 경로(히트 테스트 → UBorder → HandleDevPlateClicked), direct 는 히트 테스트만 건너뛴다.
			// routed 의 ProcessMouseButtonDownEvent 반환은 항상 true 라 판정에 안 쓴다.
			FString DirectReply;
			if (bDirect)
			{
				DirectReply = FString::Printf(TEXT(" handled=%d"), PlateSlate->OnMouseButtonDown(PlateGeometry, Down).IsEventHandled());
			}
			else
			{
				App.ProcessMouseButtonDownEvent(nullptr, Down);
				App.ProcessMouseButtonUpEvent(Up);
			}
			UItemTooltipWidget* Opened = FindTip(Card);
			bPassed = bClearBefore && Opened && (bDirect || bReaches);
			if (bPassed)
			{
				Session.TipWidget = Opened;
				Session.TipOpenedAt = FPlatformTime::Seconds();
				++Session.TipClicks;
			}
			Detail = FString::Printf(TEXT("click=%d plate=%s mode=%s clear_before=%d reaches=%d%s at=(%.0f,%.0f) hit=%s"), Session.TipClicks,
				*Plate->GetName(), bDirect ? TEXT("direct") : TEXT("routed"), bClearBefore, bReaches, *DirectReply, Point.X, Point.Y,
				Hit.IsValid() ? *FReflectionMetaData::GetWidgetDebugInfo(Hit.GetLastWidget().Get()) : TEXT("none"));
		}
		else
		{
			Detail = TEXT("plate missing, hidden or not in the live window");
		}
	}
	else if ((Action == TEXT("measure") || Action == TEXT("shoot")) && Board)
	{
		const FString Name = Args.Num() > 2 ? Args[2] : FString();
		bool bNameOk = !Name.IsEmpty() && Name.Len() <= 64;
		for (const TCHAR Character : Name)
		{
			bNameOk &= (Character < 128 && FChar::IsAlnum(Character)) || Character == TEXT('_');
		}
		if (bNameOk && (Arg == TEXT("2304") || Arg == TEXT("3120")))
		{
			bPassed = CaptureBoard(*Board, FCString::Atoi(*Arg), Name, Action == TEXT("shoot"), Detail);
		}
		else
		{
			Detail = TEXT("usage: measure|shoot <2304|3120> <ascii_name>");
		}
	}
	else if (Action == TEXT("restore"))
	{
		UItemTooltipWidget* Tip = FindTip(Card);
		CloseTip(Tip);
		if (Board) Board->DeactivateWidget();
		Session = FSession();
		bPassed = true;
		Detail = FString::Printf(TEXT("tip_hidden=%d board_closed=%d"), Tip != nullptr, Board != nullptr);
	}
	else
	{
		Detail = TEXT("unknown action or no active pitch board");
	}
	UE_LOG(LogTemp, Display, TEXT("PitchBoardUI.TidyStep %s %s passed=%d %s"), *Action, *Arg, bPassed, *Detail);
}

static FAutoConsoleCommandWithWorldAndArgs TidyStepCommand(TEXT("PitchBoardUI.TidyStep"),
	TEXT("open | select <ProjectIndex> | tip [rows] [direct] | measure <2304|3120> <name> | shoot <2304|3120> <name> | restore. ")
	TEXT("Isolated -game only; run one step per frame. Output: Saved/PitchProjectTidy20261028/{measure,shoot}/<name>_<width>.{json,png}."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TidyStep));
}

#endif
