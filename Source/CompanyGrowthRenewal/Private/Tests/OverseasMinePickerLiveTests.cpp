#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/Panel/MinePickerWidget.h"
#include "UI/Element/Cards/MineResourceCardWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Notifications/NotificationElementWidget.h"
#include "UI/Element/Notifications/NotificationContainerWidget.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/MineManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/CountryInfoTable.h"
#include "Enum/WidgetType.h"
#include "Components/UniformGridPanel.h"
#include "Components/Widget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "Input/HittestGrid.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"

namespace CGRMinePickerLive
{
	template <typename T> static T* Named(UUserWidget* Host, const TCHAR* Name);
	static FString OutputDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task8/8b/live"));
	}

	struct FStage
	{
		TSharedPtr<SVirtualWindow> Window;
		TUniquePtr<FHittestGrid> Grid;
		TUniquePtr<FWidgetRenderer> Renderer;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		FIntPoint Size = FIntPoint::ZeroValue;

		bool Init(const TSharedRef<SWidget>& Content, FIntPoint InSize)
		{
			Size = InSize;
			const FVector2D DrawSize(Size.X, Size.Y);
			Window = SNew(SVirtualWindow).Size(DrawSize);
			Window->SetContent(Content);
			Window->Resize(DrawSize);
			Grid = MakeUnique<FHittestGrid>();
			Renderer = MakeUnique<FWidgetRenderer>(true);
			Target.Reset(FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false));
			return Target.IsValid();
		}

		bool Draw(FImage& OutImage)
		{
			if (!Window.IsValid() || !Target.IsValid()) return false;
			const FVector2D DrawSize(Size.X, Size.Y);
			const FGeometry Geometry = FGeometry::MakeRoot(DrawSize, FSlateLayoutTransform(1.f));
			for (int32 Pass = 0; Pass < 4; ++Pass)
			{
				const FPaintArgs Args(nullptr, *Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), 0.016f);
				Renderer->DrawWindow(Args, Target.Get(), Window.ToSharedRef(), Geometry, Geometry.GetLayoutBoundingRect(), 0.016f);
				FlushRenderingCommands();
			}
			if (!FImageUtils::GetRenderTargetImage(Target.Get(), OutImage) || OutImage.Format != ERawImageFormat::BGRA8) return false;
			OutImage.GammaSpace = EGammaSpace::sRGB;
			return true;
		}

		void Detach()
		{
			if (Window.IsValid()) Window->SetContent(SNullWidget::NullWidget);
			Window.Reset();
		}
	};

	static bool SavePNG(const FImage& Image, const FString& Path)
	{
		TArray64<uint8> Bytes;
		return FImageUtils::CompressImage(Bytes, TEXT("png"), Image) && FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	struct FLayoutBox
	{
		bool bValid = false;
		double L = 0, T = 0, W = 0, H = 0;
		double R() const { return L + W; }
		double B() const { return T + H; }
	};

	static FLayoutBox BoxOf(const UWidget* Widget)
	{
		FLayoutBox Result;
		if (!Widget || Widget->GetVisibility() == ESlateVisibility::Collapsed) return Result;
		const FGeometry& G = Widget->GetCachedGeometry();
		const FVector2D P = G.GetAbsolutePosition();
		const FVector2D S = G.GetAbsoluteSize();
		Result.bValid = S.X > 0.5 && S.Y > 0.5;
		Result.L = P.X; Result.T = P.Y; Result.W = S.X; Result.H = S.Y;
		return Result;
	}

	static double Overlap(const FLayoutBox& A, const FLayoutBox& B)
	{
		if (!A.bValid || !B.bValid) return 0;
		const double W = FMath::Min(A.R(), B.R()) - FMath::Max(A.L, B.L);
		const double H = FMath::Min(A.B(), B.B()) - FMath::Max(A.T, B.T);
		return W > 0.5 && H > 0.5 ? W * H : 0;
	}

	static FLinearColor MeanColor(const FImage& Frame, double L, double T, double R, double B)
	{
		const int32 X0 = FMath::Clamp(FMath::FloorToInt(L), 0, Frame.SizeX - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt(T), 0, Frame.SizeY - 1);
		const int32 X1 = FMath::Clamp(FMath::CeilToInt(R), X0 + 1, Frame.SizeX);
		const int32 Y1 = FMath::Clamp(FMath::CeilToInt(B), Y0 + 1, Frame.SizeY);
		const FColor* Pixels = reinterpret_cast<const FColor*>(Frame.RawData.GetData());
		double Red = 0, Green = 0, Blue = 0;
		int64 Count = 0;
		for (int32 Y = Y0; Y < Y1; ++Y)
			for (int32 X = X0; X < X1; ++X)
			{
				const FColor& Pixel = Pixels[static_cast<int64>(Y) * Frame.SizeX + X];
				Red += Pixel.R; Green += Pixel.G; Blue += Pixel.B; ++Count;
			}
		return Count > 0 ? FLinearColor(Red / Count, Green / Count, Blue / Count, 255.f) : FLinearColor::Black;
	}

	static UWidget* FindDeep(UUserWidget* Host, const TCHAR* Name, int32 Depth = 0)
	{
		if (!Host || !Host->WidgetTree || Depth > 4) return nullptr;
		if (UWidget* Direct = Host->GetWidgetFromName(FName(Name))) return Direct;
		UWidget* Found = nullptr;
		Host->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (!Found)
				if (UUserWidget* Child = Cast<UUserWidget>(Widget)) Found = FindDeep(Child, Name, Depth + 1);
		});
		return Found;
	}

	static TSharedPtr<FJsonObject> Geometry(UUserWidget* Host, UUniformGridPanel* Grid)
	{
		auto Rect = [](const UWidget* W, const UWidget* Ref) -> TSharedPtr<FJsonObject>
		{
			TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
			const FGeometry G = W ? W->GetCachedGeometry() : FGeometry();
			const FGeometry R = Ref ? Ref->GetCachedGeometry() : FGeometry();
			const FVector2D P = G.GetAbsolutePosition() - R.GetAbsolutePosition();
			const FVector2D S = G.GetAbsoluteSize();
			Object->SetNumberField(TEXT("x"), P.X);
			Object->SetNumberField(TEXT("y"), P.Y);
			Object->SetNumberField(TEXT("w"), S.X);
			Object->SetNumberField(TEXT("h"), S.Y);
			return Object;
		};
		TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
		UWidget* Plate = Named<UWidget>(Host, TEXT("BodyPlate"));
		TSharedPtr<FJsonObject> Panel = MakeShared<FJsonObject>();
		Panel->SetObjectField(TEXT("__ref"), Rect(Plate, Plate));
		Panel->SetObjectField(TEXT("ResourceGrid"), Rect(Grid, Plate));
		Panel->SetObjectField(TEXT("BottomRow"), Rect(Named<UWidget>(Host, TEXT("BottomRow")), Plate));
		Root->SetObjectField(TEXT("panel"), Panel);
		TSharedPtr<FJsonObject> GridGroup = MakeShared<FJsonObject>();
		GridGroup->SetObjectField(TEXT("__ref"), Rect(Grid, Grid));
		for (int32 Index = 0; Grid && Index < FMath::Min(3, Grid->GetChildrenCount()); ++Index)
		{
			UMineResourceCardWidget* Card = Cast<UMineResourceCardWidget>(Grid->GetChildAt(Index));
			GridGroup->SetObjectField(FString::Printf(TEXT("Card%d.CardSize"), Index), Rect(Named<UWidget>(Card, TEXT("CardSize")), Grid));
			if (Index == 0 || Index == 2)
			{
				UWidget* CardSize = Named<UWidget>(Card, TEXT("CardSize"));
				TSharedPtr<FJsonObject> CardGroup = MakeShared<FJsonObject>();
				CardGroup->SetObjectField(TEXT("__ref"), Rect(CardSize, CardSize));
				CardGroup->SetObjectField(TEXT("EntityImage"), Rect(Named<UWidget>(Card, TEXT("EntityImage")), CardSize));
				if (Index == 0)
				{
					for (const TCHAR* Name : { TEXT("SelectCheck"), TEXT("ProductionNameText"), TEXT("RateText") })
						CardGroup->SetObjectField(Name, Rect(Named<UWidget>(Card, Name), CardSize));
				}
				Root->SetObjectField(Index == 0 ? TEXT("card0") : TEXT("card2"), CardGroup);
			}
		}
		Root->SetObjectField(TEXT("grid"), GridGroup);
		return Root;
	}

	static void CheckLayout(FAutomationTestBase* Test, UMinePickerWidget* Picker, int32 Width)
	{
		UUniformGridPanel* Grid = Named<UUniformGridPanel>(Picker, TEXT("ResourceGrid"));
		const FLayoutBox Frame = BoxOf(Named<UWidget>(Picker, TEXT("ModalFrame")));
		const FLayoutBox Plate = BoxOf(Named<UWidget>(Picker, TEXT("BodyPlate")));
		const FLayoutBox GridBox = BoxOf(Named<UWidget>(Picker, TEXT("ResourceGridHeight")));
		const FLayoutBox GridContent = BoxOf(Grid);
		const FLayoutBox Bottom = BoxOf(Named<UWidget>(Picker, TEXT("BottomRow")));
		Test->TestTrue(TEXT("모달이 가상 화면 안"), Frame.bValid && Frame.L >= -1 && Frame.T >= -1 && Frame.R() <= Width + 1 && Frame.B() <= 1441);
		Test->TestTrue(TEXT("본문 판 안에 카드와 하단"), Plate.bValid && GridBox.bValid && Bottom.bValid
			&& GridBox.L >= Plate.L - 1 && GridBox.R() <= Plate.R() + 1 && Bottom.L >= Plate.L - 1 && Bottom.R() <= Plate.R() + 1);
		Test->TestTrue(TEXT("자원 카드와 하단 겹침 없음"), GridBox.bValid && Bottom.bValid && GridBox.B() <= Bottom.T + 1);
		for (const TCHAR* Name : { TEXT("SubtitleText"), TEXT("SelectedResourceText"), TEXT("AutoDepositText") })
		{
			UTextBlock* Label = Named<UTextBlock>(Picker, Name);
			const FLayoutBox LabelBox = BoxOf(Label);
			if (!Label || !LabelBox.bValid || Label->GetText().IsEmpty()) continue;
			const FVector2D Desired = Label->GetDesiredSize();
			const bool bFits = Desired.X <= LabelBox.W + 1 && Desired.Y <= LabelBox.H + 1;
			const bool bSafeEllipsis = Desired.X > LabelBox.W && Desired.Y <= LabelBox.H + 1
				&& Label->GetTextOverflowPolicy() == ETextOverflowPolicy::Ellipsis && Label->GetClipping() == EWidgetClipping::ClipToBounds;
			Test->TestTrue(FString::Printf(TEXT("%s 글자 넘침 없음"), Name), bFits || bSafeEllipsis);
		}
		for (int32 Index = 0; Grid && Index < Grid->GetChildrenCount(); ++Index)
		{
			UMineResourceCardWidget* Card = Cast<UMineResourceCardWidget>(Grid->GetChildAt(Index));
			if (!Card) continue;
			const FLayoutBox Tile = BoxOf(Named<UWidget>(Card, TEXT("CardSize")));
			Test->TestTrue(TEXT("카드가 격자 경계 안"), Tile.bValid && GridContent.bValid && Tile.L >= GridContent.L - 1 && Tile.R() <= GridContent.R() + 1);
			for (const TCHAR* Name : { TEXT("ProductionNameText"), TEXT("RateText"), TEXT("OccupiedLineText"), TEXT("UnavailableText") })
			{
				UTextBlock* Label = Named<UTextBlock>(Card, Name);
				const FLayoutBox LabelBox = BoxOf(Label);
				if (!Label || !LabelBox.bValid || Label->GetText().IsEmpty()) continue;
				Test->TestTrue(FString::Printf(TEXT("%d번 카드 %s 경계 안"), Index, Name), Tile.bValid
					&& LabelBox.L >= Tile.L - 1 && LabelBox.R() <= Tile.R() + 1 && LabelBox.T >= Tile.T - 1 && LabelBox.B() <= Tile.B() + 1);
				const FVector2D Desired = Label->GetDesiredSize();
				const bool bFits = Desired.X <= LabelBox.W + 1 && Desired.Y <= LabelBox.H + 1;
				const bool bSafeEllipsis = Desired.X > LabelBox.W && Desired.Y <= LabelBox.H + 1
					&& Label->GetTextOverflowPolicy() == ETextOverflowPolicy::Ellipsis && Label->GetClipping() == EWidgetClipping::ClipToBounds;
				Test->TestTrue(FString::Printf(TEXT("%d번 카드 %s 글자 넘침 없음"), Index, Name), bFits || bSafeEllipsis);
			}
		}
		const FLayoutBox Selected = BoxOf(Named<UWidget>(Picker, TEXT("SelectedResourceText")));
		const FLayoutBox Guidance = BoxOf(Named<UWidget>(Picker, TEXT("AutoDepositText")));
		const FLayoutBox Start = BoxOf(Named<UWidget>(Picker, TEXT("StartButton")));
		for (const FLayoutBox* Control : { &Selected, &Guidance, &Start })
			Test->TestTrue(TEXT("하단 정보와 설치 버튼이 하단 판 경계 안"), Control->bValid && Bottom.bValid
				&& Control->L >= Bottom.L - 1 && Control->R() <= Bottom.R() + 1 && Control->T >= Bottom.T - 1 && Control->B() <= Bottom.B() + 1);
		Test->TestTrue(TEXT("선택명·안내·설치 버튼 겹침 없음"), Selected.bValid && Guidance.bValid && Start.bValid
			&& Overlap(Selected, Guidance) == 0 && Overlap(Selected, Start) == 0 && Overlap(Guidance, Start) == 0);
	}
	static UWorld* FindWorld()
	{
		if (!GEngine) return nullptr;
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
				if (Context.WorldType == Wanted && Context.World() && Context.World()->GetGameInstance()) return Context.World();
		return nullptr;
	}

	template <typename T>
	static T* Named(UUserWidget* Host, const TCHAR* Name)
	{
		return Host ? Cast<T>(Host->GetWidgetFromName(FName(Name))) : nullptr;
	}


}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasMinePickerLiveTest, "CGR.Overseas.DrawerLive.MinePicker",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasMinePickerLiveTest::RunTest(const FString& Parameters)
{
	using namespace CGRMinePickerLive;
	UWorld* PlayWorld = FindWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	if (!GI) { AddError(TEXT("플레이 월드가 필요합니다")); return false; }
	UTableManagerSubsystem* Tables = GI->GetSubsystem<UTableManagerSubsystem>();
	UMineManager* Mines = GI->GetSubsystem<UMineManager>();
	UResourceItemManager* Resources = GI->GetSubsystem<UResourceItemManager>();
	if (!Tables || !Mines || !Resources) { AddError(TEXT("광산 시험 매니저가 없습니다")); return false; }

	ECountryType Country = ECountryType::None;
	const UEnum* CountryEnum = StaticEnum<ECountryType>();
	for (int32 Index = 0; CountryEnum && Index < CountryEnum->NumEnums() - 1; ++Index)
	{
		const ECountryType Candidate = static_cast<ECountryType>(CountryEnum->GetValueByIndex(Index));
		bool bFound = false;
		const FCountryInfoTable Info = Tables->GetCountryInfo(Candidate, bFound);
		if (bFound && Info.bSupportsMine && Info.MinableResources.Num() >= 3)
		{
			Country = Candidate;
			break;
		}
	}
	if (Country == ECountryType::None) { AddError(TEXT("채광 자원 3종 이상인 나라가 없습니다")); return false; }
	const TSubclassOf<UUserWidget> WidgetClass = Tables->GetWidgetClass(EWidgetType::MinePicker);
	if (!WidgetClass) { AddError(TEXT("DT_WidgetClass MinePicker 행이 없습니다")); return false; }

	TMap<ECountryType, FCountryMineData> MineBackup;
	Mines->SerializeForSave(MineBackup);
	const TMap<EResourceType, int64> WalletBackup = Resources->GetAllResources();
	TMap<ECountryType, FCountryMineData> EmptyMines = MineBackup;
	EmptyMines.FindOrAdd(Country).ActiveLines.Reset();
	EmptyMines.FindOrAdd(Country).UpgradeLevels.Add(EMineUpgradeType::LineExpansion, 1);
	Mines->LoadFromSave(EmptyMines);
	if (Mines->GetMaxLines(Country) != 2 || Mines->GetMaxStorage(Country) < 3)
	{
		Mines->LoadFromSave(MineBackup);
		AddError(TEXT("두 라인과 3개 저장 한도를 설치할 수 없습니다"));
		return false;
	}
	TMap<EResourceType, int64> RichWallet = WalletBackup;
	RichWallet.Add(EResourceType::Money, 1000000000);
	Resources->SetAllResources(RichWallet, true);

	UMinePickerWidget* Picker = CreateWidget<UMinePickerWidget>(GI, WidgetClass);
	if (!Picker)
	{
		Mines->LoadFromSave(MineBackup);
		Resources->SetAllResources(WalletBackup, true);
		AddError(TEXT("MinePicker 생성 실패"));
		return false;
	}
	Picker->InitializeForCountry(Country);
	const TSharedRef<SWidget> PickerSlate = Picker->TakeWidget();
	IFileManager::Get().MakeDirectory(*OutputDir(), true);
	for (int32 Width : { 2304, 3120 })
	{
		FStage Stage;
		FImage Frame;
		if (!Stage.Init(PickerSlate, FIntPoint(Width, 1440)) || !Stage.Draw(Frame))
		{
			AddError(FString::Printf(TEXT("%d 폭 MinePicker 렌더 실패"), Width));
			Stage.Detach();
			continue;
		}
		const FString Prefix = OutputDir() / FString::Printf(TEXT("%d_selected"), Width);
		TestTrue(TEXT("선택 장면 PNG 저장"), SavePNG(Frame, Prefix + TEXT(".png")));
		UUniformGridPanel* RenderGrid = Named<UUniformGridPanel>(Picker, TEXT("ResourceGrid"));
		TSharedPtr<FJsonObject> Measured = Geometry(Picker, RenderGrid);
		FString Json;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		FJsonSerializer::Serialize(Measured.ToSharedRef(), Writer);
		TestTrue(TEXT("선택 장면 기하 저장"), FFileHelper::SaveStringToFile(Json, *(Prefix + TEXT(".geometry.json"))));
		CheckLayout(this, Picker, Width);
		const UWidget* Plate = Named<UWidget>(Picker, TEXT("BodyPlate"));
		const UWidget* Bottom = Named<UWidget>(Picker, TEXT("BottomRow"));
		TestTrue(TEXT("본문 판·자원 격자·하단이 실제 배치"), Plate && RenderGrid && Bottom
			&& Plate->GetCachedGeometry().GetAbsoluteSize().X > 0 && RenderGrid->GetCachedGeometry().GetAbsoluteSize().Y > 0);
		const UWidget* GridViewport = Named<UWidget>(Picker, TEXT("ResourceGridHeight"));
		if (GridViewport && Bottom)
		{
			const FGeometry& A = GridViewport->GetCachedGeometry();
			const FGeometry& B = Bottom->GetCachedGeometry();
			TestTrue(TEXT("자원 카드와 하단 줄 겹침 없음"), A.GetAbsolutePosition().Y + A.GetAbsoluteSize().Y <= B.GetAbsolutePosition().Y + 1.0);
		}
		Stage.Detach();
	}
	ECountryType ColumnCountries[4] = { ECountryType::None, ECountryType::None, ECountryType::None, ECountryType::None };
	for (int32 Index = 0; CountryEnum && Index < CountryEnum->NumEnums() - 1; ++Index)
	{
		const ECountryType Candidate = static_cast<ECountryType>(CountryEnum->GetValueByIndex(Index));
		bool bFound = false;
		const FCountryInfoTable Info = Tables->GetCountryInfo(Candidate, bFound);
		if (bFound && Info.bSupportsMine && Info.MinableResources.Num() >= 1 && Info.MinableResources.Num() <= 3)
			ColumnCountries[Info.MinableResources.Num()] = Candidate;
	}
	for (int32 ResourceCount = 1; ResourceCount <= 3; ++ResourceCount)
	{
		if (ColumnCountries[ResourceCount] == ECountryType::None)
		{
			AddError(FString::Printf(TEXT("자원 %d종 광산 국가 fixture 누락"), ResourceCount));
			continue;
		}
		Picker->InitializeForCountry(ColumnCountries[ResourceCount]);
		for (int32 Width : { 2304, 3120 })
		{
			FStage Stage;
			FImage Frame;
			if (!Stage.Init(PickerSlate, FIntPoint(Width, 1440)) || !Stage.Draw(Frame))
			{
				AddError(TEXT("1·2·3종 카드 열 렌더 실패"));
				Stage.Detach();
				continue;
			}
			const FString Path = OutputDir() / FString::Printf(TEXT("%d_columns_%d.png"), Width, ResourceCount);
			TestTrue(TEXT("자원 수별 3열 PNG 저장"), SavePNG(Frame, Path));
			UUniformGridPanel* LayoutGrid = Named<UUniformGridPanel>(Picker, TEXT("ResourceGrid"));
			const FLayoutBox GridBox = BoxOf(LayoutGrid);
			int32 CardCount = 0;
			FLayoutBox PreviousCard;
			for (int32 ChildIndex = 0; LayoutGrid && ChildIndex < LayoutGrid->GetChildrenCount(); ++ChildIndex)
			{
				UMineResourceCardWidget* Card = Cast<UMineResourceCardWidget>(LayoutGrid->GetChildAt(ChildIndex));
				if (!Card) continue;
				const FLayoutBox CardBox = BoxOf(Named<UWidget>(Card, TEXT("CardSize")));
				TestTrue(TEXT("1·2·3종 카드 폭 544"), CardBox.bValid && FMath::Abs(CardBox.W - 544.0) <= 1.5);
				TestTrue(TEXT("1·2·3종 카드 슬롯 위치"), CardBox.bValid && GridBox.bValid
					&& FMath::Abs(CardBox.L - (GridBox.L + CardCount * 568.0)) <= 1.5);
				if (CardCount > 0) TestTrue(TEXT("1·2·3종 카드 간격 24"), FMath::Abs(CardBox.L - PreviousCard.R() - 24.0) <= 1.5);
				PreviousCard = CardBox;
				++CardCount;
			}
			TestEqual(TEXT("비상호작용 열 확보 칸은 자원 카드 수에 포함하지 않음"), CardCount, ResourceCount);
			Stage.Detach();
		}
	}
	Picker->InitializeForCountry(Country);
	auto CaptureState = [this, Picker, PickerSlate](const TCHAR* StateName)
	{
		for (int32 Width : { 2304, 3120 })
		{
			FStage Stage;
			FImage Frame;
			if (!Stage.Init(PickerSlate, FIntPoint(Width, 1440)) || !Stage.Draw(Frame))
			{
				AddError(FString::Printf(TEXT("%s %d 렌더 실패"), StateName, Width));
				Stage.Detach();
				continue;
			}
			const FString Path = OutputDir() / FString::Printf(TEXT("%d_%s.png"), Width, StateName);
			TestTrue(TEXT("광산 선택 상태 PNG 저장"), SavePNG(Frame, Path));
			if (FCString::Strcmp(StateName, TEXT("poor")) == 0)
			{
				const FLayoutBox Button = BoxOf(Named<UWidget>(Picker, TEXT("StartButton")));
				const FLinearColor Face = Button.bValid ? MeanColor(Frame, Button.L + 30, Button.T + Button.H * 0.84,
					Button.R() - 30, Button.T + Button.H * 0.92) : FLinearColor::Black;
				TestTrue(TEXT("돈 부족에도 시작 버튼 면은 초록"), Button.bValid && Face.G > Face.R + 25.f && Face.G > Face.B + 25.f);
			}
			CheckLayout(this, Picker, Width);
			Stage.Detach();
		}
	};
	UUniformGridPanel* Grid = Named<UUniformGridPanel>(Picker, TEXT("ResourceGrid"));
	UCostActionButtonWidget* Start = Named<UCostActionButtonWidget>(Picker, TEXT("StartButton"));
	UMineResourceCardWidget* First = Grid ? Cast<UMineResourceCardWidget>(Grid->GetChildAt(0)) : nullptr;
	UMineResourceCardWidget* Second = Grid ? Cast<UMineResourceCardWidget>(Grid->GetChildAt(1)) : nullptr;
	UButtonWidget* FirstClick = Named<UButtonWidget>(First, TEXT("AcceptButton"));
	UButtonWidget* SecondClick = Named<UButtonWidget>(Second, TEXT("AcceptButton"));
	if (!Grid || !Start || !FirstClick || !SecondClick) AddError(TEXT("광산 선택 WBP 필수 바인딩 누락"));
	else
	{
		for (const TCHAR* Gone : { TEXT("QuantityInput"), TEXT("MinusButton"), TEXT("PlusButton"), TEXT("QuantityTitleText"), TEXT("TimeToCapText") })
			TestNull(TEXT("수량 입력 위젯 제거"), Named<UWidget>(Picker, Gone));
		TestNull(TEXT("카드 저장 한도 제거"), Named<UWidget>(First, TEXT("CapacityText")));
		TestTrue(TEXT("자동 입고 안내 표시"), Named<UTextBlock>(Picker, TEXT("AutoDepositText")) != nullptr);
		const int64 MoneyBeforeChoice = Resources->GetAllResources().FindRef(EResourceType::Money);
		SecondClick->SimulateClick();
		TestEqual(TEXT("자원 선택만 하면 라인 불변"), Mines->GetActiveLineCount(Country), 0);
		TestEqual(TEXT("자원 선택만 하면 돈 불변"), Resources->GetAllResources().FindRef(EResourceType::Money), MoneyBeforeChoice);
		UWidget* SecondRing = Named<UWidget>(Second, TEXT("SelectRing"));
		TestTrue(TEXT("둘째 카드 선택 표시"), SecondRing && SecondRing->GetVisibility() != ESlateVisibility::Collapsed);
		const int64 SelectedCost = Mines->GetCreateLineCost(Second->GetResource());
		TestEqual(TEXT("선택 자원 고정 설치비"), Start->GetCurrentCost(), SelectedCost);
		FirstClick->SimulateClick();
		TestEqual(TEXT("첫 자원 비용으로 갱신"), Start->GetCurrentCost(), Mines->GetCreateLineCost(First->GetResource()));
		TestTrue(TEXT("외부에서 첫 자원 라인 설치"), Mines->CreateMineLine(Country, First->GetResource()));
		Grid = Named<UUniformGridPanel>(Picker, TEXT("ResourceGrid"));
		First = Grid ? Cast<UMineResourceCardWidget>(Grid->GetChildAt(0)) : nullptr;
		FirstClick = Named<UButtonWidget>(First, TEXT("AcceptButton"));
		const int32 BeforeRepeat = Mines->GetActiveLineCount(Country);
		const int64 BeforeRepeatMoney = Resources->GetAllResources().FindRef(EResourceType::Money);
		if (FirstClick) FirstClick->SimulateClick();
		TestEqual(TEXT("설치된 자원 선택만으로 라인 불변"), Mines->GetActiveLineCount(Country), BeforeRepeat);
		TestEqual(TEXT("설치된 자원 선택만으로 돈 불변"), Resources->GetAllResources().FindRef(EResourceType::Money), BeforeRepeatMoney);
		UWidget* InstalledRing = Named<UWidget>(First, TEXT("SelectRing"));
		TestTrue(TEXT("설치된 자원도 선택 가능"), InstalledRing && InstalledRing->GetVisibility() != ESlateVisibility::Collapsed);
		UTextBlock* Installed = Named<UTextBlock>(First, TEXT("OccupiedLineText"));
		TestTrue(TEXT("설치된 라인 수 표시"), Installed && Installed->GetText().ToString().Contains(TEXT("1라인")));
		CaptureState(TEXT("occupied"));
		TMap<EResourceType, int64> PoorWallet = Resources->GetAllResources();
		PoorWallet.Add(EResourceType::Money, 0);
		Resources->SetAllResources(PoorWallet, true);
		CaptureState(TEXT("poor"));
		TestEqual(TEXT("돈 부족에도 설치비 유지"), Start->GetCurrentCost(), Mines->GetCreateLineCost(First->GetResource()));
		UTextBlock* CostAmount = Cast<UTextBlock>(FindDeep(Start, TEXT("ResourceAmountText")));
		const FLinearColor CostInk = CostAmount ? CostAmount->GetColorAndOpacity().GetSpecifiedColor() : FLinearColor::Black;
		TestTrue(TEXT("돈 부족 비용칩 숫자는 빨강"), CostAmount && CostInk.R > CostInk.G * 1.4f && CostInk.R > CostInk.B * 1.4f);
		UButtonWidget* Inner = Named<UButtonWidget>(Start, TEXT("Btn"));
		TestNotNull(TEXT("현행 CommonUI 버튼 입력"), Inner);
		if (Inner) Inner->SimulateClick();
		TestEqual(TEXT("돈 부족이면 라인 불변"), Mines->GetActiveLineCount(Country), BeforeRepeat);
		TestEqual(TEXT("돈 부족이면 비용 차감 없음"), Resources->GetAllResources().FindRef(EResourceType::Money), int64(0));
		Resources->SetAllResources(RichWallet, true);
		const EResourceType Chosen = First->GetResource();
		const int64 Cost = Mines->GetCreateLineCost(Chosen);
		TestTrue(TEXT("설치비가 양수"), Cost > 0);
		Picker->AddToViewport(100);
		Start = Named<UCostActionButtonWidget>(Picker, TEXT("StartButton"));
		Inner = Named<UButtonWidget>(Start, TEXT("Btn"));
		TestNotNull(TEXT("뷰포트 설치 버튼 입력"), Inner);
		if (Inner) Inner->SimulateClick();
		TestEqual(TEXT("같은 자원 반복 설치"), Mines->GetActiveLineCount(Country), BeforeRepeat + 1);
		FMineLineState Created;
		TestTrue(TEXT("두 번째 라인 조회"), Mines->GetLineStateByIndex(Country, BeforeRepeat, Created));
		TestEqual(TEXT("두 번째 라인 자원"), Created.Resource, Chosen);
		TestEqual(TEXT("한 번만 차감"), Resources->GetAllResources().FindRef(EResourceType::Money), RichWallet.FindRef(EResourceType::Money) - Cost);
		TestFalse(TEXT("생성 후 선택창 닫힘"), Picker->IsInViewport());
	}

	if (Picker->IsInViewport()) Picker->RemoveFromParent();
	TMap<ECountryType, FCountryMineData> NineSlotMines = MineBackup;
	NineSlotMines.FindOrAdd(Country).ActiveLines.Reset();
	NineSlotMines.FindOrAdd(Country).UpgradeLevels.Add(EMineUpgradeType::LineExpansion, 8);
	Mines->LoadFromSave(NineSlotMines);
	Resources->SetAllResources(RichWallet, true);
	TestEqual(TEXT("최대 광산 슬롯은 9개"), Mines->GetMaxLines(Country), 9);
	bool bCountryFound = false;
	const FCountryInfoTable MineCountry = Tables->GetCountryInfo(Country, bCountryFound);
	const EResourceType RepeatedResource = bCountryFound && !MineCountry.MinableResources.IsEmpty()
		? MineCountry.MinableResources[0] : EResourceType::None;
	TestTrue(TEXT("반복 설치 자원은 국가 채굴 목록에 있음"), RepeatedResource != EResourceType::None);
	for (int32 Index = 0; Index < 8; ++Index)
	{
		TestTrue(FString::Printf(TEXT("반복 자원 %d번 설치"), Index + 1), Mines->CreateMineLine(Country, RepeatedResource));
	}
	UMinePickerWidget* NinthPicker = CreateWidget<UMinePickerWidget>(GI, WidgetClass);
	if (NinthPicker)
	{
		NinthPicker->InitializeForCountry(Country);
		NinthPicker->AddToViewport(100);
		UCostActionButtonWidget* NinthStart = Named<UCostActionButtonWidget>(NinthPicker, TEXT("StartButton"));
		UButtonWidget* NinthInner = Named<UButtonWidget>(NinthStart, TEXT("Btn"));
		TestNotNull(TEXT("9번째 라인 시작 버튼"), NinthInner);
		if (NinthInner) NinthInner->SimulateClick();
		TestEqual(TEXT("9번째 같은 자원 라인 설치"), Mines->GetActiveLineCount(Country), 9);
		if (NinthPicker->IsInViewport()) NinthPicker->RemoveFromParent();
	}
	UMinePickerWidget* TenthPicker = CreateWidget<UMinePickerWidget>(GI, WidgetClass);
	if (TenthPicker)
	{
		TenthPicker->InitializeForCountry(Country);
		TenthPicker->AddToViewport(100);
		UTextBlock* TenthGuide = Named<UTextBlock>(TenthPicker, TEXT("AutoDepositText"));
		TestTrue(TEXT("9개 설치 후 빈 라인 없음 안내"), TenthGuide && TenthGuide->GetText().ToString().Contains(TEXT("빈 광산 라인")));
		const int64 MoneyBeforeTenth = Resources->GetAllResources().FindRef(EResourceType::Money);
		UCostActionButtonWidget* TenthStart = Named<UCostActionButtonWidget>(TenthPicker, TEXT("StartButton"));
		UButtonWidget* TenthInner = Named<UButtonWidget>(TenthStart, TEXT("Btn"));
		if (TenthInner) TenthInner->SimulateClick();
		TestEqual(TEXT("10번째 라인 거부"), Mines->GetActiveLineCount(Country), 9);
		TestEqual(TEXT("10번째 라인 비용 차감 없음"), Resources->GetAllResources().FindRef(EResourceType::Money), MoneyBeforeTenth);
		if (TenthPicker->IsInViewport()) TenthPicker->RemoveFromParent();
	}
	Mines->LoadFromSave(MineBackup);
	Resources->SetAllResources(WalletBackup, true);
	return !HasAnyErrors();
}

#endif
