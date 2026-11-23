// 국가 서랍 실기 검증 ― 격리 -game 에서 진짜 월드맵 패널로 서랍을 열고 잰다(디자이너 렌더가 못 보는 것: 매니저 상태·토글 그룹·스크롤 막대 이벤트·입력 경로).
// 세이브 안전: 매니저 상태를 메모리에서만 바꾸고 시험 끝에 되돌린다. 격리 러너는 저장 자체를 막는다(CF1).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UI/Panel/WorldMapPanelWidget.h"
#include "UI/Panel/CountryDetailWidget.h"
#include "UI/Panel/BuildOpenWidget.h"
#include "UI/Panel/MinePickerWidget.h"
#include "UI/Element/Cards/MineResourceCardWidget.h"
#include "UI/Panel/InstantFinishConfirmWidget.h"
#include "UI/Element/Trade/CountryNameWidget.h"
#include "UI/Element/WorldMap/MapActionBubbleWidget.h"
#include "UI/Element/Chat/BubbleElementWidget.h"
#include "UI/Element/Trade/WorldFactoryLineWidget.h"
#include "UI/Element/Trade/MineLineWidget.h"
#include "UI/Element/Trade/DrawerInfoRowWidget.h"
#include "UI/Element/Trade/DrawerGoodsTileWidget.h"
#include "UI/Element/Trade/DrawerHeroRowWidget.h"
#include "UI/Element/Trade/DrawerPageToggleWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Buttons/DrawerClaimButtonWidget.h"
#include "UI/Element/Building/UpgradeSlot.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/UIBase.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/MineManager.h"
#include "Manager/TradeOrderManager.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/WorldMapManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/OverseasActions.h"
#include "Manager/OverseasDioramaSubsystem.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "Global/CGDevSettings.h"
#include "Manager/TradePort.h"
#include "Player/MainMapPlayerController.h"
#include "Table/CountryInfoTable.h"
#include "Table/ProjectDataTable.h"
#include "Table/ResourceInfo.h"
#include "Data/WorldFactoryUpgradeData.h"
#include "Data/MineUpgradeData.h"
#include "Data/WorldMapTypes.h"
#include "Enum/QualityGrade.h"
#include "Enum/WidgetType.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/PanelWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/Spacer.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/UniformGridPanel.h"
#include "Components/Button.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "CommonActivatableWidget.h"
#include "CommonTextBlock.h"
#include "CommonButtonBase.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Containers/Ticker.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#if WITH_EDITOR
#include "MaterialShared.h"
#endif

// 익명 ns 금지 ― 유니티 TU 병합 시 형제 시험 파일과 재정의 충돌
namespace CGRDrawerLive
{
	static constexpr int32 CaptureWidths[] = { 2304, 3120 };
	static constexpr int32 CaptureHeight = 1440;
	static constexpr double Tol = 1.0;

	// 진행 기록 원칙과 같은 곳 ― 격리 -game 의 Saved 는 실행마다 따로라 프로젝트 Saved 에 남긴다
	static FString LiveDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task7/live"));
	}

	static UWorld* FindPlayWorld()
	{
		if (!GEngine) { return nullptr; }
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == Wanted && Context.World() && Context.World()->GetGameInstance())
				{
					return Context.World();
				}
			}
		}
		return nullptr;
	}

	static bool CallNoArg(UObject* Target, const TCHAR* FunctionName)
	{
		UFunction* Fn = Target ? Target->FindFunction(FName(FunctionName)) : nullptr;
		if (!Fn || Fn->NumParms != 0) { return false; }
		Target->ProcessEvent(Fn, nullptr);
		return true;
	}

	static bool ClickPin(UWorldMapPanelWidget* Panel, ECountryType Country)
	{
		UCountryNameWidget* Pin = Panel ? Panel->GetMedallions().FindRef(Country) : nullptr;
		if (!Pin) { return false; }
		// 해금은 세이브를 건드리지 않고 이 인스턴스에서만 연다
		Pin->SetLockState(false);
		if (!CallNoArg(Pin, TEXT("HandleButtonClicked"))) { return false; }
		return Panel->IsDrawerOpen() || CallNoArg(Pin, TEXT("HandleButtonClicked"));
	}

	static bool DisableAutoActivate(UUserWidget* Widget)
	{
		FBoolProperty* Prop = Widget ? FindFProperty<FBoolProperty>(Widget->GetClass(), TEXT("bAutoActivate")) : nullptr;
		if (!Prop) { return false; }
		Prop->SetPropertyValue_InContainer(Widget, false);
		return true;
	}

	static UCountryDetailWidget* ActiveDetail(UWorldMapPanelWidget* Panel)
	{
		return Panel ? Cast<UCountryDetailWidget>(Panel->GetActiveDrawerWidget()) : nullptr;
	}

	template <typename T>
	static T* Named(UUserWidget* Host, const TCHAR* Name)
	{
		return Host ? Cast<T>(Host->GetWidgetFromName(FName(Name))) : nullptr;
	}

	// 자기·조상 어디든 접혔거나 꺼진 스위처 페이지면 「안 보임」 ― 그 지오메트리는 마지막으로 그려진 때의 낡은 값이다
	static bool IsShown(const UWidget* Widget)
	{
		const UWidget* Cur = Widget;
		while (Cur)
		{
			const ESlateVisibility Vis = Cur->GetVisibility();
			if (Vis == ESlateVisibility::Collapsed || Vis == ESlateVisibility::Hidden) { return false; }
			const UWidget* Parent = Cur->GetParent();
			if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Parent))
			{
				if (Switcher->GetActiveWidget() != Cur) { return false; }
			}
			if (Parent) { Cur = Parent; continue; }
			const UWidgetTree* Tree = Cast<UWidgetTree>(Cur->GetOuter());
			Cur = Tree ? Cast<UUserWidget>(Tree->GetOuter()) : nullptr;
		}
		return Widget != nullptr;
	}

	struct FBox2
	{
		bool bValid = false;
		double L = 0, T = 0, W = 0, H = 0;
		double R() const { return L + W; }
		double B() const { return T + H; }
		FVector2D Center() const { return FVector2D(L + W * 0.5, T + H * 0.5); }
	};

	// 레이아웃 박스(렌더 변형 제외) ― 펀치 애니가 끼어도 슬롯 크기는 그대로 잰다
	static FBox2 BoxOf(const UWidget* Widget)
	{
		FBox2 Out;
		if (!Widget || !IsShown(Widget)) { return Out; }
		const FGeometry& Geo = Widget->GetCachedGeometry();
		const FVector2D Pos = Geo.GetAbsolutePosition();
		const FVector2D Size = Geo.GetAbsoluteSize();
		Out.bValid = Size.X > 0.5 && Size.Y > 0.5;
		Out.L = Pos.X; Out.T = Pos.Y; Out.W = Size.X; Out.H = Size.Y;
		return Out;
	}

	static double Overlap(const FBox2& A, const FBox2& B)
	{
		if (!A.bValid || !B.bValid) { return 0.0; }
		const double OW = FMath::Min(A.R(), B.R()) - FMath::Max(A.L, B.L);
		const double OH = FMath::Min(A.B(), B.B()) - FMath::Max(A.T, B.T);
		return (OW > 0.5 && OH > 0.5) ? OW * OH : 0.0;
	}

	static FString BoxStr(const FBox2& B)
	{
		return B.bValid ? FString::Printf(TEXT("(%.0f,%.0f %.0fx%.0f)"), B.L, B.T, B.W, B.H) : TEXT("(none)");
	}

	static FLinearColor Ink(uint8 R, uint8 G, uint8 B) { return FLinearColor(FColor(R, G, B)); }

	static bool SameInk(const FLinearColor& A, const FLinearColor& B)
	{
		return FMath::Abs(A.R - B.R) < 0.01f && FMath::Abs(A.G - B.G) < 0.01f && FMath::Abs(A.B - B.B) < 0.01f;
	}

	// 오프스크린 무대 ― 가상 창 + 히트 격자를 유지해 렌더 뒤에도 같은 지오메트리를 잴 수 있다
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
			// raw target ― true target 은 하드웨어 sRGB 쓰기가 Slate 셰이더 감마와 겹친다(TableRender 와 같은 이유)
			Target.Reset(FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false));
			return Target.IsValid();
		}

		bool Draw(int32 Passes, float Delta, FImage* OutImage)
		{
			if (!Window.IsValid() || !Target.IsValid()) { return false; }
			const FVector2D DrawSize(Size.X, Size.Y);
			const FGeometry WindowGeometry = FGeometry::MakeRoot(DrawSize, FSlateLayoutTransform(1.f));
			for (int32 Pass = 0; Pass < Passes; ++Pass)
			{
				const float PassDelta = Pass == 0 ? Delta : 0.016f;
				const FPaintArgs PaintArgs(nullptr, *Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), PassDelta);
				Renderer->DrawWindow(PaintArgs, Target.Get(), Window.ToSharedRef(), WindowGeometry,
					WindowGeometry.GetLayoutBoundingRect(), PassDelta);
				FlushRenderingCommands();
			}
			if (!OutImage) { return true; }
			if (!FImageUtils::GetRenderTargetImage(Target.Get(), *OutImage) || OutImage->Format != ERawImageFormat::BGRA8)
			{
				return false;
			}
			OutImage->GammaSpace = EGammaSpace::sRGB;
			return true;
		}

		void Detach()
		{
			if (Window.IsValid()) { Window->SetContent(SNullWidget::NullWidget); }
			Window.Reset();
		}
	};

	static FLinearColor MeanColor(const FImage& Frame, double L, double T, double R, double B)
	{
		const int32 X0 = FMath::Clamp(FMath::FloorToInt(L), 0, Frame.SizeX - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt(T), 0, Frame.SizeY - 1);
		const int32 X1 = FMath::Clamp(FMath::CeilToInt(R), X0 + 1, Frame.SizeX);
		const int32 Y1 = FMath::Clamp(FMath::CeilToInt(B), Y0 + 1, Frame.SizeY);
		const FColor* Pixels = reinterpret_cast<const FColor*>(Frame.RawData.GetData());
		double SR = 0, SG = 0, SB = 0;
		int64 N = 0;
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				const FColor& C = Pixels[static_cast<int64>(Y) * Frame.SizeX + X];
				SR += C.R; SG += C.G; SB += C.B; ++N;
			}
		}
		return N > 0 ? FLinearColor(SR / N, SG / N, SB / N, 255.f) : FLinearColor::Black;
	}

	static bool SavePNG(const FImage& Image, const FString& Path)
	{
		TArray64<uint8> Bytes;
		return FImageUtils::CompressImage(Bytes, TEXT("png"), Image) && FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	// ── 위젯 지오메트리 덤프(중첩 UserWidget 안까지) ──
	static void DumpTree(UUserWidget* Host, const FString& Prefix, TArray<TSharedPtr<FJsonValue>>& Out, int32 Depth = 0)
	{
		if (!Host || !Host->WidgetTree || Depth > 6) { return; }
		Host->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			const FBox2 B = BoxOf(Widget);
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			const FString Name = Prefix + Widget->GetName();
			Obj->SetStringField(TEXT("name"), Name);
			Obj->SetStringField(TEXT("class"), Widget->GetClass()->GetName());
			Obj->SetBoolField(TEXT("shown"), IsShown(Widget));
			Obj->SetNumberField(TEXT("x"), B.L); Obj->SetNumberField(TEXT("y"), B.T);
			Obj->SetNumberField(TEXT("w"), B.W); Obj->SetNumberField(TEXT("h"), B.H);
			if (const UTextBlock* Text = Cast<UTextBlock>(Widget))
			{
				Obj->SetStringField(TEXT("text"), Text->GetText().ToString());
				Obj->SetNumberField(TEXT("font"), Text->GetFont().Size);
			}
			Out.Add(MakeShared<FJsonValueObject>(Obj));
			if (UUserWidget* Child = Cast<UUserWidget>(Widget))
			{
				DumpTree(Child, Name + TEXT("/"), Out, Depth + 1);
			}
		});
	}

	// ── 매니저 상태 백업/복원 ──
	struct FFixtureBackup
	{
		bool bCaptured = false;
		TMap<ECountryType, FCountryFactoryData> Factory;
		TMap<ECountryType, FCountryMineData> Mine;
		TArray<FTradeOrder> Orders;
		int32 NextOrderId = 1;
		int32 Combo = 0;
		TMap<FIntPoint, TPair<int64, EQualityGrade>> Goods;
		TMap<EResourceType, int64> Resources;
		TArray<FName> PendingKeys;

		void Capture(UGameInstance* GI)
		{
			if (UWorldFactoryManager* F = GI->GetSubsystem<UWorldFactoryManager>()) { F->SerializeForSave(Factory); }
			if (UMineManager* M = GI->GetSubsystem<UMineManager>()) { M->SerializeForSave(Mine); }
			if (UTradeOrderManager* O = GI->GetSubsystem<UTradeOrderManager>()) { O->SerializeForSave(Orders, NextOrderId, Combo); }
			if (UWorldMapManager* W = GI->GetSubsystem<UWorldMapManager>())
			{
				for (const FIntPoint& Key : W->GetAllProductKeys())
				{
					Goods.Add(Key, TPair<int64, EQualityGrade>(W->GetProductAmount(Key), W->GetProductGrade(Key)));
				}
			}
			if (UResourceItemManager* R = GI->GetSubsystem<UResourceItemManager>()) { Resources = R->GetAllResources(); }
			bCaptured = true;
		}

		void Restore(UGameInstance* GI)
		{
			if (!bCaptured || !GI) { return; }
			if (UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>())
			{
				for (const FName& Key : PendingKeys) { Cloud->EndPendingAction(Key); }
			}
			PendingKeys.Reset();
			if (UWorldFactoryManager* F = GI->GetSubsystem<UWorldFactoryManager>()) { F->LoadFromSave(Factory); }
			if (UMineManager* M = GI->GetSubsystem<UMineManager>()) { M->LoadFromSave(Mine); }
			if (UTradeOrderManager* O = GI->GetSubsystem<UTradeOrderManager>()) { O->LoadFromSave(Orders, NextOrderId, Combo); }
			if (UWorldMapManager* W = GI->GetSubsystem<UWorldMapManager>())
			{
				for (const FIntPoint& Key : W->GetAllProductKeys())
				{
					const int64 Have = W->GetProductAmount(Key);
					if (Have > 0) { W->ConsumeProduct(Key, Have, false); }
				}
				for (const TPair<FIntPoint, TPair<int64, EQualityGrade>>& Pair : Goods)
				{
					if (Pair.Value.Key > 0) { W->AddProduct(Pair.Key, Pair.Value.Key, Pair.Value.Value, false); }
				}
			}
			if (UResourceItemManager* R = GI->GetSubsystem<UResourceItemManager>()) { R->SetAllResources(Resources, true); }
			bCaptured = false;
		}
	};

	struct FProduct
	{
		ECompanyType Company = ECompanyType::None;
		int32 Index = 0;
		FText Name;
		TSoftObjectPtr<UTexture2D> Icon;
	};

	struct FDrawerFixtures
	{
		UGameInstance* GI = nullptr;
		UTableManagerSubsystem* Tables = nullptr;
		UWorldFactoryManager* FactoryMgr = nullptr;
		UMineManager* MineMgr = nullptr;
		UTradeOrderManager* OrderMgr = nullptr;
		UWorldMapManager* Warehouse = nullptr;
		UResourceItemManager* Resources = nullptr;
		UCloudEconomySubsystem* Cloud = nullptr;
		ECountryType FactoryCountry = ECountryType::None;
		ECountryType OtherFactoryCountry = ECountryType::None;
		ECountryType MineCountry = ECountryType::None;
		ECountryType PortCountry = ECountryType::None;
		// 흰 칩 위 잉크 대비 시험용 ― 밝은 자원색(리튬)을 캐는 나라
		ECountryType LithiumCountry = ECountryType::None;
		TArray<EResourceType> MineResources;
		// 공장 줄 = 그 나라 산업 제품, 무역항 = 그중 판매가가 있는 제품(창고에 넣으면 「모두 판매」가 열린다)
		TArray<FProduct> Products;
		TArray<FProduct> PortProducts;
		FProduct Longest;

		// 라인 시각·주문 만료는 매니저가 읽는 경제 시각 축에 심는다 ― 세이브를 불러온 실행에선 기기 시각과 다를 수 있다
		FDateTime EconomyNow() const
		{
			return UGameClockSubsystem::GetEconomyNowUtcFor(GI);
		}

		bool Resolve(UGameInstance* InGI, FString& OutError)
		{
			GI = InGI;
			Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
			FactoryMgr = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
			MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
			OrderMgr = GI ? GI->GetSubsystem<UTradeOrderManager>() : nullptr;
			Warehouse = GI ? GI->GetSubsystem<UWorldMapManager>() : nullptr;
			Resources = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
			Cloud = GI ? GI->GetSubsystem<UCloudEconomySubsystem>() : nullptr;
			if (!Tables || !FactoryMgr || !MineMgr || !OrderMgr || !Warehouse || !Resources || !Cloud)
			{
				OutError = TEXT("매니저 서브시스템이 하나 이상 없습니다");
				return false;
			}
			const UEnum* CountryEnum = StaticEnum<ECountryType>();
			TArray<ECountryType> FactoryCountries;
			int32 BestMineKinds = 0;
			for (int32 I = 0; CountryEnum && I < CountryEnum->NumEnums() - 1; ++I)
			{
				const ECountryType Country = static_cast<ECountryType>(CountryEnum->GetValueByIndex(I));
				bool bOk = false;
				const FCountryInfoTable Info = Tables->GetCountryInfo(Country, bOk);
				if (!bOk) { continue; }
				if (Info.bSupportsFactory) { FactoryCountries.Add(Country); }
				const bool bPreferredMine = Country == ECountryType::Canada;
				if (Info.bSupportsMine && Info.MinableResources.Num() >= 3 && MineCountry != ECountryType::Canada
					&& (bPreferredMine || Info.MinableResources.Num() > BestMineKinds))
				{
					MineCountry = Country;
					BestMineKinds = Info.MinableResources.Num();
					MineResources = Info.MinableResources;
				}
				if (Info.bSupportsMine && Info.MinableResources.Contains(EResourceType::Lithium) && LithiumCountry == ECountryType::None)
				{
					LithiumCountry = Country;
				}
				if (Info.bIsTradeHub && PortCountry == ECountryType::None)
				{
					PortCountry = Country;
				}
			}
			FactoryCountry = FactoryCountries.Contains(ECountryType::Korea) ? ECountryType::Korea
				: FactoryCountries.Num() > 0 ? FactoryCountries[0] : ECountryType::None;
			for (const ECountryType Country : FactoryCountries)
			{
				if (Country != FactoryCountry) { OtherFactoryCountry = Country; break; }
			}
			if (FactoryCountry == ECountryType::None || MineCountry == ECountryType::None || PortCountry == ECountryType::None
				|| LithiumCountry == ECountryType::None)
			{
				OutError = FString::Printf(TEXT("픽스처 나라를 못 찾았습니다(공장 %d 광산 %d 무역항 %d)"),
					static_cast<int32>(FactoryCountry), static_cast<int32>(MineCountry), static_cast<int32>(PortCountry));
				return false;
			}
			bool bFactoryInfoOk = false;
			const FCountryInfoTable FactoryInfo = Tables->GetCountryInfo(FactoryCountry, bFactoryInfoOk);
			TArray<ECompanyType> FactoryIndustries;
			if (bFactoryInfoOk && FactoryInfo.RepresentativeIndustry != ECompanyType::None)
			{
				FactoryIndustries.Add(FactoryInfo.RepresentativeIndustry);
			}
			for (const ECompanyType Industry : FactoryInfo.SupportedIndustries) { FactoryIndustries.AddUnique(Industry); }
			const UTradePort* Port = GI->GetSubsystem<UTradePort>();
			const UEnum* CompanyEnum = StaticEnum<ECompanyType>();
			int32 LongestLen = 0;
			for (int32 I = 0; CompanyEnum && I < CompanyEnum->NumEnums() - 1; ++I)
			{
				const ECompanyType Company = static_cast<ECompanyType>(CompanyEnum->GetValueByIndex(I));
				for (const FProjectData& Proj : Tables->GetProjectsByCompanyType(Company))
				{
					if (Proj.ProjectName.IsEmpty()) { continue; }
					FProduct P{ Company, Proj.ProjectIndex, Proj.ProjectName, Proj.Icon };
					const bool bIcon = !Proj.Icon.IsNull();
					if (bIcon && FactoryIndustries.Contains(Company) && Products.Num() < 12) { Products.Add(P); }
					// 미리보기 판매는 창고 재고로 잘리므로 판매가(기본 단가)로 거른다 ― 공장 나라 산업 제품만(실제 흐름)
					if (bIcon && Port && FactoryIndustries.Contains(Company) && PortProducts.Num() < 8
						&& Port->GetBasePrice(Company, Proj.ProjectIndex) > 0)
					{
						PortProducts.Add(P);
					}
					if (Proj.ProjectName.ToString().Len() > LongestLen)
					{
						LongestLen = Proj.ProjectName.ToString().Len();
						Longest = P;
					}
				}
			}
			if (Products.Num() < 6 || PortProducts.Num() < 4)
			{
				OutError = FString::Printf(TEXT("픽스처 제품 부족: 공장 나라 산업 제품 %d개(6 필요), 무역항 판매 가능 제품 %d개(4 필요)"),
					Products.Num(), PortProducts.Num());
				return false;
			}
			return true;
		}

		FWorldFactoryLineState MakeLine(int32 Id, const FProduct& P, int64 Target, float Rate, double ElapsedSec) const
		{
			FWorldFactoryLineState Line;
			Line.LineId = Id;
			Line.CompanyType = P.Company;
			Line.ProductIndex = P.Index;
			Line.ProductName = P.Name;
			Line.IconPath = P.Icon;
			Line.RatePerSecond = Rate;
			Line.TargetQty = Target;
			Line.StartWallUtc = EconomyNow() - FTimespan::FromSeconds(ElapsedSec);
			return Line;
		}

		// 생산 중 = 38/81 · 남은 약 5분, 완료 = 243/243
		FWorldFactoryLineState Producing(int32 Id, const FProduct& P) const
		{
			const float Rate = 81.f / 480.f;
			return MakeLine(Id, P, 81, Rate, 38.2 / Rate);
		}
		FWorldFactoryLineState Completed(int32 Id, const FProduct& P) const
		{
			return MakeLine(Id, P, 243, 1.f, 86400.0);
		}

		int32 FactoryLevelForSlots(ECountryType Country, int32 Slots, const TMap<ECountryType, FCountryFactoryData>& Base)
		{
			for (int32 Level = 0; Level <= 20; ++Level)
			{
				TMap<ECountryType, FCountryFactoryData> Data = Base;
				Data.FindOrAdd(Country).UpgradeLevels.Add(EWorldFactoryUpgradeType::LineExpansion, Level);
				FactoryMgr->LoadFromSave(Data);
				if (FactoryMgr->GetMaxLines(Country) >= Slots) { return Level; }
			}
			return 0;
		}

		void SeedFactory(ECountryType Country, const TArray<FWorldFactoryLineState>& Lines,
			const TMap<EWorldFactoryUpgradeType, int32>& Levels, const TMap<ECountryType, FCountryFactoryData>& Base)
		{
			TMap<ECountryType, FCountryFactoryData> Data = Base;
			FCountryFactoryData& D = Data.FindOrAdd(Country);
			D.ActiveLines = Lines;
			D.UpgradeLevels = Levels;
			int32 MaxId = 0;
			for (const FWorldFactoryLineState& L : Lines) { MaxId = FMath::Max(MaxId, L.LineId); }
			D.NextLineId = MaxId + 1;
			FactoryMgr->LoadFromSave(Data);
		}

		FMineLineState MineLine(ECountryType Country, EResourceType Resource, double FillRatio) const
		{
			bool bOk = false;
			const FResourceInfo Info = Tables->GetResourceInfo(Resource, bOk);
			FMineLineState Line;
			Line.Resource = Resource;
			Line.BaseRatePerSecond = bOk ? Info.MiningRatePerMinute / 60.f : 0.1f;
			const double Rate = FMath::Max(1e-3, static_cast<double>(Line.BaseRatePerSecond));
			const int64 CountryCap = MineMgr->GetMaxStorage(Country);
			Line.StartWallUtc = EconomyNow() - FTimespan::FromSeconds(FillRatio >= 1.0 ? 864000.0 : (CountryCap * FillRatio + 0.1) / Rate);
			return Line;
		}

		void SeedMine(ECountryType Country, const TArray<FMineLineState>& Lines, const TMap<EMineUpgradeType, int32>& Levels,
			const TMap<ECountryType, FCountryMineData>& Base)
		{
			TMap<ECountryType, FCountryMineData> Data = Base;
			FCountryMineData& D = Data.FindOrAdd(Country);
			D.ActiveLines = Lines;
			D.UpgradeLevels = Levels;
			// 광산 표시는 원자재 창고 보유량이다 ― 심은 시각만큼만 차 보이도록 그 자원의 창고를 비운다.
			for (const FMineLineState& Line : Lines)
			{
				const int64 Have = Resources->GetResourceAmount(Line.Resource);
				if (Have > 0) { Resources->SpendResource(Line.Resource, Have, false); }
			}
			MineMgr->LoadFromSave(Data);
		}

		void SetWarehouse(const TArray<TPair<FIntPoint, int64>>& Goods)
		{
			for (const FIntPoint& Key : Warehouse->GetAllProductKeys())
			{
				const int64 Have = Warehouse->GetProductAmount(Key);
				if (Have > 0) { Warehouse->ConsumeProduct(Key, Have, false); }
			}
			for (const TPair<FIntPoint, int64>& G : Goods)
			{
				Warehouse->AddProduct(G.Key, G.Value, EQualityGrade::B, false);
			}
		}

		void SetOrders(const TArray<FTradeOrder>& Orders)
		{
			OrderMgr->LoadFromSave(Orders, 9000, 0);
		}

		FTradeOrder Order(int32 Id, const FProduct& P, int64 Qty, ETradeOrderTier Tier, float Reward) const
		{
			FTradeOrder O;
			O.OrderId = Id;
			O.Tier = Tier;
			O.CompanyType = P.Company;
			O.ProjectIndex = P.Index;
			O.RequestedQuantity = Qty;
			O.RemainingQuantity = Qty;
			O.RewardMultiplier = Reward;
			O.ExpireTime = EconomyNow() + FTimespan::FromHours(6.0);
			O.bAccepted = true;
			O.bViewed = true;
			return O;
		}

		void SetMoney(int64 Money)
		{
			TMap<EResourceType, int64> All = Resources->GetAllResources();
			All.Add(EResourceType::Money, Money);
			All.Add(EResourceType::Diamond, FMath::Max<int64>(All.FindRef(EResourceType::Diamond), 5000));
			Resources->SetAllResources(All, true);
		}

		FName FactoryPendingKey(ECountryType Country, int32 LineId) const
		{
			// WorldFactoryManager.cpp FactoryInstantFinishKey 와 같은 형식 ― 결제 대기 중(잠김) 상태 픽스처
			return FName(*FString::Printf(TEXT("factory.instantFinish.%d.%d"), static_cast<int32>(Country), LineId));
		}

		FName MinePendingKey(ECountryType Country, EResourceType Resource) const
		{
			return FName(*FString::Printf(TEXT("mine.instantFinish.%d.%d"), static_cast<int32>(Country), static_cast<int32>(Resource)));
		}
	};

	// ── 장면 단언 ──
	struct FChecker
	{
		FAutomationTestBase* Test = nullptr;
		FString Scene;
		int32 Fails = 0;
		int32 Checks = 0;
		TArray<FString> FailLines;

		void True(const FString& What, bool bCond)
		{
			++Checks;
			if (!bCond)
			{
				++Fails;
				FailLines.Add(What);
				Test->AddError(FString::Printf(TEXT("[%s] %s"), *Scene, *What));
			}
		}
		void Near(const FString& What, double Got, double Want, double Tolerance = Tol)
		{
			True(FString::Printf(TEXT("%s = %.1f (기대 %.1f±%.0f)"), *What, Got, Want, Tolerance), FMath::Abs(Got - Want) <= Tolerance);
		}
	};

	enum class ERowKind : uint8 { Factory, Mine, Empty, Locked, Order, Upgrade, Unknown };

	static ERowKind KindOf(UWidget* Row)
	{
		if (Cast<UWorldFactoryLineWidget>(Row)) { return ERowKind::Factory; }
		if (Cast<UMineLineWidget>(Row)) { return ERowKind::Mine; }
		if (Cast<UUpgradeSlot>(Row)) { return ERowKind::Upgrade; }
		if (UDrawerInfoRowWidget* Info = Cast<UDrawerInfoRowWidget>(Row))
		{
			if (IsShown(Info->GetWidgetFromName(TEXT("LockIcon")))) { return ERowKind::Locked; }
			if (IsShown(Info->GetWidgetFromName(TEXT("EmptyPlate")))) { return ERowKind::Empty; }
			return ERowKind::Order;
		}
		return ERowKind::Unknown;
	}

	static const TCHAR* KindName(ERowKind Kind)
	{
		switch (Kind)
		{
		case ERowKind::Factory: return TEXT("factory");
		case ERowKind::Mine:    return TEXT("mine");
		case ERowKind::Empty:   return TEXT("empty");
		case ERowKind::Locked:  return TEXT("locked");
		case ERowKind::Order:   return TEXT("order");
		case ERowKind::Upgrade: return TEXT("upgrade");
		default:                return TEXT("unknown");
		}
	}

	// 줄 안에서 지금 보이는 버튼(셀이 아니라 버튼 자체)
	static UWidget* RowButton(UUserWidget* Row, ERowKind Kind)
	{
		if (Kind == ERowKind::Upgrade)
		{
			return Cast<UUpgradeSlot>(Row)->GetUpgradeButton();
		}
		for (const TCHAR* Name : { TEXT("InstantFinishButton"), TEXT("RecieveButton"), TEXT("ActionButton") })
		{
			UWidget* Button = Row->GetWidgetFromName(Name);
			if (Button && IsShown(Button)) { return Button; }
		}
		return nullptr;
	}

	static UWidget* RowPicture(UUserWidget* Row, ERowKind Kind)
	{
		if (Kind == ERowKind::Upgrade)
		{
			UWidget* Icon = Row->GetWidgetFromName(TEXT("IconImage"));
			return Icon ? Icon->GetParent() : nullptr;
		}
		return Row->GetWidgetFromName(TEXT("PlateCell"));
	}

	static UWidget* RowName(UUserWidget* Row, ERowKind Kind)
	{
		for (const TCHAR* Name : { TEXT("ProductText"), TEXT("NameText"), TEXT("DescriptionText") })
		{
			if (UWidget* Text = Row->GetWidgetFromName(Name)) { return Text; }
		}
		return nullptr;
	}

	static void CollectTexts(UUserWidget* Host, TArray<UTextBlock*>& Out, int32 Depth = 0)
	{
		if (!Host || !Host->WidgetTree || Depth > 4) { return; }
		Host->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (UTextBlock* Text = Cast<UTextBlock>(Widget))
			{
				if (IsShown(Text) && !Text->GetText().IsEmpty()) { Out.Add(Text); }
			}
			else if (UUserWidget* Child = Cast<UUserWidget>(Widget))
			{
				// 버튼 안 글자는 버튼 박스로 따로 본다
				if (!Cast<UCostActionButtonWidget>(Child) && !Cast<UCommonButtonBase>(Child))
				{
					CollectTexts(Child, Out, Depth + 1);
				}
			}
		});
	}

	// 글자 상자는 그 줄 칸 폭이 아니라 실제 글자 폭으로 잰다(왼쪽 정렬 기준)
	static FBox2 TextInkBox(UTextBlock* Text)
	{
		FBox2 B = BoxOf(Text);
		if (!B.bValid) { return B; }
		const FVector2D Desired = Text->GetDesiredSize();
		// 칸보다 긴 글자는 말줄임 + 제 칸 자르기일 때만 칸 안에 머문다 ― 아니면 칸 밖으로 그려진다(7b 실기에서 실측)
		const bool bClipped = Text->GetTextOverflowPolicy() == ETextOverflowPolicy::Ellipsis
			&& Text->GetClipping() == EWidgetClipping::ClipToBounds;
		const double InkW = Desired.X > B.W && bClipped ? B.W : Desired.X;
		if (InkW > 0.5 && FMath::Abs(InkW - B.W) > 0.5)
		{
			const FByteProperty* JustifyProp = CastField<FByteProperty>(UTextLayoutWidget::StaticClass()->FindPropertyByName(TEXT("Justification")));
			const ETextJustify::Type Justify = JustifyProp
				? static_cast<ETextJustify::Type>(JustifyProp->GetPropertyValue_InContainer(Text)) : ETextJustify::Left;
			if (Justify == ETextJustify::Right) { B.L = B.R() - InkW; }
			else if (Justify == ETextJustify::Center) { B.L = B.L + (B.W - InkW) * 0.5; }
			B.W = InkW;
		}
		return B;
	}

	struct FRowResult
	{
		ERowKind Kind = ERowKind::Unknown;
		FBox2 Box;
		UUserWidget* Row = nullptr;
	};

	// 줄 목록 한 개 ― 줄 문법(198/140/160 · 그림 158/124 · 글자 x 202 · 버튼 268×148 · 막대 58) + 줄 안 겹침 0
	// bScrolled = 스크롤 장면: 막대 밖으로 잘려 한 번도 안 그려진 줄은 건너뛰고(지오메트리 0) 끝까지 내린 두 번째 렌더에서 잰다
	// 이번 렌더에서 그려진 줄인가 ― 잘려 안 그려진 줄은 지난 렌더(다른 폭·다른 스크롤)의 낡은 지오메트리를 들고 있다
	static bool IsFreshRow(const FBox2& Box, const FBox2& PlateInner, const FBox2& Visible)
	{
		return Box.bValid && FMath::Abs(Box.L - PlateInner.L) <= 2.0
			&& (!Visible.bValid || (Box.B() > Visible.T + 0.5 && Box.T < Visible.B() - 0.5));
	}

	static TArray<FRowResult> CheckRows(FChecker& C, UPanelWidget* List, const FBox2& PlateInner, bool bAllowBelowPlate,
		bool bScrolled = false, int32 FirstIndex = 0, const FBox2& Visible = FBox2())
	{
		TArray<FRowResult> Rows;
		if (!List) { C.True(TEXT("줄 목록 위젯이 있다"), false); return Rows; }
		for (UWidget* Child : List->GetAllChildren())
		{
			UUserWidget* Row = Cast<UUserWidget>(Child);
			if (!Row || !IsShown(Row)) { continue; }
			FRowResult R;
			R.Kind = KindOf(Row);
			R.Box = BoxOf(Row);
			R.Row = Row;
			Rows.Add(R);
		}
		for (int32 I = FirstIndex; I < Rows.Num(); ++I)
		{
			const FRowResult& R = Rows[I];
			UUserWidget* Row = R.Row;
			const FString Tag = FString::Printf(TEXT("줄%d(%s)"), I + 1, KindName(R.Kind));
			if (bScrolled && !IsFreshRow(R.Box, PlateInner, Visible)) { continue; }
			const double WantH = R.Kind == ERowKind::Locked ? 140.0 : R.Kind == ERowKind::Order ? 160.0 : 198.0;
			C.Near(Tag + TEXT(" 높이"), R.Box.H, WantH);
			C.Near(Tag + TEXT(" 폭"), R.Box.W, 1064.0);
			C.True(FString::Printf(TEXT("%s 가 판 안쪽 가로 안 %s ⊂ %s"), *Tag, *BoxStr(R.Box), *BoxStr(PlateInner)),
				R.Box.L >= PlateInner.L - Tol && R.Box.R() <= PlateInner.R() + Tol);
			if (!bAllowBelowPlate)
			{
				C.True(FString::Printf(TEXT("%s 가 스크롤 없이 판 안 (아래 %.0f ≤ %.0f)"), *Tag, R.Box.B(), PlateInner.B()),
					R.Box.B() <= PlateInner.B() + Tol);
			}
			if (I > FirstIndex && (!bScrolled || IsFreshRow(Rows[I - 1].Box, PlateInner, Visible)))
			{
				C.Near(FString::Printf(TEXT("줄%d↔줄%d 간격"), I, I + 1), R.Box.T - Rows[I - 1].Box.B(), 16.0);
				C.True(FString::Printf(TEXT("줄%d↔줄%d 겹침 0"), I, I + 1), Overlap(R.Box, Rows[I - 1].Box) <= 0.0);
			}

			const FBox2 Picture = BoxOf(RowPicture(Row, R.Kind));
			if (R.Kind == ERowKind::Order)
			{
				C.Near(Tag + TEXT(" 그림 칸 높이"), BoxOf(Row->GetWidgetFromName(TEXT("IconPlate"))).H, 124.0);
			}
			else if (R.Kind != ERowKind::Locked)
			{
				C.Near(Tag + TEXT(" 그림 칸 폭"), Picture.W, 158.0);
				C.Near(Tag + TEXT(" 그림 칸 높이"), Picture.H, 158.0);
			}
			UTextBlock* NameText = Cast<UTextBlock>(RowName(Row, R.Kind));
			const FBox2 NameBox = BoxOf(NameText);
			C.Near(Tag + TEXT(" 글자 시작 x(줄 기준)"), NameBox.L - R.Box.L, R.Kind == ERowKind::Locked ? 20.0 : 202.0);
			if (NameText && R.Kind != ERowKind::Upgrade)
			{
				C.Near(Tag + TEXT(" 이름 글자 pt"), NameText->GetFont().Size, 31.5, 0.01);
			}
			if (R.Kind == ERowKind::Factory || R.Kind == ERowKind::Mine)
			{
				C.Near(Tag + TEXT(" 막대 바깥 높이"), BoxOf(Row->GetWidgetFromName(TEXT("BarSize"))).H, 58.0);
				if (UTextBlock* Status = Named<UTextBlock>(Row, TEXT("StatusText")))
				{
					C.Near(Tag + TEXT(" 상태 글자 pt"), Status->GetFont().Size, 24.0, 0.01);
				}
			}
			UWidget* Button = RowButton(Row, R.Kind);
			const FBox2 ButtonBox = BoxOf(Button);
			const bool bAcceleration = Button && Button->GetFName() == FName(TEXT("InstantFinishButton"));
			if (R.Kind != ERowKind::Locked && R.Kind != ERowKind::Order)
			{
				C.Near(Tag + TEXT(" 버튼 폭(버튼 자체)"), ButtonBox.W, bAcceleration ? 115.5 : R.Kind == ERowKind::Empty ? 228.0 : 268.0);
				C.Near(Tag + TEXT(" 버튼 높이(버튼 자체)"), ButtonBox.H, bAcceleration ? 115.5 : R.Kind == ERowKind::Empty ? 108.0 : 148.0);
				if (bAcceleration)
				{
					const FBox2 Face = BoxOf(Named<UWidget>(Cast<UUserWidget>(Button), TEXT("PillFaceSize")));
					C.Near(Tag + TEXT(" 알약 보이는 폭"), Face.W, 112.5);
					C.Near(Tag + TEXT(" 알약 보이는 높이"), Face.H, 66.0);
					C.Near(Tag + TEXT(" 막대와 알약 오른쪽 끝선"), BoxOf(Row->GetWidgetFromName(TEXT("BarSize"))).R(), Face.R());
					C.Near(Tag + TEXT(" 다른 행동 버튼과 오른쪽 여백"), R.Box.R() - Face.R(), 20.0);
				}
				C.True(FString::Printf(TEXT("%s 버튼이 줄 안 %s ⊂ %s"), *Tag, *BoxStr(ButtonBox), *BoxStr(R.Box)),
					ButtonBox.L >= R.Box.L - Tol && ButtonBox.R() <= R.Box.R() + Tol && ButtonBox.T >= R.Box.T - Tol && ButtonBox.B() <= R.Box.B() + Tol);
			}
			// 줄 안 겹침 ― 글자끼리 · 글자↔버튼 · 글자↔그림(번호 원은 그림 위 겹침이 의도)
			TArray<UTextBlock*> Texts;
			CollectTexts(Row, Texts);
			for (int32 A = 0; A < Texts.Num(); ++A)
			{
				const FBox2 TA = TextInkBox(Texts[A]);
				const FString NA = Texts[A]->GetName();
				const bool bBadge = NA.Contains(TEXT("Number"));
				if (ButtonBox.bValid)
				{
					C.True(FString::Printf(TEXT("%s 글자 %s 「%s」 %s ↔ 버튼 %s 겹침 0"), *Tag, *NA, *Texts[A]->GetText().ToString(), *BoxStr(TA), *BoxStr(ButtonBox)),
						Overlap(TA, ButtonBox) <= 0.0);
				}
				if (!bBadge && Picture.bValid && R.Kind != ERowKind::Locked)
				{
					C.True(FString::Printf(TEXT("%s 글자 %s ↔ 그림 칸 겹침 0"), *Tag, *NA), Overlap(TA, Picture) <= 0.0);
				}
				C.True(FString::Printf(TEXT("%s 글자 %s 가 줄 안"), *Tag, *NA),
					TA.L >= R.Box.L - Tol && TA.R() <= R.Box.R() + Tol && TA.T >= R.Box.T - Tol && TA.B() <= R.Box.B() + Tol);
				for (int32 K = A + 1; K < Texts.Num(); ++K)
				{
					const FString NK = Texts[K]->GetName();
					// 막대 안 글자는 막대 위에 얹힌다
					if (NA.Contains(TEXT("Bar")) != NK.Contains(TEXT("Bar"))) { continue; }
					if (bBadge || NK.Contains(TEXT("Number"))) { continue; }
					const FBox2 TK = TextInkBox(Texts[K]);
					C.True(FString::Printf(TEXT("%s 글자 %s %s ↔ %s %s 겹침 0"), *Tag, *NA, *BoxStr(TA), *NK, *BoxStr(TK)), Overlap(TA, TK) <= 0.0);
				}
			}
		}
		return Rows;
	}

	struct FSceneSpec
	{
		FString Label;
		EDioramaModule Facility = EDioramaModule::Factory;
		bool bUpgradePage = false;
		bool bExpectScroll = false;
		bool bLithiumCountry = false;
		// 단언·저장 없이 한 번 그리기만 ― 오프스크린 첫 렌더는 칩 재질이 아직 안 올라와 흰 칩 면이 빠진다(Task 6 README 「첫 렌더」)
		bool bWarmupOnly = false;
		TFunction<void(FDrawerFixtures&, FFixtureBackup&)> Seed;
		// 장면별 추가 단언(상태 색·잠금 등). Frame 은 그 폭의 렌더
		TFunction<void(FChecker&, UCountryDetailWidget&, const FImage&, const TArray<FRowResult>&)> Extra;
	};

	static ECountryType CountryFor(const FDrawerFixtures& W, EDioramaModule Facility)
	{
		return Facility == EDioramaModule::Mine ? W.MineCountry : Facility == EDioramaModule::Port ? W.PortCountry : W.FactoryCountry;
	}

	static int32 TabFor(EDioramaModule Facility)
	{
		return Facility == EDioramaModule::Mine ? UCountryDetailWidget::TAB_INDEX_MINE
			: Facility == EDioramaModule::Port ? UCountryDetailWidget::TAB_INDEX_PORT : UCountryDetailWidget::TAB_INDEX_FACTORY;
	}

	static bool IsPurple(const FLinearColor& M) { return M.B > M.G + 30.f && M.R > M.G + 10.f; }
	static bool IsGray(const FLinearColor& M) { return FMath::Max3(M.R, M.G, M.B) - FMath::Min3(M.R, M.G, M.B) < 30.f; }

	static double RelLuma(const FLinearColor& Linear) { return 0.2126 * Linear.R + 0.7152 * Linear.G + 0.0722 * Linear.B; }
	static bool IsGold(const FLinearColor& M) { return M.R > M.B + 60.f && M.G > M.B + 25.f; }
	static bool IsGreen(const FLinearColor& M) { return M.G > M.R + 25.f && M.G > M.B + 25.f; }
	static FString ColorStr(const FLinearColor& M) { return FString::Printf(TEXT("rgb(%.0f,%.0f,%.0f)"), M.R, M.G, M.B); }

	// 버튼 면 색 = 아래쪽 띠(라벨·칩 아래)
	static FLinearColor ButtonFace(const FImage& Frame, const FBox2& B)
	{
		return MeanColor(Frame, B.L + 30, B.T + B.H * 0.84, B.R() - 30, B.T + B.H * 0.92);
	}

	// 이름으로 찾되 중첩 UserWidget(버튼 안 칩 등) 안까지 내려간다
	static UWidget* FindDeep(UUserWidget* Host, const TCHAR* Name, int32 Depth = 0)
	{
		if (!Host || !Host->WidgetTree || Depth > 4) { return nullptr; }
		if (UWidget* Direct = Host->GetWidgetFromName(FName(Name))) { return Direct; }
		UWidget* Found = nullptr;
		Host->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (!Found)
			{
				if (UUserWidget* Child = Cast<UUserWidget>(Widget)) { Found = FindDeep(Child, Name, Depth + 1); }
			}
		});
		return Found;
	}

	static bool ChipShown(UWidget* Button)
	{
		UUserWidget* AsUser = Cast<UUserWidget>(Button);
		return AsUser && IsShown(AsUser->GetWidgetFromName(TEXT("CostWidget")));
	}

	static UTextBlock* ChipAmount(UWidget* Button)
	{
		return Cast<UTextBlock>(FindDeep(Cast<UUserWidget>(Button), TEXT("ResourceAmountText")));
	}

	static UObject* ChipIcon(UWidget* Button)
	{
		UImage* Icon = Cast<UImage>(FindDeep(Cast<UUserWidget>(Button), TEXT("ResourceImage")));
		return Icon ? Icon->GetBrush().GetResourceObject() : nullptr;
	}

	static UObject* ResourceIcon(UUserWidget& Any, EResourceType Type)
	{
		UGameInstance* AnyGI = Any.GetGameInstance();
		UTableManagerSubsystem* Tables = AnyGI ? AnyGI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		bool bOk = false;
		const FResourceInfo Info = Tables ? Tables->GetResourceInfo(Type, bOk) : FResourceInfo();
		return bOk && !Info.Icon.IsNull() ? Info.Icon.LoadSynchronous() : nullptr;
	}

	static FString ChipText(UWidget* Button)
	{
		UTextBlock* Amount = ChipAmount(Button);
		return Amount ? Amount->GetText().ToString() : FString();
	}


	static void CheckClaimQuantity(FChecker& C, UWidget* Button, const TCHAR* Tag)
	{
		UDrawerClaimButtonWidget* Claim = Cast<UDrawerClaimButtonWidget>(Button);
		UTextBlock* Quantity = Named<UTextBlock>(Claim, TEXT("QuantityText"));
		UTextBlock* Label = Named<UTextBlock>(Claim, TEXT("BtnText"));
		const FBox2 Face = BoxOf(Named<UWidget>(Claim, TEXT("ClaimFaceSize")));
		C.True(FString::Printf(TEXT("%s 전용 수량·행동 바인딩"), Tag), Claim && Quantity && Label && Face.bValid);
		if (!Claim || !Quantity || !Label || !Face.bValid) return;
		C.True(TEXT("받기에는 비용 칩과 상자 아이콘이 없다"), !Claim->GetWidgetFromName(TEXT("CostWidget")) && !ChipIcon(Claim));
		C.True(TEXT("수령량의 +와 개 단위"), Quantity->GetText().ToString() == FText::Format(FText::FromString(TEXT("+{0}개")), FText::AsNumber(Claim->GetCurrentCost())).ToString());
		C.True(TEXT("수령량은 흰색"), SameInk(Quantity->GetColorAndOpacity().GetSpecifiedColor(), Ink(0xFF, 0xFF, 0xFF)));
		C.True(TEXT("받기 행동은 흰색"), SameInk(Label->GetColorAndOpacity().GetSpecifiedColor(), Ink(0xFF, 0xFF, 0xFF)));
		C.Near(TEXT("금색 면 폭"), Face.W, 268.0);
		C.Near(TEXT("금색 면 높이"), Face.H, 148.0);
		C.Near(TEXT("행동 슬롯과 끝선"), Face.R(), BoxOf(Claim).R());
		C.Near(TEXT("수량22.5pt"), Quantity->GetFont().Size, 22.5, 0.01);
		C.Near(TEXT("행동33pt"), Label->GetFont().Size, 33.0, 0.01);
		for (UTextBlock* Text : { Quantity, Label })
		{
			const FBox2 InkBox = TextInkBox(Text);
			C.True(TEXT("받기 글자 아웃라인1"), Text->GetFont().OutlineSettings.OutlineSize == 1);
			C.True(TEXT("받기 글자 외곽 잉크"), SameInk(Text->GetFont().OutlineSettings.OutlineColor, Ink(0x26, 0x35, 0x2B)));
			C.True(TEXT("받기 글자가 금색 면 안에 들어간다"), InkBox.bValid && InkBox.L >= Face.L && InkBox.R() <= Face.R() && InkBox.T >= Face.T && InkBox.B() <= Face.B());
		}
		C.True(TEXT("수량은 행동 위에 있고 겹치지 않는다"), TextInkBox(Quantity).B() <= TextInkBox(Label).T);
	}

	// 광산 줄 = 받기 버튼 없음, ≫ 는 늘 보이고 가득이면 회색, 정보 글자 = 입고 상태
	static void CheckMineIntakeRow(FChecker& C, UUserWidget* Row, bool bExpectFull)
	{
		UMineLineWidget* Mine = Cast<UMineLineWidget>(Row);
		if (!Mine) { C.True(TEXT("광산 줄이 있다"), false); return; }
		C.True(TEXT("광산 줄에 받기 버튼이 보이지 않는다"), !IsShown(Row->GetWidgetFromName(TEXT("RecieveButton"))));
		UUserWidget* Rush = Cast<UUserWidget>(Row->GetWidgetFromName(TEXT("InstantFinishButton")));
		UWidget* RushFace = Rush ? Rush->GetWidgetFromName(TEXT("Btn")) : nullptr;
		C.True(TEXT("≫ 는 늘 보인다"), IsShown(Rush));
		C.True(bExpectFull ? TEXT("가득 줄의 ≫ 는 누를 수 없다") : TEXT("채우는 줄의 ≫ 는 누를 수 있다"),
			RushFace && RushFace->GetIsEnabled() != bExpectFull);
		UTextBlock* Info = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("StatusText")));
		const FString Expected = CountryDrawer::MineInfoText(Mine->GetIntakeState()).ToString();
		C.True(FString::Printf(TEXT("광산 줄 정보 글자 「%s」"), *Expected), Info && Info->GetText().ToString() == Expected);
		C.True(TEXT("가득 상태가 기대와 같다"), Mine->GetIntakeState().bFull == bExpectFull);
	}

	// 광산 요약 줄 = 버튼 자리에 「자동 입고」
	static void CheckMineAutoHero(FChecker& C, UDrawerHeroRowWidget* Hero)
	{
		C.True(TEXT("광산 요약 줄에 모두 받기 버튼이 보이지 않는다"), Hero && !IsShown(Hero->GetWidgetFromName(TEXT("ActionButton"))));
		UTextBlock* Auto = Hero ? Cast<UTextBlock>(Hero->GetWidgetFromName(TEXT("AutoStatusText"))) : nullptr;
		C.True(TEXT("광산 요약 줄에 「자동 입고」"), Auto && IsShown(Auto) && Auto->GetText().ToString() == TEXT("자동 입고"));
	}

	// 칩 숫자 = 진한 잉크 #1B2330, 대비 ≥ 4.5:1(칩 면은 렌더 픽셀, 글자 위 띠), 받을 것이면 「+」 앞글자
	static void CheckChipCount(FChecker& C, const FImage& Frame, UWidget* Button, const TCHAR* Tag, bool bIncoming)
	{
		if (Cast<UDrawerClaimButtonWidget>(Button))
		{
			CheckClaimQuantity(C, Button, Tag);
			return;
		}
		UTextBlock* Amount = ChipAmount(Button);
		UWidget* Face = FindDeep(Cast<UUserWidget>(Button), TEXT("CommonBorder_85"));
		if (!Amount || !ChipShown(Button) || !Face)
		{
			C.True(FString::Printf(TEXT("%s 칩이 보인다"), Tag), false);
			return;
		}
		const FLinearColor CountInk = Amount->GetColorAndOpacity().GetSpecifiedColor();
		const FBox2 F = BoxOf(Face);
		const FLinearColor FaceSRGB = MeanColor(Frame, F.Center().X - 6, F.T + 2, F.Center().X + 6, F.T + 6);
		const FLinearColor FaceLinear = FLinearColor::FromSRGBColor(FColor(
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FaceSRGB.R), 0, 255)),
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FaceSRGB.G), 0, 255)),
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FaceSRGB.B), 0, 255))));
		const double LumaInk = RelLuma(CountInk);
		const double LumaFace = RelLuma(FaceLinear);
		const double Ratio = (FMath::Max(LumaInk, LumaFace) + 0.05) / (FMath::Min(LumaInk, LumaFace) + 0.05);
		C.True(FString::Printf(TEXT("%s 칩 숫자 잉크 = #1B2330"), Tag), SameInk(CountInk, Ink(0x1B, 0x23, 0x30)));
		C.True(FString::Printf(TEXT("%s 칩 숫자 대비 %.1f:1 ≥ 4.5 (칩 면 %s)"), Tag, Ratio, *ColorStr(FaceSRGB)), Ratio >= 4.5);
		const FString Text = Amount->GetText().ToString();
		C.True(FString::Printf(TEXT("%s 칩 「%s」 앞글자 %s"), Tag, *Text, bIncoming ? TEXT("「+」") : TEXT("없음")),
			bIncoming ? Text.StartsWith(TEXT("+")) : !Text.StartsWith(TEXT("+")));
	}
}


// ═════════════════════════════════════════════════════════════════════════════
// CGR.Overseas.DrawerLive.LayoutGeometry ― 실제 서랍을 진짜 매니저 상태로 열고 두 폭에서 잰다 + 캡처를 남긴다
// ═════════════════════════════════════════════════════════════════════════════
namespace CGRDrawerLive
{
	class FLayoutGeometryCommand : public IAutomationLatentCommand
	{
	public:
		FLayoutGeometryCommand(FAutomationTestBase* InTest, UWorldMapPanelWidget* InPanel, const FDrawerFixtures& InWorld, TArray<FSceneSpec>&& InScenes)
			: Test(InTest), Panel(InPanel), W(InWorld), Scenes(MoveTemp(InScenes))
		{
			PanelSlate = Panel->TakeWidget();
			Stack = Cast<UCommonActivatableWidgetStack>(Panel->GetWidgetFromName(TEXT("DrawerStack")));
			bReducedBefore = FMotionGate::IsReduced();
			FMotionGate::SetReduced(true);
			Backup.Capture(W.GI);
			Report = MakeShared<FJsonObject>();
			IFileManager::Get().MakeDirectory(*LiveDir(), true);
		}

		virtual ~FLayoutGeometryCommand() override
		{
			if (Stack) { Stack->SetTransitionDuration(0.0f); Stack->ClearWidgets(); }
			Panel->ResetFocus(false);
			Backup.Restore(W.GI);
			FMotionGate::SetReduced(bReducedBefore);
			FString Serialized;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
			FJsonSerializer::Serialize(Report.ToSharedRef(), Writer);
			FFileHelper::SaveStringToFile(Serialized, *(LiveDir() / TEXT("layout_geometry.json")), FFileHelper::EEncodingOptions::ForceUTF8);
		}

		virtual bool Update() override
		{
			if (!Stack)
			{
				Test->AddError(TEXT("DrawerStack 을 못 찾았습니다"));
				return true;
			}
			if (SceneIndex >= Scenes.Num()) { return true; }
			const double Now = FPlatformTime::Seconds();
			FSceneSpec& Spec = Scenes[SceneIndex];
			if (Phase == 0)
			{
				Stack->SetTransitionDuration(0.0f);
				Backup.Restore(W.GI);
				Backup.Capture(W.GI);
				Spec.Seed(W, Backup);
				const ECountryType Country = Spec.bLithiumCountry ? W.LithiumCountry : CountryFor(W, Spec.Facility);
				ClickPin(Panel.Get(), Country);
				if (UCountryDetailWidget* Detail = ActiveDetail(Panel.Get()))
				{
					Detail->SwitchToTab(TabFor(Spec.Facility));
					Detail->SetCurrentCountry(Country);
				}
				Phase = 1;
				PhaseAt = Now;
				return false;
			}
			if (Phase == 1)
			{
				// 다음 틱 타이머(빈 라인 갱신)와 활성화가 한 프레임 돌고 난 뒤에 페이지를 고른다
				if (Now - PhaseAt < 0.25) { return false; }
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				if (!Detail)
				{
					Test->AddError(FString::Printf(TEXT("[%s] 핀 클릭 뒤 서랍이 열리지 않았습니다"), *Spec.Label));
					++SceneIndex; Phase = 0;
					return false;
				}
				UDrawerPageToggleWidget* Toggle = Named<UDrawerPageToggleWidget>(Detail, TEXT("PageToggle"));
				UButtonWidget* Want = Named<UButtonWidget>(Toggle, Spec.bUpgradePage ? TEXT("UpgradeSegment") : TEXT("ProductionSegment"));
				if (Want && !Want->GetSelected() && Spec.Facility != EDioramaModule::Port)
				{
					// 실제 버튼 클릭 경로(그룹 배타선택 → 토글 방송 → 서랍 페이지 전환)
					Want->SimulateClick();
				}
				Phase = 2;
				PhaseAt = Now;
				return false;
			}
			if (Now - PhaseAt < 0.25) { return false; }
			RunScene(Spec);
			++SceneIndex;
			Phase = 0;
			return SceneIndex >= Scenes.Num();
		}

	private:
		void RunScene(FSceneSpec& Spec)
		{
			UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
			if (!Detail) { Test->AddError(Spec.Label + TEXT(" 서랍 없음")); return; }
			if (Spec.bWarmupOnly)
			{
				for (const int32 Width : CaptureWidths)
				{
					FStage Warm;
					if (Warm.Init(PanelSlate.ToSharedRef(), FIntPoint(Width, CaptureHeight))) { Warm.Draw(6, 0.1f, nullptr); }
					Warm.Detach();
				}
				return;
			}
			TSharedPtr<FJsonObject> SceneJson = MakeShared<FJsonObject>();
			for (const int32 Width : CaptureWidths)
			{
				FChecker C;
				C.Test = Test;
				C.Scene = FString::Printf(TEXT("%s_%d"), *Spec.Label, Width);
				FStage Stage;
				FImage Frame;
				const bool bDrawn = Stage.Init(PanelSlate.ToSharedRef(), FIntPoint(Width, CaptureHeight)) && Stage.Draw(6, 0.1f, &Frame);
				C.True(TEXT("렌더 성공"), bDrawn);
				if (!bDrawn) { Stage.Detach(); continue; }
				SavePNG(Frame, LiveDir() / (C.Scene + TEXT(".png")));
				CheckScene(C, Spec, *Detail, Frame, Width);
				if (Spec.Facility == EDioramaModule::Port)
				{
					CheckPortScroll(C, *Detail, Stage);
				}
				if (Spec.bExpectScroll && Spec.Facility != EDioramaModule::Port)
				{
					CheckScrolledTail(C, Spec, *Detail, Stage);
				}

				TArray<TSharedPtr<FJsonValue>> Widgets;
				DumpTree(Detail, TEXT(""), Widgets);
				TSharedPtr<FJsonObject> Dump = MakeShared<FJsonObject>();
				Dump->SetStringField(TEXT("label"), C.Scene);
				Dump->SetNumberField(TEXT("width"), Width);
				Dump->SetNumberField(TEXT("height"), CaptureHeight);
				Dump->SetArrayField(TEXT("widgets"), Widgets);
				FString DumpText;
				const TSharedRef<TJsonWriter<>> DumpWriter = TJsonWriterFactory<>::Create(&DumpText);
				FJsonSerializer::Serialize(Dump.ToSharedRef(), DumpWriter);
				FFileHelper::SaveStringToFile(DumpText, *(LiveDir() / (C.Scene + TEXT(".json"))), FFileHelper::EEncodingOptions::ForceUTF8);

				TSharedPtr<FJsonObject> WidthJson = MakeShared<FJsonObject>();
				WidthJson->SetNumberField(TEXT("checks"), C.Checks);
				WidthJson->SetNumberField(TEXT("fails"), C.Fails);
				TArray<TSharedPtr<FJsonValue>> FailArray;
				for (const FString& Line : C.FailLines) { FailArray.Add(MakeShared<FJsonValueString>(Line)); }
				WidthJson->SetArrayField(TEXT("fail_lines"), FailArray);
				SceneJson->SetObjectField(FString::FromInt(Width), WidthJson);
				Test->AddInfo(FString::Printf(TEXT("[%s] 단언 %d · 실패 %d"), *C.Scene, C.Checks, C.Fails));
				Stage.Detach();
			}
			Report->SetObjectField(Spec.Label, SceneJson);
		}

		void CheckScene(FChecker& C, FSceneSpec& Spec, UCountryDetailWidget& Detail, const FImage& Frame, int32 Width)
		{
			// 서랍 바깥(테 포함) = 1160, 화면 오른쪽에 붙는다. 테 안 셸 = 1120(테 20 + 여백 4 = 시안 24)
			const FBox2 Outer = BoxOf(Detail.GetWidgetFromName(TEXT("UIE_PanelBorder")));
			const FBox2 Shell = BoxOf(Detail.GetWidgetFromName(TEXT("ShellVBox")));
			C.Near(TEXT("서랍 바깥 폭"), Outer.W, 1160.0);
			C.Near(TEXT("서랍 바깥 오른쪽 = 화면 오른쪽"), Outer.R(), Width);
			C.Near(TEXT("셸 폭"), Shell.W, 1120.0);
			UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(&Detail, TEXT("PanelHeader"));
			const FBox2 CloseBox = BoxOf(Header ? Header->GetCloseButton() : nullptr);
			C.True(FString::Printf(TEXT("헤더 X %s 가 화면 안"), *BoxStr(CloseBox)), CloseBox.bValid && CloseBox.R() <= Width + Tol);
			const FBox2 Toggle = BoxOf(Detail.GetWidgetFromName(TEXT("PageToggle")));
			const TCHAR* PlateName = Spec.Facility == EDioramaModule::Mine ? TEXT("MinePlate")
				: Spec.Facility == EDioramaModule::Port ? TEXT("PortPlate") : TEXT("FactoryPlate");
			const FBox2 Plate = BoxOf(Detail.GetWidgetFromName(PlateName));
			FBox2 Inner = Plate;
			Inner.L += 24; Inner.T += 24; Inner.W -= 48; Inner.H -= 48;
			C.True(FString::Printf(TEXT("본문 판 %s 이 화면 안"), *BoxStr(Plate)), Plate.bValid && Plate.B() <= CaptureHeight + Tol && Plate.R() <= Width + Tol);
			C.Near(TEXT("본문 판 폭"), Plate.W, 1112.0);
			C.Near(TEXT("본문 판 아래 = 화면 아래 - 24"), Plate.B(), CaptureHeight - 24.0);

			if (Spec.Facility == EDioramaModule::Port)
			{
				C.True(TEXT("무역항은 토글이 없다"), !Toggle.bValid);
				const TArray<FRowResult> Rows = CheckPort(C, Detail, Inner);
				if (Spec.Extra) { Spec.Extra(C, Detail, Frame, Rows); }
			}
			else
			{
				C.Near(TEXT("토글 높이"), Toggle.H, 96.0);
				C.Near(TEXT("토글 폭"), Toggle.W, 1112.0);
				C.Near(TEXT("토글 왼쪽 = 서랍 바깥 + 24"), Toggle.L - Outer.L, 24.0);
				C.True(TEXT("토글이 판 위에 겹치지 않는다"), Toggle.bValid && Toggle.B() <= Plate.T + Tol);
				CheckToggle(C, Detail, Frame, Spec.bUpgradePage);
				const bool bMine = Spec.Facility == EDioramaModule::Mine;
				if (Spec.bUpgradePage)
				{
					UPanelWidget* List = Named<UPanelWidget>(&Detail, bMine ? TEXT("MineEnhanceList") : TEXT("FactoryEnhanceList"));
					const TArray<FRowResult> Rows = CheckRows(C, List, Inner, false);
					// 광산 = 속도·창고 한도·라인 증설·오프라인 효율 4줄(자동 수령 삭제), 공장 = 5줄
					C.Near(TEXT("강화 줄 수"), Rows.Num(), bMine ? 4.0 : 5.0, 0.0);
					UScrollBox* Scroll = Named<UScrollBox>(&Detail, bMine ? TEXT("MineEnhanceScroll") : TEXT("FactoryEnhanceScroll"));
					C.True(FString::Printf(TEXT("강화 줄이 스크롤 없이 들어간다(넘침 %.1f)"), Scroll ? Scroll->GetScrollOffsetOfEnd() : -1.f),
						Scroll && Scroll->GetScrollOffsetOfEnd() <= 0.5f);
					if (Spec.Extra) { Spec.Extra(C, Detail, Frame, Rows); }
				}
				else
				{
					UDrawerHeroRowWidget* Hero = Named<UDrawerHeroRowWidget>(&Detail, bMine ? TEXT("MineHero") : TEXT("FactoryHero"));
					CheckHero(C, Hero, Inner);
					UScrollBox* Scroll = Named<UScrollBox>(&Detail, bMine ? TEXT("MineLineScroll") : TEXT("FactoryLineScroll"));
					UPanelWidget* List = Named<UPanelWidget>(&Detail, bMine ? TEXT("MineLineList") : TEXT("FactoryLineList"));
					const TArray<FRowResult> Rows = CheckRows(C, List, Inner, Spec.bExpectScroll, Spec.bExpectScroll, 0, BoxOf(Scroll));
					const float End = Scroll ? Scroll->GetScrollOffsetOfEnd() : -1.f;
					if (Spec.bExpectScroll)
					{
						C.True(FString::Printf(TEXT("라인이 많으면 목록이 스크롤된다(넘침 %.1f > 0)"), End), End > 0.5f);
						const UVerticalBoxSlot* ScrollSlot = Scroll ? Cast<UVerticalBoxSlot>(Scroll->Slot) : nullptr;
						C.True(FString::Printf(TEXT("막대가 보이면 스크롤 상자가 판 안쪽 여백으로 나간다(오른쪽 %.1f < 0)"),
							ScrollSlot ? ScrollSlot->GetPadding().Right : 0.f), ScrollSlot && ScrollSlot->GetPadding().Right < -0.5f);
					}
					else
					{
						C.True(FString::Printf(TEXT("이 장면은 스크롤 없이 들어간다(넘침 %.1f)"), End), Scroll && End <= 0.5f);
					}
					if (Hero && Rows.Num() > 0)
					{
						C.Near(TEXT("요약 줄↔첫 줄 간격"), Rows[0].Box.T - BoxOf(Hero).B(), 16.0);
					}
					if (Spec.Extra) { Spec.Extra(C, Detail, Frame, Rows); }
				}
			}
		}

		// 처음 렌더에서 막대 밖이라 안 그려진 줄(잠긴 줄 등)을 목록 끝까지 내린 렌더에서 잰다
		void CheckScrolledTail(FChecker& C, const FSceneSpec& Spec, UCountryDetailWidget& Detail, FStage& Stage)
		{
			const bool bMine = Spec.Facility == EDioramaModule::Mine;
			UScrollBox* Scroll = Named<UScrollBox>(&Detail, bMine ? TEXT("MineLineScroll") : TEXT("FactoryLineScroll"));
			UPanelWidget* List = Named<UPanelWidget>(&Detail, bMine ? TEXT("MineLineList") : TEXT("FactoryLineList"));
			if (!Scroll || !List) { C.True(TEXT("스크롤 목록이 있다"), false); return; }
			const FBox2 TopPlate = BoxOf(Detail.GetWidgetFromName(bMine ? TEXT("MinePlate") : TEXT("FactoryPlate")));
			FBox2 TopInner = TopPlate;
			TopInner.L += 24; TopInner.T += 24; TopInner.W -= 48; TopInner.H -= 48;
			const FBox2 TopVisible = BoxOf(Scroll);
			int32 FirstUnpainted = INDEX_NONE;
			int32 Index = 0;
			for (UWidget* Child : List->GetAllChildren())
			{
				if (!IsShown(Child)) { continue; }
				if (FirstUnpainted == INDEX_NONE && !IsFreshRow(BoxOf(Child), TopInner, TopVisible)) { FirstUnpainted = Index; }
				++Index;
			}
			C.True(TEXT("스크롤 장면 = 처음 화면 밖에 줄이 있다"), FirstUnpainted != INDEX_NONE);
			Scroll->ScrollToEnd();
			FImage EndFrame;
			if (!Stage.Draw(4, 0.016f, &EndFrame)) { C.True(TEXT("끝까지 내린 렌더"), false); return; }
			SavePNG(EndFrame, LiveDir() / (C.Scene + TEXT("_end.png")));
			const FBox2 Plate = BoxOf(Detail.GetWidgetFromName(bMine ? TEXT("MinePlate") : TEXT("FactoryPlate")));
			FBox2 Inner = Plate;
			Inner.L += 24; Inner.T += 24; Inner.W -= 48; Inner.H -= 48;
			const FString Scene = C.Scene;
			C.Scene = Scene + TEXT("_end");
			CheckRows(C, List, Inner, false, true, FMath::Max(0, FirstUnpainted - 1), BoxOf(Scroll));
			C.Scene = Scene;
			Scroll->ScrollToStart();
		}

		void CheckPortScroll(FChecker& C, UCountryDetailWidget& Detail, FStage& Stage)
		{
			UScrollBox* Scroll = Named<UScrollBox>(&Detail, TEXT("PortPageScroll"));
			UPanelWidget* Page = Scroll ? Cast<UPanelWidget>(Scroll->GetChildAt(0)) : nullptr;
			UDrawerHeroRowWidget* Hero = Named<UDrawerHeroRowWidget>(&Detail, TEXT("PortHero"));
			C.True(TEXT("항구 스크롤과 판매 요약 줄이 있다"), Page && Hero);
			if (!Page || !Hero) { return; }
			USpacer* Overflow = Detail.WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
			Overflow->SetSize(FVector2D(0.0, CaptureHeight));
			Page->AddChild(Overflow);
			Scroll->ScrollToStart();
			C.True(TEXT("항구 스크롤 시작 렌더"), Stage.Draw(4, 0.016f, nullptr));
			const FBox2 HeroBefore = BoxOf(Hero);
			const FBox2 PageBefore = BoxOf(Page);
			Scroll->ScrollToEnd();
			FImage EndFrame;
			const bool bDrawn = Stage.Draw(4, 0.016f, &EndFrame);
			C.True(TEXT("항구 스크롤 끝 렌더"), bDrawn);
			C.True(TEXT("항구 목록만 실제로 스크롤된다"), Scroll->GetScrollOffset() > 100.0f
				&& PageBefore.T - BoxOf(Page).T > 100.0);
			C.Near(TEXT("스크롤 뒤 판매 요약 줄의 위쪽 위치 고정"), BoxOf(Hero).T, HeroBefore.T);
			C.Near(TEXT("스크롤 뒤 판매 요약 줄의 높이 고정"), BoxOf(Hero).H, HeroBefore.H);
			if (bDrawn) { SavePNG(EndFrame, LiveDir() / (C.Scene + TEXT("_scroll.png"))); }
			Overflow->RemoveFromParent();
			Scroll->ScrollToStart();
			Stage.Draw(4, 0.016f, nullptr);
		}

		void CheckHero(FChecker& C, UDrawerHeroRowWidget* Hero, const FBox2& Inner)
		{
			const FBox2 HeroBox = BoxOf(Hero);
			C.Near(TEXT("요약 줄 높이"), HeroBox.H, 178.0);
			C.Near(TEXT("요약 줄 폭"), HeroBox.W, 1064.0);
			C.Near(TEXT("요약 줄 위 = 판 안쪽 위"), HeroBox.T, Inner.T);
			UWidget* Action = Hero ? Hero->GetWidgetFromName(TEXT("ActionButton")) : nullptr;
			// 광산은 버튼 자리에 「자동 입고」 표시가 선다 ― 글자와 겹치지 않는지만 본다
			const bool bAutoStatus = Hero && !IsShown(Action);
			const FBox2 ActionBox = BoxOf(bAutoStatus ? Hero->GetWidgetFromName(TEXT("AutoStatusBox")) : Action);
			if (bAutoStatus)
			{
				C.True(FString::Printf(TEXT("요약 줄 자동 입고 표시 %s 가 보인다"), *BoxStr(ActionBox)), ActionBox.bValid && ActionBox.W > 0.0);
			}
			else
			{
				C.Near(TEXT("요약 버튼 폭(버튼 자체)"), ActionBox.W, 268.0);
				C.Near(TEXT("요약 버튼 높이(버튼 자체)"), ActionBox.H, 148.0);
				if (Cast<UDrawerClaimButtonWidget>(Action))
				{
					UCommonButtonBase* InnerButton = Named<UCommonButtonBase>(Cast<UUserWidget>(Action), TEXT("Btn"));
					const UCommonButtonStyle* RuntimeStyle = InnerButton ? InnerButton->GetStyle() : nullptr;
					C.True(TEXT("실제 요약 버튼이 서랍 전용 스타일을 사용한다"), RuntimeStyle
						&& RuntimeStyle->GetClass()->GetName() == TEXT("CUI_Style2_Btn_DrawerClaimGold_C"));
					C.True(TEXT("비활성 수령 면도 둥근 윤곽을 사용한다"), RuntimeStyle
						&& RuntimeStyle->Disabled.DrawAs == ESlateBrushDrawType::RoundedBox);
				}
			}
			for (const TCHAR* Name : { TEXT("TitleText"), TEXT("DetailText") })
			{
				UTextBlock* Text = Named<UTextBlock>(Hero, Name);
				const FBox2 TB = TextInkBox(Text);
				C.True(FString::Printf(TEXT("요약 줄 %s %s ↔ 버튼 %s 겹침 0"), Name, *BoxStr(TB), *BoxStr(ActionBox)), Overlap(TB, ActionBox) <= 0.0);
			}
		}

		void CheckToggle(FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, bool bUpgrade)
		{
			UDrawerPageToggleWidget* Toggle = Named<UDrawerPageToggleWidget>(&Detail, TEXT("PageToggle"));
			UButtonWidget* Production = Named<UButtonWidget>(Toggle, TEXT("ProductionSegment"));
			UButtonWidget* Upgrade = Named<UButtonWidget>(Toggle, TEXT("UpgradeSegment"));
			if (!Production || !Upgrade) { C.True(TEXT("토글 두 칸이 있다"), false); return; }
			UButtonWidget* Selected = bUpgrade ? Upgrade : Production;
			UButtonWidget* Other = bUpgrade ? Production : Upgrade;
			C.True(TEXT("고른 칸이 그룹에서 선택됐다"), Selected->GetSelected() && !Other->GetSelected());
			C.True(TEXT("서랍 페이지가 토글과 같다"),
				Toggle->GetPage() == (bUpgrade ? CountryDrawer::EDrawerPage::Upgrade : CountryDrawer::EDrawerPage::Production));
			UTextBlock* SelText = Named<UTextBlock>(Selected, TEXT("ButtonText"));
			UTextBlock* OtherText = Named<UTextBlock>(Other, TEXT("ButtonText"));
			C.True(TEXT("선택 칸 글자 잉크 = #26313A"), SelText && SameInk(SelText->GetColorAndOpacity().GetSpecifiedColor(), Ink(0x26, 0x31, 0x3A)));
			C.True(TEXT("비선택 칸 글자 잉크 = #A9B3B5"), OtherText && SameInk(OtherText->GetColorAndOpacity().GetSpecifiedColor(), Ink(0xA9, 0xB3, 0xB5)));
			if (SelText) { C.Near(TEXT("토글 글자 pt"), SelText->GetFont().Size, 34.0, 0.01); }
			for (const TCHAR* Name : { TEXT("ProductionSegment"), TEXT("UpgradeSegment") })
			{
				UButtonWidget* Segment = Named<UButtonWidget>(Toggle, Name);
				const FBox2 Cell = BoxOf(Toggle->GetWidgetFromName(FName(*(FString(Name) + TEXT("Cell")))));
				const FBox2 ButtonBox = BoxOf(Segment);
				const FBox2 LabelBox = BoxOf(Named<UTextBlock>(Segment, TEXT("ButtonText")));
				C.True(FString::Printf(TEXT("%s 버튼 전체가 탭 칸 안에 표시된다"), Name), Cell.bValid && ButtonBox.bValid
					&& ButtonBox.L >= Cell.L - Tol && ButtonBox.R() <= Cell.R() + Tol
					&& ButtonBox.T >= Cell.T - Tol && ButtonBox.B() <= Cell.B() + Tol);
				C.True(FString::Printf(TEXT("%s 글자가 탭 세로 중앙에 놓인다"), Name), LabelBox.bValid && Cell.bValid
					&& FMath::Abs((LabelBox.T + LabelBox.H * 0.5) - (Cell.T + Cell.H * 0.5)) <= Tol);
			}
			const FBox2 SB = BoxOf(Selected);
			const FBox2 OB = BoxOf(Other);
			const FLinearColor Knob = MeanColor(Frame, SB.L + 30, SB.T + SB.H * 0.25, SB.L + 110, SB.T + SB.H * 0.6);
			const FLinearColor Groove = MeanColor(Frame, OB.L + 30, OB.T + OB.H * 0.25, OB.L + 110, OB.T + OB.H * 0.6);
			const float KnobLuma = 0.2126f * Knob.R + 0.7152f * Knob.G + 0.0722f * Knob.B;
			const float GrooveLuma = 0.2126f * Groove.R + 0.7152f * Groove.G + 0.0722f * Groove.B;
			C.True(FString::Printf(TEXT("선택 칸에 흰 손잡이가 그려진다(휘도 %.0f ≥ 200, %s)"), KnobLuma, *ColorStr(Knob)), KnobLuma >= 200.f);
			C.True(FString::Printf(TEXT("비선택 칸은 어두운 홈(휘도 %.0f ≤ 60)"), GrooveLuma), GrooveLuma <= 60.f);
		}

		TArray<FRowResult> CheckPort(FChecker& C, UCountryDetailWidget& Detail, const FBox2& Inner)
		{
			UDrawerHeroRowWidget* Hero = Named<UDrawerHeroRowWidget>(&Detail, TEXT("PortHero"));
			CheckHero(C, Hero, Inner);
			const FBox2 ScrollBounds = BoxOf(Detail.GetWidgetFromName(TEXT("PortPageScroll")));
			const FBox2 HeroBounds = BoxOf(Hero);
			C.True(TEXT("항구 목록 스크롤은 고정 판매 요약 줄 아래에 있다"),
				ScrollBounds.bValid && HeroBounds.bValid && ScrollBounds.T >= HeroBounds.B() - Tol);
			auto CheckProductAspect = [&C](UUserWidget* Item)
			{
				UImage* Image = Named<UImage>(Item, TEXT("IconImage"));
				UTexture2D* Texture = Image ? Cast<UTexture2D>(Image->GetBrush().GetResourceObject()) : nullptr;
				const FBox2 Picture = BoxOf(Image);
				C.True(TEXT("항구 제품 그림과 원본 텍스처가 유효하다"),
					Texture && Texture->GetSizeY() > 0 && Picture.bValid && Picture.H > 0.0);
				if (Texture && Texture->GetSizeY() > 0 && Picture.bValid && Picture.H > 0.0)
				{
					C.Near(TEXT("항구 제품 그림이 원본 비율을 유지한다"), Picture.W / Picture.H,
						static_cast<double>(Texture->GetSizeX()) / Texture->GetSizeY(), 0.01);
				}
			};
			UPanelWidget* Orders = Named<UPanelWidget>(&Detail, TEXT("PortOrderList"));
			const TArray<FRowResult> Rows = CheckRows(C, Orders, Inner, true);
			for (const FRowResult& Row : Rows) { CheckProductAspect(Row.Row); }
			TArray<TPair<FString, FBox2>> Blocks;
			Blocks.Emplace(TEXT("요약 줄"), BoxOf(Hero));
			Blocks.Emplace(TEXT("「주문」 소제목"), BoxOf(Detail.GetWidgetFromName(TEXT("PortOrderHeader"))));
			for (int32 I = 0; I < Rows.Num(); ++I) { Blocks.Emplace(FString::Printf(TEXT("주문 줄%d"), I + 1), Rows[I].Box); }
			Blocks.Emplace(TEXT("「보관 중인 완제품」 소제목"), BoxOf(Detail.GetWidgetFromName(TEXT("PortGoodsHeader"))));
			UUniformGridPanel* Grid = Named<UUniformGridPanel>(&Detail, TEXT("PortGoodsList"));
			TArray<FBox2> Tiles;
			if (Grid)
			{
				for (UWidget* Child : Grid->GetAllChildren())
				{
					if (UDrawerGoodsTileWidget* Goods = Cast<UDrawerGoodsTileWidget>(Child); Goods && IsShown(Goods))
					{
						Tiles.Add(BoxOf(Goods));
						CheckProductAspect(Goods);
					}
				}
			}
			for (int32 I = 0; I < Tiles.Num(); ++I)
			{
				Blocks.Emplace(FString::Printf(TEXT("완제품 칸%d"), I + 1), Tiles[I]);
				C.Near(FString::Printf(TEXT("완제품 칸%d 폭"), I + 1), Tiles[I].W, 254.0);
				if (I > 0 && FMath::Abs(Tiles[I].T - Tiles[I - 1].T) < 1.0)
				{
					C.Near(FString::Printf(TEXT("완제품 칸%d↔%d 간격"), I, I + 1), Tiles[I].L - Tiles[I - 1].R(), 16.0);
				}
			}
			if (Tiles.Num() > 0)
			{
				C.Near(TEXT("완제품 첫 칸 왼쪽 = 줄 왼쪽"), Tiles[0].L, Inner.L);
			}
			Blocks.Emplace(TEXT("빈 창고 안내"), BoxOf(Detail.GetWidgetFromName(TEXT("PortEmptyText"))));
			for (int32 A = 0; A < Blocks.Num(); ++A)
			{
				if (!Blocks[A].Value.bValid) { continue; }
				C.True(FString::Printf(TEXT("%s %s 가 판 안쪽 가로 안"), *Blocks[A].Key, *BoxStr(Blocks[A].Value)),
					Blocks[A].Value.L >= Inner.L - 8 - Tol && Blocks[A].Value.R() <= Inner.R() + 8 + Tol);
				for (int32 K = A + 1; K < Blocks.Num(); ++K)
				{
					if (!Blocks[K].Value.bValid) { continue; }
					C.True(FString::Printf(TEXT("%s %s ↔ %s %s 겹침 0"), *Blocks[A].Key, *BoxStr(Blocks[A].Value), *Blocks[K].Key, *BoxStr(Blocks[K].Value)),
						Overlap(Blocks[A].Value, Blocks[K].Value) <= 0.0);
				}
			}
			return Rows;
		}

		FAutomationTestBase* Test;
		TStrongObjectPtr<UWorldMapPanelWidget> Panel;
		TSharedPtr<SWidget> PanelSlate;
		UCommonActivatableWidgetStack* Stack = nullptr;
		FDrawerFixtures W;
		TArray<FSceneSpec> Scenes;
		FFixtureBackup Backup;
		TSharedPtr<FJsonObject> Report;
		int32 SceneIndex = 0;
		int32 Phase = 0;
		double PhaseAt = 0.0;
		bool bReducedBefore = false;
	};

	static TArray<FSceneSpec> BuildScenes()
	{
		TArray<FSceneSpec> Scenes;
		using FRows = TArray<FRowResult>;

		auto ExpectKinds = [](FChecker& C, const FRows& Rows, std::initializer_list<ERowKind> Kinds)
		{
			TArray<FString> Got;
			for (const FRowResult& R : Rows) { Got.Add(KindName(R.Kind)); }
			TArray<FString> Want;
			for (ERowKind K : Kinds) { Want.Add(KindName(K)); }
			C.True(FString::Printf(TEXT("줄 구성 [%s] = 기대 [%s]"), *FString::Join(Got, TEXT(",")), *FString::Join(Want, TEXT(","))), Got == Want);
		};

		// 생산 중 가속 진입은 가격 없는 초록 알약, 결제 대기는 잠긴 상태다.
		auto CheckInstant = [](FChecker& C, const FImage& Frame, const FRowResult& Row, bool bAvailable)
		{
			UWidget* Button = Row.Row->GetWidgetFromName(TEXT("InstantFinishButton"));
			C.True(TEXT("생산 중 줄에 즉시 완료 버튼이 보인다"), IsShown(Button));
			const FBox2 B = BoxOf(Named<UWidget>(Cast<UUserWidget>(Button), TEXT("PillFaceSize")));
			const FLinearColor Face = ButtonFace(Frame, B);
			if (bAvailable)
			{
				C.True(FString::Printf(TEXT("가속 진입 면이 초록 %s"), *ColorStr(Face)), IsGreen(Face));
				C.True(TEXT("가속 진입에는 보석 가격이 없다"), !ChipShown(Button));
			}
			else
			{
				C.True(FString::Printf(TEXT("즉시 완료(잠김) 면이 회색 %s"), *ColorStr(Face)), IsGray(Face));
				C.True(TEXT("즉시 완료(잠김) 칩이 숨는다"), !ChipShown(Button));
			}
		};

		auto FactoryBase = [](FDrawerFixtures& W, FFixtureBackup& B, int32 Slots, TArray<FWorldFactoryLineState> Lines, bool bPendingFirst)
		{
			const int32 Level = W.FactoryLevelForSlots(W.FactoryCountry, Slots, B.Factory);
			TMap<EWorldFactoryUpgradeType, int32> Levels;
			Levels.Add(EWorldFactoryUpgradeType::LineExpansion, Level);
			W.SeedFactory(W.FactoryCountry, Lines, Levels, B.Factory);
			W.SetMoney(1000000000);
			if (bPendingFirst && Lines.Num() > 0)
			{
				const FName Key = W.FactoryPendingKey(W.FactoryCountry, Lines[0].LineId);
				if (W.Cloud->BeginPendingAction(Key)) { B.PendingKeys.Add(Key); }
			}
		};

		{
			FSceneSpec S;
			S.Label = TEXT("factory_production");
			{
				FSceneSpec Warm;
				Warm.Label = TEXT("_warmup");
				Warm.bWarmupOnly = true;
				Warm.Seed = [FactoryBase](FDrawerFixtures& W, FFixtureBackup& B)
				{
					FactoryBase(W, B, 3, { W.Producing(1, W.Products[0]), W.Completed(2, W.Products[1]) }, false);
				};
				Scenes.Add(Warm);
			}
			S.Seed = [FactoryBase](FDrawerFixtures& W, FFixtureBackup& B)
			{
				FactoryBase(W, B, 3, { W.Producing(1, W.Products[0]), W.Completed(2, W.Products[1]) }, false);
			};
			S.Extra = [ExpectKinds, CheckInstant](FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, const FRows& Rows)
			{
				ExpectKinds(C, Rows, { ERowKind::Factory, ERowKind::Factory, ERowKind::Empty, ERowKind::Locked });
				UDrawerHeroRowWidget* Hero = Named<UDrawerHeroRowWidget>(&Detail, TEXT("FactoryHero"));
				CheckChipCount(C, Frame, Hero ? Hero->GetWidgetFromName(TEXT("ActionButton")) : nullptr, TEXT("공장 「모두 받기」"), true);
				if (Rows.Num() >= 3)
				{
					CheckInstant(C, Frame, Rows[0], true);
					CheckChipCount(C, Frame, Rows[1].Row->GetWidgetFromName(TEXT("RecieveButton")), TEXT("완료 줄 받기"), true);
					UWidget* Receive = Rows[1].Row->GetWidgetFromName(TEXT("RecieveButton"));
					const FLinearColor Face = ButtonFace(Frame, BoxOf(Named<UWidget>(Cast<UUserWidget>(Receive), TEXT("ClaimFaceSize"))));
					C.True(FString::Printf(TEXT("완료 줄 받기 버튼이 금색 %s"), *ColorStr(Face)), IsShown(Receive) && IsGold(Face));
					UWidget* Start = Rows[2].Row->GetWidgetFromName(TEXT("ActionButton"));
					const FLinearColor StartFace = ButtonFace(Frame, BoxOf(Start));
					C.True(FString::Printf(TEXT("빈 라인 생산 시작 버튼이 밝은 중립 면 %s"), *ColorStr(StartFace)),
						FMath::Min3(StartFace.R, StartFace.G, StartFace.B) > 160.f
						&& FMath::Max3(StartFace.R, StartFace.G, StartFace.B) - FMath::Min3(StartFace.R, StartFace.G, StartFace.B) < 25.f);
				}
			};
			Scenes.Add(S);
		}
		{
			FSceneSpec S;
			S.Label = TEXT("factory_instant_locked");
			S.Seed = [FactoryBase](FDrawerFixtures& W, FFixtureBackup& B)
			{
				FactoryBase(W, B, 3, { W.Producing(1, W.Products[0]), W.Completed(2, W.Products[1]) }, true);
			};
			S.Extra = [CheckInstant](FChecker& C, UCountryDetailWidget&, const FImage& Frame, const FRows& Rows)
			{
				if (Rows.Num() > 0) { CheckInstant(C, Frame, Rows[0], false); }
			};
			Scenes.Add(S);
		}
		{
			FSceneSpec S;
			S.Label = TEXT("factory_longname");
			S.Seed = [FactoryBase](FDrawerFixtures& W, FFixtureBackup& B)
			{
				FactoryBase(W, B, 3, { W.Producing(1, W.Longest), W.Completed(2, W.Longest) }, false);
			};
			S.Extra = [](FChecker& C, UCountryDetailWidget&, const FImage&, const FRows& Rows)
			{
				C.True(TEXT("최장 제품명 장면에 줄이 있다"), Rows.Num() >= 2);
			};
			Scenes.Add(S);
		}
		{
			FSceneSpec S;
			S.Label = TEXT("factory_scroll");
			S.bExpectScroll = true;
			S.Seed = [FactoryBase](FDrawerFixtures& W, FFixtureBackup& B)
			{
				FactoryBase(W, B, 5, { W.Producing(1, W.Products[0]), W.Completed(2, W.Products[1]), W.Producing(3, W.Products[2]),
					W.Completed(4, W.Products[3]), W.Producing(5, W.Products[4]) }, false);
			};
			Scenes.Add(S);
		}
		auto UpgradeStates = [](FChecker& C, const FImage& Frame, const FRows& Rows, bool bRequireShort)
			{
				int32 Maxed = 0, Short = 0, Open = 0;
				for (const FRowResult& R : Rows)
				{
					UUpgradeSlot* UpSlot = Cast<UUpgradeSlot>(R.Row);
					UCostActionButtonWidget* Button = UpSlot ? UpSlot->GetUpgradeButton() : nullptr;
					const FLinearColor Face = ButtonFace(Frame, BoxOf(Button));
					UTextBlock* Next = Named<UTextBlock>(UpSlot, TEXT("NextValueText"));
					UTextBlock* Arrow = Named<UTextBlock>(UpSlot, TEXT("NextValueArrow"));
					UWidget* LockedOverlay = UpSlot ? UpSlot->GetWidgetFromName(TEXT("LockedOverlay")) : nullptr;
					const FString Chip = ChipText(Button);
					if (!ChipShown(Button))
					{
						++Maxed;
						C.True(FString::Printf(TEXT("최대 줄 버튼이 회색 %s"), *ColorStr(Face)), IsGray(Face));
						C.True(TEXT("최대 줄에 잠금 덮개가 없다"), !IsShown(LockedOverlay));
						C.True(TEXT("서랍 강화 줄에 화살표 NextValueArrow 가 있다(이름이 없으면 C++ 가 못 접는다)"), Arrow != nullptr);
						C.True(FString::Printf(TEXT("최대 줄은 다음 값을 보이지 않는다(다음 값 「%s」 %s)"),
							Next ? *Next->GetText().ToString() : TEXT("?"), IsShown(Next) ? TEXT("보임") : TEXT("숨김")),
							!IsShown(Next) && !IsShown(Arrow));
					}
					else
					{
						C.True(FString::Printf(TEXT("강화 가능/돈 부족 줄 버튼은 초록 유지 %s"), *ColorStr(Face)), IsGreen(Face));
						UTextBlock* Amount = ChipAmount(Button);
						const FLinearColor AmountInk = Amount ? Amount->GetColorAndOpacity().GetSpecifiedColor() : FLinearColor::White;
						const bool bRed = AmountInk.R > 0.5f && AmountInk.G < 0.2f && AmountInk.B < 0.2f;
						if (bRed)
						{
							C.True(TEXT("강화 부족 가격도 + 접두사가 없다"), !Chip.StartsWith(TEXT("+")));
						}
						else
					{
							CheckChipCount(C, Frame, Button, TEXT("강화 가능 비용"), false);
						}
						(bRed ? Short : Open) += 1;
					}
				}
				C.True(FString::Printf(TEXT("강화 상태 3종이 다 있다(가능 %d · 돈 부족 %d · 최대 %d)"), Open, Short, Maxed), Open >= 1 && (Short >= 1 || !bRequireShort) && Maxed >= 1);
			};

		{
			FSceneSpec S;
			S.Label = TEXT("factory_upgrade");
			S.bUpgradePage = true;
			S.Seed = [](FDrawerFixtures& W, FFixtureBackup& B)
			{
				TMap<EWorldFactoryUpgradeType, int32> Levels;
				int32 RushMax = 10;
				FWorldFactoryUpgradeDefinition Def;
				if (W.Tables->GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType::RushProduction, Def) && Def.MaxLevel > 0) { RushMax = Def.MaxLevel; }
				Levels.Add(EWorldFactoryUpgradeType::LineExpansion, 0);
				Levels.Add(EWorldFactoryUpgradeType::Automation, 1);
				Levels.Add(EWorldFactoryUpgradeType::QualityControl, 2);
				Levels.Add(EWorldFactoryUpgradeType::StorageExpansion, 3);
				Levels.Add(EWorldFactoryUpgradeType::RushProduction, RushMax);
				W.SeedFactory(W.FactoryCountry, { W.Completed(1, W.Products[0]) }, Levels, B.Factory);
				// 가장 비싼 강화 하나만 돈이 모자라게
				int64 MaxCost = 0;
				for (EWorldFactoryUpgradeType T : { EWorldFactoryUpgradeType::LineExpansion, EWorldFactoryUpgradeType::Automation,
					EWorldFactoryUpgradeType::QualityControl, EWorldFactoryUpgradeType::StorageExpansion })
				{
					MaxCost = FMath::Max(MaxCost, W.FactoryMgr->GetUpgradeCost(W.FactoryCountry, T));
				}
				W.SetMoney(FMath::Max<int64>(0, MaxCost - 1));
			};
			S.Extra = [UpgradeStates](FChecker& C, UCountryDetailWidget&, const FImage& Frame, const FRows& Rows)
			{
				UpgradeStates(C, Frame, Rows, true);
			};
			Scenes.Add(S);
		}

		auto MineBase = [](FDrawerFixtures& W, FFixtureBackup& B, bool bPending)
		{
			TMap<EMineUpgradeType, int32> Levels;
			// 빈 라인이 보이도록 라인 증설로 3칸 이상
			for (int32 Level = 0; Level <= 10; ++Level)
			{
				Levels.Add(EMineUpgradeType::LineExpansion, Level);
				W.SeedMine(W.MineCountry, {}, Levels, B.Mine);
				if (W.MineMgr->GetMaxLines(W.MineCountry) >= 3) { break; }
			}
			TArray<FMineLineState> Lines = { W.MineLine(W.MineCountry, W.MineResources[0], 0.6), W.MineLine(W.MineCountry, W.MineResources[1], 1.0) };
			W.SeedMine(W.MineCountry, Lines, Levels, B.Mine);
			W.SetMoney(1000000000);
			if (bPending)
			{
				const FName Key = W.MinePendingKey(W.MineCountry, W.MineResources[0]);
				if (W.Cloud->BeginPendingAction(Key)) { B.PendingKeys.Add(Key); }
			}
		};
		{
			FSceneSpec S;
			S.Label = TEXT("mine_production");
			S.Facility = EDioramaModule::Mine;
			S.Seed = [MineBase](FDrawerFixtures& W, FFixtureBackup& B) { MineBase(W, B, false); };
			S.Extra = [CheckInstant](FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, const FRows& Rows)
			{
				C.True(FString::Printf(TEXT("광산 줄 = 채광 중·가득 참·빈 라인(+잠긴 줄) (%d줄)"), Rows.Num()),
					Rows.Num() >= 3 && Rows[0].Kind == ERowKind::Mine && Rows[1].Kind == ERowKind::Mine && Rows[2].Kind == ERowKind::Empty);
				if (Rows.Num() >= 2)
				{
					CheckInstant(C, Frame, Rows[0], true);
					CheckMineIntakeRow(C, Rows[1].Row, true);
					CheckMineIntakeRow(C, Rows[0].Row, false);
					for (int32 I = 0; I < 2; ++I)
					{
						UTextBlock* Number = Named<UTextBlock>(Rows[I].Row, TEXT("LineNumberText"));
						C.True(FString::Printf(TEXT("광산 줄%d 번호 원 「%d」(공장 줄과 같은 문법)"), I + 1, I + 1),
							IsShown(Named<UWidget>(Rows[I].Row, TEXT("NumberBadge"))) && Number && Number->GetText().ToString() == FString::FromInt(I + 1));
					}
				}
				CheckMineAutoHero(C, Named<UDrawerHeroRowWidget>(&Detail, TEXT("MineHero")));
			};
			Scenes.Add(S);
		}
		{
			// 한 자원·가득 찬 리튬 광산 ― 받기 칩 대신 「창고 가득」 정보와 「자동 입고」 표시
			FSceneSpec S;
			S.Label = TEXT("mine_lithium");
			S.Facility = EDioramaModule::Mine;
			S.bLithiumCountry = true;
			S.Seed = [](FDrawerFixtures& W, FFixtureBackup& B)
			{
				TMap<EMineUpgradeType, int32> Levels;
				Levels.Add(EMineUpgradeType::LineExpansion, 0);
				W.SeedMine(W.LithiumCountry, {}, Levels, B.Mine);
				W.SeedMine(W.LithiumCountry, { W.MineLine(W.LithiumCountry, EResourceType::Lithium, 1.0) }, Levels, B.Mine);
				W.SetMoney(1000000000);
			};
			S.Extra = [](FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, const FRows& Rows)
			{
				C.True(FString::Printf(TEXT("리튬 광산 첫 줄 = 가득 참 리튬 (%d줄)"), Rows.Num()), Rows.Num() >= 1 && Rows[0].Kind == ERowKind::Mine);
				if (Rows.Num() >= 1)
				{
					CheckMineIntakeRow(C, Rows[0].Row, true);
				}
				CheckMineAutoHero(C, Named<UDrawerHeroRowWidget>(&Detail, TEXT("MineHero")));
			};
			Scenes.Add(S);
		}
		{
			FSceneSpec S;
			S.Label = TEXT("mine_instant_locked");
			S.Facility = EDioramaModule::Mine;
			S.Seed = [MineBase](FDrawerFixtures& W, FFixtureBackup& B) { MineBase(W, B, true); };
			S.Extra = [CheckInstant](FChecker& C, UCountryDetailWidget&, const FImage& Frame, const FRows& Rows)
			{
				if (Rows.Num() > 0) { CheckInstant(C, Frame, Rows[0], false); }
			};
			Scenes.Add(S);
		}
		{
			FSceneSpec S;
			S.Label = TEXT("mine_upgrade");
			S.Facility = EDioramaModule::Mine;
			S.bUpgradePage = true;
			S.Seed = [MineBase](FDrawerFixtures& W, FFixtureBackup& B)
			{
				MineBase(W, B, false);
				TMap<EMineUpgradeType, int32> Levels;
				Levels.Add(EMineUpgradeType::LineExpansion, W.MineMgr->GetUpgradeLevel(W.MineCountry, EMineUpgradeType::LineExpansion));
				// 레벨 상한이 DT 에 있는 강화를 최대로(채광 속도는 상한 0 = 무제한이라 「최대」가 안 된다)
				FMineUpgradeDefinition Def;
				const int32 OfflineMax = W.Tables->GetMineUpgradeDefinition(EMineUpgradeType::OfflineCatchupBoost, Def) && Def.MaxLevel > 0 ? Def.MaxLevel : 0;
				Levels.Add(EMineUpgradeType::OfflineCatchupBoost, OfflineMax);
				Levels.Add(EMineUpgradeType::MiningRate, 3);
				Levels.Add(EMineUpgradeType::MiningStorage, 1);
				W.SeedMine(W.MineCountry, {}, Levels, B.Mine);
				W.SeedMine(W.MineCountry, { W.MineLine(W.MineCountry, W.MineResources[0], 0.6) }, Levels, B.Mine);
			};
			S.Extra = [UpgradeStates](FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, const FRows& Rows)
			{
				UpgradeStates(C, Frame, Rows, false);
				UGameInstance* AnyGI = Detail.GetGameInstance();
				UTableManagerSubsystem* Tables = AnyGI ? AnyGI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
				FMineUpgradeDefinition Def;
				const bool bDef = Tables && Tables->GetMineUpgradeDefinition(EMineUpgradeType::OfflineCatchupBoost, Def) && Def.MaxLevel > 0;
				C.True(TEXT("오프라인 효율 DT 상한이 있다(최대 줄 픽스처 전제)"), bDef);
				bool bFound = false;
				for (const FRowResult& R : Rows)
				{
					UUpgradeSlot* UpSlot = Cast<UUpgradeSlot>(R.Row);
					UTextBlock* Title = Named<UTextBlock>(UpSlot, TEXT("DescriptionText"));
					if (bDef && Title && Title->GetText().EqualTo(Def.DisplayName))
					{
						bFound = true;
						C.True(TEXT("오프라인 효율 줄 = 레벨 상한 최대(칩 없음·다음 값 없음)"),
							!ChipShown(UpSlot->GetUpgradeButton()) && !IsShown(UpSlot->GetWidgetFromName(TEXT("NextValueText"))));
					}
				}
				C.True(TEXT("오프라인 효율 줄을 찾았다"), bFound);
			};
			Scenes.Add(S);
		}

		auto PortBase = [](FDrawerFixtures& W, int32 Orders, int32 Goods)
		{
			TArray<FTradeOrder> List;
			if (Orders >= 1) { List.Add(W.Order(9001, W.PortProducts[0], 80, ETradeOrderTier::Normal, 1.5f)); }
			if (Orders >= 2) { List.Add(W.Order(9002, W.PortProducts[1], 40, ETradeOrderTier::Urgent, 2.4f)); }
			W.SetOrders(List);
			TArray<TPair<FIntPoint, int64>> Stock;
			for (int32 I = 0; I < Goods; ++I)
			{
				Stock.Emplace(FIntPoint(static_cast<int32>(W.PortProducts[I].Company), W.PortProducts[I].Index), I == 0 ? 120 : 15 + I * 7);
			}
			W.SetWarehouse(Stock);
			W.SetMoney(1000000000);
		};
		for (const TTuple<const TCHAR*, int32, int32> Def : { MakeTuple(TEXT("port"), 2, 4), MakeTuple(TEXT("port_nogoods"), 2, 0), MakeTuple(TEXT("port_noorders"), 0, 4) })
		{
			FSceneSpec S;
			S.Label = Def.Get<0>();
			S.Facility = EDioramaModule::Port;
			const int32 Orders = Def.Get<1>();
			const int32 Goods = Def.Get<2>();
			S.Seed = [PortBase, Orders, Goods](FDrawerFixtures& W, FFixtureBackup&) { PortBase(W, Orders, Goods); };
			S.Extra = [Orders, Goods](FChecker& C, UCountryDetailWidget& Detail, const FImage& Frame, const FRows& Rows)
			{
				C.Near(TEXT("주문 줄 수"), Rows.Num(), Orders, 0.0);
				UDrawerHeroRowWidget* Hero = Named<UDrawerHeroRowWidget>(&Detail, TEXT("PortHero"));
				UWidget* Sell = Hero ? Hero->GetWidgetFromName(TEXT("ActionButton")) : nullptr;
				const FLinearColor SellFace = ButtonFace(Frame, BoxOf(Sell));
				if (Goods > 0)
				{
					C.True(FString::Printf(TEXT("팔 물건이 있으면 「모두 판매」 초록 %s"), *ColorStr(SellFace)), IsGreen(SellFace));
					UObject* Money = ResourceIcon(Detail, EResourceType::Money);
					C.True(FString::Printf(TEXT("「모두 판매」 돈 칩 「%s」"), *ChipText(Sell)),
						ChipShown(Sell) && !ChipText(Sell).IsEmpty() && Money && ChipIcon(Sell) == Money);
					CheckChipCount(C, Frame, Sell, TEXT("「모두 판매」"), true);
				}
				else
				{
					C.True(FString::Printf(TEXT("팔 물건이 없으면 「모두 판매」 회색 %s"), *ColorStr(SellFace)), IsGray(SellFace) && !ChipShown(Sell));
				}
				for (const FRowResult& R : Rows)
				{
					UTextBlock* Name = Named<UTextBlock>(R.Row, TEXT("NameText"));
					UTextBlock* Detail2 = Named<UTextBlock>(R.Row, TEXT("DetailText"));
					const FString NameStr = Name ? Name->GetText().ToString() : FString();
					const FString DetailStr = Detail2 ? Detail2->GetText().ToString() : FString();
					C.True(FString::Printf(TEXT("주문 이름 「%s」 = 「<등급> 주문 · <제품명>」"), *NameStr), NameStr.Contains(TEXT(" 주문 · ")));
					C.True(FString::Printf(TEXT("주문 설명 「%s」 = 「<N>개 납품 · 보상 ×<배율>」"), *DetailStr),
						DetailStr.Contains(TEXT("개 납품 · 보상 ×")));
				}
				C.True(TEXT("「주문」 소제목 = 주문이 있을 때만"), IsShown(Detail.GetWidgetFromName(TEXT("PortOrderHeader"))) == (Orders > 0));
				C.True(TEXT("빈 창고 안내 = 완제품이 없을 때만"), IsShown(Detail.GetWidgetFromName(TEXT("PortEmptyText"))) == (Goods == 0));
				UUniformGridPanel* Grid = Named<UUniformGridPanel>(&Detail, TEXT("PortGoodsList"));
				int32 Tiles = 0;
				for (UWidget* Child : Grid ? Grid->GetAllChildren() : TArray<UWidget*>()) { Tiles += Cast<UDrawerGoodsTileWidget>(Child) && IsShown(Child) ? 1 : 0; }
				C.Near(TEXT("완제품 칸 수"), Tiles, Goods, 0.0);
			};
			Scenes.Add(S);
		}
		return Scenes;
	}
}

// ClientContext ― 에디터(PIE 없는) 시험 목록에는 안 뜨고 격리 -game 러너에서만 돈다(플레이 월드가 필요하다)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerLayoutGeometryTest, "CGR.Overseas.DrawerLive.LayoutGeometry",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerLayoutGeometryTest::RunTest(const FString& Parameters)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	if (!FApp::CanEverRender() || !GI)
	{
		AddError(TEXT("렌더 가능한 플레이 월드(-game)가 필요합니다 ― 값이 전부 0 이면 겹침 단언이 조용히 통과합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	UWorldMapPanelWidget* Panel = CreateWidget<UWorldMapPanelWidget>(GI, W.Tables->GetWidgetClass(EWidgetType::WorldMapPanel));
	if (!TestNotNull(TEXT("월드맵 패널"), Panel) || !DisableAutoActivate(Panel)) { return false; }
	AddInfo(FString::Printf(TEXT("픽스처 나라: 공장 %d · 광산 %d(자원 %d종) · 무역항 %d · 최장 제품명 「%s」"),
		static_cast<int32>(W.FactoryCountry), static_cast<int32>(W.MineCountry), W.MineResources.Num(),
		static_cast<int32>(W.PortCountry), *W.Longest.Name.ToString()));
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FLayoutGeometryCommand>(this, Panel, W, BuildScenes()));
	return true;
}

// ═════════════════════════════════════════════════════════════════════════════
// CGR.Overseas.DrawerLive.LiveFlows ― 실제 뷰포트에 올린 월드맵에서 Slate 입력으로 흐름을 탄다.
// 누름 입력 = 터치 손가락 1번(실제 마우스 커서 포인터와 상태를 안 나눈다), 누르기 전 캡처·눌린 버튼·히트 사슬을 단언.
// 대기 = 조건 폴링(시간 상한만 둔다). 빨간 점(D4)·페이지 유지는 입력과 무관하게 SimulateClick 으로 페이지를 고른다.
// ═════════════════════════════════════════════════════════════════════════════
namespace CGRDrawerLive
{
	static TSet<FKey> GNoButtons;
	static constexpr uint32 TapFinger = 1;

	static FWidgetPath HitPathAt(const FVector2D& At)
	{
		FSlateApplication& App = FSlateApplication::Get();
		TArray<TSharedRef<SWindow>> Windows;
		App.GetAllVisibleWindowsOrdered(Windows);
		return App.LocateWindowUnderMouse(At, Windows, false);
	}

	static bool PathContains(const FWidgetPath& Path, const UWidget* Target)
	{
		const TSharedPtr<SWidget> TargetSlate = Target ? Target->GetCachedWidget() : nullptr;
		if (!TargetSlate.IsValid()) { return false; }
		for (int32 I = 0; I < Path.Widgets.Num(); ++I)
		{
			if (Path.Widgets[I].Widget == TargetSlate.ToSharedRef()) { return true; }
		}
		return false;
	}

	static bool PathHasButton(const FWidgetPath& Path)
	{
		for (int32 I = 0; I < Path.Widgets.Num(); ++I)
		{
			if (Path.Widgets[I].Widget->GetTypeAsString().Contains(TEXT("Button"))) { return true; }
		}
		return false;
	}

	static FString HitReport(const FVector2D& At, const UWidget* Target)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const FWidgetPath Path = HitPathAt(At);
		FString Tail;
		for (int32 I = FMath::Max(0, Path.Widgets.Num() - 4); I < Path.Widgets.Num(); ++I)
		{
			Tail += Path.Widgets[I].Widget->GetTypeAsString() + TEXT(">");
		}
		const FVector2D RealCursor = App.GetCursorPos();
		return FString::Printf(TEXT("지점(%.0f,%.0f) 대상%s 사슬끝[%s] 앱활성=%d 실제커서(%.0f,%.0f) 캡처=%d 눌린마우스=%d"),
			At.X, At.Y, PathContains(Path, Target) ? TEXT("맞음") : TEXT("빗나감"), *Tail, App.IsActive() ? 1 : 0,
			RealCursor.X, RealCursor.Y, App.HasAnyMouseCaptor() ? 1 : 0, App.GetPressedMouseButtons().Num());
	}

	// 누르기 전 단언 ― 캡처 없음 · 눌린 마우스 버튼 없음 · 대상이 히트 사슬 안
	static bool ReadyToPress(const FVector2D& At, const UWidget* Target)
	{
		FSlateApplication& App = FSlateApplication::Get();
		return !App.HasAnyMouseCaptor() && App.GetPressedMouseButtons().Num() == 0 && PathContains(HitPathAt(At), Target);
	}

	static void TouchTap(const FVector2D& At)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
		App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, TapFinger, At, At, 1.f, true));
		App.ProcessTouchEndedEvent(FPointerEvent(User, TapFinger, At, At, 1.f, false));
	}

	static void SlateWheel(const FVector2D& At, float Delta)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
		const uint32 Pointer = FSlateApplicationBase::CursorPointerIndex;
		App.ProcessMouseMoveEvent(FPointerEvent(User, Pointer, At, At + FVector2D(1, 1), GNoButtons, EKeys::Invalid, 0.f, FModifierKeysState()));
		App.ProcessMouseWheelOrGestureEvent(FPointerEvent(User, Pointer, At, At, GNoButtons, EKeys::Invalid, Delta, FModifierKeysState()), nullptr);
	}

	static void TouchDrag(const FVector2D& From, const FVector2D& To, int32 Steps)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
		App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, TapFinger, From, From, 1.f, true));
		FVector2D Last = From;
		for (int32 I = 1; I <= Steps; ++I)
		{
			const FVector2D Next = FMath::Lerp(From, To, static_cast<double>(I) / Steps);
			App.ProcessTouchMovedEvent(FPointerEvent(User, TapFinger, Next, Last, 1.f, true));
			Last = Next;
		}
		App.ProcessTouchEndedEvent(FPointerEvent(User, TapFinger, To, Last, 1.f, false));
	}

	// 실제 뷰포트 기하: 절대 좌표 = 데스크톱 좌표
	static FVector2D AbsCenter(const UWidget* Widget)
	{
		const FGeometry& Geo = Widget->GetCachedGeometry();
		return Geo.LocalToAbsolute(Geo.GetLocalSize() * 0.5);
	}

	static double LocalWidth(const UWidget* Widget)
	{
		return Widget ? Widget->GetCachedGeometry().GetLocalSize().X : 0.0;
	}

	static bool HasGeometry(const UWidget* Widget)
	{
		return Widget && IsShown(Widget) && Widget->GetCachedGeometry().GetLocalSize().X > 0.5;
	}

	/** 단계 = 조건(매 프레임 폴링, 상한 초) → 동작. 조건이 상한 안에 안 서면 그 이름으로 실패를 남기고, bContinueOnTimeout 이면 동작을 그대로 탄다. */
	struct FFlowStep
	{
		FString Name;
		TFunction<bool()> Ready;
		TFunction<void()> Act;
		double Timeout = 3.0;
		bool bContinueOnTimeout = false;
	};

	class FLiveFlowsCommand : public IAutomationLatentCommand
	{
	public:
		FLiveFlowsCommand(FAutomationTestBase* InTest, UWorld* InPlayWorld, const FDrawerFixtures& InWorld, UUIBase* InUIBase, UBuildOpenWidget* InEntry,
			bool bInstantOnly = false, bool bClaimOnly = false)
			: Test(InTest), PlayWorld(InPlayWorld), W(InWorld), UIBase(InUIBase), Entry(InEntry)
		{
			Backup.Capture(W.GI);
			bReducedBefore = FMotionGate::IsReduced();
			if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
			{
				OriginalViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
				if (TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow())
				{
					OriginalWindowLimits = GameWindow->GetSizeLimits();
				}
			}
			FMotionGate::SetReduced(true);
			// 해금 게이트 = EntryRoundTrip 과 같은 픽스처(매니저가 없으면 열어 둔다). 끝나면 되돌린다
			CachedSaveProp = FindFProperty<FObjectProperty>(UBuildOpenWidget::StaticClass(), TEXT("CachedSaveMgr"));
			if (CachedSaveProp)
			{
				OriginalCachedSave = CachedSaveProp->GetObjectPropertyValue_InContainer(Entry);
				CachedSaveProp->SetObjectPropertyValue_InContainer(Entry, nullptr);
			}
			if (bClaimOnly) { BuildClaimSteps(); }
			else if (bInstantOnly) { BuildInstantSteps(); }
			else { BuildSteps(); }
			StepStartedAt = FPlatformTime::Seconds();
		}

		virtual ~FLiveFlowsCommand() override
		{
			if (UWorldMapPanelWidget* P = Panel.Get())
			{
				if (P->IsActivated()) { P->DeactivateWidget(); }
			}
			Backup.Restore(W.GI);
			FMotionGate::SetReduced(bReducedBefore);
			if (CachedSaveProp) { CachedSaveProp->SetObjectPropertyValue_InContainer(Entry, OriginalCachedSave); }
			if (bResizedViewport && GEngine && OriginalViewportSize.X > 0)
			{
				GEngine->Exec(PlayWorld, *FString::Printf(TEXT("r.SetRes %dx%dw"), OriginalViewportSize.X, OriginalViewportSize.Y));
				if (OriginalWindowLimits.IsSet())
				{
					if (TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow())
					{
						GameWindow->SetSizeLimits(OriginalWindowLimits.GetValue());
					}
				}
			}
		}

		virtual bool Update() override
		{
			if (StepIndex >= Steps.Num()) { return true; }
			FFlowStep& Step = Steps[StepIndex];
			++FramesInStep;
			const double Waited = FPlatformTime::Seconds() - StepStartedAt;
			// 같은 프레임에서 두 단계를 넘지 않는다 ― 앞 동작의 레이아웃·라우터 갱신이 한 프레임은 돌아야 한다
			const bool bReady = FramesInStep >= 2 && (!Step.Ready || Step.Ready());
			if (!bReady && Waited < Step.Timeout) { return false; }
			if (!bReady)
			{
				Test->AddError(FString::Printf(TEXT("[흐름 %d] 「%s」 조건이 %.1f초 안에 서지 않았습니다"), StepIndex, *Step.Name, Step.Timeout));
				if (!Step.bContinueOnTimeout) { return true; }
			}
			if (Step.Act) { Step.Act(); }
			++StepIndex;
			FramesInStep = 0;
			StepStartedAt = FPlatformTime::Seconds();
			return StepIndex >= Steps.Num();
		}

	private:
		UCountryDetailWidget* Detail() const { return ActiveDetail(Panel.Get()); }
		UDrawerPageToggleWidget* Toggle() const { return Named<UDrawerPageToggleWidget>(Detail(), TEXT("PageToggle")); }
		UButtonWidget* Segment(bool bUpgrade) const
		{
			return Named<UButtonWidget>(Toggle(), bUpgrade ? TEXT("UpgradeSegment") : TEXT("ProductionSegment"));
		}
		bool OnPage(bool bUpgrade) const
		{
			UDrawerPageToggleWidget* T = Toggle();
			return T && T->GetPage() == (bUpgrade ? CountryDrawer::EDrawerPage::Upgrade : CountryDrawer::EDrawerPage::Production);
		}
		bool DotShown() const { return IsShown(Toggle() ? Toggle()->GetWidgetFromName(TEXT("ProductionDot")) : nullptr); }
		bool DrawerOpenOn(ECountryType Country) const
		{
			UCountryDetailWidget* D = Detail();
			return D && D->IsActivated() && D->GetCurrentCountry() == Country && HasGeometry(Toggle());
		}
		bool DrawerClosed() const
		{
			UCountryDetailWidget* D = Detail();
			return !(D && D->IsActivated());
		}
		void PressCheck(const TCHAR* What, const UWidget* Target, const FVector2D& At)
		{
			const bool bOk = Target && ReadyToPress(At, Target);
			Test->AddInfo(FString::Printf(TEXT("[누름] %s %s"), What, *HitReport(At, Target)));
			Test->TestTrue(FString::Printf(TEXT("%s 누르기 전: 캡처 없음·눌린 마우스 없음·대상이 히트 사슬 안"), What), bOk);
		}
		void Esc()
		{
			FTSTicker::GetCoreTicker().Tick(0.016f);
			UCommonUIActionRouterBase* Router = UCommonUIActionRouterBase::Get(*Panel);
			LastEsc = Router ? Router->ProcessInput(EKeys::Escape, IE_Pressed) : ERouteUIInputResult::Unhandled;
			if (Router) { Router->ProcessInput(EKeys::Escape, IE_Released); }
		}
		void SeedFactoryLines(int32 Slots, const TArray<FWorldFactoryLineState>& Lines)
		{
			const int32 Level = W.FactoryLevelForSlots(W.FactoryCountry, Slots, Backup.Factory);
			TMap<EWorldFactoryUpgradeType, int32> Levels;
			Levels.Add(EWorldFactoryUpgradeType::LineExpansion, Level);
			W.SeedFactory(W.FactoryCountry, Lines, Levels, Backup.Factory);
		}
		void Add(const TCHAR* Name, TFunction<bool()> Ready, TFunction<void()> Act, double Timeout = 3.0, bool bContinue = false)
		{
			FFlowStep Step;
			Step.Name = Name;
			Step.Ready = MoveTemp(Ready);
			Step.Act = MoveTemp(Act);
			Step.Timeout = Timeout;
			Step.bContinueOnTimeout = bContinue;
			Steps.Add(MoveTemp(Step));
		}

		void BuildSteps()
		{
			Add(TEXT("시작 전 열린 프롬프트 정리"), [this]()
			{
				// 기동 직후 안내 창(출석·공지)이 진입 가드를 막는다 ― 격리 세션이니 닫는다
				if (UIBase->GetPromptStackCount() > 0 && (FramesInStep % 20) == 2)
				{
					if (UCommonActivatableWidget* Top = UIBase->GetActivePromptWidget())
					{
						Test->AddInfo(FString::Printf(TEXT("시작 전 열린 프롬프트 닫기: %s"), *Top->GetClass()->GetName()));
						Top->DeactivateWidget();
					}
				}
				return UIBase->GetPromptStackCount() == 0;
			}, [this]()
			{
				AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController());
				if (PC && PC->GetCurrentInputMode() == EInputMode::UI) { PC->GoToNormalMode(); }
				Test->TestTrue(TEXT("도크 월드맵 버튼 핸들러"), CallNoArg(Entry, TEXT("OnWorldMapButtonClicked")));
			}, 10.0);

			Add(TEXT("월드맵이 프롬프트 스택에 올라와 활성"), [this]()
			{
				UWorldMapPanelWidget* P = Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget());
				return P && P->IsActivated();
			}, [this]()
			{
				Panel.Reset(Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget()));
				if (UCommonActivatableWidgetStack* Drawers = Cast<UCommonActivatableWidgetStack>(Panel->GetWidgetFromName(TEXT("DrawerStack"))))
				{
					Drawers->SetTransitionDuration(0.0f);
				}
				// 1번 라인은 시드 후 6초 뒤 저절로 끝난다 ― 강화를 보는 동안 끝나야 한다
				SeedFactoryLines(3, { W.MakeLine(1, W.Products[0], 12, 2.f, 0.0), W.Producing(2, W.Products[1]) });
				Test->TestTrue(TEXT("공장 나라 핀 클릭"), ClickPin(Panel.Get(), W.FactoryCountry));
			}, 5.0);

			// ── 입력 경로: 터치 탭으로 「강화」 ──
			// 누를 수 있을 때까지(대상이 히트 사슬 맨 위 ― 스택 전환 중 입력 차단 막이 걷힐 때까지) 기다린 뒤 누른다
			Add(TEXT("공장 서랍이 열리고 「강화」 칸이 눌릴 수 있음"), [this]()
			{
				return DrawerOpenOn(W.FactoryCountry) && HasGeometry(Segment(true)) && ReadyToPress(AbsCenter(Segment(true)), Segment(true));
			}, [this]()
			{
				const FVector2D At = AbsCenter(Segment(true));
				PressCheck(TEXT("「강화」 칸"), Segment(true), At);
				TouchTap(At);
			});
			Add(TEXT("터치 탭으로 강화 페이지"), [this]() { return OnPage(true); }, [this]()
			{
				Test->TestTrue(TEXT("터치 탭으로 강화 페이지가 열린다(토글 히트테스트 포함)"), OnPage(true));
				// 빨간 점 검사는 입력과 무관해야 한다 ― 탭이 실패했으면 그룹 경로로 강화를 고른다
				if (!OnPage(true) && Segment(true)) { Segment(true)->SimulateClick(); }
			}, 2.0, true);
			Steps[Steps.Num() - 2].bContinueOnTimeout = true;

			// ── D4: 강화 보는 중 자연 완료 → 빨간 점 ──
			Add(TEXT("강화 페이지(완료 전)"), [this]() { return OnPage(true); }, [this]()
			{
				Test->TestTrue(TEXT("완료 전: 강화 페이지 + 아직 받을 것이 없어 빨간 점 없음"), OnPage(true) && !DotShown());
				FWorldFactoryLineState State;
				Test->TestTrue(TEXT("완료 전 전제: 1번 라인이 아직 진행 중"), W.FactoryMgr->GetLineState(W.FactoryCountry, 1, State) && !State.bCompleted);
			});
			Add(TEXT("1번 라인이 매니저에서 끝남"), [this]()
			{
				FWorldFactoryLineState State;
				return W.FactoryMgr->GetLineState(W.FactoryCountry, 1, State) && State.bCompleted;
			}, nullptr, 15.0);
			Add(TEXT("빨간 점이 뜸"), [this]() { return DotShown(); }, [this]()
			{
				Test->TestTrue(TEXT("★강화를 보는 중 라인이 저절로 끝나면 「생산」 칸에 빨간 점이 뜬다"), DotShown() && OnPage(true));
				Test->TestTrue(TEXT("다른 나라 핀 클릭"), W.OtherFactoryCountry != ECountryType::None && ClickPin(Panel.Get(), W.OtherFactoryCountry));
			}, 1.5, true);   // 경계 타이머는 완료 순간 +0.05초 ― 10초 상한이 대신 통과시키지 못하게 짧게

			// ── 나라 전환·같은 나라 재클릭 ──
			Add(TEXT("다른 나라 서랍"), [this]() { return DrawerOpenOn(W.OtherFactoryCountry); }, [this]()
			{
				Test->TestTrue(TEXT("다른 나라를 누르면 생산 페이지로 돌아간다"), OnPage(false));
				Test->TestTrue(TEXT("공장 나라 다시 클릭"), ClickPin(Panel.Get(), W.FactoryCountry));
			});
			Add(TEXT("공장 나라로 돌아옴"), [this]() { return DrawerOpenOn(W.FactoryCountry); }, [this]()
			{
				if (Segment(true)) { Segment(true)->SimulateClick(); }
			});
			Add(TEXT("강화 페이지"), [this]() { return OnPage(true); }, [this]()
			{
				Test->TestTrue(TEXT("같은 나라 재클릭"), ClickPin(Panel.Get(), W.FactoryCountry));
			});
			Add(TEXT("재클릭 후 몇 프레임"), [this]() { return FramesInStep >= 6 && DrawerOpenOn(W.FactoryCountry); }, [this]()
			{
				Test->TestTrue(TEXT("같은 나라를 다시 누르면 보던 강화 페이지를 지킨다"), OnPage(true));
				Esc();
			});

			// ── 닫기 순서: ESC → X → 바깥 ──
			Add(TEXT("ESC 로 서랍 닫힘"), [this]() { return DrawerClosed(); }, [this]()
			{
				Test->TestTrue(FString::Printf(TEXT("ESC 가 라우터에서 처리된다(%d)"), static_cast<int32>(LastEsc)), LastEsc == ERouteUIInputResult::Handled);
				Test->TestTrue(TEXT("ESC 1번 = 서랍만 닫히고 월드맵은 남는다"), DrawerClosed() && Panel->IsActivated());
				ClickPin(Panel.Get(), W.FactoryCountry);
			}, 2.0, true);
			Add(TEXT("X 검증용 서랍(X 가 눌릴 수 있음)"), [this]()
			{
				UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(Detail(), TEXT("PanelHeader"));
				UCloseButtonWidget* Close = Header ? Header->GetCloseButton() : nullptr;
				return DrawerOpenOn(W.FactoryCountry) && HasGeometry(Close) && ReadyToPress(AbsCenter(Close), Close);
			}, [this]()
			{
				UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(Detail(), TEXT("PanelHeader"));
				UCloseButtonWidget* Close = Header ? Header->GetCloseButton() : nullptr;
				if (!Close) { Test->AddError(TEXT("헤더 X 없음")); return; }
				const FVector2D At = AbsCenter(Close);
				PressCheck(TEXT("헤더 X"), Close, At);
				TouchTap(At);
			});
			Add(TEXT("X 탭으로 서랍 닫힘"), [this]() { return DrawerClosed(); }, [this]()
			{
				Test->TestTrue(TEXT("X 터치 탭 = 서랍이 닫히고 월드맵은 남는다"), DrawerClosed() && Panel->IsActivated());
				ClickPin(Panel.Get(), W.FactoryCountry);
			}, 2.0, true);
			Steps[Steps.Num() - 2].bContinueOnTimeout = true;
			Add(TEXT("바깥 검증용 서랍"), [this]() { return DrawerOpenOn(W.FactoryCountry); }, [this]()
			{
				UWidget* Shell = Detail()->GetWidgetFromName(TEXT("ShellVBox"));
				const FGeometry& ShellGeo = Shell->GetCachedGeometry();
				const FVector2D ShellLeft = ShellGeo.LocalToAbsolute(FVector2D(0, ShellGeo.GetLocalSize().Y * 0.5));
				const FGeometry& PanelGeo = Panel->GetCachedGeometry();
				const FVector2D PanelLeft = PanelGeo.LocalToAbsolute(FVector2D::ZeroVector);
				const FVector2D PanelBottom = PanelGeo.LocalToAbsolute(PanelGeo.GetLocalSize());
				// 지도 쪽에서 버튼(핀·말풍선)이 히트 사슬에 없는 지점을 고른다 ― 핀을 누르면 나라가 바뀌어 「안 닫힘」이 공허해진다
				OutsidePoint = FVector2D::ZeroVector;
				for (int32 Gy = 1; Gy <= 7 && OutsidePoint.IsZero(); ++Gy)
				{
					for (int32 Gx = 1; Gx <= 7 && OutsidePoint.IsZero(); ++Gx)
					{
						const FVector2D Candidate(FMath::Lerp(PanelLeft.X, ShellLeft.X, Gx / 8.0), FMath::Lerp(PanelLeft.Y, PanelBottom.Y, Gy / 8.0));
						if (!PathHasButton(HitPathAt(Candidate))) { OutsidePoint = Candidate; }
					}
				}
				Test->TestFalse(TEXT("지도 쪽에 버튼이 없는 바깥 지점을 찾았다"), OutsidePoint.IsZero());
				Test->AddInfo(TEXT("[누름] 서랍 바깥(지도) ") + HitReport(OutsidePoint, nullptr));
				TouchTap(OutsidePoint);
			});
			Add(TEXT("바깥 탭 뒤 몇 프레임"), [this]() { return FramesInStep >= 6; }, [this]()
			{
				// 판정(컨트롤러): 바깥 = 지도라 서랍을 닫지 않는다
				Test->TestTrue(TEXT("서랍 바깥(지도, 버튼 없는 곳) 탭은 서랍을 닫지 않는다"), !DrawerClosed());
				Test->TestTrue(TEXT("바깥 탭 뒤에도 서랍 나라가 그대로다"), Detail() && Detail()->GetCurrentCountry() == W.FactoryCountry);
				Test->TestTrue(TEXT("바깥 탭 뒤에도 월드맵은 남는다"), Panel->IsActivated());
				SeedFactoryLines(5, { W.Producing(1, W.Products[0]), W.Completed(2, W.Products[1]), W.Producing(3, W.Products[2]),
					W.Completed(4, W.Products[3]), W.Producing(5, W.Products[4]) });
				if (UCountryDetailWidget* D = Detail()) { D->SetCurrentCountry(W.FactoryCountry); }
				if (Segment(false)) { Segment(false)->SimulateClick(); }
			});

			// ── 스크롤: 막대 이벤트·휠·끌기·막대 사라짐 ──
			Add(TEXT("라인 5개 = 스크롤 + 막대 여백"), [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				const UVerticalBoxSlot* ScrollSlot = Scroll ? Cast<UVerticalBoxSlot>(Scroll->Slot) : nullptr;
				return OnPage(false) && Scroll && Scroll->GetScrollOffsetOfEnd() > 0.5f && ScrollSlot && ScrollSlot->GetPadding().Right < -0.5f;
			}, [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				UPanelWidget* List = Named<UPanelWidget>(Detail(), TEXT("FactoryLineList"));
				const UVerticalBoxSlot* ScrollSlot = Scroll ? Cast<UVerticalBoxSlot>(Scroll->Slot) : nullptr;
				Test->TestTrue(FString::Printf(TEXT("라인 5개 = 스크롤 생김(넘침 %.0f) + 막대 이벤트로 스크롤 상자가 판 여백으로(오른쪽 %.1f)"),
					Scroll ? Scroll->GetScrollOffsetOfEnd() : -1.f, ScrollSlot ? ScrollSlot->GetPadding().Right : 0.f),
					Scroll && Scroll->GetScrollOffsetOfEnd() > 0.5f && ScrollSlot && ScrollSlot->GetPadding().Right < -0.5f);
				Test->TestEqual(TEXT("막대가 보여도 줄 폭 1064"), LocalWidth(List && List->GetChildrenCount() > 0 ? List->GetChildAt(0) : nullptr), 1064.0, 1.0);
				UUserWidget* Row = List && List->GetChildrenCount() > 1 ? Cast<UUserWidget>(List->GetChildAt(1)) : nullptr;
				UWidget* Body = Row ? Row->GetWidgetFromName(TEXT("BarSize")) : nullptr;
				if (!Body || !Scroll) { Test->AddError(TEXT("줄 몸통(막대) 위젯 없음")); return; }
				Scroll->ScrollToStart();
				BodyPoint = AbsCenter(Body);
				PressCheck(TEXT("줄 몸통(휠)"), Scroll, BodyPoint);
				SlateWheel(BodyPoint, -1.f);
			}, 3.0, true);
			Add(TEXT("휠로 내려감"), [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				return Scroll && Scroll->GetScrollOffset() > 1.f;
			}, [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				Test->TestTrue(FString::Printf(TEXT("줄 몸통 위 휠 = 목록이 내려간다(오프셋 %.0f)"), Scroll ? Scroll->GetScrollOffset() : 0.f),
					Scroll && Scroll->GetScrollOffset() > 1.f);
				if (Scroll) { Scroll->ScrollToStart(); }
			}, 2.0, true);
			Add(TEXT("목록 처음으로"), [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				return Scroll && Scroll->GetScrollOffset() < 0.5f;
			}, [this]()
			{
				PressCheck(TEXT("줄 몸통(끌기)"), Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll")), BodyPoint);
				TouchDrag(BodyPoint, BodyPoint - FVector2D(0, 220), 12);
			});
			Add(TEXT("끌기로 내려감"), [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				return Scroll && Scroll->GetScrollOffset() > 1.f;
			}, [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				Test->TestTrue(FString::Printf(TEXT("줄 몸통을 끌면 목록이 내려간다(오프셋 %.0f)"), Scroll ? Scroll->GetScrollOffset() : 0.f),
					Scroll && Scroll->GetScrollOffset() > 1.f);
				SeedFactoryLines(3, { W.Producing(1, W.Products[0]) });
				if (UCountryDetailWidget* D = Detail()) { D->SetCurrentCountry(W.FactoryCountry); }
			}, 2.0, true);
			Add(TEXT("라인이 줄면 막대·여백 사라짐"), [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				const UVerticalBoxSlot* ScrollSlot = Scroll ? Cast<UVerticalBoxSlot>(Scroll->Slot) : nullptr;
				return Scroll && Scroll->GetScrollOffsetOfEnd() <= 0.5f && ScrollSlot && FMath::IsNearlyZero(ScrollSlot->GetPadding().Right);
			}, [this]()
			{
				UScrollBox* Scroll = Named<UScrollBox>(Detail(), TEXT("FactoryLineScroll"));
				const UVerticalBoxSlot* ScrollSlot = Scroll ? Cast<UVerticalBoxSlot>(Scroll->Slot) : nullptr;
				UPanelWidget* List = Named<UPanelWidget>(Detail(), TEXT("FactoryLineList"));
				Test->TestTrue(TEXT("라인이 줄면 스크롤이 사라지고 여백이 0 으로 돌아온다"),
					Scroll && Scroll->GetScrollOffsetOfEnd() <= 0.5f && ScrollSlot && FMath::IsNearlyZero(ScrollSlot->GetPadding().Right));
				Test->TestEqual(TEXT("막대가 없어도 줄 폭 1064"), LocalWidth(List && List->GetChildrenCount() > 0 ? List->GetChildAt(0) : nullptr), 1064.0, 1.0);
				// Task 8a: 빈 줄 「생산 시작」 = 실제 서랍 경로(HandleEmptyLineStart → AddToViewport)로 생산 설정 창
				UButtonWidget* Start = EmptyRowStart();
				Test->TestTrue(TEXT("빈 줄 「생산 시작」 버튼이 있다"), Start != nullptr);
				if (Start) { Start->SimulateClick(); }
			}, 3.0, true);
			Add(TEXT("빈 줄 → 생산 설정 창이 뜸"), [this]() { return Detail() && Detail()->IsProductionStartPopupOpen(); }, [this]()
			{
				Test->TestTrue(TEXT("서랍 빈 줄 「생산 시작」 → 생산 설정 창이 뷰포트에 뜬다"), Detail() && Detail()->IsProductionStartPopupOpen());
				Esc();
			}, 3.0, true);
			Add(TEXT("ESC → 생산 설정 창만 닫힘"), [this]() { return Detail() && !Detail()->IsProductionStartPopupOpen(); }, [this]()
			{
				Test->TestTrue(FString::Printf(TEXT("ESC 가 라우터에서 처리된다(%d)"), static_cast<int32>(LastEsc)), LastEsc == ERouteUIInputResult::Handled);
				Test->TestTrue(TEXT("ESC 1번 = 생산 설정 창만 닫히고 서랍은 남는다"), !DrawerClosed() && Detail() && !Detail()->IsProductionStartPopupOpen());
				TMap<EMineUpgradeType, int32> EmptyMineLevels;
				EmptyMineLevels.Add(EMineUpgradeType::LineExpansion, 1);
				W.SeedMine(W.MineCountry, {}, EmptyMineLevels, Backup.Mine);
				Test->TestTrue(TEXT("광산 나라 핀 클릭"), ClickPin(Panel.Get(), W.MineCountry));
			}, 3.0, true);

			// ── 광산 창고 가득 경계 ──
			Add(TEXT("광산 서랍 빈 줄"), [this]() { return DrawerOpenOn(W.MineCountry) && HasGeometry(EmptyMineRowStart()); }, [this]()
			{
				UButtonWidget* Start = EmptyMineRowStart();
				if (Test->TestTrue(TEXT("실제 광산 빈 줄 터치 영역"), Start && ReadyToPress(AbsCenter(Start), Start)))
					TouchTap(AbsCenter(Start));
			}, 5.0);
			Add(TEXT("빈 광산 줄 → 선택창"), [this]() { return MinePickerOpen(); }, [this]()
			{
				Test->TestTrue(TEXT("광산 빈 줄 경로로 선택창이 열린다"), MinePickerOpen());
			}, 3.0, true);
			Add(TEXT("광산 자원 카드 터치"), [this]() { return HasGeometry(MinePickerCardButton()); }, [this]()
			{
				UMinePickerWidget* Picker = MinePicker();
				UMineResourceCardWidget* Card = MinePickerCard();
				UButtonWidget* Button = MinePickerCardButton();
				if (!Picker || !Card || !Button) { Test->AddError(TEXT("광산 자원 카드 바인딩 누락")); return; }
				Test->TestNull(TEXT("실제 선택창에 저장 한도 입력 없음"), Named<UWidget>(Picker, TEXT("QuantityInput")));
				Test->TestNull(TEXT("실제 자원 카드에 한도 표시 없음"), Named<UWidget>(Card, TEXT("CapacityText")));
				MineChosenResource = Card->GetResource();
				MineMoneyBefore = W.Resources->GetResourceAmount(EResourceType::Money);
				if (Test->TestTrue(TEXT("광산 자원 카드 실제 히트 영역"), ReadyToPress(AbsCenter(Button), Button)))
					TouchTap(AbsCenter(Button));
				Test->TestEqual(TEXT("선택만 하면 라인이 생성되지 않음"), W.MineMgr->GetActiveLineCount(W.MineCountry), 0);
				Test->TestEqual(TEXT("선택만 하면 비용 차감 없음"), W.Resources->GetResourceAmount(EResourceType::Money), MineMoneyBefore);
				UWidget* Ring = Named<UWidget>(Card, TEXT("SelectRing"));
				Test->TestTrue(TEXT("실제 터치한 자원 선택 표시"), Ring && Ring->GetVisibility() != ESlateVisibility::Collapsed);
				UCostActionButtonWidget* Start = Named<UCostActionButtonWidget>(Picker, TEXT("StartButton"));
				Test->TestTrue(TEXT("실제 설치 버튼 고정 비용"), Start && Start->GetCurrentCost() == W.MineMgr->GetCreateLineCost(MineChosenResource));
				FScreenshotRequest::RequestScreenshot(LiveDir() / TEXT("mine_resource_only_picker.png"), true, false);
			}, 3.0, true);
			Add(TEXT("광산 라인 설치 터치"), [this]()
			{
				return !FScreenshotRequest::IsScreenshotRequested() && HasGeometry(Named<UWidget>(MinePicker(), TEXT("StartButton")));
			}, [this]()
			{
				UCostActionButtonWidget* Start = Named<UCostActionButtonWidget>(MinePicker(), TEXT("StartButton"));
				if (Test->TestTrue(TEXT("광산 설치 버튼 실제 히트 영역"), Start && ReadyToPress(AbsCenter(Start), Start)))
					TouchTap(AbsCenter(Start));
			}, 3.0, true);
			Add(TEXT("설치 성공으로 선택창 닫힘"), [this]() { return !MinePickerOpen(); }, [this]()
			{
				Test->TestTrue(TEXT("설치 후 같은 광산 서랍 유지"), DrawerOpenOn(W.MineCountry));
				Test->TestEqual(TEXT("터치 설치는 라인 하나만 생성"), W.MineMgr->GetActiveLineCount(W.MineCountry), 1);
				FMineLineState Installed;
				Test->TestTrue(TEXT("터치로 고른 자원 설치"), W.MineMgr->GetLineStateByIndex(W.MineCountry, 0, Installed) && Installed.Resource == MineChosenResource);
				Test->TestEqual(TEXT("터치 설치 비용 한 번만 차감"), W.Resources->GetResourceAmount(EResourceType::Money), MineMoneyBefore - W.MineMgr->GetCreateLineCost(MineChosenResource));
				Test->TestEqual(TEXT("설치한 라인은 현재 창고 강화 한도 사용"), W.MineMgr->GetEffectiveMaxStorage(W.MineCountry, MineChosenResource), W.MineMgr->GetMaxStorage(W.MineCountry));
			}, 3.0, true);
			Add(TEXT("두 번째 빈 광산 줄 재열기"), [this]() { return HasGeometry(EmptyMineRowStart()); }, [this]()
			{
				UButtonWidget* Start = EmptyMineRowStart();
				if (Test->TestTrue(TEXT("설치 뒤 다음 빈 줄 실제 터치 가능"), Start && ReadyToPress(AbsCenter(Start), Start)))
					TouchTap(AbsCenter(Start));
			}, 3.0, true);
			Add(TEXT("재연 선택창 ESC 닫기"), [this]() { return MinePickerOpen(); }, [this]()
			{
				Esc();
			}, 3.0, true);
			Add(TEXT("ESC → 선택창만 닫힘"), [this]() { return !MinePickerOpen(); }, [this]()
			{
				Test->TestTrue(FString::Printf(TEXT("광산 선택창 ESC 처리(%d)"), static_cast<int32>(LastEsc)), LastEsc == ERouteUIInputResult::Handled);
				Test->TestTrue(TEXT("광산 선택창만 닫히고 서랍 유지"), !DrawerClosed() && Detail());
				SeedMineEdge();
				if (UCountryDetailWidget* D = Detail()) D->SetCurrentCountry(W.MineCountry);
			}, 3.0, true);
			Add(TEXT("광산 서랍 생산 페이지"), [this]() { return DrawerOpenOn(W.MineCountry) && OnPage(false) && HasGeometry(MineRowButton(TEXT("InstantFinishButton"))); },
				[this]()
			{
				Test->TestFalse(TEXT("광산 줄에 받기 버튼이 보이지 않는다"), IsShown(MineRowButton(TEXT("RecieveButton"))));
				UCostActionButtonWidget* Rush = Cast<UCostActionButtonWidget>(MineRowButton(TEXT("InstantFinishButton")));
				Test->TestTrue(TEXT("채우는 중 ≫ 는 누를 수 있다"), Rush && Named<UWidget>(Rush, TEXT("Btn"))->GetIsEnabled());
				Segment(true)->SimulateClick();
			}, 5.0);
			Add(TEXT("광산 강화 페이지(가득 차기 전)"), [this]() { return OnPage(true); }, [this]()
			{
				FMineIntakeState State;
				Test->TestTrue(TEXT("광산 가득 차기 전: 빨간 점 없음"), !DotShown()
					&& W.MineMgr->GetIntakeState(W.MineCountry, W.MineResources[0], State) && !State.bFull);
			});
			Add(TEXT("광산 창고가 가득 참"), [this]()
			{
				FMineIntakeState State;
				return W.MineMgr->GetIntakeState(W.MineCountry, W.MineResources[0], State) && State.bFull;
			}, nullptr, 15.0);
			Add(TEXT("광산 가득 = 받을 것 없음"), [this]() { return OnPage(true); }, [this]()
			{
				Test->TestFalse(TEXT("★광산은 창고가 가득 차도 「생산」 칸에 빨간 점이 없다(받을 것이 없다)"), DotShown());
				Segment(false)->SimulateClick();
			}, 1.5, true);
			Add(TEXT("광산 가득 줄"), [this]() { return OnPage(false) && HasGeometry(MineRowButton(TEXT("InstantFinishButton"))); }, [this]()
			{
				UCostActionButtonWidget* Rush = Cast<UCostActionButtonWidget>(MineRowButton(TEXT("InstantFinishButton")));
				Test->TestTrue(TEXT("가득 줄의 ≫ 는 회색으로 남는다"), Rush && IsShown(Rush) && !Named<UWidget>(Rush, TEXT("Btn"))->GetIsEnabled());
				UTextBlock* Info = Named<UTextBlock>(MineRow(), TEXT("StatusText"));
				Test->TestEqual(TEXT("가득 줄 정보 글자"), Info ? Info->GetText().ToString() : FString(), FString(TEXT("창고 가득 · 채광 멈춤")));
				Esc();
			}, 3.0, true);

			// ── ESC 두 번 = 서랍 → 월드맵 ──
			Add(TEXT("ESC 1번째로 서랍만 닫힘"), [this]() { return DrawerClosed(); }, [this]()
			{
				Test->TestTrue(TEXT("ESC 첫 번째는 서랍만 닫는다"), DrawerClosed() && Panel->IsActivated());
				Esc();
			}, 2.0, true);
			Add(TEXT("ESC 2번째로 월드맵 닫힘"), [this]() { return !Panel->IsActivated(); }, [this]()
			{
				AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController());
				Test->TestFalse(TEXT("ESC 두 번째는 월드맵을 닫는다"), Panel->IsActivated());
				Test->TestTrue(TEXT("닫은 뒤 입력 모드 Normal"), PC && PC->GetCurrentInputMode() == EInputMode::Normal);
			}, 2.0, true);
		}

		UInstantFinishConfirmWidget* InstantWindow() const
		{
			TArray<UUserWidget*> Found;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UInstantFinishConfirmWidget::StaticClass(), false);
			for (UUserWidget* Candidate : Found)
			{
				UInstantFinishConfirmWidget* Window = Cast<UInstantFinishConfirmWidget>(Candidate);
				if (Window && Window->IsInViewport()) return Window;
			}
			return nullptr;
		}

		UCostActionButtonWidget* InstantLineButton(bool bMine) const
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail(), bMine ? TEXT("MineLineList") : TEXT("FactoryLineList"));
			for (UWidget* Child : List ? List->GetAllChildren() : TArray<UWidget*>())
			{
				if (bMine ? Cast<UMineLineWidget>(Child) != nullptr : Cast<UWorldFactoryLineWidget>(Child) != nullptr)
				{
					UCostActionButtonWidget* Button = Named<UCostActionButtonWidget>(Cast<UUserWidget>(Child), TEXT("InstantFinishButton"));
					if (Button && IsShown(Button) && Button->GetIsEnabled()) return Button;
				}
			}
			return nullptr;
		}

		bool ClickInstantLine(bool bMine) const
		{
			UCostActionButtonWidget* CostButton = InstantLineButton(bMine);
			UButtonWidget* Inner = Named<UButtonWidget>(CostButton, TEXT("Btn"));
			if (!Inner) return false;
			Inner->SimulateClick();
			return true;
		}

		void SeedTimedFactory(int32 DurationSeconds)
		{
			SeedFactoryLines(3, { W.MakeLine(1, W.Products[0], DurationSeconds * 3 / 4, 0.75f, 0.0) });
			if (UCountryDetailWidget* D = Detail()) D->SetCurrentCountry(W.FactoryCountry);
		}

		void SeedTimedMine(int32 DurationSeconds)
		{
			TMap<EMineUpgradeType, int32> Levels;
			Levels.Add(EMineUpgradeType::LineExpansion, 0);
			W.SeedMine(W.MineCountry, {}, Levels, Backup.Mine);
			FMineLineState Line = W.MineLine(W.MineCountry, W.MineResources[0], 0.0);
			const double RateMul = W.MineMgr->GetRateMultiplier(W.MineCountry);
			const double CountryCap = static_cast<double>(W.MineMgr->GetMaxStorage(W.MineCountry));
			const double TargetRate = CountryCap / static_cast<double>(DurationSeconds);
			Line.BaseRatePerSecond = RateMul > 0.0 ? static_cast<float>(TargetRate / RateMul) : static_cast<float>(TargetRate);
			Line.StartWallUtc = W.EconomyNow();
			W.SeedMine(W.MineCountry, { Line }, Levels, Backup.Mine);
			if (UCountryDetailWidget* D = Detail()) D->SetCurrentCountry(W.MineCountry);
		}

		UCostActionButtonWidget* ClaimButton(bool bMine, bool bAll) const
		{
			if (bAll)
			{
				UUserWidget* Hero = Named<UUserWidget>(Detail(), bMine ? TEXT("MineHero") : TEXT("FactoryHero"));
				return Named<UCostActionButtonWidget>(Hero, TEXT("ActionButton"));
			}
			UPanelWidget* List = Named<UPanelWidget>(Detail(), bMine ? TEXT("MineLineList") : TEXT("FactoryLineList"));
			for (UWidget* Child : List ? List->GetAllChildren() : TArray<UWidget*>())
			{
				UCostActionButtonWidget* Button = Named<UCostActionButtonWidget>(Cast<UUserWidget>(Child), TEXT("RecieveButton"));
				if (Button && IsShown(Button)) return Button;
			}
			return nullptr;
		}

		int64 ClaimInventory(bool bMine, int32 Index) const
		{
			return bMine ? W.Resources->GetResourceAmount(W.MineResources[Index])
				: W.Warehouse->GetProductAmount(FIntPoint(static_cast<int32>(W.Products[Index].Company), W.Products[Index].Index));
		}

		void BuildClaimSteps()
		{
			Add(TEXT("받기 검사 기동 안내 닫기"), [this]()
			{
				if (UIBase->GetPromptStackCount() > 0 && FramesInStep % 20 == 2)
				{
					if (UCommonActivatableWidget* Top = UIBase->GetActivePromptWidget()) Top->DeactivateWidget();
				}
				return UIBase->GetPromptStackCount() == 0;
			}, nullptr, 10.0);
			for (const int32 Width : CaptureWidths)
			{
				// 광산은 원자재 창고로 바로 들어와 받기 버튼이 없다 ― 받기 검사는 공장만 한다.
				for (const bool bMine : { false })
				{
					const FString Label = FString::Printf(TEXT("claim_%s_%d"), bMine ? TEXT("mine") : TEXT("factory"), Width);
					Add(*(Label + TEXT(" 뷰포트 진입")), [this]() { return UIBase->GetPromptStackCount() == 0; }, [this, Width]()
					{
						bResizedViewport = true;
						if (TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow())
						{
							FWindowSizeLimits Limits = GameWindow->GetSizeLimits();
							Limits.SetMaxWidth(4096.f).SetMaxHeight(2160.f);
							GameWindow->SetSizeLimits(Limits);
						}
						GEngine->Exec(PlayWorld, *FString::Printf(TEXT("r.SetRes %dx1440w"), Width));
						Test->TestTrue(TEXT("받기 검사 실제 월드맵 진입"), CallNoArg(Entry, TEXT("OnWorldMapButtonClicked")));
					});
					Add(*(Label + TEXT(" 국가 진입")), [this, Width]()
					{
						return GEngine->GameViewport->Viewport->GetSizeXY() == FIntPoint(Width, CaptureHeight)
							&& Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget());
					}, [this, bMine]()
					{
						Panel.Reset(Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget()));
						SeedFactoryLines(3, { W.Completed(1, W.Products[0]), W.Completed(2, W.Products[1]) });
						ClaimInventoryBefore0 = ClaimInventory(bMine, 0);
						ClaimInventoryBefore1 = ClaimInventory(bMine, 1);
						ClaimDiamondBefore = W.Resources->GetResourceAmount(EResourceType::Diamond);
						Test->TestTrue(TEXT("받기 검사 국가 핀"), ClickPin(Panel.Get(), bMine ? W.MineCountry : W.FactoryCountry));
					}, 10.0);
					Add(*(Label + TEXT(" 수량·기하")), [this, bMine]()
					{
						return DrawerOpenOn(bMine ? W.MineCountry : W.FactoryCountry) && HasGeometry(ClaimButton(bMine, false));
					}, [this, bMine, Label]()
					{
						FChecker Checker; Checker.Test = Test; Checker.Scene = Label;
						for (const bool bAll : { false, true })
						{
							UCostActionButtonWidget* Button = ClaimButton(bMine, bAll);
							CheckClaimQuantity(Checker, Button, bAll ? TEXT("모두 받기") : TEXT("받기"));
							Test->TestEqual(TEXT("받기 표시와 실제 준비 수량"), Button ? Button->GetCurrentCost() : -1, bAll ? int64(486) : int64(243));
						}
					}, 10.0);
					AddViewportShot(Label + TEXT("_before"), TEXT("WorldMapDrawerClaim/viewport"));
					Add(*(Label + TEXT(" 개별 받기 터치")), [this, bMine]()
					{
						UWidget* Face = Named<UWidget>(ClaimButton(bMine, false), TEXT("Btn"));
						return HasGeometry(Face) && ReadyToPress(AbsCenter(Face), Face);
					}, [this, bMine]()
					{
						UWidget* Face = Named<UWidget>(ClaimButton(bMine, false), TEXT("Btn"));
						PressCheck(TEXT("받기 금색 면"), Face, AbsCenter(Face));
						TouchTap(AbsCenter(Face));
					});
					Add(*(Label + TEXT(" 개별 수령 결과")), [this, bMine]()
					{
						return ClaimInventory(bMine, 0) == ClaimInventoryBefore0 + 243 && ClaimButton(bMine, true)
							&& ClaimButton(bMine, true)->GetCurrentCost() == 243;
					}, [this, bMine]()
					{
						Test->TestEqual(TEXT("개별 받기는 다른 줄을 수령하지 않는다"), ClaimInventory(bMine, 1), ClaimInventoryBefore1);
						Test->TestEqual(TEXT("수령 보석 비용0"), W.Resources->GetResourceAmount(EResourceType::Diamond), ClaimDiamondBefore);
					}, 15.0);
					Add(*(Label + TEXT(" 모두 받기 확장 터치")), [this, bMine]()
					{
						UButton* Hit = ClaimButton(bMine, true) ? ClaimButton(bMine, true)->GetButton() : nullptr;
						if (!HasGeometry(Hit)) return false;
						const FGeometry& Geo = Hit->GetCachedGeometry();
						return ReadyToPress(Geo.LocalToAbsolute(Geo.GetLocalSize() * FVector2D(0.1, 0.5)), Hit);
					}, [this, bMine]()
					{
						UButton* Hit = ClaimButton(bMine, true)->GetButton();
						const FGeometry& Geo = Hit->GetCachedGeometry();
						const FVector2D At = Geo.LocalToAbsolute(Geo.GetLocalSize() * FVector2D(0.1, 0.5));
						PressCheck(TEXT("모두 받기 넓은 터치 범위"), Hit, At);
						TouchTap(At);
					});
					Add(*(Label + TEXT(" 모두 수령 결과")), [this, bMine]()
					{
						return ClaimInventory(bMine, 1) == ClaimInventoryBefore1 + 243 && ClaimButton(bMine, true)
							&& ClaimButton(bMine, true)->GetCurrentCost() == 0;
					}, [this, bMine]()
					{
						UCostActionButtonWidget* Button = ClaimButton(bMine, true);
						Test->TestFalse(TEXT("수량0이면 수량 글자 숨김"), IsShown(Named<UWidget>(Button, TEXT("QuantityText"))));
						Test->TestFalse(TEXT("수량0이면 실제 행동 버튼 비활성"), Named<UWidget>(Button, TEXT("Btn"))->GetIsEnabled());
						Test->TestEqual(TEXT("개별 수령분은 중복 지급되지 않는다"), ClaimInventory(bMine, 0), ClaimInventoryBefore0 + 243);
						Test->TestEqual(TEXT("모두 받기도 보석 비용0"), W.Resources->GetResourceAmount(EResourceType::Diamond), ClaimDiamondBefore);
					}, 15.0);
					AddViewportShot(Label + TEXT("_after"), TEXT("WorldMapDrawerClaim/viewport"));
					Add(*(Label + TEXT(" 닫기")), nullptr, [this]() { Esc(); });
					Add(*(Label + TEXT(" 재열기")), [this]() { return DrawerClosed() && !Panel->IsDrawerOpen(); }, [this, bMine]()
					{
						ClickPin(Panel.Get(), bMine ? W.MineCountry : W.FactoryCountry);
					});
					Add(*(Label + TEXT(" 빈 상태 유지")), [this, bMine]()
					{
						return DrawerOpenOn(bMine ? W.MineCountry : W.FactoryCountry) && HasGeometry(ClaimButton(bMine, true));
					}, [this, bMine]()
					{
						Test->TestFalse(TEXT("재열기에도 이전 수량이 남지 않는다"), IsShown(Named<UWidget>(ClaimButton(bMine, true), TEXT("QuantityText"))));
						Esc();
					});
					Add(*(Label + TEXT(" 서랍 닫힘")), [this]() { return DrawerClosed() && !Panel->IsDrawerOpen(); }, [this]() { Esc(); });
					Add(*(Label + TEXT(" 지도 닫힘")), [this]() { return !Panel->IsActivated() && UIBase->GetPromptStackCount() == 0; }, nullptr);
				}
			}
		}

		void BuildInstantSteps()
		{
			Add(TEXT("기동 프롬프트 정리"), [this]()
			{
				if (UIBase->GetPromptStackCount() > 0 && (FramesInStep % 20) == 2)
				{
					if (UCommonActivatableWidget* Top = UIBase->GetActivePromptWidget()) Top->DeactivateWidget();
				}
				return UIBase->GetPromptStackCount() == 0;
			}, [this]() { Test->TestTrue(TEXT("월드맵 진입"), CallNoArg(Entry, TEXT("OnWorldMapButtonClicked"))); }, 10.0);
			Add(TEXT("월드맵 활성"), [this]() { return Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget()) != nullptr; }, [this]()
			{
				Panel.Reset(Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget()));
				if (UCommonActivatableWidgetStack* Drawers = Cast<UCommonActivatableWidgetStack>(Panel->GetWidgetFromName(TEXT("DrawerStack"))))
				{
					Drawers->SetTransitionDuration(0.0f);
				}
				SeedTimedFactory(68);
				W.SetMoney(10000000);
				WalletBeforeInstant = W.Resources->GetResourceAmount(EResourceType::Diamond);
				Test->TestTrue(TEXT("공장 나라 진입"), ClickPin(Panel.Get(), W.FactoryCountry));
			}, 5.0);
			Add(TEXT("공장 가속 버튼 확장 터치 영역"), [this]()
			{
				UCostActionButtonWidget* CostButton = InstantLineButton(false);
				UButton* Hit = CostButton ? CostButton->GetButton() : nullptr;
				if (!DrawerOpenOn(W.FactoryCountry) || !Hit) return false;
				const FGeometry& Geometry = Hit->GetCachedGeometry();
				const FVector2D At = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.5, 0.1));
				return ReadyToPress(At, Hit);
			}, [this]()
			{
				const UButton* Hit = InstantLineButton(false)->GetButton();
				const FGeometry& Geometry = Hit->GetCachedGeometry();
				TouchTap(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.5, 0.1)));
			});
			Add(TEXT("공장 확인 창 취소"), [this]() { return InstantWindow() != nullptr; }, [this]()
			{
				UInstantFinishConfirmWidget* Window = InstantWindow();
				Test->TestNotNull(TEXT("공장 전용 창"), Window);
				if (UCostActionButtonWidget* Confirm = Named<UCostActionButtonWidget>(Window, TEXT("ConfirmButton")))
				{
					PriceBeforeInstant = Confirm->GetCurrentCost();
				}
				if (UCommonTextBlock* Wallet = Named<UCommonTextBlock>(Window, TEXT("WalletText")))
				{
					Test->TestEqual(TEXT("보유 보석은 실제 지갑 값"), Wallet->GetText().ToString(),
						FText::Format(FText::FromString(TEXT("보유 보석 {0}")), FText::AsNumber(WalletBeforeInstant)).ToString());
				}
				if (UCommonTextBlock* Status = Named<UCommonTextBlock>(Window, TEXT("StatusText")))
				{
					StatusBeforeInstant = Status->GetText().ToString();
				}
				if (UCommonTextBlock* Bar = Named<UCommonTextBlock>(Window, TEXT("BarText")))
				{
					FactoryBarBefore = Bar->GetText().ToString();
				}
				if (UProgressBar* Bar = Named<UProgressBar>(Window, TEXT("ProgressBar")))
				{
					FactoryProgressBefore = Bar->GetPercent();
				}
			});
			Add(TEXT("열린 창 시간 표시 갱신"), [this]()
			{
				UCommonTextBlock* Status = Named<UCommonTextBlock>(InstantWindow(), TEXT("StatusText"));
				UCommonTextBlock* Bar = Named<UCommonTextBlock>(InstantWindow(), TEXT("BarText"));
				UProgressBar* Progress = Named<UProgressBar>(InstantWindow(), TEXT("ProgressBar"));
				UCostActionButtonWidget* Confirm = Named<UCostActionButtonWidget>(InstantWindow(), TEXT("ConfirmButton"));
				return Status && Bar && Progress && Status->GetText().ToString() != StatusBeforeInstant
					&& Confirm && Confirm->GetCurrentCost() < PriceBeforeInstant
					&& Bar->GetText().ToString() != FactoryBarBefore
					&& !FMath::IsNearlyEqual(Progress->GetPercent(), FactoryProgressBefore, 0.001f);
			}, [this]()
			{
				Test->TestTrue(TEXT("열린 공장 창의 남은 시간이 실제 시간에 따라 바뀐다"), InstantWindow() != nullptr);
				UInstantFinishConfirmWidget* Window = InstantWindow();
				if (Window)
				{
					Window->OnCancelled().AddLambda([this]() { ++CancelEmits; });
					UModalFrameWidget* Frame = Named<UModalFrameWidget>(Window, TEXT("ModalFrame"));
					if (UCloseButtonWidget* Cancel = Frame ? Frame->GetCloseButton() : nullptr)
					{
						Cancel->OnCloseClicked.Broadcast();
						Cancel->OnCloseClicked.Broadcast();
					}
				}
				Test->TestEqual(TEXT("취소 연타 결과 이벤트 1회"), CancelEmits, 1);
			}, 10.0, true);
			Add(TEXT("취소 무과금·고아 없음"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("취소 뒤 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				Test->TestTrue(TEXT("공장 재열기 내부 버튼 클릭"), ClickInstantLine(false));
			});
			Add(TEXT("공장 확인 창 ESC"), [this]() { return InstantWindow() != nullptr; }, [this]() { Esc(); });
			Add(TEXT("ESC는 창만 닫음"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestTrue(TEXT("ESC 처리·서랍 유지"), LastEsc == ERouteUIInputResult::Handled && DrawerOpenOn(W.FactoryCountry));
				Test->TestEqual(TEXT("ESC 뒤 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				SeedTimedFactory(8);
				Test->TestTrue(TEXT("공장 자연 완료 검사 내부 버튼 클릭"), ClickInstantLine(false));
			});
			Add(TEXT("공장 열린 채 실제 시간 완료"), [this]()
			{
				FWorldFactoryLineState State;
				return W.FactoryMgr->GetLineState(W.FactoryCountry, 1, State) && State.bCompleted;
			}, nullptr, 12.0);
			Add(TEXT("공장 완료 후 창 자동 닫힘"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("공장 자연 완료 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				Test->TestTrue(TEXT("광산 나라 진입"), ClickPin(Panel.Get(), W.MineCountry));
				SeedTimedMine(8);
			}, 2.0);
			Add(TEXT("광산 즉시 완료 버튼"), [this]() { return DrawerOpenOn(W.MineCountry) && InstantLineButton(true); }, [this]()
			{
				Test->TestTrue(TEXT("광산 줄 실제 내부 버튼 클릭"), ClickInstantLine(true));
			});
			Add(TEXT("광산 확인 창 표시"), [this]() { return InstantWindow() != nullptr; }, [this]()
			{
				if (UCommonTextBlock* Status = Named<UCommonTextBlock>(InstantWindow(), TEXT("StatusText")))
				{
					MineStatusBefore = Status->GetText().ToString();
				}
				if (UCommonTextBlock* Bar = Named<UCommonTextBlock>(InstantWindow(), TEXT("BarText")))
				{
					MineBarBefore = Bar->GetText().ToString();
				}
				if (UProgressBar* Bar = Named<UProgressBar>(InstantWindow(), TEXT("ProgressBar")))
				{
					MineProgressBefore = Bar->GetPercent();
				}
			});
			Add(TEXT("광산 열린 창 시간 갱신"), [this]()
			{
				UCommonTextBlock* Status = Named<UCommonTextBlock>(InstantWindow(), TEXT("StatusText"));
				UCommonTextBlock* Bar = Named<UCommonTextBlock>(InstantWindow(), TEXT("BarText"));
				UProgressBar* Progress = Named<UProgressBar>(InstantWindow(), TEXT("ProgressBar"));
				return Status && Bar && Progress && Status->GetText().ToString() != MineStatusBefore
					&& Bar->GetText().ToString() != MineBarBefore
					&& !FMath::IsNearlyEqual(Progress->GetPercent(), MineProgressBefore, 0.001f);
			}, [this]()
			{
				Test->TestNotNull(TEXT("시간 갱신 중 광산 창 유지"), InstantWindow());
				// 갱신된 막대 = 창고 보유량 / 한도(라인에 남은 자투리가 아님). 한 칸(1/한도)까지 허용.
				FMineIntakeState Intake;
				UProgressBar* Progress = Named<UProgressBar>(InstantWindow(), TEXT("ProgressBar"));
				const bool bKnown = Progress && W.MineMgr->GetIntakeState(W.MineCountry, W.MineResources[0], Intake) && Intake.Cap > 0;
				const double Expected = bKnown ? static_cast<double>(Intake.Stock) / static_cast<double>(Intake.Cap) : -1.0;
				Test->TestTrue(FString::Printf(TEXT("갱신된 광산 창 막대 %.2f = 창고 %lld / %lld"),
					Progress ? Progress->GetPercent() : -1.f, Intake.Stock, Intake.Cap),
					bKnown && FMath::Abs(Progress->GetPercent() - Expected) <= 1.0 / static_cast<double>(Intake.Cap) + 0.01);
			}, 3.0, true);
			Add(TEXT("광산 열린 채 실제 시간 포화"), [this]()
			{
				FMineLineState State;
				return W.MineMgr->GetLineState(W.MineCountry, W.MineResources[0], State) && State.bSaturated;
			}, nullptr, 12.0);
			Add(TEXT("광산 포화 후 창 자동 닫힘"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("광산 자연 포화 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				SeedTimedFactory(60);
				Test->TestTrue(TEXT("국가 변경 검사용 공장 진입"), ClickPin(Panel.Get(), W.FactoryCountry));
			}, 2.0);
			Add(TEXT("공장 재열기"), [this]() { return DrawerOpenOn(W.FactoryCountry) && InstantLineButton(false); }, [this]()
			{
				Test->TestTrue(TEXT("국가 변경 검사 내부 버튼 클릭"), ClickInstantLine(false));
			});
			Add(TEXT("열린 창에서 국가 변경"), [this]() { return InstantWindow() != nullptr; }, [this]()
			{
				Test->TestTrue(TEXT("다른 나라 클릭"), ClickPin(Panel.Get(), W.OtherFactoryCountry));
			});
			Add(TEXT("국가 변경 고아 창 없음"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("국가 변경 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				Test->TestTrue(TEXT("광산 재진입"), ClickPin(Panel.Get(), W.MineCountry));
				SeedTimedMine(60);
			});
			Add(TEXT("광산 X 검사 열기"), [this]() { return DrawerOpenOn(W.MineCountry) && InstantLineButton(true); }, [this]()
			{
				Test->TestTrue(TEXT("X 검사 내부 버튼 클릭"), ClickInstantLine(true));
			});
			Add(TEXT("전용 창 X"), [this]() { return InstantWindow() != nullptr; }, [this]()
			{
				UModalFrameWidget* Frame = Named<UModalFrameWidget>(InstantWindow(), TEXT("ModalFrame"));
				UCloseButtonWidget* Close = Frame ? Frame->GetCloseButton() : nullptr;
				UButton* Button = Named<UButton>(Close, TEXT("CloseBtn"));
				Test->TestNotNull(TEXT("모달 X 내부 버튼"), Button);
				if (Button) Button->OnClicked.Broadcast();
			});
			Add(TEXT("X 고아 창 없음"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("X 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				SeedTimedMine(60);
				Test->TestTrue(TEXT("서랍 닫힘 검사 내부 버튼 클릭"), ClickInstantLine(true));
			});
			Add(TEXT("서랍 닫힘 검사"), [this]() { return InstantWindow() != nullptr; }, [this]()
			{
				if (UCountryDetailWidget* D = Detail()) D->DeactivateWidget();
			});
			Add(TEXT("서랍 닫힘 고아 창 없음"), [this]() { return InstantWindow() == nullptr; }, [this]()
			{
				Test->TestEqual(TEXT("서랍 닫힘 다이아 불변"), W.Resources->GetResourceAmount(EResourceType::Diamond), WalletBeforeInstant);
				SeedTimedFactory(60);
				Test->TestTrue(TEXT("구매 배선 검사 공장 재진입"), ClickPin(Panel.Get(), W.FactoryCountry));
			}, 2.0);
			Add(TEXT("구매 배선 검사 공장 줄"), [this]() { return DrawerOpenOn(W.FactoryCountry) && InstantLineButton(false); }, [this]()
			{
				Test->TestTrue(TEXT("구매 배선 검사 줄 내부 버튼 클릭"), ClickInstantLine(false));
			});
			Add(TEXT("전용 창 보석 터치와 중복 확인"), [this]()
			{
				UCostActionButtonWidget* Confirm = Named<UCostActionButtonWidget>(InstantWindow(), TEXT("ConfirmButton"));
				UButtonWidget* Inner = Named<UButtonWidget>(Confirm, TEXT("Btn"));
				if (!Inner || !HasGeometry(Inner)) return false;
				const FGeometry& Geometry = Inner->GetCachedGeometry();
				return ReadyToPress(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5), Inner);
			}, [this]()
			{
				UInstantFinishConfirmWidget* Window = InstantWindow();
				TStrongObjectPtr<UInstantFinishConfirmWidget> KeepAlive(Window);
				UCostActionButtonWidget* Confirm = Named<UCostActionButtonWidget>(Window, TEXT("ConfirmButton"));
				UButtonWidget* Inner = Named<UButtonWidget>(Confirm, TEXT("Btn"));
				PurchaseExpectedCost = W.FactoryMgr->GetInstantFinishCost(W.FactoryCountry, 1);
				PurchaseWalletBefore = W.Resources->GetResourceAmount(EResourceType::Diamond);
				Test->TestTrue(TEXT("클릭 직전 실제 매니저 견적은 양수"), PurchaseExpectedCost > 0);
				Test->TestTrue(TEXT("클릭 직전 지갑은 견적 이상"), PurchaseWalletBefore >= PurchaseExpectedCost);
				Test->TestNotNull(TEXT("전용 창 확인 비용 버튼"), Confirm);
				Test->TestNotNull(TEXT("확인 버튼 내부 Btn"), Inner);
				if (Window && Inner)
				{
					Window->OnConfirmed().AddLambda([this]() { ++ConfirmEmits; });
					const FGeometry& Geometry = Inner->GetCachedGeometry();
					TouchTap(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5));
					Test->TestEqual(TEXT("보석 아이콘·숫자 위 실제 터치가 확인에 도달"), ConfirmEmits, 1);
					Inner->SimulateClick();
				}
				Test->TestEqual(TEXT("확인 연타 결과 이벤트 1회"), ConfirmEmits, 1);
			});
			Add(TEXT("전용 확인 구매 완료"), [this]()
			{
				FWorldFactoryLineState State;
				return W.FactoryMgr->GetLineState(W.FactoryCountry, 1, State) && State.bCompleted
					&& W.Resources->GetResourceAmount(EResourceType::Diamond) == PurchaseWalletBefore - PurchaseExpectedCost
					&& InstantWindow() == nullptr;
			}, [this]()
			{
				FWorldFactoryLineState State;
				Test->TestTrue(TEXT("전용 확인 뒤 대상 라인 완료"), W.FactoryMgr->GetLineState(W.FactoryCountry, 1, State) && State.bCompleted);
				Test->TestEqual(TEXT("전용 확인 뒤 다이아 견적 1회 감소"), W.Resources->GetResourceAmount(EResourceType::Diamond),
					PurchaseWalletBefore - PurchaseExpectedCost);
				Test->TestNull(TEXT("전용 확인 뒤 창 0"), InstantWindow());
				Test->TestEqual(TEXT("확인 결과 이벤트 여전히 1회"), ConfirmEmits, 1);
				PurchaseSettledAt = FPlatformTime::Seconds();
			}, 15.0);
			Add(TEXT("연타 뒤 추가 결제 없음"), [this]() { return FPlatformTime::Seconds() - PurchaseSettledAt >= 2.0; }, [this]()
			{
				Test->TestEqual(TEXT("2초 뒤 다이아는 정확히 한 번만 감소"), W.Resources->GetResourceAmount(EResourceType::Diamond),
					PurchaseWalletBefore - PurchaseExpectedCost);
				Test->TestEqual(TEXT("2초 뒤 확인 이벤트는 여전히 1회"), ConfirmEmits, 1);
				Test->TestNull(TEXT("2초 뒤 전용 창 고아 0"), InstantWindow());
				Test->TestTrue(TEXT("구매 후 ESC 전에 공장 서랍 유지"), DrawerOpenOn(W.FactoryCountry));
				Esc();
			}, 4.0);
			Add(TEXT("구매 후 ESC로 서랍만 닫힘"), [this]()
			{
				return DrawerClosed() && Panel->IsActivated() && InstantWindow() == nullptr;
			}, [this]()
			{
				Test->TestTrue(TEXT("구매 후 첫 ESC는 서랍만 닫음"), DrawerClosed() && Panel->IsActivated());
				Test->TestNull(TEXT("구매 후 첫 ESC에서 전용 창 고아 0"), InstantWindow());
				Esc();
			}, 3.0);
			Add(TEXT("구매 후 ESC로 월드맵 닫힘"), [this]()
			{
				return !Panel->IsActivated() && UIBase->GetPromptStackCount() == 0;
			}, [this]()
			{
				AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController());
				Test->TestFalse(TEXT("구매 후 두 번째 ESC는 월드맵 닫음"), Panel->IsActivated());
				Test->TestEqual(TEXT("구매 후 프롬프트 스택 0"), UIBase->GetPromptStackCount(), 0);
				Test->TestTrue(TEXT("구매 후 입력 모드 Normal"), PC && PC->GetCurrentInputMode() == EInputMode::Normal);
			}, 3.0);
			AddAccelerationViewportSteps();
		}

		void AddViewportShot(const FString& Label, const TCHAR* Folder = TEXT("WorldMapAcceleration/viewport"))
		{
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Folder);
			const FString Path = Dir / (Label + TEXT(".png"));
			Add(*Label, [this]() { return FPlatformTime::Seconds() - StepStartedAt >= 0.4; }, [Dir, Path]()
			{
				IFileManager::Get().MakeDirectory(*Dir, true);
				FScreenshotRequest::RequestScreenshot(Path, true, false);
			});
			Add(*(Label + TEXT(" 저장")), [Path]()
			{
				return !FScreenshotRequest::IsScreenshotRequested() && IFileManager::Get().FileSize(*Path) > 0;
			}, nullptr, 10.0);
		}

		void AddAccelerationViewportSteps()
		{
			for (const int32 Width : CaptureWidths)
			{
				for (const bool bMine : { false, true })
				{
					const FString Label = FString::Printf(TEXT("%s_%d"), bMine ? TEXT("mine") : TEXT("factory"), Width);
					Add(*(Label + TEXT(" 뷰포트 준비")), [this]() { return UIBase->GetPromptStackCount() == 0; }, [this, Width]()
					{
						bResizedViewport = true;
						if (TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow())
						{
							FWindowSizeLimits CaptureLimits = GameWindow->GetSizeLimits();
							CaptureLimits.SetMaxWidth(4096.f).SetMaxHeight(2160.f);
							GameWindow->SetSizeLimits(CaptureLimits);
						}
						GEngine->Exec(PlayWorld, *FString::Printf(TEXT("r.SetRes %dx1440w"), Width));
						Test->TestTrue(TEXT("캡처도 실제 월드맵 진입 경로"), CallNoArg(Entry, TEXT("OnWorldMapButtonClicked")));
					});
					Add(*(Label + TEXT(" 국가 진입")), [this, Width]()
					{
						const UWorldMapPanelWidget* ActiveMap = Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget());
						return GEngine->GameViewport->Viewport->GetSizeXY() == FIntPoint(Width, CaptureHeight)
							&& ActiveMap && ActiveMap->IsActivated();
					}, [this, bMine]()
					{
						Panel.Reset(Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget()));
						if (bMine) SeedTimedMine(300);
						else SeedTimedFactory(300);
						Test->TestTrue(TEXT("캡처 국가 핀 진입"), ClickPin(Panel.Get(), bMine ? W.MineCountry : W.FactoryCountry));
					}, 10.0);
					Add(*(Label + TEXT(" 서랍 준비")), [this, bMine]()
					{
						return DrawerOpenOn(bMine ? W.MineCountry : W.FactoryCountry);
					}, nullptr, 10.0);
					AddViewportShot(Label + TEXT("_drawer"));
					Add(*(Label + TEXT(" 가속 터치 준비")), [this, bMine]()
					{
						UCostActionButtonWidget* Button = InstantLineButton(bMine);
						UButton* Hit = Button ? Button->GetButton() : nullptr;
						if (!Hit || !HasGeometry(Hit)) return false;
						const FGeometry& Geometry = Hit->GetCachedGeometry();
						return ReadyToPress(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.5, 0.1)), Hit);
					}, nullptr, 10.0);
					Add(*(Label + TEXT(" 가속 터치")), nullptr, [this, bMine]()
					{
						const FGeometry& Geometry = InstantLineButton(bMine)->GetButton()->GetCachedGeometry();
						TouchTap(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2D(0.5, 0.1)));
					});
					Add(*(Label + TEXT(" 가속 창")), [this]()
					{
						return InstantWindow() && HasGeometry(InstantWindow()->GetWidgetFromName(TEXT("ConfirmButton")));
					}, [this]()
					{
						UInstantFinishConfirmWidget* Window = InstantWindow();
						const FBox2 Message = BoxOf(Window->GetWidgetFromName(TEXT("MessageText")));
						const FBox2 Confirm = BoxOf(Window->GetWidgetFromName(TEXT("ConfirmButton")));
						Test->TestTrue(TEXT("실제 뷰포트 설명과 비용 버튼 겹침 없음"), Message.bValid && Confirm.bValid && Overlap(Message, Confirm) == 0.0);
					});
					AddViewportShot(Label + TEXT("_modal"));
					for (const TCHAR* MethodButton : { TEXT("VideoButton"), TEXT("TicketButton") })
					{
						Add(*(Label + FString(MethodButton) + TEXT(" 준비 중 터치")), [this, MethodButton]()
						{
							UWidget* Button = Named<UWidget>(InstantWindow(), MethodButton);
							return HasGeometry(Button) && ReadyToPress(AbsCenter(Button), Button);
						}, [this, MethodButton]()
						{
							UInstantFinishConfirmWidget* BeforeWindow = InstantWindow();
							const int64 BeforeDiamonds = W.Resources->GetResourceAmount(EResourceType::Diamond);
							UWidget* Button = Named<UWidget>(BeforeWindow, MethodButton);
							PressCheck(MethodButton, Button, AbsCenter(Button));
							TouchTap(AbsCenter(Button));
							Test->TestTrue(TEXT("준비 중 누름은 가속 창을 유지"), InstantWindow() == BeforeWindow);
							UTextBlock* InlineMessage = Named<UTextBlock>(BeforeWindow, FCString::Strcmp(MethodButton, TEXT("VideoButton")) == 0
								? TEXT("VideoMethodDescription") : TEXT("TicketMethodDescription"));
							Test->TestTrue(TEXT("미연결 안내는 보이는 방법 줄 안에 표시"), IsShown(InlineMessage) && InlineMessage->GetText().ToString().Contains(TEXT("아직")));
							Test->TestEqual(TEXT("준비 중 누름의 보석 차감 없음"), W.Resources->GetResourceAmount(EResourceType::Diamond), BeforeDiamonds);
							Test->TestTrue(TEXT("준비 중 누름이 라인을 완료시키지 않는다"), Named<UCostActionButtonWidget>(BeforeWindow, TEXT("ConfirmButton"))->GetCurrentCost() > 0);
						});
					}
					Add(*(Label + TEXT(" X 닫기")), nullptr, [this]()
					{
						UModalFrameWidget* Frame = Named<UModalFrameWidget>(InstantWindow(), TEXT("ModalFrame"));
						UButton* Close = Named<UButton>(Frame ? Frame->GetCloseButton() : nullptr, TEXT("CloseBtn"));
						if (Close)
						{
							const FGeometry& Geometry = Close->GetCachedGeometry();
							const FVector2D At = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5);
							PressCheck(TEXT("가속 창 X 터치"), Close, At);
							TouchTap(At);
						}
					});
					Add(*(Label + TEXT(" 창 닫힘")), [this]() { return InstantWindow() == nullptr; }, [this]() { Esc(); });
					Add(*(Label + TEXT(" 서랍 닫힘")), [this]() { return DrawerClosed(); }, [this]() { Esc(); });
					Add(*(Label + TEXT(" 지도 닫힘")), [this]()
					{
						return !Panel->IsActivated() && UIBase->GetPromptStackCount() == 0;
					}, nullptr);
				}
			}
		}

		// 공장 목록의 첫 빈 줄(UIE_DrawerInfoRow) 「생산 시작」 버튼
		UButtonWidget* EmptyRowStart() const
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail(), TEXT("FactoryLineList"));
			for (UWidget* Child : List ? List->GetAllChildren() : TArray<UWidget*>())
			{
				UDrawerInfoRowWidget* Row = Cast<UDrawerInfoRowWidget>(Child);
				UButtonWidget* Button = Row ? Named<UButtonWidget>(Row, TEXT("ActionButton")) : nullptr;
				if (Button && IsShown(Button) && Button->GetIsEnabled()) { return Button; }
			}
			return nullptr;
		}

		UButtonWidget* EmptyMineRowStart() const
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail(), TEXT("MineLineList"));
			for (UWidget* Child : List ? List->GetAllChildren() : TArray<UWidget*>())
			{
				UDrawerInfoRowWidget* Row = Cast<UDrawerInfoRowWidget>(Child);
				UButtonWidget* Button = Row ? Named<UButtonWidget>(Row, TEXT("ActionButton")) : nullptr;
				if (Button && IsShown(Button) && Button->GetIsEnabled()) return Button;
			}
			return nullptr;
		}

		UMinePickerWidget* MinePicker() const
		{
			TArray<UUserWidget*> Found;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UMinePickerWidget::StaticClass(), false);
			for (UUserWidget* Widget : Found)
				if (UMinePickerWidget* Picker = Cast<UMinePickerWidget>(Widget); Picker && Picker->IsInViewport()) return Picker;
			return nullptr;
		}

		UMineResourceCardWidget* MinePickerCard() const
		{
			UPanelWidget* Grid = Named<UPanelWidget>(MinePicker(), TEXT("ResourceGrid"));
			return Grid && Grid->GetChildrenCount() > 1 ? Cast<UMineResourceCardWidget>(Grid->GetChildAt(1)) : nullptr;
		}

		UButtonWidget* MinePickerCardButton() const
		{
			return Named<UButtonWidget>(MinePickerCard(), TEXT("AcceptButton"));
		}

		bool MinePickerOpen() const { return MinePicker() != nullptr; }

		EResourceType MineChosenResource = EResourceType::None;
		int64 MineMoneyBefore = 0;

		UUserWidget* MineRow() const
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail(), TEXT("MineLineList"));
			for (UWidget* Child : List ? List->GetAllChildren() : TArray<UWidget*>())
			{
				if (UMineLineWidget* Row = Cast<UMineLineWidget>(Child)) return Row;
			}
			return nullptr;
		}

		UWidget* MineRowButton(const TCHAR* Name) const
		{
			UUserWidget* Row = MineRow();
			return Row ? Row->GetWidgetFromName(Name) : nullptr;
		}

		// 광산 1줄의 현재 국가 창고가 지금부터 6초 뒤 가득 찬다.
		void SeedMineEdge()
		{
			TMap<EMineUpgradeType, int32> Levels;
			Levels.Add(EMineUpgradeType::LineExpansion, 0);
			W.SeedMine(W.MineCountry, {}, Levels, Backup.Mine);
			FMineLineState Line = W.MineLine(W.MineCountry, W.MineResources[0], 0.0);
			// 실효 속도 = 현재 국가 한도 / 6초. 기본 속도는 국가 배율을 역산한다.
			const double RateMul = W.MineMgr->GetRateMultiplier(W.MineCountry);
			const double TargetRate = static_cast<double>(W.MineMgr->GetMaxStorage(W.MineCountry)) / 6.0;
			Line.BaseRatePerSecond = RateMul > 0.0 ? static_cast<float>(TargetRate / RateMul) : static_cast<float>(TargetRate);
			Line.StartWallUtc = W.EconomyNow();
			W.SeedMine(W.MineCountry, { Line }, Levels, Backup.Mine);
		}

		FAutomationTestBase* Test;
		UWorld* PlayWorld;
		FDrawerFixtures W;
		UUIBase* UIBase;
		UBuildOpenWidget* Entry;
		FObjectProperty* CachedSaveProp = nullptr;
		UObject* OriginalCachedSave = nullptr;
		TStrongObjectPtr<UWorldMapPanelWidget> Panel;
		FFixtureBackup Backup;
		TArray<FFlowStep> Steps;
		int32 StepIndex = 0;
		int32 FramesInStep = 0;
		double StepStartedAt = 0.0;
		ERouteUIInputResult LastEsc = ERouteUIInputResult::Unhandled;
		FVector2D OutsidePoint = FVector2D::ZeroVector;
		FVector2D BodyPoint = FVector2D::ZeroVector;
		bool bReducedBefore = false;
		int64 ClaimInventoryBefore0 = 0;
		int64 ClaimInventoryBefore1 = 0;
		int64 ClaimDiamondBefore = 0;
		int64 WalletBeforeInstant = 0;
		int64 PriceBeforeInstant = 0;
		FIntPoint OriginalViewportSize = FIntPoint::ZeroValue;
		TOptional<FWindowSizeLimits> OriginalWindowLimits;
		bool bResizedViewport = false;
		FString StatusBeforeInstant;
		FString MineStatusBefore;
		FString FactoryBarBefore;
		FString MineBarBefore;
		float FactoryProgressBefore = -1.f;
		float MineProgressBefore = -1.f;
		int32 CancelEmits = 0;
		int32 ConfirmEmits = 0;
		int64 PurchaseWalletBefore = 0;
		int64 PurchaseExpectedCost = 0;
		double PurchaseSettledAt = 0.0;
	};
}

// ClientContext ― 에디터(PIE 없는) 시험 목록에는 안 뜨고 격리 -game 러너에서만 돈다(플레이 월드가 필요하다)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerLiveFlowsTest, "CGR.Overseas.DrawerLive.LiveFlows",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerLiveFlowsTest::RunTest(const FString& Parameters)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	AMainMapPlayerController* PC = PlayWorld ? Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController()) : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !PC)
	{
		AddError(TEXT("실제 뷰포트·UIBase·MainMap 컨트롤러가 있는 -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }

	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* AsEntry = Cast<UBuildOpenWidget>(Candidate);
		if (AsEntry && (!Entry || AsEntry->IsActivated())) { Entry = AsEntry; }
	}
	if (!Entry)
	{
		AddError(TEXT("라이브 BuildOpen 도크가 없습니다 ― 실제 진입 경로로 월드맵을 열 수 없습니다."));
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FLiveFlowsCommand>(this, PlayWorld, W, UIBase, Entry));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasInstantFinishFlowTest,
	"CGR.Overseas.DrawerLive.InstantFinishFlow",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasInstantFinishFlowTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasUIWritable")))
	{
		AddError(TEXT("즉시 완료 UI 구매 흐름은 -WritableIsolatedSave의 Saved_OverseasUIWritable<GUID> 격리 세이브에서만 실행합니다."));
		return false;
	}
	if (!UCGDevSettings::IsOfflineMode())
	{
		AddError(TEXT("즉시 완료 UI 구매 흐름은 로컬 백엔드에서만 실행합니다."));
		return false;
	}
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!Save || Save->IsSaveLockedForDevMode())
	{
		AddError(TEXT("즉시 완료 UI 구매 흐름은 저장 가능한 격리 세션이 필요합니다. CF1 저장 잠금 또는 SaveLoadManager 누락입니다."));
		return false;
	}
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !PlayWorld->GetFirstPlayerController())
	{
		AddError(TEXT("실제 뷰포트·UIBase·컨트롤러가 있는 -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* AsEntry = Cast<UBuildOpenWidget>(Candidate);
		if (AsEntry && (!Entry || AsEntry->IsActivated())) Entry = AsEntry;
	}
	if (!TestNotNull(TEXT("라이브 WorldMap 진입 도크"), Entry)) return false;
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FLiveFlowsCommand>(this, PlayWorld, W, UIBase, Entry, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerClaimFlowTest,
	"CGR.Overseas.DrawerLive.ClaimFlow",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerClaimFlowTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OverseasUIWritable")))
	{
		AddError(TEXT("서랍 수령 UI 흐름은 -WritableIsolatedSave의 Saved_OverseasUIWritable<GUID> 격리 세이브에서만 실행합니다."));
		return false;
	}
	if (!UCGDevSettings::IsOfflineMode())
	{
		AddError(TEXT("서랍 수령 UI 흐름은 로컬 백엔드에서만 실행합니다."));
		return false;
	}
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	USaveLoadManager* Save = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!Save || Save->IsSaveLockedForDevMode())
	{
		AddError(TEXT("서랍 수령 UI 흐름은 저장 가능한 격리 세션이 필요합니다. CF1 저장 잠금 또는 SaveLoadManager 누락입니다."));
		return false;
	}
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !PlayWorld->GetFirstPlayerController())
	{
		AddError(TEXT("실제 뷰포트·UIBase·컨트롤러가 있는 -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* AsEntry = Cast<UBuildOpenWidget>(Candidate);
		if (AsEntry && (!Entry || AsEntry->IsActivated())) Entry = AsEntry;
	}
	if (!TestNotNull(TEXT("라이브 WorldMap 진입 도크"), Entry)) return false;
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FLiveFlowsCommand>(this, PlayWorld, W, UIBase, Entry, false, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasInstantFinishPreviewTest,
	"CGR.Overseas.DrawerLive.InstantFinishPreview",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasInstantFinishPreviewTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!FApp::CanEverRender() || !Tables)
	{
		AddError(TEXT("실제 렌더 가능한 -game 월드가 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString FixtureError;
	if (!W.Resolve(GI, FixtureError)) { AddError(FixtureError); return false; }
	TSubclassOf<UUserWidget> Class = Tables->GetWidgetClass(EWidgetType::InstantFinishConfirm);
	if (!TestNotNull(TEXT("등록된 즉시 완료 창"), Class.Get())) return false;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Saved/AccelerationMethods20261024/preview"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	for (const bool bMine : { false, true })
	{
		bool bResourceFound = false;
		const FResourceInfo Resource = bMine ? Tables->GetResourceInfo(W.MineResources[0], bResourceFound) : FResourceInfo();
		UTexture2D* IconTexture = bMine
			? (bResourceFound && !Resource.Icon.IsNull() ? Resource.Icon.LoadSynchronous() : nullptr)
			: (W.Products[0].Icon.IsNull() ? nullptr : W.Products[0].Icon.LoadSynchronous());
		if (!TestNotNull(TEXT("실제 제품/자원 아이콘"), IconTexture)) return false;
		TStrongObjectPtr<UInstantFinishConfirmWidget> Window(CreateWidget<UInstantFinishConfirmWidget>(GI, Class));
		if (!TestNotNull(TEXT("전용 확인 창 생성"), Window.Get())) return false;
		const TSharedRef<SWidget> Slate = Window->TakeWidget();
		Window->Configure(IconTexture, bMine ? Resource.DisplayName : W.Products[0].Name,
			FText::FromString(bMine ? TEXT("대한민국 광산 · 1번 라인") : TEXT("대한민국 공장 · 1번 라인")),
			bMine ? 3 : 38, bMine ? 5 : 81, 0.38, FTimespan::FromSeconds(72), 12, bMine);
		UButtonWidget* Video = Named<UButtonWidget>(Window.Get(), TEXT("VideoButton"));
		UButtonWidget* Ticket = Named<UButtonWidget>(Window.Get(), TEXT("TicketButton"));
		if (!TestNotNull(TEXT("동영상 버튼"), Video) || !TestNotNull(TEXT("가속권 버튼"), Ticket)) return false;
		UCommonTextBlock* VideoDescription = Named<UCommonTextBlock>(Window.Get(), TEXT("VideoMethodDescription"));
		UCommonTextBlock* TicketDescription = Named<UCommonTextBlock>(Window.Get(), TEXT("TicketMethodDescription"));
		TestTrue(TEXT("미연결 상태는 허위 잔량 대신 준비 중 안내"), VideoDescription && TicketDescription
			&& VideoDescription->GetText().ToString().Contains(TEXT("준비 중")) && TicketDescription->GetText().ToString().Contains(TEXT("준비 중")));
		int32 VideoRequests = 0;
		int32 TicketRequests = 0;
		Window->OnVideoRequested().AddLambda([&VideoRequests]() { ++VideoRequests; });
		Window->OnTicketRequested().AddLambda([&TicketRequests]() { ++TicketRequests; });
		Window->SetMethodAvailability(0, 0);
		Video->SimulateClick(); Ticket->SimulateClick();
		TestTrue(TEXT("소진 상태는 비활성·요청 없음"), !Video->GetIsEnabled() && !Ticket->GetIsEnabled() && VideoRequests == 0 && TicketRequests == 0);
		TestEqual(TEXT("동영상 소진 라벨"), Named<UCommonTextBlock>(Video, TEXT("ButtonText"))->GetText().ToString(), FString(TEXT("내일 다시")));
		TestEqual(TEXT("가속권 소진 라벨"), Named<UCommonTextBlock>(Ticket, TEXT("ButtonText"))->GetText().ToString(), FString(TEXT("없음")));
		Window->SetMethodAvailability(5, 12);
		Video->SimulateClick(); Video->SimulateClick(); Ticket->SimulateClick();
		Window->RefreshPresentation(38, 81, 0.38, FTimespan::FromSeconds(60), 5, bMine);
		TestTrue(TEXT("동영상 요청은1회·다른 방법 연타 잠금"), VideoRequests == 1 && TicketRequests == 0 && !Ticket->GetIsEnabled());
		Window->SetMethodAvailability(4, 12);
		Ticket->SimulateClick(); Ticket->SimulateClick();
		TestEqual(TEXT("가속권 요청은1회"), TicketRequests, 1);
		// 디자인 프리뷰의 가용 상태. 실제 게임의 미연결 상태와 구분한다.
		Window->SetMethodAvailability(5, 12);
		if (UCostActionButtonWidget* PreviewConfirm = Named<UCostActionButtonWidget>(Window.Get(), TEXT("ConfirmButton")))
		{
			PreviewConfirm->SetCanAfford(true);
		}
		for (const int32 Width : CaptureWidths)
		{
			FChecker C;
			C.Test = this;
			C.Scene = FString::Printf(TEXT("%s_%d"), bMine ? TEXT("mine") : TEXT("factory"), Width);
			FStage Stage;
			FImage Frame;
			const bool bDrawn = Stage.Init(Slate, FIntPoint(Width, CaptureHeight)) && Stage.Draw(6, 0.1f, &Frame);
			C.True(TEXT("전용 창 렌더"), bDrawn);
			if (!bDrawn) { Stage.Detach(); continue; }
			SavePNG(Frame, Dir / (C.Scene + TEXT(".png")));
			UWidget* Body = Window->GetWidgetFromName(TEXT("BodyPlate"));
			UWidget* Row = Window->GetWidgetFromName(TEXT("RowPlate"));
			UWidget* Picture = Window->GetWidgetFromName(TEXT("PicturePlate"));
			UWidget* Icon = Window->GetWidgetFromName(TEXT("ProductIcon"));
			UWidget* Bar = Window->GetWidgetFromName(TEXT("BarSize"));
			UWidget* Confirm = Window->GetWidgetFromName(TEXT("ConfirmButton"));
			UWidget* Name = Window->GetWidgetFromName(TEXT("ProductName"));
			UWidget* Context = Window->GetWidgetFromName(TEXT("FacilityContextText"));
			UWidget* Status = Window->GetWidgetFromName(TEXT("StatusText"));
			UWidget* Count = Window->GetWidgetFromName(TEXT("BarText"));
			UWidget* Message = Window->GetWidgetFromName(TEXT("MessageText"));
			C.Near(TEXT("보석 버튼 폭: 시안 300px × 0.75"), BoxOf(Confirm).W, 225.0);
			C.Near(TEXT("보석 버튼 높이: 시안 140px × 0.75"), BoxOf(Confirm).H, 105.0);
			C.True(TEXT("이름·시설 설명이 겹치지 않는다"), BoxOf(Name).bValid && BoxOf(Context).bValid
				&& Overlap(BoxOf(Name), BoxOf(Context)) <= 0.0);
			C.True(TEXT("시간과 수량이 겹치지 않는다"), BoxOf(Status).bValid && BoxOf(Count).bValid
				&& Overlap(BoxOf(Status), BoxOf(Count)) <= 0.0);
			C.True(TEXT("시간은 진행 막대 안에 있다"), BoxOf(Status).L >= BoxOf(Bar).L
				&& BoxOf(Status).R() <= BoxOf(Bar).R() && BoxOf(Status).T >= BoxOf(Bar).T
				&& BoxOf(Status).B() <= BoxOf(Bar).B());
			C.True(TEXT("완료 설명과 결제 버튼이 겹치지 않는다"), BoxOf(Message).bValid
				&& Overlap(BoxOf(Message), BoxOf(Confirm)) <= 0.0);
			C.True(TEXT("본문이 화면 안에 있다"), BoxOf(Body).bValid && BoxOf(Row).bValid
				&& BoxOf(Body).L >= 0 && BoxOf(Body).R() <= Width
				&& BoxOf(Body).T >= 0 && BoxOf(Body).B() <= CaptureHeight);
			C.Near(TEXT("아이콘 가로 중앙"), BoxOf(Icon).Center().X, BoxOf(Picture).Center().X);
			C.Near(TEXT("아이콘 세로 중앙"), BoxOf(Icon).Center().Y, BoxOf(Picture).Center().Y);
			C.True(TEXT("보석 버튼 초록"), IsGreen(ButtonFace(Frame, BoxOf(Confirm))));
			for (const TCHAR* MethodName : { TEXT("VideoMethod"), TEXT("TicketMethod") })
			{
				const FString Key(MethodName);
				UWidget* Method = Window->GetWidgetFromName(FName(*(Key + TEXT("Row"))));
				UWidget* Description = Window->GetWidgetFromName(FName(*(Key + TEXT("Description"))));
				UWidget* Button = Window->GetWidgetFromName(Key == TEXT("VideoMethod") ? TEXT("VideoButton") : TEXT("TicketButton"));
				C.True(TEXT("세 가속 방법이 모두 보인다"), IsShown(Method));
				C.True(TEXT("추가 방법 행이 본문 안"), BoxOf(Method).T >= BoxOf(Body).T && BoxOf(Method).B() <= BoxOf(Body).B());
				UTextBlock* Title = Named<UTextBlock>(Window.Get(), *(Key + TEXT("Title")));
				C.True(TEXT("추가 방법 제목과 버튼 겹침 없음"), Title && Overlap(TextInkBox(Title), BoxOf(Button)) == 0.0);
				C.True(TEXT("추가 방법 제목은33pt·외곽선0"), Title && FMath::IsNearlyEqual(Title->GetFont().Size, 33.0f) && Title->GetFont().OutlineSettings.OutlineSize == 0);
				C.True(TEXT("추가 방법 설명과 버튼 겹침 없음"), BoxOf(Description).bValid && Overlap(BoxOf(Description), BoxOf(Button)) == 0.0);
				C.Near(TEXT("추가 방법 버튼225x105 폭"), BoxOf(Button).W, 225.0);
				C.Near(TEXT("추가 방법 버튼225x105 높이"), BoxOf(Button).H, 105.0);
			}
			C.True(TEXT("결제 버튼에 설명 라벨 없음"), Named<UTextBlock>(Cast<UUserWidget>(Confirm), TEXT("BtnText")) == nullptr);
			UUserWidget* ConfirmFace = Named<UUserWidget>(Cast<UUserWidget>(Confirm), TEXT("Btn"));
			UCommonTextBlock* DefaultLabel = Named<UCommonTextBlock>(ConfirmFace, TEXT("ButtonText"));
			C.True(TEXT("내부 공용 버튼의 기본 문구가 비용 뒤에 남지 않는다"), DefaultLabel && DefaultLabel->GetText().IsEmpty());
			UUserWidget* Cost = Named<UUserWidget>(Cast<UUserWidget>(Confirm), TEXT("CostWidget"));
			UTextBlock* Amount = Named<UTextBlock>(Cost, TEXT("ResourceAmountText"));
			C.True(TEXT("동적 비용 갱신 후에도 보석 행동 수치 흰색·외곽선1"), Amount
				&& SameInk(Amount->GetColorAndOpacity().GetSpecifiedColor(), Ink(0xFF, 0xFF, 0xFF))
				&& Amount->GetFont().OutlineSettings.OutlineSize == 1);
			TSharedRef<FJsonObject> Geometry = MakeShared<FJsonObject>();
			struct FGeometryPair { const TCHAR* Group; const TCHAR* Parent; const TCHAR* Child; };
			const FGeometryPair GeometryPairs[] = {
				{ TEXT("panel"), TEXT("BodyPlate"), TEXT("RowPlate") },
				{ TEXT("panel"), TEXT("BodyPlate"), TEXT("GemMethodRow") },
				{ TEXT("panel"), TEXT("BodyPlate"), TEXT("WalletText") },
				{ TEXT("row"), TEXT("RowPlate"), TEXT("PicturePlate") },
				{ TEXT("row"), TEXT("RowPlate"), TEXT("BarSize") },
				{ TEXT("picture"), TEXT("PicturePlate"), TEXT("ProductIcon") },
				{ TEXT("method"), TEXT("GemMethodRow"), TEXT("GemMethodIconWellSize") },
				{ TEXT("method"), TEXT("GemMethodRow"), TEXT("MessageText") },
				{ TEXT("method"), TEXT("GemMethodRow"), TEXT("ConfirmButton") }
			};
			for (const FGeometryPair& Pair : GeometryPairs)
			{
				const FBox2 ParentBox = BoxOf(Window->GetWidgetFromName(Pair.Parent));
				const FBox2 ChildBox = BoxOf(Window->GetWidgetFromName(Pair.Child));
				C.True(FString::Printf(TEXT("기하 쌍 %s/%s 유효"), Pair.Parent, Pair.Child), ParentBox.bValid && ChildBox.bValid);
				TSharedPtr<FJsonObject> Group = Geometry->HasField(Pair.Group) ? Geometry->GetObjectField(Pair.Group) : MakeShared<FJsonObject>();
				TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
				Item->SetNumberField(TEXT("x"), ChildBox.L - ParentBox.L);
				Item->SetNumberField(TEXT("y"), ChildBox.T - ParentBox.T);
				Item->SetNumberField(TEXT("w"), ChildBox.W);
				Item->SetNumberField(TEXT("h"), ChildBox.H);
				Group->SetObjectField(Pair.Child, Item);
				Geometry->SetObjectField(Pair.Group, Group);
			}
			FString Json;
			FJsonSerializer::Serialize(Geometry, TJsonWriterFactory<>::Create(&Json));
			FFileHelper::SaveStringToFile(Json, *(Dir / (C.Scene + TEXT(".json"))), FFileHelper::EEncodingOptions::ForceUTF8);
			Stage.Detach();
		}
		Window->Dismiss();
	}
	return true;
}

namespace CGRDrawerLive
{
	struct FMapLabelItem
	{
		ECountryType Country = ECountryType::None;
		FBox2 Label;
		FBox2 VisualLabel;
		FBox2 LabelBox;
		FBox2 Miniature;
		FBox2 Content;
		FBox2 Tag;
		FBox2 ReadyMarker;
		FBox2 Production;
		int32 TagCount = 0;
	};

	struct FMapBubbleItem
	{
		ECountryType Country = ECountryType::None;
		EMapActionBubbleKind Kind = EMapActionBubbleKind::Claim;
		FBox2 Bounds;
	};

	static FBox2 RenderBoxOf(const UWidget* Widget, const FVector2D& Origin)
	{
		FBox2 Out;
		if (!IsShown(Widget)) { return Out; }
		const FSlateRect Rect = Widget->GetCachedGeometry().GetRenderBoundingRect();
		Out.L = Rect.Left - Origin.X;
		Out.T = Rect.Top - Origin.Y;
		Out.W = Rect.Right - Rect.Left;
		Out.H = Rect.Bottom - Rect.Top;
		Out.bValid = FMath::IsFinite(Out.L) && FMath::IsFinite(Out.T)
			&& Out.W > 0.5 && Out.H > 0.5;
		return Out;
	}

	static double RenderOverlap(const FBox2& A, const FBox2& B)
	{
		if (!A.bValid || !B.bValid) { return 0.0; }
		const double W = FMath::Min(A.R(), B.R()) - FMath::Max(A.L, B.L);
		const double H = FMath::Min(A.B(), B.B()) - FMath::Max(A.T, B.T);
		return W > 0.0 && H > 0.0 ? W * H : 0.0;
	}

	static TSharedRef<FJsonObject> RenderBoxJson(const FBox2& B)
	{
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetBoolField(TEXT("valid"), B.bValid);
		Out->SetNumberField(TEXT("x"), B.L);
		Out->SetNumberField(TEXT("y"), B.T);
		Out->SetNumberField(TEXT("w"), B.W);
		Out->SetNumberField(TEXT("h"), B.H);
		return Out;
	}

	static FBox2 MiniatureContentBoxOf(const UCountryNameWidget* Pin, const FVector2D& Origin)
	{
		FBox2 Result;
		FSlateRect Content;
		if (!Pin || !Pin->GetMiniatureContentBounds(Content)) { return Result; }
		const FGeometry& Geometry = Pin->GetCachedGeometry();
		const FVector2D Min = Geometry.LocalToAbsolute(FVector2D(Content.Left, Content.Top)) - Origin;
		const FVector2D Max = Geometry.LocalToAbsolute(FVector2D(Content.Right, Content.Bottom)) - Origin;
		Result.L = Min.X; Result.T = Min.Y; Result.W = Max.X - Min.X; Result.H = Max.Y - Min.Y;
		Result.bValid = Result.W > 0.0 && Result.H > 0.0;
		return Result;
	}


	static FBox2 MapBubbleVisibleBounds(UMapActionBubbleWidget* Bubble, const FVector2D& Origin)
	{
		FBox2 Result;
		UBubbleElementWidget* Visual = Bubble->GetBubbleVisual();
		for (UWidget* Part : { Named<UWidget>(Visual, TEXT("BGImage")), Named<UWidget>(Visual, TEXT("IconImage")),
			Named<UWidget>(Visual, TEXT("ShadowImg")), Named<UWidget>(Bubble, TEXT("LabelText")) })
		{
			FBox2 Bounds = RenderBoxOf(Part, Origin);
			if (!Bounds.bValid) { continue; }
			if (Part != Named<UWidget>(Visual, TEXT("ShadowImg")))
			{
				Bounds.T -= Bubble->GetFloatOffsetY() + Bubble->GetFloatDistance();
				Bounds.H += Bubble->GetFloatDistance();
			}
			if (!Result.bValid) { Result = Bounds; continue; }
			const double Right = FMath::Max(Result.R(), Bounds.R()), Bottom = FMath::Max(Result.B(), Bounds.B());
			Result.L = FMath::Min(Result.L, Bounds.L); Result.T = FMath::Min(Result.T, Bounds.T);
			Result.W = Right - Result.L; Result.H = Bottom - Result.T;
		}
		return Result;
	}

	static void AddMapBubbleVisualJson(TSharedRef<FJsonObject> Json, UMapActionBubbleWidget* Bubble)
	{
		UBubbleElementWidget* Visual = Bubble->GetBubbleVisual();
		const UImage* Shell = Named<UImage>(Visual, TEXT("BGImage"));
		const UImage* Icon = Named<UImage>(Visual, TEXT("IconImage"));
		Json->SetStringField(TEXT("visual_class"), Visual ? Visual->GetClass()->GetPathName() : FString());
		Json->SetStringField(TEXT("shell_material"), Shell && Shell->GetBrush().GetResourceObject()
			? Shell->GetBrush().GetResourceObject()->GetPathName() : FString());
		Json->SetStringField(TEXT("icon_resource"), Icon && Icon->GetBrush().GetResourceObject()
			? Icon->GetBrush().GetResourceObject()->GetPathName() : FString());
		Json->SetBoolField(TEXT("fallback_visible"), IsShown(Named<UWidget>(Bubble, TEXT("LabelText"))));
	}
	static TSharedRef<FJsonObject> MapTopBarJson(UWorldMapPanelWidget* Panel, const FVector2D& Origin)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetObjectField(TEXT("money"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Panel, TEXT("UIE_Resource_MoneyBox")), Origin)));
		Result->SetObjectField(TEXT("diamond"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Panel, TEXT("UIE_Resource_DiamondBox")), Origin)));
		Result->SetObjectField(TEXT("market_cap"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Panel, TEXT("UIE_Resource_MarketCapBox")), Origin)));
		Result->SetObjectField(TEXT("mine_stock_tray"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Panel, TEXT("MineStockTray")), Origin)));
		UUserWidget* Header = Named<UUserWidget>(Panel, TEXT("PanelHeader"));
		UUserWidget* Close = Named<UUserWidget>(Panel, TEXT("CloseButton"));
		Result->SetObjectField(TEXT("title"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Header, TEXT("TitleText")), Origin)));
		Result->SetObjectField(TEXT("close"), RenderBoxJson(RenderBoxOf(Named<UWidget>(Close, TEXT("GlyphSize")), Origin)));
		TSharedRef<FJsonObject> Decorations = MakeShared<FJsonObject>();
		Decorations->SetBoolField(TEXT("wallet_separator"), IsShown(Named<UWidget>(Panel, TEXT("HeaderVSepBox"))));
		for (const TCHAR* Name : { TEXT("TitleDividerLBox"), TEXT("TitleDividerRBox"), TEXT("HeaderIcon") })
		{
			Decorations->SetBoolField(Name, IsShown(Named<UWidget>(Header, Name)));
		}
		Result->SetObjectField(TEXT("decorations"), Decorations);
		return Result;
	}

	static FString LabelCountry(ECountryType Country)
	{
		const UEnum* Enum = StaticEnum<ECountryType>();
		return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Country)) : FString::FromInt(static_cast<int32>(Country));
	}
}

namespace CGRDrawerLive
{
	class FMapLabelOverlapCommand : public IAutomationLatentCommand
	{
	public:
		FMapLabelOverlapCommand(FAutomationTestBase* InTest, UGameInstance* InGI,
			const FDrawerFixtures& InW, FFixtureBackup&& InBackup,
			TStrongObjectPtr<UWorldMapPanelWidget>&& InPanel, const TSharedRef<SWidget>& InSlate,
			ECountryType InSalePort, int64 InSaleMoney)
			: Test(InTest), GI(InGI), W(InW), Backup(MoveTemp(InBackup)),
				Panel(MoveTemp(InPanel)), Slate(InSlate), SalePort(InSalePort), SaleMoney(InSaleMoney),
				StartedAt(FPlatformTime::Seconds()) {}

		virtual ~FMapLabelOverlapCommand() override
		{
			TransitionStage.Detach();
			if (!bFinished)
			{
				if (Panel.IsValid() && Panel->IsActivated()) { Panel->DeactivateWidget(); }
				Backup.Restore(GI);
			}
		}

		virtual bool Update() override
		{
			if (StatePhase > 0) { return UpdateSupplemental(); }
			if (bBaseCaptured)
			{
				if (!CaptureSelections()) { return false; }
				if (bFinished) { return true; }
				Test->TestTrue(TEXT("보상이 남은 상태에서 실제 공장 국가가 해금됨"),
					OverseasActions::IsCountryUnlocked(GI, W.FactoryCountry));
				if (!TransitionStage.Init(Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight))
					|| !TransitionStage.Draw(6, 0.1f, nullptr))
				{
					Test->AddError(TEXT("공용 버블 입력용 무대 초기화 실패"));
					Finish();
					return true;
				}
				UMapActionBubbleWidget* FullBubble = nullptr;
				UPanelWidget* ActionCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas"));
				for (UWidget* RowWidget : ActionCanvas ? ActionCanvas->GetAllChildren() : TArray<UWidget*>())
				{
					UPanelWidget* ActionRow = Cast<UPanelWidget>(RowWidget);
					for (UWidget* Child : ActionRow ? ActionRow->GetAllChildren() : TArray<UWidget*>())
					{
						UMapActionBubbleWidget* Candidate = Cast<UMapActionBubbleWidget>(Child);
						if (Candidate && IsShown(Candidate) && Candidate->GetKind() == EMapActionBubbleKind::MineFull
							&& Candidate->GetCountry() == W.MineCountry) { FullBubble = Candidate; }
					}
				}
				if (!Test->TestTrue(TEXT("공용 버블 실제 포인터 탭"), ClickMapBubble(TransitionStage, FullBubble)))
				{
					Finish();
					return true;
				}
				Test->TestTrue(TEXT("중첩 공용 버블 탭으로 해당 국가 서랍 열림"),
					Panel->GetSelectedCountry() == W.MineCountry && Panel->IsDrawerOpen());
				StatePhase = 1;
				StateStartedAt = FPlatformTime::Seconds();
				return false;
			}
			UOverseasDioramaSubsystem* Diorama = GI && GI->GetWorld()
				? GI->GetWorld()->GetSubsystem<UOverseasDioramaSubsystem>() : nullptr;
			const auto& Pins = Panel->GetMedallions();
			const TArray<FCountryInfoTable> Countries = W.Tables->GetAllCountryInfos();
			TArray<TSharedPtr<FJsonValue>> MissingCountries;
			TArray<FString> MissingNames;
			int32 ReadyCountries = 0;
			for (const FCountryInfoTable& Row : Countries)
			{
				FDioramaStillInfo StillInfo;
				const bool bCached = Diorama && Diorama->GetMiniature(Row.CountryType, StillInfo);
				const UCountryNameWidget* Pin = Pins.FindRef(Row.CountryType);
				const bool bPinReady = Pin && Pin->HasMiniature();
				if (bCached && bPinReady)
				{
					++ReadyCountries;
					continue;
				}
				TSharedRef<FJsonObject> Missing = MakeShared<FJsonObject>();
				Missing->SetStringField(TEXT("country"), LabelCountry(Row.CountryType));
				Missing->SetBoolField(TEXT("cached"), bCached);
				Missing->SetBoolField(TEXT("pin_exists"), Pin != nullptr);
				Missing->SetBoolField(TEXT("pin_has_miniature"), bPinReady);
				MissingCountries.Add(MakeShared<FJsonValueObject>(Missing));
				MissingNames.Add(LabelCountry(Row.CountryType));
			}
			UPanelWidget* BubbleCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas"));
			bool bClaim = false, bSell = false;
			for (UWidget* RowWidget : BubbleCanvas ? BubbleCanvas->GetAllChildren() : TArray<UWidget*>())
			{
				UPanelWidget* Row = Cast<UPanelWidget>(RowWidget);
				for (UWidget* Child : Row ? Row->GetAllChildren() : TArray<UWidget*>())
				{
					const UMapActionBubbleWidget* Bubble = Cast<UMapActionBubbleWidget>(Child);
					if (!Bubble || !IsShown(Bubble)) { continue; }
					bClaim |= Bubble->GetKind() == EMapActionBubbleKind::Claim;
					bSell |= Bubble->GetKind() == EMapActionBubbleKind::Sell && Bubble->GetCountry() == SalePort;
				}
			}
			const bool bMiniatures = Countries.Num() == 10 && Pins.Num() == 10 && ReadyCountries == 10;
			if (!bMiniatures || bClaim || bSell)
			{
				if (FPlatformTime::Seconds() - StartedAt < 30.0) { return false; }
				const FString Diagnostic = FString::Printf(
					TEXT("LabelOverlap 30s warmup timeout: ready=%d/%d pins=%d claim=%d sell=%d missing=%s"),
					ReadyCountries, Countries.Num(), Pins.Num(), bClaim, bSell, *FString::Join(MissingNames, TEXT(",")));
				Test->AddError(Diagnostic);
				const FString Dir = FPaths::ConvertRelativePathToFull(
					FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task9/label_overlap"));
				IFileManager::Get().MakeDirectory(*Dir, true);
				TSharedRef<FJsonObject> Prereq = MakeShared<FJsonObject>();
				Prereq->SetNumberField(TEXT("country_count"), Countries.Num());
				Prereq->SetNumberField(TEXT("pin_count"), Pins.Num());
				Prereq->SetNumberField(TEXT("ready_countries"), ReadyCountries);
				Prereq->SetArrayField(TEXT("missing_countries"), MissingCountries);
				Prereq->SetBoolField(TEXT("claim_bubble"), bClaim);
				Prereq->SetBoolField(TEXT("sell_bubble"), bSell);
				FString Json;
				FJsonSerializer::Serialize(Prereq, TJsonWriterFactory<>::Create(&Json));
				FFileHelper::SaveStringToFile(Json, *(Dir / TEXT("prerequisites.json")),
					FFileHelper::EEncodingOptions::ForceUTF8);
				Finish();
				return true;
			}
			if (!bRenderWarmed)
			{
#if WITH_EDITOR
				TArray<TSharedPtr<FJsonValue>> MaterialRows;
				for (const TCHAR* MaterialName : { TEXT("M_UI_BubbleShell") })
				{
					const FString MaterialPath = FString(TEXT("/Game/CompanyGrowth/UI/Materials/")) + MaterialName;
					UMaterial* Material = LoadObject<UMaterial>(nullptr, *MaterialPath);
					FMaterialResource* Resource = Material ? Material->GetMaterialResource(GMaxRHIFeatureLevel) : nullptr;
					if (Resource) { Resource->FinishCompilation(); }
					const bool bWasIncomplete = !Resource || !Resource->IsGameThreadShaderMapComplete();
					if (Material && bWasIncomplete)
					{
						FMaterialUpdateContext UpdateContext;
						UpdateContext.AddMaterial(Material);
						Material->ForceRecompileForRendering(EMaterialShaderPrecompileMode::Synchronous);
						Resource = Material->GetMaterialResource(GMaxRHIFeatureLevel);
						if (Resource) { Resource->FinishCompilation(); }
					}
					const bool bComplete = Resource && Resource->IsGameThreadShaderMapComplete();
					Test->TestTrue(FString::Printf(TEXT("Capture shader complete: %s"), MaterialName), bComplete);
					TSharedRef<FJsonObject> MaterialRow = MakeShared<FJsonObject>();
					MaterialRow->SetStringField(TEXT("material"), MaterialPath);
					MaterialRow->SetBoolField(TEXT("was_incomplete"), bWasIncomplete);
					MaterialRow->SetBoolField(TEXT("complete"), bComplete);
					MaterialRows.Add(MakeShared<FJsonValueObject>(MaterialRow));
				}
				FlushRenderingCommands();
				TSharedRef<FJsonObject> MaterialReport = MakeShared<FJsonObject>();
				MaterialReport->SetArrayField(TEXT("materials"), MaterialRows);
				FString MaterialJson;
				FJsonSerializer::Serialize(MaterialReport, TJsonWriterFactory<>::Create(&MaterialJson));
				const FString MaterialDir = FPaths::ConvertRelativePathToFull(
					FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task9/label_overlap"));
				IFileManager::Get().MakeDirectory(*MaterialDir, true);
				FFileHelper::SaveStringToFile(MaterialJson, *(MaterialDir / TEXT("capture_materials.json")), FFileHelper::EEncodingOptions::ForceUTF8);
#endif
				for (const int32 Width : CaptureWidths)
				{
					FStage Warm;
					if (Warm.Init(Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight))) { Warm.Draw(6, 0.1f, nullptr); }
					Warm.Detach();
				}
				bRenderWarmed = true;
				RenderWarmStartedAt = FPlatformTime::Seconds();
				return false;
			}
			if (FPlatformTime::Seconds() - RenderWarmStartedAt < 0.25) { return false; }
			Capture();
			bBaseCaptured = true;
			return false;
		}

	private:
		bool UpdateSupplemental()
		{
			if (!TransitionStage.Window.IsValid()
				&& !TransitionStage.Init(Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight)))
			{
				Test->AddError(TEXT("보조 상태 전환용 오프스크린 렌더 초기화 실패"));
				Finish();
				return true;
			}
			if (!TransitionStage.Draw(1, 0.016f, nullptr))
			{
				Test->AddError(TEXT("보조 상태 전환용 오프스크린 렌더 실패"));
				Finish();
				return true;
			}
			const double Elapsed = FPlatformTime::Seconds() - StateStartedAt;
			if (StatePhase == 1)
			{
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				if ((!Panel->IsDrawerOpen() || !Detail || !Detail->IsActivated() || Elapsed < 0.8) && Elapsed < 5.0)
				{
					return false;
				}
				if (!Panel->IsDrawerOpen() || !Detail || !Detail->IsActivated())
				{
					ReportSupplementalState(TEXT("핀 클릭 뒤 국가 서랍이 5초 안에 활성화되지 않았습니다"));
					Finish();
					return true;
				}
				CaptureSupplemental(TEXT("drawer_open"), true);
				UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(Detail, TEXT("PanelHeader"));
				UCloseButtonWidget* CloseWidget = Header ? Header->GetCloseButton() : nullptr;
				UButton* CloseBtn = Named<UButton>(CloseWidget, TEXT("CloseBtn"));
				if (!Test->TestTrue(TEXT("서랍 헤더의 실제 X 버튼이 표시됨"),
					CloseWidget && CloseBtn && IsShown(CloseWidget) && IsShown(CloseBtn)))
				{
					Finish();
					return true;
				}
				CloseBtn->OnClicked.Broadcast();
				StatePhase = 2;
				StateStartedAt = FPlatformTime::Seconds();
				return false;
			}
			if (StatePhase == 2)
			{
				// 서랍 제거 뒤에도 디오라마와 지도 포커스의 복귀가 이어진다.
				if ((Panel->IsDrawerOpen() || !IsOverviewRestored()) && Elapsed < 5.0) { return false; }
				if (Panel->IsDrawerOpen() || !IsOverviewRestored())
				{
					ReportSupplementalState(TEXT("헤더 X 콜백 뒤 서랍·지도·디오라마 복귀가 5초 안에 끝나지 않았습니다"));
					Finish();
					return true;
				}
				if (!Test->TestTrue(TEXT("헤더 X 콜백 뒤 서랍만 닫히고 지도 활성"),
					!Panel->IsDrawerOpen() && Panel->IsActivated()))
				{
					ReportSupplementalState(TEXT("헤더 X 콜백 뒤 지도 상태 불일치"));
					Finish();
					return true;
				}
				Test->TestTrue(TEXT("실제 모두 받기 API가 보상을 수령"), OverseasActions::ClaimAll(GI) > 0);
				StatePhase = 3;
				StateStartedAt = FPlatformTime::Seconds();
				return false;
			}
			const int32 Pending = OverseasActions::CountAllPending(GI);
			UWidget* ClaimAll = Named<UWidget>(Panel.Get(), TEXT("ClaimAllButton"));
			if ((Pending > 0 || IsShown(ClaimAll)) && Elapsed < 5.0) { return false; }
			const bool bNoReward = Pending == 0 && !IsShown(ClaimAll)
				&& !MapBubbles::ShouldShowClaimAll(Pending, Panel->IsDrawerOpen());
			if (!Test->TestTrue(TEXT("모두 받은 뒤 대기 보상 0·ClaimAll 숨김"), bNoReward))
			{
				ReportSupplementalState(TEXT("모두 받은 뒤 보상 상태 불일치"));
				Finish();
				return true;
			}
			FStage EmptySeaStage;
			FVector2D SeaPoint = FVector2D::ZeroVector;
			const bool bSeaRendered = EmptySeaStage.Init(Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight))
				&& EmptySeaStage.Draw(6, 0.1f, nullptr);
			const bool bSeaClicked = bSeaRendered && ClickEmptySea(EmptySeaStage, SeaPoint);
			const bool bSelectionCleared = bSeaClicked && EmptySeaStage.Draw(6, 0.1f, nullptr)
				&& Panel->GetSelectedCountry() == ECountryType::None && !Panel->IsDrawerOpen();
			EmptySeaStage.Detach();
			if (!Test->TestTrue(TEXT("모두 받은 뒤 실제 빈 바다 탭으로 기본 지도 선택 해제"), bSelectionCleared))
			{
				ReportSupplementalState(TEXT("모두 받은 뒤 빈 바다 탭으로 기본 지도 선택을 해제하지 못했습니다"));
				Finish();
				return true;
			}
			CaptureSupplemental(TEXT("no_reward"), false);
			for (const auto& Pair : Panel->GetMedallions())
			{
				const UCanvasPanelSlot* PinSlot = Pair.Value ? Cast<UCanvasPanelSlot>(Pair.Value->Slot) : nullptr;
				const FVector2D* Initial = DefaultPinPositions.Find(Pair.Key);
				Test->TestTrue(TEXT("서랍 복귀 후 기본 지도 핀 위치 복원"), PinSlot && Initial
					&& PinSlot->GetPosition().Equals(*Initial, 0.5));
			}
			CheckEmptyFlag();
			Finish();
			return true;
		}

		void CheckEmptyFlag()
		{
			UCountryNameWidget* Pin = Panel->GetMedallions().FindRef(W.FactoryCountry);
			if (!Test->TestNotNull(TEXT("빈 국기 검사 국가"), Pin)) { return; }
			Pin->SetCountryFlag(nullptr);
			for (const int32 Width : CaptureWidths)
			{
				FStage Stage;
				FImage Frame;
				if (Stage.Init(Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight)) && Stage.Draw(3, 0.1f, &Frame))
				{
					const FVector2D Origin = Panel->GetRootWidget()->GetCachedGeometry().GetAbsolutePosition();
					const FBox2 Name = RenderBoxOf(Named<UWidget>(Pin, TEXT("NameText")), Origin);
					const FBox2 Row = RenderBoxOf(Named<UWidget>(Pin, TEXT("NameRow")), Origin);
					UWidget* FlagSize = Named<UWidget>(Pin, TEXT("FlagSize"));
					Test->TestTrue(TEXT("국기 없음은 고정 상자까지 Collapsed"), FlagSize && FlagSize->GetVisibility() == ESlateVisibility::Collapsed);
					Test->TestTrue(TEXT("빈 국기에 이름 앞 여백이 남지 않음"), Row.bValid && Name.bValid && FMath::IsNearlyEqual(Row.W, Name.W, 0.5));
				}
				else { Test->AddError(TEXT("빈 국기 상태 실제 렌더 실패")); }
				Stage.Detach();
			}
			bool bCountryOk = false;
			const FCountryInfoTable Row = W.Tables->GetCountryInfo(W.FactoryCountry, bCountryOk);
			Pin->SetCountryFlag(bCountryOk ? Row.FlagIcon.LoadSynchronous() : nullptr);
		}

		bool IsOverviewRestored() const
		{
			const UWidget* View = Named<UWidget>(Panel.Get(), TEXT("DioramaView"));
			const UWidget* Map = Named<UWidget>(Panel.Get(), TEXT("MapTable"));
			const UOverseasDioramaSubsystem* Diorama = GI && GI->GetWorld()
				? GI->GetWorld()->GetSubsystem<UOverseasDioramaSubsystem>() : nullptr;
			return View && Map && Diorama && !IsShown(View) && !Diorama->IsLiveView()
				&& FMath::IsNearlyEqual(Map->GetRenderOpacity(), 1.0f)
				&& !Panel->IsFocusAnimating() && FMath::IsNearlyEqual(Panel->GetAppliedFocusScale(), 1.0f)
				&& Panel->GetAppliedFocusTranslation().IsNearlyZero(0.5);
		}

		void CaptureSupplemental(const TCHAR* StateName, bool bExpectDrawer)
		{
			TransitionStage.Detach();
			const FString Dir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task9/label_overlap"));
			IFileManager::Get().MakeDirectory(*Dir, true);
			TSharedRef<FJsonObject> StateJson = MakeShared<FJsonObject>();
			for (const int32 Width : CaptureWidths)
			{
				FStage Stage;
				FImage Frame;
				const bool bRendered = Stage.Init(Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight))
					&& Stage.Draw(6, 0.1f, &Frame);
				Test->TestTrue(FString::Printf(TEXT("%s %d: 실제 렌더"), StateName, Width), bRendered);
				if (bRendered)
				{
					const FString PNG = Dir / FString::Printf(TEXT("map_%s_%d.png"), StateName, Width);
					Test->TestTrue(FString::Printf(TEXT("%s %d: PNG 저장"), StateName, Width), SavePNG(Frame, PNG));
					const UWidget* Root = Panel->GetRootWidget();
					const FVector2D Origin = Root ? Root->GetCachedGeometry().GetAbsolutePosition() : FVector2D::ZeroVector;
					const FBox2 Viewport = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("MapViewport")), Origin);
					const FBox2 ClaimAll = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("ClaimAllButton")), Origin);
					const FBox2 Drawer = RenderBoxOf(ActiveDetail(Panel.Get()), Origin);
					Test->TestTrue(FString::Printf(TEXT("%s %d: 지도 뷰포트"), StateName, Width), Viewport.bValid);
					Test->TestTrue(FString::Printf(TEXT("%s %d: 서랍 표시 계약"), StateName, Width),
						Panel->IsDrawerOpen() == bExpectDrawer && Drawer.bValid == bExpectDrawer);
					const int32 Pending = OverseasActions::CountAllPending(GI);
					Test->TestTrue(FString::Printf(TEXT("%s %d: 대기 보상 상태"), StateName, Width),
						bExpectDrawer ? Pending > 0 : Pending == 0);
					Test->TestFalse(FString::Printf(TEXT("%s %d: ClaimAll 판정"), StateName, Width),
						MapBubbles::ShouldShowClaimAll(Pending, Panel->IsDrawerOpen()));
					Test->TestFalse(FString::Printf(TEXT("%s %d: ClaimAll 실제 표시"), StateName, Width), ClaimAll.bValid);
					for (const TCHAR* PartName : { TEXT("ClaimAllHost"), TEXT("ClaimAllIcon"), TEXT("ClaimAllBadge"), TEXT("ClaimAllGroundShadow") })
					{
						Test->TestFalse(FString::Printf(TEXT("%s %d: %s 함께 숨김"), StateName, Width, PartName),
							IsShown(Named<UWidget>(Panel.Get(), PartName)));
					}
					TSharedRef<FJsonObject> WidthJson = MakeShared<FJsonObject>();
					WidthJson->SetStringField(TEXT("png"), PNG);
					WidthJson->SetNumberField(TEXT("pending"), Pending);
					WidthJson->SetBoolField(TEXT("drawer_open"), Panel->IsDrawerOpen());
					WidthJson->SetBoolField(TEXT("overview_restored"), IsOverviewRestored());
					if (!bExpectDrawer)
					{
						Test->TestTrue(FString::Printf(TEXT("no_reward %d: 디오라마·포커스 복귀 완료"), Width), IsOverviewRestored());
					}
					WidthJson->SetObjectField(TEXT("viewport"), RenderBoxJson(Viewport));
					WidthJson->SetObjectField(TEXT("drawer"), RenderBoxJson(Drawer));
					WidthJson->SetObjectField(TEXT("claim_all"), RenderBoxJson(ClaimAll));
					TArray<TSharedPtr<FJsonValue>> ProgressStates;
					TArray<TSharedPtr<FJsonValue>> ProgressCollisions;
					for (const auto& PinPair : Panel->GetMedallions())
					{
						UCountryNameWidget* Pin = PinPair.Value.Get();
						UProgressBar* Bar = Named<UProgressBar>(Pin, TEXT("ProductionProgressBar"));
						const FBox2 BarBounds = RenderBoxOf(Bar, Origin);
						const FBox2 RimBounds = RenderBoxOf(Named<UWidget>(Pin, TEXT("ProductionProgressRim")), Origin);
						float Expected = 0.0f;
						const bool bHasProgress = OverseasActions::GetProductionProgress(GI, PinPair.Key, Expected);
						if (!bExpectDrawer)
						{
							Test->TestTrue(TEXT("수령 후 광산/가동 라인 막대 복원·빈 공장 숨김"),
								BarBounds.bValid == bHasProgress && (!bHasProgress || (Bar && FMath::IsNearlyEqual(Bar->GetPercent(), Expected, 0.02f))));
						}
						TSharedRef<FJsonObject> Progress = MakeShared<FJsonObject>();
						Progress->SetStringField(TEXT("country"), LabelCountry(PinPair.Key));
						Progress->SetObjectField(TEXT("bounds"), RenderBoxJson(BarBounds));
						Progress->SetObjectField(TEXT("rim"), RenderBoxJson(RimBounds));
						Progress->SetNumberField(TEXT("percent"), Bar ? Bar->GetPercent() : -1.0f);
						ProgressStates.Add(MakeShared<FJsonValueObject>(Progress));
						UPanelWidget* BubbleCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas"));
						for (UWidget* BubbleRowWidget : BubbleCanvas->GetAllChildren())
						{
							UPanelWidget* BubbleRow = Cast<UPanelWidget>(BubbleRowWidget);
							if (!BubbleRow || !IsShown(BubbleRow)) { continue; }
							for (UWidget* BubbleWidget : BubbleRow->GetAllChildren())
							{
								UMapActionBubbleWidget* Bubble = Cast<UMapActionBubbleWidget>(BubbleWidget);
								if (!Bubble || !IsShown(Bubble)) { continue; }
								const FBox2 BubbleBounds = MapBubbleVisibleBounds(Bubble, Origin);
								const double Area = RenderOverlap(RimBounds, BubbleBounds);
								Test->TestTrue(FString::Printf(TEXT("%s %d: %s 진행막대와 %s 말풍선 비중첩 (%.3f)"),
									StateName, Width, *LabelCountry(PinPair.Key), *LabelCountry(Bubble->GetCountry()), Area), Area == 0.0);
								if (Area > 0.0)
								{
									TSharedRef<FJsonObject> Collision = MakeShared<FJsonObject>();
									Collision->SetStringField(TEXT("country"), LabelCountry(PinPair.Key));
									Collision->SetStringField(TEXT("bubble_country"), LabelCountry(Bubble->GetCountry()));
									Collision->SetNumberField(TEXT("area"), Area);
									ProgressCollisions.Add(MakeShared<FJsonValueObject>(Collision));
								}
							}
						}
					}
					WidthJson->SetArrayField(TEXT("production"), ProgressStates);
					WidthJson->SetArrayField(TEXT("production_collisions"), ProgressCollisions);
					StateJson->SetObjectField(FString::FromInt(Width), WidthJson);
				}
				Stage.Detach();
			}
			FString Json;
			FJsonSerializer::Serialize(StateJson, TJsonWriterFactory<>::Create(&Json));
			Test->TestTrue(FString::Printf(TEXT("%s: 상태 JSON 저장"), StateName), FFileHelper::SaveStringToFile(
				Json, *(Dir / FString::Printf(TEXT("map_%s.json"), StateName)), FFileHelper::EEncodingOptions::ForceUTF8));
		}

		void Finish()
		{
			if (bFinished) { return; }
			bFinished = true;
			TransitionStage.Detach();
			if (Panel.IsValid() && Panel->IsActivated()) { Panel->DeactivateWidget(); }
			AMainMapPlayerController* PC = GI && GI->GetWorld()
				? Cast<AMainMapPlayerController>(GI->GetWorld()->GetFirstPlayerController()) : nullptr;
			Test->TestTrue(TEXT("LabelOverlap 종료 입력 모드 Normal"),
				PC && PC->GetCurrentInputMode() == EInputMode::Normal);
			Backup.Restore(GI);
		}

		void ReportSupplementalState(const TCHAR* Reason)
		{
			const UCommonActivatableWidget* ActiveDrawer = Panel.IsValid() ? Panel->GetActiveDrawerWidget() : nullptr;
			const UCommonActivatableWidgetStack* DrawerStack = Panel.IsValid()
				? Named<UCommonActivatableWidgetStack>(Panel.Get(), TEXT("DrawerStack")) : nullptr;
			const AMainMapPlayerController* PC = GI && GI->GetWorld()
				? Cast<AMainMapPlayerController>(GI->GetWorld()->GetFirstPlayerController()) : nullptr;
			Test->AddError(FString::Printf(
				TEXT("%s: drawer_open=%d panel_active=%d drawer_active=%d stack_count=%d input_mode=%d"),
				Reason, Panel.IsValid() && Panel->IsDrawerOpen(), Panel.IsValid() && Panel->IsActivated(),
				ActiveDrawer && ActiveDrawer->IsActivated(), DrawerStack ? DrawerStack->GetNumWidgets() : -1,
				PC ? static_cast<int32>(PC->GetCurrentInputMode()) : -1));
		}

		int32 ExpectedMineFullCount(ECountryType Selected) const
		{
			int32 Count = 0;
			for (const auto& Pair : Panel->GetMedallions())
			{
				const bool bSelectedClaim = Pair.Key == Selected && OverseasActions::CountPending(GI, Pair.Key) > 0;
				Count += W.MineMgr->IsCountryAnyFull(Pair.Key) && !bSelectedClaim ? 1 : 0;
			}
			return Count;
		}


		bool ClickMapBubble(FStage& Stage, UMapActionBubbleWidget* Bubble)
		{
			if (!Bubble || !Stage.Grid) { return false; }
			UWidget* Shell = Named<UWidget>(Bubble->GetBubbleVisual(), TEXT("BGImage"));
			if (!Shell) { return false; }
			const FGeometry& Geo = Shell->GetCachedGeometry();
			const FVector2D At = Geo.LocalToAbsolute(Geo.GetLocalSize() * 0.5);
			const uint32 User = static_cast<uint32>(FSlateApplication::Get().GetUserIndexForMouse());
			TArray<FWidgetAndPointer> Widgets = Stage.Grid->GetBubblePath(At, 0.0f, false, User);
			FWidgetPath Path(MoveTemp(Widgets));
			if (!Test->TestTrue(TEXT("공용 버블 중앙 히트는 바깥 지도 행동 버튼"), Path.IsValid()
				&& PathContains(Path, Bubble) && !PathContains(Path, Bubble->GetBubbleVisual()))) { return false; }
			TSet<FKey> Pressed;
			Pressed.Add(EKeys::LeftMouseButton);
			const uint32 Pointer = FSlateApplicationBase::CursorPointerIndex;
			const FPointerEvent Move(User, Pointer, At, At - FVector2D(1.0, 0.0), GNoButtons, EKeys::Invalid, 0.0f, FModifierKeysState());
			FSlateApplication::Get().RoutePointerMoveEvent(Path, Move, false);
			const FPointerEvent Down(User, Pointer, At, At, Pressed, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			const FPointerEvent Up(User, Pointer, At, At, GNoButtons, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			const bool bHandled = FSlateApplication::Get().RoutePointerDownEvent(Path, Down).IsEventHandled();
			FSlateApplication::Get().RoutePointerUpEvent(Path, Up);
			return bHandled;
		}
		bool ClickEmptySea(FStage& Stage, FVector2D& SeaPoint)
		{
			UWidget* MapViewport = Named<UWidget>(Panel.Get(), TEXT("MapViewport"));
			FWidgetPath EmptyPath;
			SeaPoint = FVector2D::ZeroVector;
			const uint32 User = static_cast<uint32>(FSlateApplication::Get().GetUserIndexForMouse());
			if (MapViewport && Stage.Grid)
			{
				const FGeometry& Geo = MapViewport->GetCachedGeometry();
				for (const double Y : { 0.35, 0.5, 0.65, 0.8 })
				{
					for (const double X : { 0.18, 0.3, 0.42, 0.54, 0.66, 0.78, 0.9 })
					{
						const FVector2D At = Geo.LocalToAbsolute(Geo.GetLocalSize() * FVector2D(X, Y));
						const auto Covers = [&At](const FBox2& B)
						{
							return B.bValid && At.X >= B.L && At.X <= B.R() && At.Y >= B.T && At.Y <= B.B();
						};
						bool bOverVisual = Covers(BoxOf(Named<UWidget>(Panel.Get(), TEXT("ClaimAllButton"))));
						for (const auto& Pair : Panel->GetMedallions())
						{
							UCountryNameWidget* Pin = Pair.Value.Get();
							bOverVisual |= Covers(BoxOf(Named<UWidget>(Pin, TEXT("MiniatureImage"))))
								|| Covers(BoxOf(Named<UWidget>(Pin, TEXT("StatusPlate"))))
								|| Covers(BoxOf(Named<UWidget>(Pin, TEXT("ClaimReadyHost"))));
						}
						if (bOverVisual) { continue; }
						TArray<FWidgetAndPointer> Widgets = Stage.Grid->GetBubblePath(At, 0.0f, false, User);
						FWidgetPath Candidate(MoveTemp(Widgets));
						if (Candidate.IsValid() && PathContains(Candidate, Panel.Get())
							&& PathContains(Candidate, MapViewport) && !PathHasButton(Candidate))
						{
							EmptyPath = MoveTemp(Candidate);
							SeaPoint = At;
							break;
						}
					}
					if (EmptyPath.IsValid()) { break; }
				}
			}
			if (!Test->TestTrue(TEXT("빈 바다 실제 히트 경로는 지도 뷰포트·패널이며 버튼이 아님"), EmptyPath.IsValid()))
			{
				return false;
			}
			TSet<FKey> Pressed;
			Pressed.Add(EKeys::LeftMouseButton);
			const uint32 Pointer = FSlateApplicationBase::CursorPointerIndex;
			const FPointerEvent Down(User, Pointer, SeaPoint, SeaPoint, Pressed,
				EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			const FPointerEvent Up(User, Pointer, SeaPoint, SeaPoint, GNoButtons,
				EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			const bool bHandled = FSlateApplication::Get().RoutePointerDownEvent(EmptyPath, Down).IsEventHandled();
			Test->TestTrue(TEXT("빈 바다 Slate pointer down 처리"), bHandled);
			FSlateApplication::Get().RoutePointerUpEvent(EmptyPath, Up);
			return bHandled;
		}

		bool CaptureSelections()
		{
			const FString Dir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task9/label_overlap"));
			IFileManager::Get().MakeDirectory(*Dir, true);
			const ECountryType Selections[] = { ECountryType::Korea, ECountryType::China,
				ECountryType::Japan, ECountryType::Canada, ECountryType::Australia,
				ECountryType::SouthAfrica, ECountryType::USA };
			if (SelectionIndex < static_cast<int32>(UE_ARRAY_COUNT(Selections)))
			{
				const ECountryType Selected = Selections[SelectionIndex];
				UCountryNameWidget* SelectedPin = Panel->GetMedallions().FindRef(Selected);
				if (SelectionPhase == 0)
				{
					if (!Test->TestTrue(FString::Printf(TEXT("%s 실제 핀 단일 클릭"), *LabelCountry(Selected)),
						SelectedPin && CallNoArg(SelectedPin, TEXT("HandleButtonClicked"))))
					{
						Finish();
						return true;
					}
					SelectionPhase = 1;
					SelectionStartedAt = FPlatformTime::Seconds();
					return false;
				}
				if (SelectionPhase == 1 || SelectionPhase == 2)
				{
					if (!TransitionStage.Window.IsValid()
						&& !TransitionStage.Init(Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight)))
					{
						ReportSupplementalState(TEXT("선택 국가 전환용 렌더 초기화 실패"));
						Finish();
						return true;
					}
					if (!TransitionStage.Draw(1, 0.016f, nullptr))
					{
						ReportSupplementalState(TEXT("선택 국가 전환용 렌더 실패"));
						Finish();
						return true;
					}
					const double Elapsed = FPlatformTime::Seconds() - SelectionStartedAt;
					if (SelectionPhase == 1)
					{
						UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
						UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(Detail, TEXT("PanelHeader"));
						UCloseButtonWidget* CloseWidget = Header ? Header->GetCloseButton() : nullptr;
						UButton* CloseBtn = Named<UButton>(CloseWidget, TEXT("CloseBtn"));
						const bool bReady = Panel->IsDrawerOpen() && Detail && Detail->IsActivated()
							&& CloseBtn && IsShown(CloseWidget) && IsShown(CloseBtn) && HasGeometry(CloseBtn);
						if (!bReady && Elapsed < 5.0) { return false; }
						if (!bReady || Panel->GetSelectedCountry() != Selected)
						{
							ReportSupplementalState(TEXT("핀 단일 클릭 뒤 선택 국가 서랍·헤더 X가 5초 안에 활성화되지 않았습니다"));
							Finish();
							return true;
						}
						Test->TestTrue(TEXT("단일 클릭은 그 나라를 고르고 서랍을 연다"),
							Panel->GetSelectedCountry() == Selected && Panel->IsDrawerOpen() && Detail->IsActivated());
						CloseBtn->OnClicked.Broadcast();
						SelectionPhase = 2;
						SelectionStartedAt = FPlatformTime::Seconds();
						return false;
					}
					const bool bRestored = !Panel->IsDrawerOpen() && IsOverviewRestored()
						&& Panel->GetSelectedCountry() == Selected;
					if (!bRestored && Elapsed < 5.0) { return false; }
					if (!bRestored)
					{
						ReportSupplementalState(TEXT("헤더 X 뒤 선택 유지·지도/디오라마 복귀가 5초 안에 끝나지 않았습니다"));
						Finish();
						return true;
					}
					TransitionStage.Detach();
					SelectionPhase = 3;
				}
				Test->TestTrue(TEXT("서랍을 닫아도 고른 나라가 남는다"), Panel->GetSelectedCountry() == Selected);
				TSharedRef<FJsonObject> SelectionJson = MakeShared<FJsonObject>();
				for (const int32 Width : CaptureWidths)
				{
				FStage Stage;
				FImage Frame;
				const bool bRendered = Stage.Init(Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight))
					&& Stage.Draw(6, 0.1f, &Frame);
				if (!Test->TestTrue(FString::Printf(TEXT("%s %d 실제 선택 렌더"), *LabelCountry(Selected), Width), bRendered))
				{
					Stage.Detach();
					continue;
				}
				const FString PNG = Dir / FString::Printf(TEXT("map_selected_%s_%d.png"), *LabelCountry(Selected), Width);
				Test->TestTrue(TEXT("선택 PNG 저장"), SavePNG(Frame, PNG));
				const UWidget* Root = Panel->GetRootWidget();
				const FVector2D Origin = Root ? Root->GetCachedGeometry().GetAbsolutePosition() : FVector2D::ZeroVector;
				const FBox2 Viewport = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("MapViewport")), Origin);
				TArray<FMapLabelItem> Labels;
				TArray<TSharedPtr<FJsonValue>> CountryJson;
				int32 VisibleTagCount = 0;
				for (const auto& Pair : Panel->GetMedallions())
				{
					UCountryNameWidget* Pin = Pair.Value.Get();
					FMapLabelItem Item;
					Item.Country = Pair.Key;
					Item.Label = RenderBoxOf(Named<UWidget>(Pin, TEXT("StatusPlate")), Origin);
					Item.Tag = RenderBoxOf(Named<UWidget>(Pin, TEXT("TagRow")), Origin);
					Item.Miniature = RenderBoxOf(Named<UWidget>(Pin, TEXT("MiniatureImage")), Origin);
					Item.Content = MiniatureContentBoxOf(Pin, Origin);
					Item.Production = RenderBoxOf(Named<UWidget>(Pin, TEXT("ProductionProgressRim")), Origin);
					Item.ReadyMarker = RenderBoxOf(Named<UWidget>(Pin, TEXT("ClaimReadyHost")), Origin);
					const bool bSelected = Pair.Key == Selected;
					const bool bPending = OverseasActions::CountPending(GI, Pair.Key) > 0;
					Test->TestFalse(TEXT("선택 지도 모든 구 AlertDot 숨김"),
						IsShown(Named<UWidget>(Pin, TEXT("AlertDot"))));
					Test->TestTrue(TEXT("선택 상태와 핀 상태 일치"), Pin && Pin->GetSelected() == bSelected);
					Test->TestTrue(TEXT("선택한 생산 국가만 상세 태그 표시"),
						Item.Tag.bValid == (bSelected && Pin && Pin->GetTagCount() > 0));
					Test->TestTrue(TEXT("미선택 수령 표시56x56"),
						Item.ReadyMarker.bValid == (bPending && !bSelected)
						&& (!Item.ReadyMarker.bValid || (FMath::IsNearlyEqual(Item.ReadyMarker.W, 56.0, 0.5)
							&& FMath::IsNearlyEqual(Item.ReadyMarker.H, 56.0, 0.5))));
					UImage* ReadyIcon = Named<UImage>(Pin, TEXT("ClaimReadyIcon"));
					const FBox2 ReadyIconBox = RenderBoxOf(ReadyIcon, Origin);
					Test->TestTrue(TEXT("미선택 수령 아이콘 hub_collect 36x36"),
						ReadyIconBox.bValid == Item.ReadyMarker.bValid
						&& (!ReadyIconBox.bValid || (ReadyIcon && ReadyIcon->GetBrush().GetResourceObject()
							&& ReadyIcon->GetBrush().GetResourceObject()->GetPathName().Contains(TEXT("/HubDock/hub_collect."))
							&& FMath::IsNearlyEqual(ReadyIconBox.W, 36.0, 0.5)
							&& FMath::IsNearlyEqual(ReadyIconBox.H, 36.0, 0.5))));
					Test->TestTrue(TEXT("수령 대기 중 생산 막대 숨김"), !bPending || !Item.Production.bValid);
					Test->TestTrue(TEXT("미니어처 최대168x124"), Item.Miniature.bValid
						&& Item.Miniature.W <= 168.5 && Item.Miniature.H <= 124.5);
					UCommonTextBlock* NameText = Named<UCommonTextBlock>(Pin, TEXT("NameText"));
					if (bSelected)
					{
						const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("FFE08A")));
						Test->TestTrue(TEXT("선택 이름 금색"), NameText
							&& NameText->GetColorAndOpacity().GetSpecifiedColor().Equals(Gold, 0.02f));
						if (UPanelWidget* TagRow = Named<UPanelWidget>(Pin, TEXT("TagRow")))
						{
							for (UWidget* TagChild : TagRow->GetAllChildren())
							{
								UMapIndustryTagWidget* Tag = Cast<UMapIndustryTagWidget>(TagChild);
								if (!Tag || !IsShown(Tag)) { continue; }
								++VisibleTagCount;
								UCommonTextBlock* TagText = Named<UCommonTextBlock>(Tag, TEXT("LabelText"));
								Test->TestTrue(TEXT("선택 태그20pt"), TagText && TagText->GetFont().Size == 20);
								if (UPanelWidget* IconRow = Named<UPanelWidget>(Tag, TEXT("IconRow")))
								{
									for (UWidget* Icon : IconRow->GetAllChildren())
									{
										if (!IsShown(Icon)) { continue; }
										const FBox2 IconBox = RenderBoxOf(Icon, Origin);
										Test->TestTrue(TEXT("선택 태그 아이콘34x34"), IconBox.bValid
											&& FMath::IsNearlyEqual(IconBox.W, 34.0, 0.5)
											&& FMath::IsNearlyEqual(IconBox.H, 34.0, 0.5));
									}
								}
							}
						}
					}
					Item.VisualLabel = Item.Label;
					for (const FBox2 Part : { Item.Tag })
					{
						if (!Part.bValid) { continue; }
						const double L = FMath::Min(Item.VisualLabel.L, Part.L);
						const double T = FMath::Min(Item.VisualLabel.T, Part.T);
						const double R = FMath::Max(Item.VisualLabel.R(), Part.R());
						const double B = FMath::Max(Item.VisualLabel.B(), Part.B());
						Item.VisualLabel.bValid = true;
						Item.VisualLabel.L = L;
						Item.VisualLabel.T = T;
						Item.VisualLabel.W = R - L;
						Item.VisualLabel.H = B - T;
					}
					Test->TestTrue(TEXT("선택 상태 이름표가 뷰포트 안에 있음"), Viewport.bValid && Item.VisualLabel.bValid
						&& Item.VisualLabel.L >= Viewport.L && Item.VisualLabel.T >= Viewport.T
						&& Item.VisualLabel.R() <= Viewport.R() && Item.VisualLabel.B() <= Viewport.B());
					Test->TestTrue(TEXT("수령 표식이 뷰포트 안에 있음"), !Item.ReadyMarker.bValid || (Viewport.bValid
						&& Item.ReadyMarker.L >= Viewport.L && Item.ReadyMarker.T >= Viewport.T
						&& Item.ReadyMarker.R() <= Viewport.R() && Item.ReadyMarker.B() <= Viewport.B()));
					TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
					C->SetStringField(TEXT("country"), LabelCountry(Pair.Key));
					C->SetObjectField(TEXT("label"), RenderBoxJson(Item.VisualLabel));
					C->SetObjectField(TEXT("miniature"), RenderBoxJson(Item.Miniature));
					C->SetObjectField(TEXT("content"), RenderBoxJson(Item.Content));
					C->SetObjectField(TEXT("marker"), RenderBoxJson(Item.ReadyMarker));
					C->SetObjectField(TEXT("production"), RenderBoxJson(Item.Production));
					C->SetBoolField(TEXT("selected"), bSelected);
					CountryJson.Add(MakeShared<FJsonValueObject>(C));
					Labels.Add(Item);
				}
				Test->TestTrue(TEXT("선택 지도 10개국"), Labels.Num() == 10);
				Test->TestTrue(TEXT("선택 상세 태그 수가 위젯과 일치"),
					VisibleTagCount == SelectedPin->GetTagCount());
				TArray<TSharedPtr<FJsonValue>> Collisions;
				auto CheckPair = [&](const TCHAR* Kind, const FString& A, const FBox2& AB,
					const FString& B, const FBox2& BB)
				{
					const double Area = RenderOverlap(AB, BB);
					if (Area > 0.0)
					{
						TSharedRef<FJsonObject> Collision = MakeShared<FJsonObject>();
						Collision->SetStringField(TEXT("kind"), Kind);
						Collision->SetStringField(TEXT("a"), A);
						Collision->SetStringField(TEXT("b"), B);
						Collision->SetNumberField(TEXT("area_px2"), Area);
						Collisions.Add(MakeShared<FJsonValueObject>(Collision));
					}
					Test->TestTrue(FString::Printf(TEXT("%s %d %s %s/%s 교차 %.2fpx2"),
						*LabelCountry(Selected), Width, Kind, *A, *B, Area), Area == 0.0);
				};
				for (int32 A = 0; A < Labels.Num(); ++A)
				{
					for (int32 B = A + 1; B < Labels.Num(); ++B)
					{
						CheckPair(TEXT("label_label"), LabelCountry(Labels[A].Country), Labels[A].VisualLabel,
							LabelCountry(Labels[B].Country), Labels[B].VisualLabel);
					}
					for (const FMapLabelItem& Other : Labels)
					{
						CheckPair(TEXT("label_miniature"), LabelCountry(Labels[A].Country), Labels[A].VisualLabel,
							LabelCountry(Other.Country), Other.Content);
						CheckPair(TEXT("progress_label"), LabelCountry(Labels[A].Country), Labels[A].Production,
							LabelCountry(Other.Country), Other.VisualLabel);
						CheckPair(TEXT("marker_label"), LabelCountry(Labels[A].Country), Labels[A].ReadyMarker,
							LabelCountry(Other.Country), Other.VisualLabel);
						if (Labels[A].Country != Other.Country)
						{
							CheckPair(TEXT("marker_miniature"), LabelCountry(Labels[A].Country), Labels[A].ReadyMarker,
								LabelCountry(Other.Country), Other.Content);
						}
					}
				}
				TArray<TSharedPtr<FJsonValue>> BubbleJson;
				int32 ClaimCount = 0, SellCount = 0, MineFullCount = 0;
				if (UPanelWidget* BubbleCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas")))
				{
					for (UWidget* RowWidget : BubbleCanvas->GetAllChildren())
					{
						UPanelWidget* Row = Cast<UPanelWidget>(RowWidget);
						for (UWidget* Child : Row ? Row->GetAllChildren() : TArray<UWidget*>())
						{
							UMapActionBubbleWidget* Bubble = Cast<UMapActionBubbleWidget>(Child);
							if (!Bubble || !IsShown(Bubble)) { continue; }
							const EMapActionBubbleKind Kind = Bubble->GetKind();
							ClaimCount += Kind == EMapActionBubbleKind::Claim ? 1 : 0;
							SellCount += Kind == EMapActionBubbleKind::Sell ? 1 : 0;
							MineFullCount += Kind == EMapActionBubbleKind::MineFull ? 1 : 0;
							Test->TestTrue(TEXT("선택 행동 또는 실제 가득 찬 광산 말풍선"),
								(Kind == EMapActionBubbleKind::Claim && Bubble->GetCountry() == Selected
									&& OverseasActions::CountPending(GI, Selected) > 0)
								|| (Kind == EMapActionBubbleKind::Sell && Bubble->GetCountry() == Selected
									&& Selected == SalePort)
								|| (Kind == EMapActionBubbleKind::MineFull && W.MineMgr->IsCountryAnyFull(Bubble->GetCountry())
									&& !(Bubble->GetCountry() == Selected && OverseasActions::CountPending(GI, Selected) > 0)));
							UBubbleElementWidget* Visual = Bubble->GetBubbleVisual();
							const FBox2 Body = RenderBoxOf(Named<UWidget>(Visual, TEXT("BGImage")), Origin);
							const FBox2 Shadow = RenderBoxOf(Named<UWidget>(Visual, TEXT("ShadowImg")), Origin);
							UImage* BubbleIcon = Named<UImage>(Visual, TEXT("IconImage"));
							const FBox2 Icon = RenderBoxOf(BubbleIcon, Origin);
							const bool bMissingMineIcon = Kind == EMapActionBubbleKind::MineFull
								&& BubbleIcon && !BubbleIcon->GetBrush().GetResourceObject();
							if (bMissingMineIcon)
							{
								Test->TestTrue(TEXT("자원 아이콘 없는 가득 상태는 아이콘을 접는다"),
									BubbleIcon->GetVisibility() == ESlateVisibility::Collapsed && !Icon.bValid);
							}
							const FBox2 Visible = MapBubbleVisibleBounds(Bubble, Origin);
							const FBox2 DecoratedBody = Visible;
							Test->TestTrue(TEXT("선택 말풍선 공용 셸·그림자·전체 경계"),
								Body.bValid && Shadow.bValid && (Icon.bValid || bMissingMineIcon) && Visible.bValid);
							Test->TestTrue(TEXT("선택 말풍선이 뷰포트 안에 있음"), Viewport.bValid
								&& Visible.L >= Viewport.L && Visible.T >= Viewport.T
								&& Visible.R() <= Viewport.R() && Visible.B() <= Viewport.B());
							for (const FMapLabelItem& Label : Labels)
							{
								CheckPair(TEXT("bubble_label"), LabelCountry(Bubble->GetCountry()), Visible,
									LabelCountry(Label.Country), Label.VisualLabel);
								CheckPair(TEXT("bubble_progress"), LabelCountry(Bubble->GetCountry()), Visible,
									LabelCountry(Label.Country), Label.Production);
								CheckPair(TEXT("bubble_marker"), LabelCountry(Bubble->GetCountry()), Visible,
									LabelCountry(Label.Country), Label.ReadyMarker);
								if (Label.Country != Bubble->GetCountry())
								{
									CheckPair(TEXT("bubble_miniature"), LabelCountry(Bubble->GetCountry()), Visible,
										LabelCountry(Label.Country), Label.Content);
								}
								else
								{
									CheckPair(TEXT("bubble_body_own_miniature"), LabelCountry(Bubble->GetCountry()), DecoratedBody,
										LabelCountry(Label.Country), Label.Content);
								}
							}
							TSharedRef<FJsonObject> B = MakeShared<FJsonObject>();
							B->SetStringField(TEXT("country"), LabelCountry(Bubble->GetCountry()));
							B->SetStringField(TEXT("kind"), Kind == EMapActionBubbleKind::Claim ? TEXT("claim")
								: Kind == EMapActionBubbleKind::Sell ? TEXT("sell") : TEXT("mine_full"));
							B->SetObjectField(TEXT("bounds"), RenderBoxJson(Visible));
							B->SetObjectField(TEXT("shell"), RenderBoxJson(Body));
							B->SetObjectField(TEXT("shadow"), RenderBoxJson(Shadow));
							B->SetObjectField(TEXT("touch"), RenderBoxJson(RenderBoxOf(Bubble, Origin)));
							AddMapBubbleVisualJson(B, Bubble);
							B->SetObjectField(TEXT("icon"), RenderBoxJson(Icon));
							BubbleJson.Add(MakeShared<FJsonValueObject>(B));
						}
					}
				}
				Test->TestTrue(TEXT("선택 국가 공장 받기 말풍선 표시 계약"),
					ClaimCount == (OverseasActions::CountPending(GI, Selected) > 0 ? 1 : 0));
				Test->TestTrue(TEXT("선택 국가 판매 말풍선 표시 계약"), SellCount == (Selected == SalePort ? 1 : 0));
				Test->TestEqual(TEXT("선택 중 가득 찬 광산 말풍선 표시 계약"), MineFullCount, ExpectedMineFullCount(Selected));
				const FBox2 ClaimAll = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("ClaimAllButton")), Origin);
				Test->TestTrue(TEXT("선택 중에도 모두 받기 표시"), ClaimAll.bValid);
				for (const FMapLabelItem& Label : Labels)
				{
				CheckPair(TEXT("claimall_label"), TEXT("ClaimAll"), ClaimAll,
					LabelCountry(Label.Country), Label.VisualLabel);
				CheckPair(TEXT("claimall_marker"), TEXT("ClaimAll"), ClaimAll,
					LabelCountry(Label.Country), Label.ReadyMarker);
				}
				TSharedRef<FJsonObject> WidthJson = MakeShared<FJsonObject>();
				WidthJson->SetStringField(TEXT("png"), PNG);
				WidthJson->SetObjectField(TEXT("viewport"), RenderBoxJson(Viewport));
				WidthJson->SetObjectField(TEXT("topbar"), MapTopBarJson(Panel.Get(), Origin));
				WidthJson->SetArrayField(TEXT("countries"), CountryJson);
				WidthJson->SetArrayField(TEXT("bubbles"), BubbleJson);
				WidthJson->SetObjectField(TEXT("claim_all"), RenderBoxJson(ClaimAll));
				WidthJson->SetArrayField(TEXT("collisions"), Collisions);
				SelectionJson->SetObjectField(FString::FromInt(Width), WidthJson);
				Stage.Detach();
			}
			SelectionReport->SetObjectField(LabelCountry(Selected), SelectionJson);
			++SelectionIndex;
			SelectionPhase = 0;
			return false;
			}
		// 선택된 미국에서 빈 바다를 실제 Slate 경로로 한 번 누른다.
		FStage EmptySeaStage;
		if (Test->TestTrue(TEXT("빈 바다 입력용 2304 무대"),
			EmptySeaStage.Init(Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight))
			&& EmptySeaStage.Draw(6, 0.1f, nullptr)))
		{
			FVector2D SeaPoint = FVector2D::ZeroVector;
			if (ClickEmptySea(EmptySeaStage, SeaPoint))
			{
				FImage Frame;
				Test->TestTrue(TEXT("빈 바다 탭 뒤 실제 렌더"), EmptySeaStage.Draw(6, 0.1f, &Frame));
				Test->TestTrue(TEXT("빈 바다 탭으로 선택 해제"),
					Panel->GetSelectedCountry() == ECountryType::None && !Panel->IsDrawerOpen());
				TSharedRef<FJsonObject> SeaJson = MakeShared<FJsonObject>();
				SeaJson->SetNumberField(TEXT("x"), SeaPoint.X);
				SeaJson->SetNumberField(TEXT("y"), SeaPoint.Y);
				SeaJson->SetStringField(TEXT("selected_after"), LabelCountry(Panel->GetSelectedCountry()));
				int32 Markers = 0;
				for (const auto& Pair : Panel->GetMedallions())
				{
					UCountryNameWidget* Pin = Pair.Value.Get();
					const bool bPending = OverseasActions::CountPending(GI, Pair.Key) > 0;
					const bool bMarker = IsShown(Named<UWidget>(Pin, TEXT("ClaimReadyHost")));
					Markers += bMarker ? 1 : 0;
					Test->TestTrue(TEXT("빈 바다 탭 뒤 상세 태그 숨김"),
						!Pin->GetSelected() && !IsShown(Named<UWidget>(Pin, TEXT("TagRow"))));
					Test->TestTrue(TEXT("빈 바다 탭 뒤 미선택 수령 표식 복원"), bMarker == bPending);
				}
				SeaJson->SetNumberField(TEXT("markers"), Markers);
				int32 Bubbles = 0;
				if (UPanelWidget* BubbleCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas")))
				{
					for (UWidget* RowWidget : BubbleCanvas->GetAllChildren())
					{
						UPanelWidget* Row = Cast<UPanelWidget>(RowWidget);
						for (UWidget* Child : Row ? Row->GetAllChildren() : TArray<UWidget*>())
						{
							const UMapActionBubbleWidget* Bubble = Cast<UMapActionBubbleWidget>(Child);
							if (!Bubble || !IsShown(Bubble)) { continue; }
							++Bubbles;
							Test->TestTrue(TEXT("빈 바다 탭 뒤 실제 가득 찬 광산 상태만 표시"),
								Bubble->GetKind() == EMapActionBubbleKind::MineFull
								&& W.MineMgr->IsCountryAnyFull(Bubble->GetCountry()));
						}
					}
				}
				Test->TestEqual(TEXT("빈 바다 탭 뒤 가득 찬 광산 말풍선 수"), Bubbles,
					ExpectedMineFullCount(ECountryType::None));
				SeaJson->SetNumberField(TEXT("bubbles"), Bubbles);
				const FString PNG = Dir / TEXT("map_empty_sea_2304.png");
				Test->TestTrue(TEXT("빈 바다 탭 PNG 저장"), SavePNG(Frame, PNG));
				SeaJson->SetStringField(TEXT("png"), PNG);
				SelectionReport->SetObjectField(TEXT("empty_sea"), SeaJson);
			}
		}
		EmptySeaStage.Detach();
		FString Json;
		FJsonSerializer::Serialize(SelectionReport, TJsonWriterFactory<>::Create(&Json));
		Test->TestTrue(TEXT("선택 상태 JSON 저장"), FFileHelper::SaveStringToFile(
			Json, *(Dir / TEXT("map_selected.json")), FFileHelper::EEncodingOptions::ForceUTF8));
		return true;
		}

		void Capture()
		{
			UPanelWidget* BubbleCanvas = Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas"));
			if (!Test->TestNotNull(TEXT("BubbleCanvas"), BubbleCanvas)) { return; }
			const FString Dir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectDir() / TEXT("Saved/WorldMapUIOverhaul/Task9/label_overlap"));
			IFileManager::Get().MakeDirectory(*Dir, true);
			TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
			Report->SetStringField(TEXT("factory_country"), LabelCountry(W.FactoryCountry));
			Report->SetStringField(TEXT("mine_country"), LabelCountry(W.MineCountry));
			Report->SetStringField(TEXT("sale_country"), LabelCountry(SalePort));
			Report->SetNumberField(TEXT("sale_money"), static_cast<double>(SaleMoney));

			for (const int32 Width : CaptureWidths)
			{
				FStage Stage;
				FImage Frame;
				const bool bRendered = Stage.Init(Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight))
					&& Stage.Draw(6, 0.1f, &Frame);
				if (!Test->TestTrue(FString::Printf(TEXT("%d: 월드맵 실제 렌더"), Width), bRendered))
				{
					Stage.Detach();
					continue;
				}
				const FString PNG = Dir / FString::Printf(TEXT("map_labels_%d.png"), Width);
				Test->TestTrue(FString::Printf(TEXT("%d: PNG 저장"), Width), SavePNG(Frame, PNG));
				const UWidget* Root = Panel->GetRootWidget();
				const FVector2D Origin = Root ? Root->GetCachedGeometry().GetAbsolutePosition() : FVector2D::ZeroVector;
				const FBox2 Board = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("MapBaseImage")), Origin);
				const FBox2 Viewport = RenderBoxOf(Named<UWidget>(Panel.Get(), TEXT("MapViewport")), Origin);
				const auto& Pins = Panel->GetMedallions();
				Test->TestTrue(FString::Printf(TEXT("%d: 실제 DT 국가 10개"), Width),
					W.Tables->GetAllCountryInfos().Num() == 10 && Pins.Num() == 10);
				Test->TestEqual(TEXT("기본 지도에서 선택 국가는 없음"), Panel->GetSelectedCountry(), ECountryType::None);
				Test->TestTrue(FString::Printf(TEXT("%d: 판 유효"), Width), Board.bValid);
				Test->TestTrue(FString::Printf(TEXT("%d: 실제 지도 뷰포트 유효"), Width), Viewport.bValid);
				bool bOpaque = false;
				const FColor* Pixels = reinterpret_cast<const FColor*>(Frame.RawData.GetData());
				for (int64 I = 0, N = static_cast<int64>(Frame.SizeX) * Frame.SizeY; I < N; ++I)
				{
					if (Pixels[I].A > 8) { bOpaque = true; break; }
				}
				Test->TestTrue(FString::Printf(TEXT("%d: 불투명 픽셀 있음"), Width), bOpaque);
				TArray<FMapLabelItem> Labels;
				TArray<TSharedPtr<FJsonValue>> CountryJson;
				int32 Miniatures = 0;
				int32 ProductionBars = 0;
				for (const auto& Pair : Pins)
				{
					UCountryNameWidget* Pin = Pair.Value.Get();
					if (const UCanvasPanelSlot* PinSlot = Pin ? Cast<UCanvasPanelSlot>(Pin->Slot) : nullptr)
					{
						DefaultPinPositions.Add(Pair.Key, PinSlot->GetPosition());
					}
					FMapLabelItem Item;
					Item.Country = Pair.Key;
					Item.Label = RenderBoxOf(Named<UWidget>(Pin, TEXT("StatusPlate")), Origin);
					Item.LabelBox = RenderBoxOf(Named<UWidget>(Pin, TEXT("LabelBox")), Origin);
					Item.Tag = RenderBoxOf(Named<UWidget>(Pin, TEXT("TagRow")), Origin);
					Item.Miniature = Pin && Pin->HasMiniature()
						? RenderBoxOf(Named<UWidget>(Pin, TEXT("MiniatureImage")), Origin) : FBox2();
					Item.Content = MiniatureContentBoxOf(Pin, Origin);
					Item.TagCount = Pin ? Pin->GetTagCount() : 0;
					Test->TestTrue(FString::Printf(TEXT("%d: %s 실제 이름표 경계"), Width, *LabelCountry(Item.Country)), Item.Label.bValid);
					Test->TestFalse(FString::Printf(TEXT("%d: %s 기본 지도 상세 숨김"), Width, *LabelCountry(Item.Country)), Item.Tag.bValid);
					if (Pin && Pin->HasMiniature())
					{
						++Miniatures;
						Test->TestTrue(FString::Printf(TEXT("%d: %s 실제 미니어처 경계"), Width, *LabelCountry(Item.Country)), Item.Miniature.bValid);
						Test->TestTrue(FString::Printf(TEXT("%d: %s 미니어처 최대168x124"), Width, *LabelCountry(Item.Country)),
							Item.Miniature.W <= 168.5 && Item.Miniature.H <= 124.5);
					}
					Item.ReadyMarker = RenderBoxOf(Named<UWidget>(Pin, TEXT("ClaimReadyHost")), Origin);
					const bool bPending = OverseasActions::CountPending(GI, Item.Country) > 0;
					Test->TestFalse(TEXT("기본 지도 모든 구 AlertDot 숨김"),
						IsShown(Named<UWidget>(Pin, TEXT("AlertDot"))));
					Test->TestTrue(FString::Printf(TEXT("%d: %s 기본 수령 표시56x56"), Width, *LabelCountry(Item.Country)),
						bPending ? Item.ReadyMarker.bValid && FMath::IsNearlyEqual(Item.ReadyMarker.W, 56.0, 0.5)
							&& FMath::IsNearlyEqual(Item.ReadyMarker.H, 56.0, 0.5) : !Item.ReadyMarker.bValid);
					UImage* ReadyIcon = Named<UImage>(Pin, TEXT("ClaimReadyIcon"));
					const FBox2 ReadyIconBox = RenderBoxOf(ReadyIcon, Origin);
					Test->TestTrue(TEXT("기본 수령 아이콘 hub_collect 36x36"),
						ReadyIconBox.bValid == Item.ReadyMarker.bValid
						&& (!ReadyIconBox.bValid || (ReadyIcon && ReadyIcon->GetBrush().GetResourceObject()
							&& ReadyIcon->GetBrush().GetResourceObject()->GetPathName().Contains(TEXT("/HubDock/hub_collect."))
							&& FMath::IsNearlyEqual(ReadyIconBox.W, 36.0, 0.5)
							&& FMath::IsNearlyEqual(ReadyIconBox.H, 36.0, 0.5))));
					TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
					C->SetStringField(TEXT("country"), LabelCountry(Item.Country));
					C->SetObjectField(TEXT("label"), RenderBoxJson(Item.Label));
					C->SetObjectField(TEXT("label_box"), RenderBoxJson(Item.LabelBox));
					C->SetObjectField(TEXT("tag"), RenderBoxJson(Item.Tag));
					C->SetObjectField(TEXT("miniature"), RenderBoxJson(Item.Miniature));
					C->SetObjectField(TEXT("content"), RenderBoxJson(Item.Content));
					C->SetObjectField(TEXT("ready_marker"), RenderBoxJson(Item.ReadyMarker));
					C->SetBoolField(TEXT("pending"), bPending);
					double OutsideLeft = 0.0, OutsideTop = 0.0, OutsideRight = 0.0, OutsideBottom = 0.0;
					auto IncludeLabelBounds = [&](const FBox2& Bounds)
					{
						if (!Bounds.bValid) { return; }
						if (!Item.VisualLabel.bValid)
						{
							Item.VisualLabel = Bounds;
						}
						else
						{
							const double Left = FMath::Min(Item.VisualLabel.L, Bounds.L);
							const double Top = FMath::Min(Item.VisualLabel.T, Bounds.T);
							const double Right = FMath::Max(Item.VisualLabel.R(), Bounds.R());
							const double Bottom = FMath::Max(Item.VisualLabel.B(), Bounds.B());
							Item.VisualLabel.L = Left;
							Item.VisualLabel.T = Top;
							Item.VisualLabel.W = Right - Left;
							Item.VisualLabel.H = Bottom - Top;
						}
						if (!Viewport.bValid) { return; }
						OutsideLeft = FMath::Max(OutsideLeft, Viewport.L - Bounds.L);
						OutsideTop = FMath::Max(OutsideTop, Viewport.T - Bounds.T);
						OutsideRight = FMath::Max(OutsideRight, Bounds.R() - Viewport.R());
						OutsideBottom = FMath::Max(OutsideBottom, Bounds.B() - Viewport.B());
					};
					IncludeLabelBounds(Item.Label);
					IncludeLabelBounds(Item.LabelBox);
					IncludeLabelBounds(Item.Tag);
					Test->TestTrue(TEXT("수령 표식은 지도 뷰포트 안에 있음"), !Item.ReadyMarker.bValid
						|| (Viewport.bValid && Item.ReadyMarker.L >= Viewport.L && Item.ReadyMarker.T >= Viewport.T
							&& Item.ReadyMarker.R() <= Viewport.R() && Item.ReadyMarker.B() <= Viewport.B()));
					UCommonTextBlock* NameText = Named<UCommonTextBlock>(Pin, TEXT("NameText"));
					const FBox2 NameBounds = RenderBoxOf(NameText, Origin);
					UImage* Flag = Named<UImage>(Pin, TEXT("FlagImage"));
					const FBox2 FlagBounds = RenderBoxOf(Flag, Origin);
					bool bCountryRowOk = false;
					const FCountryInfoTable CountryRow = W.Tables->GetCountryInfo(Item.Country, bCountryRowOk);
					const bool bFlagMatches = bCountryRowOk && Flag && Flag->GetBrush().GetResourceObject() == CountryRow.FlagIcon.Get();
					C->SetObjectField(TEXT("name_bounds"), RenderBoxJson(NameBounds));
					C->SetObjectField(TEXT("flag"), RenderBoxJson(FlagBounds));
					C->SetBoolField(TEXT("flag_matches_dt"), bFlagMatches);
					IncludeLabelBounds(FlagBounds);
					Test->TestTrue(TEXT("국기 실제 DT 주입 및 이름 앞 표시"), FlagBounds.bValid && NameBounds.bValid && bFlagMatches
						&& FMath::IsNearlyEqual(FlagBounds.H, 44.0, 0.5)
						&& FMath::IsNearlyEqual(NameBounds.L - FlagBounds.R(), 12.0, 0.5));
					UProgressBar* ProgressBar = Named<UProgressBar>(Pin, TEXT("ProductionProgressBar"));
					const FBox2 ProgressBounds = RenderBoxOf(ProgressBar, Origin);
					Item.Production = RenderBoxOf(Named<UWidget>(Pin, TEXT("ProductionProgressRim")), Origin);
					float ExpectedProgress = 0.0f;
					const bool bProducing = bCountryRowOk && !CountryRow.bIsTradeHub
						&& (CountryRow.bSupportsFactory || CountryRow.bSupportsMine)
						&& OverseasActions::GetProductionProgress(GI, Item.Country, ExpectedProgress);
					const bool bExpectProgress = bProducing && OverseasActions::CountPending(GI, Item.Country) == 0;
						Test->TestTrue(TEXT("생산 없음·항구·수령 대기 시 막대 숨김"), ProgressBounds.bValid == bExpectProgress);
					TSharedRef<FJsonObject> Production = MakeShared<FJsonObject>();
					Production->SetBoolField(TEXT("visible"), ProgressBounds.bValid);
					Production->SetNumberField(TEXT("percent"), ProgressBar ? ProgressBar->GetPercent() : -1.0);
					Production->SetObjectField(TEXT("bounds"), RenderBoxJson(ProgressBounds));
					Production->SetObjectField(TEXT("rim"), RenderBoxJson(Item.Production));
					C->SetObjectField(TEXT("production"), Production);
					if (bExpectProgress)
					{
						++ProductionBars;
						Test->TestTrue(TEXT("생산 막대가 실제 대표 진행률을 표시"), ProgressBar && FMath::IsNearlyEqual(ProgressBar->GetPercent(), ExpectedProgress, 0.02f));
						Test->TestTrue(TEXT("생산 막대 바깥 테가 뷰포트 안에 있음"), Item.Production.bValid
							&& Item.Production.L >= Viewport.L && Item.Production.R() <= Viewport.R()
							&& Item.Production.T >= Viewport.T && Item.Production.B() <= Viewport.B());
					}
					if (NameText)
					{
						IncludeLabelBounds(RenderBoxOf(NameText, Origin));
						const FSlateFontInfo& Font = NameText->GetFont();
						C->SetNumberField(TEXT("name_font_pt"), Font.Size);
						C->SetNumberField(TEXT("name_outline_px"), Font.OutlineSettings.OutlineSize);
						C->SetStringField(TEXT("name_font_object"), Font.FontObject ? Font.FontObject->GetPathName() : TEXT(""));
					}
					TArray<TSharedPtr<FJsonValue>> Tags;
					if (UPanelWidget* TagRow = Named<UPanelWidget>(Pin, TEXT("TagRow")))
					{
						for (UWidget* TagChild : TagRow->GetAllChildren())
						{
							UMapIndustryTagWidget* Tag = Cast<UMapIndustryTagWidget>(TagChild);
							if (!Tag || !IsShown(Tag)) { continue; }
							TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
							T->SetStringField(TEXT("label"), Tag->GetLabel().ToString());
							T->SetNumberField(TEXT("icon_count"), Tag->GetIconCount());
							const FBox2 TagBounds = RenderBoxOf(Tag, Origin);
							T->SetObjectField(TEXT("bounds"), RenderBoxJson(TagBounds));
							IncludeLabelBounds(TagBounds);
							if (UCommonTextBlock* TagText = Named<UCommonTextBlock>(Tag, TEXT("LabelText")))
							{
								const FBox2 TextBounds = RenderBoxOf(TagText, Origin);
								T->SetObjectField(TEXT("text_bounds"), RenderBoxJson(TextBounds));
								IncludeLabelBounds(TextBounds);
								T->SetNumberField(TEXT("font_pt"), TagText->GetFont().Size);
								T->SetNumberField(TEXT("outline_px"), TagText->GetFont().OutlineSettings.OutlineSize);
							}
							if (UPanelWidget* IconRow = Named<UPanelWidget>(Tag, TEXT("IconRow")))
							{
								TArray<TSharedPtr<FJsonValue>> IconJson;
								for (UWidget* Icon : IconRow->GetAllChildren())
								{
									if (!IsShown(Icon)) { continue; }
									const FBox2 IconBounds = RenderBoxOf(Icon, Origin);
									Test->TestTrue(FString::Printf(TEXT("%d: %s %s icon %d render 48x48"),
										Width, *LabelCountry(Item.Country), *Tag->GetLabel().ToString(), IconJson.Num()),
										IconBounds.bValid && FMath::IsNearlyEqual(IconBounds.W, 48.0, 0.5)
										&& FMath::IsNearlyEqual(IconBounds.H, 48.0, 0.5));
									TSharedRef<FJsonObject> IconEntry = MakeShared<FJsonObject>();
									IconEntry->SetObjectField(TEXT("stack"), RenderBoxJson(IconBounds));
									IncludeLabelBounds(IconBounds);
									TArray<TSharedPtr<FJsonValue>> Layers;
									if (UPanelWidget* IconStack = Cast<UPanelWidget>(Icon))
									{
										for (UWidget* Layer : IconStack->GetAllChildren())
										{
											if (!IsShown(Layer)) { continue; }
											const FBox2 LayerBounds = RenderBoxOf(Layer, Origin);
											Layers.Add(MakeShared<FJsonValueObject>(RenderBoxJson(LayerBounds)));
											IncludeLabelBounds(LayerBounds);
										}
									}
									IconEntry->SetArrayField(TEXT("layers"), Layers);
									IconJson.Add(MakeShared<FJsonValueObject>(IconEntry));
								}
								T->SetArrayField(TEXT("icons"), IconJson);
							}
							Tags.Add(MakeShared<FJsonValueObject>(T));
						}
					}
					C->SetArrayField(TEXT("tags"), Tags);
					C->SetObjectField(TEXT("visual_label"), RenderBoxJson(Item.VisualLabel));
					Test->TestTrue(FString::Printf(TEXT("%d: %s 실제 시각 이름표 경계"), Width, *LabelCountry(Item.Country)), Item.VisualLabel.bValid);
					C->SetNumberField(TEXT("tag_count"), Item.TagCount);
					TSharedRef<FJsonObject> Outside = MakeShared<FJsonObject>();
					Outside->SetNumberField(TEXT("left"), OutsideLeft);
					Outside->SetNumberField(TEXT("top"), OutsideTop);
					Outside->SetNumberField(TEXT("right"), OutsideRight);
					Outside->SetNumberField(TEXT("bottom"), OutsideBottom);
					C->SetObjectField(TEXT("outside_viewport_px"), Outside);
					Test->TestTrue(FString::Printf(TEXT("%d: %s 이름표가 지도 뷰포트 안에 있음 (L%.2f T%.2f R%.2f B%.2f)"),
						Width, *LabelCountry(Item.Country), OutsideLeft, OutsideTop, OutsideRight, OutsideBottom),
						Viewport.bValid && OutsideLeft <= 0.0 && OutsideTop <= 0.0
						&& OutsideRight <= 0.0 && OutsideBottom <= 0.0);
					CountryJson.Add(MakeShared<FJsonValueObject>(C));
					Labels.Add(Item);
				}
				Test->TestTrue(FString::Printf(TEXT("%d: 10개 이름표와 실제 미니어처"), Width),
					Labels.Num() == 10 && Miniatures == 10);
				Test->TestTrue(TEXT("실제 생산 막대 검사는 빈 집합이 아님"), ProductionBars > 0);
				TArray<FMapBubbleItem> Bubbles;
				TArray<TSharedPtr<FJsonValue>> BubbleJson;
				for (UWidget* RowWidget : BubbleCanvas->GetAllChildren())
				{
					UPanelWidget* Row = Cast<UPanelWidget>(RowWidget);
					if (!Row || !IsShown(Row)) { continue; }
					for (UWidget* Child : Row->GetAllChildren())
					{
						UMapActionBubbleWidget* Bubble = Cast<UMapActionBubbleWidget>(Child);
						if (!Bubble || !IsShown(Bubble)) { continue; }
						UBubbleElementWidget* Visual = Bubble->GetBubbleVisual();
						const FBox2 BodyBounds = RenderBoxOf(Named<UWidget>(Visual, TEXT("BGImage")), Origin);
						const FBox2 ShadowBounds = RenderBoxOf(Named<UWidget>(Visual, TEXT("ShadowImg")), Origin);
						UImage* RewardIcon = Named<UImage>(Visual, TEXT("IconImage"));
						const FBox2 IconBounds = RenderBoxOf(RewardIcon, Origin);
						if (Bubble->GetKind() == EMapActionBubbleKind::Claim)
						{
							Test->TestEqual(TEXT("받기 말풍선은 개수 없이 행동만"), Bubble->GetLabel().ToString(), FString(TEXT("받기")));
							Test->TestTrue(TEXT("국가별 실제 수령 대상 DT 그림"), RewardIcon
								&& RewardIcon->GetBrush().GetResourceObject() == OverseasActions::GetPendingIcon(GI, Bubble->GetCountry()));
						}
						else if (Bubble->GetKind() == EMapActionBubbleKind::MineFull)
						{
							Test->TestEqual(TEXT("가득 찬 광산 말풍선 상태 문구"),
								Bubble->GetLabel().ToString(), MapBubbles::MineFullLabel().ToString());
							Test->TestTrue(TEXT("가득 찬 광산만 말풍선 표시"),
								W.MineMgr->IsCountryAnyFull(Bubble->GetCountry()));
						}
						const UCountryNameWidget* BubblePin = Panel->GetMedallions().FindRef(Bubble->GetCountry());
						Test->TestFalse(TEXT("말풍선 국가의 중복 AlertDot 숨김"), BubblePin && IsShown(BubblePin->GetWidgetFromName(TEXT("AlertDot"))));
						Test->TestTrue(TEXT("말풍선 scale은1 유지"), Bubble->GetRenderTransform().Scale.Equals(FVector2D(1.0, 1.0), 0.001));
						Test->TestTrue(TEXT("부유 이동은 승인된 세로 범위"), Bubble->GetFloatOffsetY() <= 0.01
							&& Bubble->GetFloatOffsetY() >= -Bubble->GetFloatDistance() - 0.01);
						const FBox2 FullBounds = MapBubbleVisibleBounds(Bubble, Origin);
						FMapBubbleItem Item{ Bubble->GetCountry(), Bubble->GetKind(), FullBounds };
						double CountryAnchorX = 0.0;
						if (BubblePin)
						{
							const FGeometry& PinGeometry = BubblePin->GetCachedGeometry();
							CountryAnchorX = PinGeometry.LocalToAbsolute(PinGeometry.GetLocalSize() * BubblePin->GetAnchorAlignment()).X - Origin.X;
						}
						Test->TestTrue(TEXT("공용 셸의 꼬리 중심은 국가 앵커"), BubblePin
							&& FMath::IsNearlyEqual(BodyBounds.L + BodyBounds.W * 0.5, CountryAnchorX, 1.0));
						Test->TestTrue(TEXT("실제 메인맵 공용 버블 WBP 재사용"), Visual
							&& Visual->GetClass()->GetPathName() == TEXT("/Game/CompanyGrowth/UI/Elements/Common/UIE_BubbleElement.UIE_BubbleElement_C"));
						Test->TestTrue(TEXT("하위 비주얼은 바깥 행동 버튼의 입력을 가로채지 않는다"), Visual
							&& Visual->GetVisibility() == ESlateVisibility::HitTestInvisible);
						Test->TestTrue(TEXT("공용 셸과 고정 그림자의 실제 경계"), BodyBounds.bValid && ShadowBounds.bValid);
						TSharedRef<FJsonObject> B = MakeShared<FJsonObject>();
						B->SetStringField(TEXT("country"), LabelCountry(Item.Country));
						B->SetStringField(TEXT("kind"), Item.Kind == EMapActionBubbleKind::Claim ? TEXT("claim")
							: Item.Kind == EMapActionBubbleKind::Sell ? TEXT("sell") : TEXT("mine_full"));
						B->SetStringField(TEXT("text"), Bubble->GetLabel().ToString());
						B->SetObjectField(TEXT("bounds"), RenderBoxJson(Item.Bounds));
						B->SetObjectField(TEXT("shell_bounds"), RenderBoxJson(BodyBounds));
						B->SetObjectField(TEXT("touch_bounds"), RenderBoxJson(RenderBoxOf(Bubble, Origin)));
						B->SetObjectField(TEXT("shadow_bounds"), RenderBoxJson(ShadowBounds));
						AddMapBubbleVisualJson(B, Bubble);
						B->SetNumberField(TEXT("country_anchor_x"), CountryAnchorX);
						B->SetNumberField(TEXT("float_distance"), Bubble->GetFloatDistance());
						B->SetObjectField(TEXT("icon_bounds"), RenderBoxJson(IconBounds));
						B->SetNumberField(TEXT("body_offset_x"), Bubble->GetBodyOffsetX());
						B->SetNumberField(TEXT("float_y"), Bubble->GetFloatOffsetY());
						if (const UCommonTextBlock* BubbleLabel = Named<UCommonTextBlock>(Bubble, TEXT("LabelText")))
						{
							B->SetObjectField(TEXT("label_bounds"), RenderBoxJson(RenderBoxOf(BubbleLabel, Origin)));
							B->SetNumberField(TEXT("font_pt"), BubbleLabel->GetFont().Size);
							B->SetNumberField(TEXT("outline_px"), BubbleLabel->GetFont().OutlineSettings.OutlineSize);
							Test->TestTrue(TEXT("누락 아이콘용 상태 라벨34pt 외곽선0"), BubbleLabel->GetFont().Size == 34
								&& BubbleLabel->GetFont().OutlineSettings.OutlineSize == 0);
						}
						const bool bMissingMineIcon = Item.Kind == EMapActionBubbleKind::MineFull
							&& RewardIcon && !RewardIcon->GetBrush().GetResourceObject();
						if (bMissingMineIcon)
						{
							Test->TestTrue(TEXT("자원 아이콘 없는 가득 상태는 아이콘을 접는다"),
								RewardIcon->GetVisibility() == ESlateVisibility::Collapsed && !IconBounds.bValid);
						}
						Test->TestTrue(TEXT("공용 말풍선 셸148x141.35/표시 그림80"), BodyBounds.bValid
							&& FMath::IsNearlyEqual(BodyBounds.W, 148.0, 0.5)
							&& FMath::IsNearlyEqual(BodyBounds.H, 148.0 * 170.0 / 178.0, 0.5)
							&& (bMissingMineIcon || (IconBounds.bValid
								&& FMath::IsNearlyEqual(IconBounds.W, 80.0, 0.5)
								&& FMath::IsNearlyEqual(IconBounds.H, 80.0, 0.5))));
						Test->TestTrue(TEXT("공용 말풍선 아이콘은 꼬리 위 몸체 중심에 있다"), BodyBounds.bValid
							&& (bMissingMineIcon || (IconBounds.bValid
								&& FMath::IsNearlyEqual(BodyBounds.T + BodyBounds.H * 0.5 - 8.3146067,
									IconBounds.T + IconBounds.H * 0.5, 0.5))));
						Test->TestTrue(TEXT("아이콘과 상태 라벨은 둘 중 하나만 표시"), RewardIcon
							&& IsShown(Named<UWidget>(Bubble, TEXT("LabelText"))) == !RewardIcon->GetBrush().GetResourceObject());
						if (bMissingMineIcon)
						{
							const FBox2 LabelBounds = RenderBoxOf(Named<UWidget>(Bubble, TEXT("LabelText")), Origin);
							Test->TestTrue(TEXT("누락 아이콘 상태 라벨도 공용 아이콘 중심에 있다"), LabelBounds.bValid
								&& FMath::IsNearlyEqual(BodyBounds.T + BodyBounds.H * 0.5 - 8.3146067,
									LabelBounds.T + LabelBounds.H * 0.5, 0.5));
						}
						const double OutsideLeft = Viewport.bValid && Item.Bounds.bValid ? FMath::Max(0.0, Viewport.L - Item.Bounds.L) : 0.0;
						const double OutsideTop = Viewport.bValid && Item.Bounds.bValid ? FMath::Max(0.0, Viewport.T - Item.Bounds.T) : 0.0;
						const double OutsideRight = Viewport.bValid && Item.Bounds.bValid ? FMath::Max(0.0, Item.Bounds.R() - Viewport.R()) : 0.0;
						const double OutsideBottom = Viewport.bValid && Item.Bounds.bValid ? FMath::Max(0.0, Item.Bounds.B() - Viewport.B()) : 0.0;
						TSharedRef<FJsonObject> Outside = MakeShared<FJsonObject>();
						Outside->SetNumberField(TEXT("left"), OutsideLeft);
						Outside->SetNumberField(TEXT("top"), OutsideTop);
						Outside->SetNumberField(TEXT("right"), OutsideRight);
						Outside->SetNumberField(TEXT("bottom"), OutsideBottom);
						B->SetObjectField(TEXT("outside_viewport_px"), Outside);
						Test->TestTrue(FString::Printf(TEXT("%d: %s %s 말풍선이 지도 뷰포트 안에 있음 (L%.2f T%.2f R%.2f B%.2f)"),
							Width, *LabelCountry(Item.Country), Item.Kind == EMapActionBubbleKind::Claim ? TEXT("claim")
								: Item.Kind == EMapActionBubbleKind::Sell ? TEXT("sell") : TEXT("mine_full"),
							OutsideLeft, OutsideTop, OutsideRight, OutsideBottom),
							Viewport.bValid && Item.Bounds.bValid && OutsideLeft <= 0.0 && OutsideTop <= 0.0
							&& OutsideRight <= 0.0 && OutsideBottom <= 0.0);
						BubbleJson.Add(MakeShared<FJsonValueObject>(B));
						Bubbles.Add(Item);
					}
				}
				Test->TestTrue(FString::Printf(TEXT("%d: 비선택 지도는 가득 찬 광산 상태만 표시"), Width),
					Bubbles.Num() == ExpectedMineFullCount(ECountryType::None)
					&& Bubbles.ContainsByPredicate([this](const FMapBubbleItem& B)
						{ return B.Kind == EMapActionBubbleKind::MineFull && B.Country == W.MineCountry; })
					&& Bubbles.FindByPredicate([this](const FMapBubbleItem& B)
						{ return B.Kind != EMapActionBubbleKind::MineFull || !W.MineMgr->IsCountryAnyFull(B.Country); }) == nullptr);
				UWidget* ClaimAllButton = Named<UWidget>(Panel.Get(), TEXT("ClaimAllButton"));
				const bool bClaimAllVisible = IsShown(ClaimAllButton);
				const FBox2 ClaimAllBody = RenderBoxOf(ClaimAllButton, Origin);
				FBox2 ClaimAllBounds = ClaimAllBody;
				TSharedRef<FJsonObject> ClaimAllParts = MakeShared<FJsonObject>();
				ClaimAllParts->SetObjectField(TEXT("Body"), RenderBoxJson(ClaimAllBody));
				for (const TCHAR* PartName : { TEXT("ClaimAllIcon"), TEXT("ClaimAllBadge"), TEXT("ClaimAllCountText"), TEXT("ClaimAllGroundShadow") })
				{
					const FBox2 Part = RenderBoxOf(Named<UWidget>(Panel.Get(), PartName), Origin);
					ClaimAllParts->SetObjectField(PartName, RenderBoxJson(Part));
					Test->TestTrue(FString::Printf(TEXT("%d: %s 실제 표시"), Width, PartName), Part.bValid);
					if (Part.bValid)
					{
						const double Right = FMath::Max(ClaimAllBounds.R(), Part.R());
						const double Bottom = FMath::Max(ClaimAllBounds.B(), Part.B());
						ClaimAllBounds.L = FMath::Min(ClaimAllBounds.L, Part.L);
						ClaimAllBounds.T = FMath::Min(ClaimAllBounds.T, Part.T);
						ClaimAllBounds.W = Right - ClaimAllBounds.L;
						ClaimAllBounds.H = Bottom - ClaimAllBounds.T;
					}
				}
				TArray<ECountryType> PlacedCountries;
				Panel->GetMedallions().GetKeys(PlacedCountries);
				const int32 PendingCountries = OverseasActions::CountPendingCountries(GI, PlacedCountries);
				const UCommonTextBlock* BadgeText = Named<UCommonTextBlock>(Panel.Get(), TEXT("ClaimAllCountText"));
				const UImage* CollectIcon = Named<UImage>(Panel.Get(), TEXT("ClaimAllIcon"));
				UUserWidget* CollectButton = Cast<UUserWidget>(ClaimAllButton);
				const UTextBlock* CollectLabel = Named<UTextBlock>(CollectButton, TEXT("BtnText"));
				Test->TestTrue(TEXT("모두 받기 배지는 수령 가능한 고유 국가 수"), BadgeText
					&& BadgeText->GetText().EqualTo(FText::AsNumber(PendingCountries)));
				Test->TestTrue(TEXT("모두 받기 글리프는 hub_collect"), CollectIcon && CollectIcon->GetBrush().GetResourceObject()
					&& CollectIcon->GetBrush().GetResourceObject()->GetPathName().Contains(TEXT("/HubDock/hub_collect.")));
				const FBox2 CollectIconBox = RenderBoxOf(CollectIcon, Origin);
				Test->TestTrue(TEXT("모두 받기 아이콘108x108"), CollectIconBox.bValid
					&& FMath::IsNearlyEqual(CollectIconBox.W, 108.0, 0.5)
					&& FMath::IsNearlyEqual(CollectIconBox.H, 108.0, 0.5));
				Test->TestFalse(TEXT("기존 흰 비용 칩은 숨김"), IsShown(Named<UWidget>(CollectButton, TEXT("CostWidget"))));
				Test->TestTrue(TEXT("모두 받기 판432x164"), ClaimAllBody.bValid && FMath::IsNearlyEqual(ClaimAllBody.W, 432.0, 0.5)
					&& FMath::IsNearlyEqual(ClaimAllBody.H, 164.0, 0.5));
				Test->TestTrue(TEXT("모두 받기 라벨38pt 짙은 잉크·외곽선0"), CollectLabel && CollectLabel->GetFont().Size == 38
					&& CollectLabel->GetFont().OutlineSettings.OutlineSize == 0
					&& CollectLabel->GetColorAndOpacity().GetSpecifiedColor().ToFColor(true) == FColor(0x4A, 0x2A, 0x00));
				Test->TestTrue(TEXT("배지 Pretendard SemiBold28"), BadgeText && BadgeText->GetFont().Size == 28
					&& BadgeText->GetFont().TypefaceFontName == FName(TEXT("SemiBold")));
				const FBox2 CollectLabelBounds = RenderBoxOf(CollectLabel, Origin);
				Test->TestTrue(TEXT("모두 받기 라벨이 판 안에 있다"), CollectLabelBounds.bValid && ClaimAllBody.bValid
					&& CollectLabelBounds.L >= ClaimAllBody.L && CollectLabelBounds.R() <= ClaimAllBody.R()
					&& CollectLabelBounds.T >= ClaimAllBody.T && CollectLabelBounds.B() <= ClaimAllBody.B());
				ClaimAllParts->SetObjectField(TEXT("Label"), RenderBoxJson(CollectLabelBounds));
				Test->TestTrue(FString::Printf(TEXT("%d: 받을 건이 있어 모두 받기 표시"), Width), bClaimAllVisible);
				Test->TestTrue(FString::Printf(TEXT("%d: 모두 받기 실제 렌더 경계"), Width), ClaimAllBounds.bValid);
				const double ClaimAllOutsideLeft = Viewport.bValid && ClaimAllBounds.bValid ? FMath::Max(0.0, Viewport.L - ClaimAllBounds.L) : 0.0;
				const double ClaimAllOutsideTop = Viewport.bValid && ClaimAllBounds.bValid ? FMath::Max(0.0, Viewport.T - ClaimAllBounds.T) : 0.0;
				const double ClaimAllOutsideRight = Viewport.bValid && ClaimAllBounds.bValid ? FMath::Max(0.0, ClaimAllBounds.R() - Viewport.R()) : 0.0;
				const double ClaimAllOutsideBottom = Viewport.bValid && ClaimAllBounds.bValid ? FMath::Max(0.0, ClaimAllBounds.B() - Viewport.B()) : 0.0;
				TSharedRef<FJsonObject> ClaimAllJson = MakeShared<FJsonObject>();
				ClaimAllJson->SetStringField(TEXT("label_ink_srgb"), CollectLabel ? CollectLabel->GetColorAndOpacity().GetSpecifiedColor().ToFColor(true).ToHex() : FString());
				ClaimAllJson->SetNumberField(TEXT("label_font_pt"), CollectLabel ? CollectLabel->GetFont().Size : 0);
				ClaimAllJson->SetNumberField(TEXT("label_outline_px"), CollectLabel ? CollectLabel->GetFont().OutlineSettings.OutlineSize : -1);
				ClaimAllJson->SetBoolField(TEXT("visible"), bClaimAllVisible);
				ClaimAllJson->SetNumberField(TEXT("country_count"), PendingCountries);
				ClaimAllJson->SetObjectField(TEXT("parts"), ClaimAllParts);
				ClaimAllJson->SetStringField(TEXT("badge_text"), BadgeText ? BadgeText->GetText().ToString() : FString());
				ClaimAllJson->SetObjectField(TEXT("bounds"), RenderBoxJson(ClaimAllBounds));
				TSharedRef<FJsonObject> ClaimAllOutside = MakeShared<FJsonObject>();
				ClaimAllOutside->SetNumberField(TEXT("left"), ClaimAllOutsideLeft);
				ClaimAllOutside->SetNumberField(TEXT("top"), ClaimAllOutsideTop);
				ClaimAllOutside->SetNumberField(TEXT("right"), ClaimAllOutsideRight);
				ClaimAllOutside->SetNumberField(TEXT("bottom"), ClaimAllOutsideBottom);
				ClaimAllJson->SetObjectField(TEXT("outside_viewport_px"), ClaimAllOutside);
				Test->TestTrue(FString::Printf(TEXT("%d: 모두 받기가 지도 뷰포트 안에 있음 (L%.2f T%.2f R%.2f B%.2f)"),
					Width, ClaimAllOutsideLeft, ClaimAllOutsideTop, ClaimAllOutsideRight, ClaimAllOutsideBottom),
					Viewport.bValid && ClaimAllBounds.bValid && ClaimAllOutsideLeft <= 0.0 && ClaimAllOutsideTop <= 0.0
					&& ClaimAllOutsideRight <= 0.0 && ClaimAllOutsideBottom <= 0.0);
				TArray<TSharedPtr<FJsonValue>> Collisions;
				auto CheckPair = [&](const TCHAR* Kind, const FString& A, const FBox2& AB,
					const FString& B, const FBox2& BB)
				{
					const double Area = RenderOverlap(AB, BB);
					if (Area > 0.0)
					{
						TSharedRef<FJsonObject> Pair = MakeShared<FJsonObject>();
						Pair->SetStringField(TEXT("kind"), Kind);
						Pair->SetStringField(TEXT("a"), A);
						Pair->SetStringField(TEXT("b"), B);
						Pair->SetNumberField(TEXT("area_px2"), Area);
						Collisions.Add(MakeShared<FJsonValueObject>(Pair));
					}
					Test->TestTrue(FString::Printf(TEXT("%d %s %s/%s 교차 %.2fpx2"), Width, Kind, *A, *B, Area), Area <= 0.0);
				};
				for (int32 A = 0; A < Labels.Num(); ++A)
				{
					for (int32 B = A + 1; B < Labels.Num(); ++B)
					{
						CheckPair(TEXT("label_label"), LabelCountry(Labels[A].Country), Labels[A].VisualLabel,
							LabelCountry(Labels[B].Country), Labels[B].VisualLabel);
					}
					for (const FMapLabelItem& Other : Labels)
					{
						CheckPair(TEXT("progress_label"), LabelCountry(Labels[A].Country), Labels[A].Production,
							LabelCountry(Other.Country), Other.VisualLabel);
						CheckPair(TEXT("marker_label"), LabelCountry(Labels[A].Country), Labels[A].ReadyMarker,
							LabelCountry(Other.Country), Other.VisualLabel);
						if (Labels[A].Country != Other.Country)
						{
							CheckPair(TEXT("progress_miniature"), LabelCountry(Labels[A].Country), Labels[A].Production,
								LabelCountry(Other.Country), Other.Content);
							CheckPair(TEXT("marker_miniature"), LabelCountry(Labels[A].Country), Labels[A].ReadyMarker,
								LabelCountry(Other.Country), Other.Content);
						}
						if (Other.Content.bValid)
						{
							CheckPair(TEXT("label_miniature"), LabelCountry(Labels[A].Country), Labels[A].VisualLabel,
								LabelCountry(Other.Country), Other.Content);
						}
					}
				}
				for (const FMapBubbleItem& Bubble : Bubbles)
				{
					for (const FMapLabelItem& Label : Labels)
					{
						CheckPair(TEXT("bubble_label"), LabelCountry(Bubble.Country), Bubble.Bounds,
							LabelCountry(Label.Country), Label.VisualLabel);
						CheckPair(TEXT("bubble_progress"), LabelCountry(Bubble.Country), Bubble.Bounds,
							LabelCountry(Label.Country), Label.Production);
						CheckPair(TEXT("bubble_marker"), LabelCountry(Bubble.Country), Bubble.Bounds,
							LabelCountry(Label.Country), Label.ReadyMarker);
						if (Bubble.Country != Label.Country)
						{
							CheckPair(TEXT("bubble_miniature"), LabelCountry(Bubble.Country), Bubble.Bounds,
								LabelCountry(Label.Country), Label.Content);
						}
					}
				}
				if (bClaimAllVisible && ClaimAllBounds.bValid)
				{
					for (const FMapLabelItem& Label : Labels)
					{
						CheckPair(TEXT("claimall_label"), TEXT("ClaimAll"), ClaimAllBounds,
							LabelCountry(Label.Country), Label.VisualLabel);
						CheckPair(TEXT("claimall_progress"), TEXT("ClaimAll"), ClaimAllBounds,
							LabelCountry(Label.Country), Label.Production);
						CheckPair(TEXT("claimall_marker"), TEXT("ClaimAll"), ClaimAllBounds,
							LabelCountry(Label.Country), Label.ReadyMarker);
					}
				}
				TSharedRef<FJsonObject> WidthJson = MakeShared<FJsonObject>();
				WidthJson->SetStringField(TEXT("png"), PNG);
				WidthJson->SetObjectField(TEXT("board"), RenderBoxJson(Board));
				WidthJson->SetObjectField(TEXT("viewport"), RenderBoxJson(Viewport));
				WidthJson->SetObjectField(TEXT("topbar"), MapTopBarJson(Panel.Get(), Origin));
				WidthJson->SetArrayField(TEXT("countries"), CountryJson);
				WidthJson->SetArrayField(TEXT("bubbles"), BubbleJson);
				WidthJson->SetObjectField(TEXT("claim_all"), ClaimAllJson);
				WidthJson->SetArrayField(TEXT("collisions"), Collisions);
				Report->SetObjectField(FString::FromInt(Width), WidthJson);
				Stage.Detach();
			}
			FString Json;
			FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
			Test->TestTrue(TEXT("LabelOverlap JSON 저장"), FFileHelper::SaveStringToFile(
				Json, *(Dir / TEXT("map_label_overlap.json")), FFileHelper::EEncodingOptions::ForceUTF8));
		}
		FAutomationTestBase* Test = nullptr;
		UGameInstance* GI = nullptr;
		FDrawerFixtures W;
		FFixtureBackup Backup;
		TStrongObjectPtr<UWorldMapPanelWidget> Panel;
		TSharedPtr<SWidget> Slate;
		FStage TransitionStage;
		TMap<ECountryType, FVector2D> DefaultPinPositions;
		ECountryType SalePort = ECountryType::None;
		int64 SaleMoney = 0;
		double StartedAt = 0.0;
		double RenderWarmStartedAt = 0.0;
		double SelectionStartedAt = 0.0;
		int32 StatePhase = 0;
		int32 SelectionIndex = 0;
		double StateStartedAt = 0.0;
		bool bRenderWarmed = false;
		bool bBaseCaptured = false;
		int32 SelectionPhase = 0;
		TSharedRef<FJsonObject> SelectionReport = MakeShared<FJsonObject>();
		bool bFinished = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasMapLabelOverlapTest, "CGR.Overseas.Map.LabelOverlap",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasMapLabelOverlapTest::RunTest(const FString& Parameters)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	if (!FApp::CanEverRender() || !GI)
	{
		AddError(TEXT("LabelOverlap: 실제 RHI와 플레이 월드가 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	AMainMapPlayerController* PC = GI && GI->GetWorld()
		? Cast<AMainMapPlayerController>(GI->GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!TestTrue(TEXT("LabelOverlap 시작 입력 모드 Normal"),
		PC && PC->GetCurrentInputMode() == EInputMode::Normal)) { return false; }
	FFixtureBackup Backup;
	Backup.Capture(GI);
	W.SetMoney(1000000000);
	TMap<EResourceType, int64> Resources = W.Resources->GetAllResources();
	int64 MaxRequired = 0;
	for (const FCountryInfoTable& Row : W.Tables->GetAllCountryInfos())
	{
		MaxRequired = FMath::Max(MaxRequired, Row.RequiredMarketCap);
	}
	Resources.Add(EResourceType::MarketCap, MaxRequired);
	W.Resources->SetAllResources(Resources, true);
	TMap<ECountryType, FCountryFactoryData> ProgressFactories = Backup.Factory;
	for (const FCountryInfoTable& Row : W.Tables->GetAllCountryInfos())
	{
		if (Row.bSupportsFactory && Row.CountryType != W.FactoryCountry
			&& Row.SupportedIndustries.Contains(W.Products[0].Company))
		{
			FCountryFactoryData& Factory = ProgressFactories.FindOrAdd(Row.CountryType);
			Factory.ActiveLines = { W.Producing(9001, W.Products[0]) };
			Factory.UpgradeLevels.Reset();
			Factory.NextLineId = 9002;
		}
	}
	W.SeedFactory(W.FactoryCountry, { W.Completed(1, W.Products[0]) }, {}, ProgressFactories);
	TMap<EMineUpgradeType, int32> MineLevels;
	MineLevels.Add(EMineUpgradeType::LineExpansion, 0);
	TMap<ECountryType, FCountryMineData> SlowMineBase = Backup.Mine;
	for (TPair<ECountryType, FCountryMineData>& CountryMine : SlowMineBase)
	{
		for (FMineLineState& MineLine : CountryMine.Value.ActiveLines)
		{
			MineLine.BaseRatePerSecond = 0.01f;
		}
	}
	W.SeedMine(W.MineCountry, {}, MineLevels, SlowMineBase);
	FMineLineState SlowMine = W.MineLine(W.MineCountry, W.MineResources[0], 1.0);
	SlowMine.BaseRatePerSecond = 0.01f;
	W.SeedMine(W.MineCountry, { SlowMine }, MineLevels, SlowMineBase);
	W.SetWarehouse({ TPair<FIntPoint, int64>(
		FIntPoint(static_cast<int32>(W.PortProducts[0].Company), W.PortProducts[0].Index), 100) });
	FWorldFactoryLineState FactoryState;
	FMineLineState MineState;
	const bool bFixtureReady = W.FactoryMgr->GetLineState(W.FactoryCountry, 1, FactoryState)
		&& FactoryState.bCompleted
		&& W.MineMgr->GetLineState(W.MineCountry, W.MineResources[0], MineState)
		&& MineState.bSaturated
		&& W.MineMgr->IsCountryAnyFull(W.MineCountry);
	ECountryType SalePort = ECountryType::None;
	int64 SaleMoney = 0;
	const bool bSaleReady = OverseasActions::FindBestSalePort(GI, SalePort, SaleMoney) && SaleMoney > 0;
	if (!TestTrue(TEXT("완료된 공장·광산 상태"), bFixtureReady)
		|| !TestTrue(TEXT("공장만 실제 받을 건수에 포함되고 광산은 자동 입고"),
			OverseasActions::CountPending(GI, W.FactoryCountry) > 0
			&& OverseasActions::CountPending(GI, W.MineCountry) == 0)
		|| !TestTrue(TEXT("실제 DT 제품으로 판매 가능한 무역항"), bSaleReady))
	{
		Backup.Restore(GI);
		return false;
	}
	const TSubclassOf<UUserWidget> PanelClass = W.Tables->GetWidgetClass(EWidgetType::WorldMapPanel);
	if (!TestTrue(TEXT("WorldMapPanel DT class"), PanelClass && PanelClass->IsChildOf(UWorldMapPanelWidget::StaticClass())))
	{
		Backup.Restore(GI);
		return false;
	}
	TStrongObjectPtr<UWorldMapPanelWidget> Panel(CreateWidget<UWorldMapPanelWidget>(GI, PanelClass));
	if (!TestTrue(TEXT("실제 DT 월드맵 클래스/패널"), Panel.IsValid()) || !DisableAutoActivate(Panel.Get()))
	{
		if (Panel.IsValid() && Panel->IsActivated()) { Panel->DeactivateWidget(); }
		Backup.Restore(GI);
		return false;
	}
	TSharedRef<SWidget> Slate = Panel->TakeWidget();
	if (!TestNotNull(TEXT("BubbleCanvas"), Named<UPanelWidget>(Panel.Get(), TEXT("BubbleCanvas"))))
	{
		if (Panel->IsActivated()) { Panel->DeactivateWidget(); }
		Backup.Restore(GI);
		return false;
	}
	Panel->ActivateWidget();
	if (!TestTrue(TEXT("월드맵 실제 활성화"), Panel->IsActivated()))
	{
		if (Panel->IsActivated()) { Panel->DeactivateWidget(); }
		Backup.Restore(GI);
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FMapLabelOverlapCommand>(this, GI, W, MoveTemp(Backup),
			MoveTemp(Panel), Slate, SalePort, SaleMoney));
	return true;
}

namespace CGRDrawerLive
{
	class FMiningMotionCommand final : public IAutomationLatentCommand
	{
	public:
		FMiningMotionCommand(FAutomationTestBase* InTest, UWorld* InWorld, const FDrawerFixtures& InFixtures,
			UUIBase* InUIBase, UBuildOpenWidget* InEntry, EResourceType InMineResource,
			bool bInFactoryTruck = false, bool bInProductIconAspect = false)
			: Test(InTest), PlayWorld(InWorld), W(InFixtures), UIBase(InUIBase), Entry(InEntry), MineResource(InMineResource),
			  bFactoryTruck(bInFactoryTruck), bProductIconAspect(bInProductIconAspect)
		{
			Backup.Capture(W.GI);
			CachedSaveProp = FindFProperty<FObjectProperty>(UBuildOpenWidget::StaticClass(), TEXT("CachedSaveMgr"));
			if (CachedSaveProp)
			{
				OriginalCachedSave = CachedSaveProp->GetObjectPropertyValue_InContainer(Entry.Get());
				CachedSaveProp->SetObjectPropertyValue_InContainer(Entry.Get(), nullptr);
			}
			StateStartedAt = FPlatformTime::Seconds();
		}

		virtual ~FMiningMotionCommand() override
		{
			if (UWorldMapPanelWidget* Map = Panel.Get())
			{
				if (Map->IsActivated()) { Map->DeactivateWidget(); }
			}
			if (W.GI) { Backup.Restore(W.GI); }
			if (CachedSaveProp && Entry.IsValid())
			{
				CachedSaveProp->SetObjectPropertyValue_InContainer(Entry.Get(), OriginalCachedSave);
			}
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - StateStartedAt > 12.0)
			{
				Test->AddError(FString::Printf(TEXT("%s 라이브 동작 단계 %d 시간 초과"), bFactoryTruck ? TEXT("공장 트럭") : TEXT("채광"), State));
				return true;
			}
			if (State == 0)
			{
				if (UIBase->GetPromptStackCount() > 0)
				{
					if (++PromptWaitFrames % 20 == 2)
					{
						if (UCommonActivatableWidget* Prompt = UIBase->GetActivePromptWidget()) { Prompt->DeactivateWidget(); }
					}
					return false;
				}
				if (!Test->TestTrue(TEXT("실제 도크 월드맵 버튼"), Entry.IsValid())) { return true; }
				if (!Test->TestTrue(TEXT("도크 월드맵 버튼 핸들러"), CallNoArg(Entry.Get(), TEXT("OnWorldMapButtonClicked"))))
				{
					return true;
				}
				Advance();
				return false;
			}
			if (State == 1)
			{
				UWorldMapPanelWidget* Map = Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget());
				if (!Map || !Map->IsActivated()) { return false; }
				Panel = Map;
				if (bFactoryTruck)
				{
					const FWorldFactoryLineState Line = W.Producing(1, W.Products[0]);
					W.SeedFactory(W.FactoryCountry, { Line }, {}, Backup.Factory);
					Test->TestTrue(TEXT("유효 제품 생산 중 공장 라인"),
						W.FactoryMgr->GetActiveLines(W.FactoryCountry).Num() == 1);
					if (!Test->TestTrue(TEXT("공장 국가 핀으로 상세 열기"), ClickPin(Map, W.FactoryCountry))) { return true; }
					Advance();
					return false;
				}
				TArray<FMineLineState> Lines;
				const EResourceType Resource = MineResource;
				for (int32 Index = 0; Index < UMineManager::MaxLineCount; ++Index)
				{
					FMineLineState Line;
					Line.Resource = Resource;
					Line.BaseRatePerSecond = 0.01f;
					Line.StartWallUtc = W.EconomyNow();
					Lines.Add(Line);
				}
				TMap<EMineUpgradeType, int32> Levels;
				Levels.Add(EMineUpgradeType::LineExpansion, 8);
				Levels.Add(EMineUpgradeType::MiningRate, 1);
				W.SeedMine(W.MineCountry, Lines, Levels, Backup.Mine);
				FMineIntakeState Intake;
				const bool bIntake = W.MineMgr->GetIntakeState(W.MineCountry, Resource, Intake);
				if (!Test->TestTrue(TEXT("9개 동일 자원 채광 라인"), W.MineMgr->GetMineLines(W.MineCountry).Num() == UMineManager::MaxLineCount
					&& W.MineMgr->GetMaxLines(W.MineCountry) == UMineManager::MaxLineCount)
					|| !Test->TestTrue(TEXT("움직일 수 있는 채광 상태"), bIntake && Intake.Cap > 0 && !Intake.bFull)) { return true; }
				if (!Test->TestTrue(TEXT("국가 핀으로 상세 열기"), ClickPin(Map, W.MineCountry))) { return true; }
				Advance();
				return false;
			}
			if (State == 2)
			{
				UOverseasDioramaSubsystem* Diorama = PlayWorld->GetSubsystem<UOverseasDioramaSubsystem>();
				AOverseasDioramaStage* Stage = Diorama ? Diorama->GetStageForTest() : nullptr;
				UWorldMapPanelWidget* Map = Panel.Get();
				UCountryDetailWidget* Detail = ActiveDetail(Map);
				UImage* View = Named<UImage>(Map, TEXT("DioramaView"));
				if (!Detail || !Detail->IsActivated() || !Diorama || !Diorama->IsLiveView() || !Stage || !Stage->IsLive()
					|| !View || !IsShown(View)) { return false; }
				if (bFactoryTruck && Now - StateStartedAt < 1.5) { return false; }
				UMaterialInstanceDynamic* ViewMaterial = Cast<UMaterialInstanceDynamic>(View->GetBrush().GetResourceObject());
				UTextureRenderTarget2D* ViewTarget = ViewMaterial
					? Cast<UTextureRenderTarget2D>(ViewMaterial->K2_GetTextureParameterValue(TEXT("RT"))) : nullptr;
				const ECountryType ExpectedCountry = bFactoryTruck ? W.FactoryCountry : W.MineCountry;
				const bool bLiveView = Test->TestTrue(TEXT("선택 국가의 실제 상세와 라이브 RT"),
					(!bFactoryTruck || Map->IsDrawerOpen()) && Detail->GetCurrentCountry() == ExpectedCountry && Diorama->GetLiveCountry() == ExpectedCountry
					&& ViewTarget && ViewTarget->SizeX > 0 && ViewTarget->SizeY > 0)
					&& Test->TestTrue(TEXT("라이브 액터 Tick과 상세 모형"), Stage->IsActorTickEnabled() && !Stage->IsBuiltMiniature()
						&& (bFactoryTruck ? Stage->GetBuiltSpec().Factory.bPresent
							&& Stage->GetBuiltSpec().Factory.Slots.Contains(EDioramaSlotState::Running)
							: Stage->GetBuiltSpec().Mine.RateTier >= 1 && Stage->GetBuiltSpec().Mine.Units.Num() == UMineManager::MaxLineCount));
				if (!bLiveView)
				{
					if (!bFactoryTruck) { return true; }
				}
				if (bFactoryTruck)
				{
					if (bProductIconAspect) { CheckProductIconAspect(Detail); }
					TArray<UStaticMeshComponent*> StaticMeshes;
					Stage->GetComponents<UStaticMeshComponent>(StaticMeshes);
					for (UStaticMeshComponent* Mesh : StaticMeshes)
					{
						if (Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName() == TEXT("SM_Truck_Large"))
						{
							Trucks.Add(Mesh);
						}
					}
					Test->TestEqual(TEXT("실제 상세 원본 트럭 한 대"), Trucks.Num(), 1);
					if (Trucks.Num() == 1)
					{
						UStaticMeshComponent* Truck = Trucks[0].Get();
						InitialTruckLocation = Truck->GetRelativeLocation();
						const int32 SlotCount = Truck->GetNumMaterials();
						Test->TestTrue(TEXT("트럭 원본 차체·유리 재질 슬롯 보존"), SlotCount == 2
							&& SlotCount == Truck->GetStaticMesh()->GetStaticMaterials().Num());
						for (int32 SlotIndex = 0; SlotIndex < SlotCount; ++SlotIndex)
						{
							UMaterialInterface* Material = Truck->GetMaterial(SlotIndex);
							UMaterialInterface* SourceMaterial = Truck->GetStaticMesh()->GetMaterial(SlotIndex);
							Test->TestTrue(FString::Printf(TEXT("트럭 렌더 슬롯 %d 유효한 Unlit 재질"), SlotIndex),
								Material && Material->GetMaterial() && Material->GetMaterial()->GetShadingModels().HasShadingModel(MSM_Unlit));
							if (SlotIndex == 0)
							{
								UTexture* SourceDiffuse = nullptr;
								UTexture* RenderDiffuse = nullptr;
								float TextureBlend = 0.f;
								FLinearColor BodyTint;
								Test->TestTrue(TEXT("트럭 차체 원본 atlas가 툰 재질 BaseColorTexture에 연결됨"),
									SourceMaterial && Material &&
									SourceMaterial->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Diffuse")), SourceDiffuse) &&
									Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("BaseColorTexture")), RenderDiffuse) &&
									SourceDiffuse && RenderDiffuse == SourceDiffuse);
								Test->TestTrue(TEXT("차체 도색·타이어 atlas 샘플이 실제 렌더에 사용됨"),
									Material && Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("TexBlend")), TextureBlend)
									&& TextureBlend > 0.99f
									&& Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TintColor")), BodyTint)
									&& BodyTint.Equals(FLinearColor::White, 0.005f));
							}
							else if (SlotIndex == 1)
							{
								FLinearColor SourceGlassTint;
								FLinearColor RenderGlassTint;
								float TextureBlend = -1.f;
								Test->TestTrue(TEXT("트럭 유리 원본 색을 별도 툰 슬롯에 유지"),
									SourceMaterial && Material &&
									SourceMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), SourceGlassTint) &&
									Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TintColor")), RenderGlassTint) &&
									SourceGlassTint.Equals(RenderGlassTint, 0.005f)
									&& Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("TexBlend")), TextureBlend)
									&& TextureBlend < 0.01f);
							}
						}
					}
					const FString ShotDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
						/ (bProductIconAspect ? TEXT("WorldMapValidation/ProductIconAspect") : TEXT("WorldMapValidation/FactoryTruck")));
					IFileManager::Get().MakeDirectory(*ShotDir, true);
					FirstShotPath = ShotDir / TEXT("factory_open.png");
					IFileManager::Get().Delete(*FirstShotPath);
					FScreenshotRequest::RequestScreenshot(FirstShotPath, true, false);
					Advance();
					return false;
				}
				TArray<USkeletalMeshComponent*> SkeletalMeshes;
				Stage->GetComponents<USkeletalMeshComponent>(SkeletalMeshes);
				for (USkeletalMeshComponent* Mesh : SkeletalMeshes)
				{
					if (Mesh && Mesh->GetBoneIndex(TEXT("bucket")) != INDEX_NONE) { Excavators.Add(Mesh); }
				}
				if (!Test->TestEqual(TEXT("실제 상세 굴착기 9대"), Excavators.Num(), UMineManager::MaxLineCount)) { return true; }
				for (const TWeakObjectPtr<USkeletalMeshComponent>& WeakMesh : Excavators)
				{
					USkeletalMeshComponent* Mesh = WeakMesh.Get();
					InitialTimes.Add(Mesh->GetPosition());
					InitialBuckets.Add(Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("bucket"))));
					ClipMoved.Add(false);
					BucketMoved.Add(false);
				}
				Advance();
				return false;
			}
			if (State == 3)
			{
				if (bFactoryTruck)
				{
					if (!bFirstShotDone)
					{
						if (FScreenshotRequest::IsScreenshotRequested() || IFileManager::Get().FileSize(*FirstShotPath) <= 0) { return false; }
						bFirstShotDone = true;
						StateStartedAt = Now;
					}
					if (UStaticMeshComponent* Truck = Trucks.Num() == 1 ? Trucks[0].Get() : nullptr)
					{
						bTruckMoved |= !Truck->GetRelativeLocation().Equals(InitialTruckLocation, 0.1);
					}
					if (Now - StateStartedAt < 2.0) { return false; }
					Test->TestTrue(TEXT("실제 게임 프레임에서 공장 트럭 이동"), bTruckMoved);
					const FString ShotDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
						/ (bProductIconAspect ? TEXT("WorldMapValidation/ProductIconAspect") : TEXT("WorldMapValidation/FactoryTruck")));
					ShotPath = ShotDir / TEXT("factory_live.png");
					IFileManager::Get().Delete(*ShotPath);
					FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
					Advance();
					return false;
				}
				for (int32 Index = 0; Index < Excavators.Num(); ++Index)
				{
					USkeletalMeshComponent* Mesh = Excavators[Index].Get();
					if (!Test->TestNotNull(FString::Printf(TEXT("채광 굴착기 %d 유지"), Index), Mesh)) { return true; }
					ClipMoved[Index] |= !FMath::IsNearlyEqual(Mesh->GetPosition(), InitialTimes[Index], 0.01f);
					BucketMoved[Index] |= !Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("bucket"))).Equals(InitialBuckets[Index], 0.01f);
				}
				if (Now - StateStartedAt < 2.0) { return false; }
				for (int32 Index = 0; Index < Excavators.Num(); ++Index)
				{
					Test->TestTrue(FString::Printf(TEXT("실제 엔진 프레임에서 굴착기 %d 클립 전진"), Index), ClipMoved[Index]);
					Test->TestTrue(FString::Printf(TEXT("실제 엔진 프레임에서 굴착기 %d 버킷 이동"), Index), BucketMoved[Index]);
				}
				const FString ShotDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("WorldMapValidation/MiningMotion"));
				IFileManager::Get().MakeDirectory(*ShotDir, true);
				ShotPath = ShotDir / TEXT("nine_live.png");
				FScreenshotRequest::RequestScreenshot(ShotPath, true, false);
				Advance();
				return false;
			}
			if (State == 4)
			{
				if (FScreenshotRequest::IsScreenshotRequested() || IFileManager::Get().FileSize(*ShotPath) <= 0) { return false; }
				if (UCountryDetailWidget* Detail = ActiveDetail(Panel.Get())) { Detail->DeactivateWidget(); }
				Advance();
				return false;
			}
			if (State == 5)
			{
				if (Panel.IsValid() && Panel->IsDrawerOpen()) { return false; }
				if (Panel.IsValid()) { Panel->NativeOnHandleBackAction(); }
				Advance();
				return false;
			}
			return !Panel.IsValid() || !Panel->IsActivated();
		}

	private:
		void CheckProductIconAspect(UCountryDetailWidget* Detail)
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail, TEXT("FactoryLineList"));
			UWorldFactoryLineWidget* Row = List && List->GetChildrenCount() > 0
				? Cast<UWorldFactoryLineWidget>(List->GetChildAt(0)) : nullptr;
			UImage* Icon = Named<UImage>(Row, TEXT("IconImage"));
			UTexture2D* Source = W.Products[0].Icon.LoadSynchronous();
			if (!Test->TestTrue(TEXT("실제 생산 행의 원본 제품 이미지"), Row && Icon && IsShown(Icon)
				&& Source && Icon->GetBrush().GetResourceObject() == Source)) { return; }
			Test->TestTrue(TEXT("원본 제조 제품 이미지 384x288"), Source->GetSizeX() == 384 && Source->GetSizeY() == 288);
			const FBox2f UV = Icon->GetBrush().GetUVRegion();
			Test->TestTrue(TEXT("제품 이미지 전체 UV를 사용하고 잘라내지 않는다"), !UV.bIsValid
				|| (UV.Min.Equals(FVector2f::ZeroVector, 0.001f) && UV.Max.Equals(FVector2f(1.f, 1.f), 0.001f)));
			const FGeometry& Geo = Icon->GetCachedGeometry();
			const FVector2D LocalSize = Geo.GetLocalSize();
			const FVector2D Origin = Geo.LocalToAbsolute(FVector2D::ZeroVector);
			const double RenderWidth = (Geo.LocalToAbsolute(FVector2D(LocalSize.X, 0.0)) - Origin).Size();
			const double RenderHeight = (Geo.LocalToAbsolute(FVector2D(0.0, LocalSize.Y)) - Origin).Size();
			const double SourceAspect = static_cast<double>(Source->GetSizeX()) / Source->GetSizeY();
			const double RenderAspect = RenderHeight > 0.5 ? RenderWidth / RenderHeight : 0.0;
			Test->TestTrue(FString::Printf(TEXT("실제 제품 이미지 비율 %.3f = 원본 %.3f"), RenderAspect, SourceAspect),
				RenderWidth > 0.5 && RenderHeight > 0.5 && FMath::IsNearlyEqual(RenderAspect, SourceAspect, 0.02));
			const FBox2 Plate = BoxOf(Row->GetWidgetFromName(TEXT("PlateCell")));
			const FBox2 Picture = BoxOf(Icon);
			Test->TestTrue(TEXT("제품 그림 칸은 정사각형"), Plate.bValid && FMath::Abs(Plate.W - Plate.H) <= 1.0);
			Test->TestTrue(TEXT("제품 이미지 전체가 그림 칸 안에 표시된다"), Picture.bValid && Plate.bValid
				&& Picture.L >= Plate.L - 1.0 && Picture.R() <= Plate.R() + 1.0
				&& Picture.T >= Plate.T - 1.0 && Picture.B() <= Plate.B() + 1.0);
		}

		void Advance() { ++State; StateStartedAt = FPlatformTime::Seconds(); }
		FAutomationTestBase* Test = nullptr;
		UWorld* PlayWorld = nullptr;
		FDrawerFixtures W;
		FFixtureBackup Backup;
		UUIBase* UIBase = nullptr;
		TWeakObjectPtr<UBuildOpenWidget> Entry;
		TWeakObjectPtr<UWorldMapPanelWidget> Panel;
		FObjectProperty* CachedSaveProp = nullptr;
		UObject* OriginalCachedSave = nullptr;
		int32 State = 0;
		int32 PromptWaitFrames = 0;
		double StateStartedAt = 0.0;
		EResourceType MineResource = EResourceType::None;
		bool bFactoryTruck = false;
		bool bProductIconAspect = false;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> Trucks;
		FVector InitialTruckLocation = FVector::ZeroVector;
		bool bTruckMoved = false;
		bool bFirstShotDone = false;
		FString FirstShotPath;
		TArray<TWeakObjectPtr<USkeletalMeshComponent>> Excavators;
		TArray<float> InitialTimes;
		TArray<FTransform> InitialBuckets;
		TArray<bool> ClipMoved;
		TArray<bool> BucketMoved;
		FString ShotPath;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerMiningMotionTest, "CGR.Overseas.DrawerLive.MiningMotion",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerMiningMotionTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController()))
	{
		AddError(TEXT("렌더 가능한 실제 MainMap -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	const EResourceType* MineResource = W.MineResources.FindByPredicate([](EResourceType Resource)
	{
		return Resource != EResourceType::None && Resource != EResourceType::Oil;
	});
	if (!TestNotNull(TEXT("굴착기를 쓰는 노천광산 자원"), MineResource)) { return false; }
	AddInfo(FString::Printf(TEXT("loaded target mine country=%d lines=%d rateLv=%d storageLv=%d"),
		static_cast<int32>(W.MineCountry), W.MineMgr->GetMineLines(W.MineCountry).Num(),
		W.MineMgr->GetUpgradeLevel(W.MineCountry, EMineUpgradeType::MiningRate),
		W.MineMgr->GetUpgradeLevel(W.MineCountry, EMineUpgradeType::MiningStorage)));
	for (ECountryType Country : W.MineMgr->GetActiveCountries())
	{
		const int32 RateLevel = W.MineMgr->GetUpgradeLevel(Country, EMineUpgradeType::MiningRate);
		const int32 StorageLevel = W.MineMgr->GetUpgradeLevel(Country, EMineUpgradeType::MiningStorage);
		for (const FMineLineState& Line : W.MineMgr->GetMineLines(Country))
		{
			FMineIntakeState Intake;
			const bool bFound = W.MineMgr->GetIntakeState(Country, Line.Resource, Intake);
			AddInfo(FString::Printf(TEXT("loaded mine country=%d resource=%d rateLv=%d storageLv=%d stock=%lld cap=%lld full=%d valid=%d"),
				static_cast<int32>(Country), static_cast<int32>(Line.Resource), RateLevel, StorageLevel,
				bFound ? Intake.Stock : -1, bFound ? Intake.Cap : -1, bFound && Intake.bFull, bFound));
		}
	}
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* Dock = Cast<UBuildOpenWidget>(Candidate);
		if (Dock && (!Entry || Dock->IsActivated())) { Entry = Dock; }
	}
	if (!TestNotNull(TEXT("실제 월드맵 진입 도크"), Entry)) { return false; }
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FMiningMotionCommand>(this, PlayWorld, W, UIBase, Entry, *MineResource));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerFactoryTruckTest, "CGR.Overseas.DrawerLive.FactoryTruck",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerFactoryTruckTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController()))
	{
		AddError(TEXT("렌더 가능한 실제 MainMap -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* Dock = Cast<UBuildOpenWidget>(Candidate);
		if (Dock && (!Entry || Dock->IsActivated())) { Entry = Dock; }
	}
	if (!TestNotNull(TEXT("실제 월드맵 진입 도크"), Entry)) { return false; }
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FMiningMotionCommand>(this, PlayWorld, W, UIBase, Entry, EResourceType::None, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasDrawerProductIconAspectTest, "CGR.Overseas.DrawerLive.ProductIconAspect",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasDrawerProductIconAspectTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController()))
	{
		AddError(TEXT("렌더 가능한 실제 MainMap -game 세션이 필요합니다."));
		return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* Dock = Cast<UBuildOpenWidget>(Candidate);
		if (Dock && (!Entry || Dock->IsActivated())) { Entry = Dock; }
	}
	if (!TestNotNull(TEXT("실제 월드맵 진입 도크"), Entry)) { return false; }
	FAutomationTestFramework::Get().EnqueueLatentCommand(
		MakeShared<FMiningMotionCommand>(this, PlayWorld, W, UIBase, Entry, EResourceType::None, true, true));
	return true;
}

namespace CGRDrawerLive
{
	class FAdditionFeedbackCommand final : public IAutomationLatentCommand
	{
	public:
		FAdditionFeedbackCommand(FAutomationTestBase* InTest, const FDrawerFixtures& InFixtures,
			UUIBase* InUIBase, UBuildOpenWidget* InEntry)
			: Test(InTest), W(InFixtures), UIBase(InUIBase), Entry(InEntry), bReducedBefore(FMotionGate::IsReduced())
		{
			Backup.Capture(W.GI);
			FMotionGate::SetReduced(false);
			W.SeedFactory(W.FactoryCountry, {}, {}, Backup.Factory);
			W.SeedMine(W.MineCountry, {}, {}, Backup.Mine);
			W.SetMoney(1000000000000LL);
			CachedSaveProp = FindFProperty<FObjectProperty>(UBuildOpenWidget::StaticClass(), TEXT("CachedSaveMgr"));
			if (CachedSaveProp)
			{
				OriginalCachedSave = CachedSaveProp->GetObjectPropertyValue_InContainer(Entry.Get());
				CachedSaveProp->SetObjectPropertyValue_InContainer(Entry.Get(), nullptr);
			}
			ShotDir = LiveDir() / TEXT("AdditionFeedback");
			IFileManager::Get().MakeDirectory(*ShotDir, true);
			Advance();
		}

		virtual ~FAdditionFeedbackCommand() override
		{
			if (UWorldMapPanelWidget* Map = Panel.Get(); Map && Map->IsActivated()) Map->DeactivateWidget();
			FMotionGate::SetReduced(bReducedBefore);
			Backup.Restore(W.GI);
			if (CachedSaveProp && Entry.IsValid())
			{
				CachedSaveProp->SetObjectPropertyValue_InContainer(Entry.Get(), OriginalCachedSave);
			}
		}

		virtual bool Update() override
		{
			const double Age = FPlatformTime::Seconds() - StartedAt;
			if (Age > 8.0) { Test->AddError(FString::Printf(TEXT("AdditionFeedback 단계 %d 시간 초과"), State)); return true; }
			if (State == 0)
			{
				if (UIBase->GetPromptStackCount() > 0)
				{
					if (++WaitFrames % 20 == 1)
					{
						if (UCommonActivatableWidget* Prompt = UIBase->GetActivePromptWidget()) Prompt->DeactivateWidget();
					}
					return false;
				}
				if (!Test->TestTrue(TEXT("실제 도크 월드맵 열기"), CallNoArg(Entry.Get(), TEXT("OnWorldMapButtonClicked")))) return true;
				Advance(); return false;
			}
			if (State == 1)
			{
				UWorldMapPanelWidget* Map = Cast<UWorldMapPanelWidget>(UIBase->GetActivePromptWidget());
				if (!Map || !Map->IsActivated()) return false;
				Panel = Map;
				if (!Test->TestTrue(TEXT("공장 핀 실제 클릭"), ClickPin(Map, W.FactoryCountry))) return true;
				Advance(); return false;
			}
			if (State == 2 || State == 7)
			{
				const bool bMine = State == 7;
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				if (!Detail || !Detail->IsActivated() || Detail->GetCurrentCountry() != (bMine ? W.MineCountry : W.FactoryCountry)) return false;
				UDrawerPageToggleWidget* Toggle = Named<UDrawerPageToggleWidget>(Detail, TEXT("PageToggle"));
				UButtonWidget* Segment = Named<UButtonWidget>(Toggle, TEXT("UpgradeSegment"));
				if (!Test->TestNotNull(TEXT("실제 강화 페이지 버튼"), Segment)) return true;
				Segment->SimulateClick(); Advance(); return false;
			}
			if (State == 3 || State == 8)
			{
				if (Age < 1.3) return false;
				const bool bMine = State == 8;
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				UDrawerPageToggleWidget* Toggle = Named<UDrawerPageToggleWidget>(Detail, TEXT("PageToggle"));
				if (!Toggle || Toggle->GetPage() != CountryDrawer::EDrawerPage::Upgrade) return false;
				Target = FindExpansionSlot(Detail, bMine);
				UCostActionButtonWidget* Button = Target.IsValid() ? Target->GetUpgradeButton() : nullptr;
				if (!Button || !HasGeometry(Button)) return false;
				if (!Test->TestTrue(TEXT("강화 버튼 실제 히트 영역"), ReadyToPress(AbsCenter(Button), Button))) return true;
				Test->AddInfo(HitReport(AbsCenter(Button), Button));
				BaseScale = Target->GetRenderTransform().Scale;
				BaseOpacity = Target->GetRenderOpacity();
				BaseClipping = Target->GetClipping();
				TouchTap(AbsCenter(Button));
				const int32 Level = bMine ? W.MineMgr->GetUpgradeLevel(W.MineCountry, EMineUpgradeType::LineExpansion)
					: W.FactoryMgr->GetUpgradeLevel(W.FactoryCountry, EWorldFactoryUpgradeType::LineExpansion);
				if (!Test->TestEqual(bMine ? TEXT("광산 실제 버튼 증설 성공") : TEXT("공장 실제 버튼 증설 성공"), Level, 1)) return true;
				Test->TestTrue(TEXT("강화 팝은 트레이 밖의 확대 경계까지 표시"),
					Target->GetClipping() == EWidgetClipping::ClipToBoundsWithoutIntersecting);
				for (UWidget* Ancestor = Target->GetParent(); Ancestor; Ancestor = Ancestor->GetParent())
				{
					Test->TestTrue(FString::Printf(TEXT("강화 팝을 막는 Always 클립 없음: %s"), *Ancestor->GetName()),
						Ancestor->GetClipping() != EWidgetClipping::ClipToBoundsAlways);
				}
				bObservedScale = false; Advance(); return false;
			}
			if (State == 4 || State == 9)
			{
				if (!Target.IsValid()) { Test->AddError(TEXT("강화 행이 사라졌습니다")); return true; }
				bObservedScale |= !Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f);
				if (Age < 0.18) return false;
				Test->TestTrue(State == 4 ? TEXT("공장 성공 팝 스케일 변화") : TEXT("광산 증설 팝 스케일 변화"), bObservedScale);
				if (State == 4)
				{
					FirstShot = ShotDir / TEXT("factory_expansion_pop.png");
					FScreenshotRequest::RequestScreenshot(FirstShot, true, false);
				}
				Advance(); return false;
			}
			if (State == 5 || State == 10)
			{
				if (Age < 0.55 || (State == 5 && (FScreenshotRequest::IsScreenshotRequested() || IFileManager::Get().FileSize(*FirstShot) <= 0))) return false;
				Test->TestTrue(TEXT("0.5초 후 강화 행 변환·불투명도 원복"), Target.IsValid()
					&& Target->GetClipping() == BaseClipping
					&& Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f)
					&& FMath::IsNearlyEqual(Target->GetRenderOpacity(), BaseOpacity, 0.002f));
				if (State == 5)
				{
					FScreenshotRequest::RequestScreenshot(ShotDir / TEXT("factory_expansion_settled.png"), true, false);
				}
				Advance(); return false;
			}
			if (State == 6)
			{
				if (FScreenshotRequest::IsScreenshotRequested()
					|| IFileManager::Get().FileSize(*(ShotDir / TEXT("factory_expansion_settled.png"))) <= 0) return false;
				if (!bSecondClicked)
				{
					UCostActionButtonWidget* Button = Target.IsValid() ? Target->GetUpgradeButton() : nullptr;
					if (!Button || !ReadyToPress(AbsCenter(Button), Button)) { Test->AddError(TEXT("두 번째 공장 강화 버튼 터치 불가")); return true; }
					TouchTap(AbsCenter(Button));
					Test->TestEqual(TEXT("두 번째 공장 강화 성공"),
						W.FactoryMgr->GetUpgradeLevel(W.FactoryCountry, EWorldFactoryUpgradeType::LineExpansion), 2);
					bSecondClicked = true;
					StartedAt = FPlatformTime::Seconds();
					return false;
				}
				if (Age < 0.10) return false;
				Test->TestFalse(TEXT("페이지 전환 전 공장 강화 팝 진행 중"),
					Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f));
				UDrawerPageToggleWidget* Toggle = Named<UDrawerPageToggleWidget>(ActiveDetail(Panel.Get()), TEXT("PageToggle"));
				if (UButtonWidget* Segment = Named<UButtonWidget>(Toggle, TEXT("ProductionSegment"))) Segment->SimulateClick();
				Test->TestTrue(TEXT("생산 페이지 전환 즉시 강화 행 원복"), Target.IsValid()
					&& Target->GetClipping() == BaseClipping
					&& Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f)
					&& FMath::IsNearlyEqual(Target->GetRenderOpacity(), BaseOpacity, 0.002f));
				if (!Test->TestTrue(TEXT("광산 핀 실제 클릭"), ClickPin(Panel.Get(), W.MineCountry))) return true;
				Advance(); return false;
			}
			if (State == 11)
			{
				FMotionGate::SetReduced(true);
				UCostActionButtonWidget* Button = Target.IsValid() ? Target->GetUpgradeButton() : nullptr;
				if (!Button || !HasGeometry(Button) || !ReadyToPress(AbsCenter(Button), Button))
				{
					Test->AddError(TEXT("광산 강화 버튼이 보이지 않거나 터치 불가입니다")); return true;
				}
				TouchTap(AbsCenter(Button));
				Test->TestEqual(TEXT("모션 감소 상태 광산 증설 성공"), W.MineMgr->GetUpgradeLevel(W.MineCountry, EMineUpgradeType::LineExpansion), 2);
				Test->TestTrue(TEXT("모션 감소 즉시 스케일 고정"), Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f));
				Test->TestTrue(TEXT("모션 감소는 기존 클리핑 유지"), Target->GetClipping() == BaseClipping);
				Test->TestTrue(TEXT("모션 감소 즉시 불투명도 강조"), Target->GetRenderOpacity() < BaseOpacity);
				Advance(); return false;
			}
			if (State == 12)
			{
				Test->TestTrue(TEXT("모션 감소 중 스케일 고정"), Target.IsValid()
					&& Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f));
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				UPanelHeaderWidget* Header = Named<UPanelHeaderWidget>(Detail, TEXT("PanelHeader"));
				UCloseButtonWidget* Close = Header ? Header->GetCloseButton() : nullptr;
				if (!Test->TestTrue(TEXT("실제 헤더 X 터치 가능"),
					Close && HasGeometry(Close) && ReadyToPress(AbsCenter(Close), Close))) return true;
				TouchTap(AbsCenter(Close));
				if (!Test->TestTrue(TEXT("헤더 X로 서랍 닫힘"), !Detail->IsActivated())) return true;
				if (!Test->TestTrue(TEXT("닫기 즉시 변환·불투명도 복원"), Target.IsValid()
					&& Target->GetClipping() == BaseClipping
					&& Target->GetRenderTransform().Scale.Equals(BaseScale, 0.002f)
					&& FMath::IsNearlyEqual(Target->GetRenderOpacity(), BaseOpacity, 0.002f))) return true;
				FMotionGate::SetReduced(bReducedBefore);
				if (!Test->TestTrue(TEXT("같은 광산 재열기"), ClickPin(Panel.Get(), W.MineCountry))) return true;
				Advance(); return false;
			}
			if (State == 13)
			{
				UCountryDetailWidget* Detail = ActiveDetail(Panel.Get());
				if (!Detail || !Detail->IsActivated()) return false;
				UUpgradeSlot* Reopened = FindExpansionSlot(Detail, true);
				Test->TestTrue(TEXT("재열기에서 성공 팝 재생 없음"), Reopened
					&& Reopened->GetClipping() == BaseClipping
					&& Reopened->GetRenderTransform().Scale.Equals(BaseScale, 0.002f)
					&& FMath::IsNearlyEqual(Reopened->GetRenderOpacity(), BaseOpacity, 0.002f));
				Test->AddInfo(FString::Printf(TEXT("AdditionFeedback PNG: %s"), *ShotDir));
				return true;
			}
			return true;
		}

	private:
		void Advance() { ++State; StartedAt = FPlatformTime::Seconds(); }
		UUpgradeSlot* FindExpansionSlot(UCountryDetailWidget* Detail, bool bMine) const
		{
			UPanelWidget* List = Named<UPanelWidget>(Detail, bMine ? TEXT("MineEnhanceList") : TEXT("FactoryEnhanceList"));
			FText Title;
			if (bMine) { FMineUpgradeDefinition Def; if (W.Tables->GetMineUpgradeDefinition(EMineUpgradeType::LineExpansion, Def)) Title = Def.DisplayName; }
			else { FWorldFactoryUpgradeDefinition Def; if (W.Tables->GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType::LineExpansion, Def)) Title = Def.DisplayName; }
			for (int32 Index = 0; List && Index < List->GetChildrenCount(); ++Index)
			{
				UUpgradeSlot* Candidate = Cast<UUpgradeSlot>(List->GetChildAt(Index));
				if (Candidate && Candidate->Description.EqualTo(Title)) return Candidate;
			}
			return nullptr;
		}
		FAutomationTestBase* Test;
		FDrawerFixtures W;
		FFixtureBackup Backup;
		TWeakObjectPtr<UUIBase> UIBase;
		TWeakObjectPtr<UBuildOpenWidget> Entry;
		TWeakObjectPtr<UWorldMapPanelWidget> Panel;
		TWeakObjectPtr<UUpgradeSlot> Target;
		FObjectProperty* CachedSaveProp = nullptr;
		UObject* OriginalCachedSave = nullptr;
		FVector2D BaseScale = FVector2D(1.f, 1.f);
		EWidgetClipping BaseClipping = EWidgetClipping::Inherit;
		float BaseOpacity = 1.f;
		bool bReducedBefore = false;
		bool bObservedScale = false;
		bool bSecondClicked = false;
		int32 State = -1;
		int32 WaitFrames = 0;
		double StartedAt = 0.0;
		FString ShotDir;
		FString FirstShot;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOverseasAdditionFeedbackTest, "CGR.Overseas.DrawerLive.AdditionFeedback",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FOverseasAdditionFeedbackTest::RunTest(const FString&)
{
	using namespace CGRDrawerLive;
	UWorld* PlayWorld = FindPlayWorld();
	UGameInstance* GI = PlayWorld ? PlayWorld->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!FApp::CanEverRender() || !GI || !UIBase || !Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController()))
	{
		AddError(TEXT("렌더 가능한 MainMap -game 세션이 필요합니다.")); return false;
	}
	FDrawerFixtures W;
	FString Error;
	if (!W.Resolve(GI, Error)) { AddError(Error); return false; }
	TArray<UUserWidget*> Found;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UBuildOpenWidget::StaticClass(), false);
	UBuildOpenWidget* Entry = nullptr;
	for (UUserWidget* Candidate : Found)
	{
		UBuildOpenWidget* Dock = Cast<UBuildOpenWidget>(Candidate);
		if (Dock && (!Entry || Dock->IsActivated())) Entry = Dock;
	}
	if (!TestNotNull(TEXT("실제 월드맵 진입 도크"), Entry)) return false;
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FAdditionFeedbackCommand>(this, W, UIBase, Entry));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
