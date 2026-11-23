#include "Misc/AutomationTest.h"

// 실제 RHI·플레이 월드가 있어야 하는 시험 ― 격리 -game 스탠드얼론(Tools/ProbabilityInfo/run_game_checks.ps1)이나 PIE 에서 돈다.
// FImage(ImageCore) 가 에디터 타깃에만 링크되어 에디터 바이너리(-game 포함) 한정이다.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Tests/ProbabilityInfoFixtures.h"

#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGroupHeaderWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityItemRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityMatrixCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityPityRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityTabButtonWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoPanelWidget.h"
#include "UI/UIBase.h"
#include "UObject/StrongObjectPtr.h"

namespace ProbabilityInfoPanelTestLocal
{
	static constexpr int32 CaptureWidths[] = { 2304, 3120 };
	static constexpr int32 CaptureHeight = 1440;
	// 화면 위 다른 팝업보다 위 ― 뒤로가기 시험에서 이 창이 맨 위여야 한다
	static constexpr int32 PopupZOrder = 2000;
	static constexpr double EdgeTolerance = 0.5;

	struct FContext
	{
		UWorld* World = nullptr;
		UGameInstance* GameInstance = nullptr;
		APlayerController* PlayerController = nullptr;
		UTableManagerSubsystem* Tables = nullptr;
	};

	struct FBox2DLayout
	{
		bool bFound = false;
		double Left = 0.0, Top = 0.0, Width = 0.0, Height = 0.0;
		double Right() const { return Left + Width; }
		double Bottom() const { return Top + Height; }
		bool HasArea() const { return bFound && Width > 0.5 && Height > 0.5; }
	};

	static UWorld* FindPlayWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		// PIE 우선 2패스 ― 둘 다 떠 있을 때 어느 쪽을 잡을지 확정한다
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				if (WorldContext.WorldType == Wanted && WorldContext.World())
				{
					return WorldContext.World();
				}
			}
		}
		return nullptr;
	}

	static bool MakeContext(FAutomationTestBase& Test, FContext& Out)
	{
		if (!FApp::CanEverRender())
		{
			// -nullrhi 면 지오메트리가 전부 0 이라 「안에 있다」「겹치지 않는다」가 조용히 참이 된다
			Test.AddError(TEXT("렌더 불가 세션입니다(-nullrhi). 실제 RHI 의 -game 또는 PIE 에서 실행하세요."));
			return false;
		}
		Out.World = FindPlayWorld();
		Out.GameInstance = Out.World ? Out.World->GetGameInstance() : nullptr;
		Out.PlayerController = Out.World ? Out.World->GetFirstPlayerController() : nullptr;
		Out.Tables = Out.GameInstance ? Out.GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (!Out.PlayerController || !Out.Tables)
		{
			Test.AddError(TEXT("플레이 월드·플레이어 컨트롤러·TableManager 가 없습니다 ― -game 스탠드얼론이나 PIE 에서 실행하세요."));
			return false;
		}
		return true;
	}

	static TSubclassOf<UUserWidget> PanelClass(const FContext& Context)
	{
		const TSubclassOf<UUserWidget> Found = Context.Tables->GetWidgetClass(EWidgetType::ProbabilityInfoPanel);
		return Found && Found->IsChildOf(UProbabilityInfoPanelWidget::StaticClass()) ? Found : nullptr;
	}

	/** 뷰포트에 올리지 않은 창 ― FWidgetRenderer 로 원하는 화면 폭에 그린다 */
	struct FDetachedPanel
	{
		TStrongObjectPtr<UProbabilityInfoPanelWidget> Panel;
		// UWidget 은 Slate 위젯을 약하게만 쥔다 ― 이 참조를 버리면 그 자리에서 NativeDestruct(탭 그룹 해제)되고 지오메트리도 사라진다
		TSharedPtr<SWidget> Slate;

		UProbabilityInfoPanelWidget* Get() const { return Panel.Get(); }
		UProbabilityInfoPanelWidget* operator->() const { return Panel.Get(); }
		bool IsValid() const { return Panel.IsValid() && Slate.IsValid(); }
	};

	static FDetachedPanel CreateDetached(const FContext& Context, const FProbabilityInfoSpec& Spec)
	{
		FDetachedPanel Out;
		const TSubclassOf<UUserWidget> Cls = PanelClass(Context);
		UProbabilityInfoPanelWidget* Created = Cls ? CreateWidget<UProbabilityInfoPanelWidget>(Context.PlayerController, Cls) : nullptr;
		if (Created)
		{
			Created->SetSpec(Spec);
			Out.Panel.Reset(Created);
			Out.Slate = Created->TakeWidget();
		}
		return Out;
	}

	template <typename T>
	static T* Named(UUserWidget* Host, const TCHAR* Name)
	{
		return Host ? Cast<T>(Host->GetWidgetFromName(FName(Name))) : nullptr;
	}

	static bool IsShown(const UWidget* Widget)
	{
		if (!Widget)
		{
			return false;
		}
		const ESlateVisibility Vis = Widget->GetVisibility();
		return Vis != ESlateVisibility::Collapsed && Vis != ESlateVisibility::Hidden;
	}

	static FString TextOf(UUserWidget* Host, const TCHAR* Name)
	{
		const UTextBlock* Text = Named<UTextBlock>(Host, Name);
		return Text ? Text->GetText().ToString() : FString(TEXT("<없음>"));
	}

	template <typename T>
	static int32 CountChildrenOf(const UPanelWidget* Panel)
	{
		int32 Count = 0;
		for (int32 Index = 0; Panel && Index < Panel->GetChildrenCount(); ++Index)
		{
			Count += Panel->GetChildAt(Index) && Panel->GetChildAt(Index)->IsA<T>() ? 1 : 0;
		}
		return Count;
	}

	static int32 SelectedTabButton(const UHorizontalBox* TabRow)
	{
		for (int32 Index = 0; TabRow && Index < TabRow->GetChildrenCount(); ++Index)
		{
			const UCommonButtonBase* Button = Cast<UCommonButtonBase>(TabRow->GetChildAt(Index));
			if (Button && Button->GetSelected())
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	static FBox2DLayout Measure(const UWidget* Widget, const FVector2D& Origin)
	{
		FBox2DLayout Out;
		if (!Widget || !IsShown(Widget))
		{
			return Out;
		}
		const FSlateRect Rect = Widget->GetCachedGeometry().GetLayoutBoundingRect();
		Out.bFound = true;
		Out.Left = Rect.Left - Origin.X;
		Out.Top = Rect.Top - Origin.Y;
		Out.Width = Rect.Right - Rect.Left;
		Out.Height = Rect.Bottom - Rect.Top;
		return Out;
	}

	static bool Inside(const FBox2DLayout& Frame, const FBox2DLayout& Inner)
	{
		return Inner.Left >= Frame.Left - EdgeTolerance && Inner.Top >= Frame.Top - EdgeTolerance
			&& Inner.Right() <= Frame.Right() + EdgeTolerance && Inner.Bottom() <= Frame.Bottom() + EdgeTolerance;
	}

	static FString Describe(const FBox2DLayout& Box)
	{
		return Box.bFound ? FString::Printf(TEXT("(%.1f, %.1f, %.1f x %.1f)"), Box.Left, Box.Top, Box.Width, Box.Height) : FString(TEXT("(없음)"));
	}

	// raw target(false) ― true target 은 하드웨어 sRGB 쓰기와 Slate 셰이더 감마가 겹친다 (WorldMapMedallionTests 와 같은 판단)
	static bool DrawToImage(const TSharedRef<SWidget>& Widget, FIntPoint Size, FImage& OutImage)
	{
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(FVector2D(Size.X, Size.Y), TF_Bilinear, false));
		if (!Target.IsValid())
		{
			return false;
		}
		// 첫 패스는 레이아웃만 세운다 ― 지오메트리가 잡힌 다음 패스라야 셸 재질의 px 보정과 자식 크기가 맞는다
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Renderer.DrawWidget(Target.Get(), Widget, 1.f, FVector2D(Size.X, Size.Y), Pass == 0 ? 1.f : 0.f);
			FlushRenderingCommands();
		}
		if (!FImageUtils::GetRenderTargetImage(Target.Get(), OutImage) || OutImage.Format != ERawImageFormat::BGRA8)
		{
			return false;
		}
		OutImage.GammaSpace = EGammaSpace::sRGB;
		return true;
	}

	static bool SavePNG(const FImage& Image, const FString& Path)
	{
		TArray64<uint8> Bytes;
		return FImageUtils::CompressImage(Bytes, TEXT("png"), Image) && FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	static FString RenderDirectory()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ProbabilityInfo") / TEXT("Render"));
	}

	/** 그린 뒤 창 위치 기준 상자들 ― Tools/MockupParity/compare.py 형식(그룹 → 부품 → x·y·w·h) */
	struct FMeasureSheet
	{
		TSharedRef<FJsonObject> Group = MakeShared<FJsonObject>();
		FVector2D Origin = FVector2D::ZeroVector;

		void Put(const FString& Name, const FBox2DLayout& Box)
		{
			if (!Box.HasArea())
			{
				return;
			}
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("x"), Box.Left);
			Json->SetNumberField(TEXT("y"), Box.Top);
			Json->SetNumberField(TEXT("w"), Box.Width);
			Json->SetNumberField(TEXT("h"), Box.Height);
			Group->SetObjectField(Name, Json);
		}

		void PutWidget(const FString& Name, const UWidget* Widget)
		{
			Put(Name, Measure(Widget, Origin));
		}
	};

	static void MeasurePanel(UProbabilityInfoPanelWidget* Panel, FMeasureSheet& Sheet)
	{
		const UWidget* PanelSize = Named<UWidget>(Panel, TEXT("PanelSize"));
		Sheet.Origin = PanelSize ? FVector2D(PanelSize->GetCachedGeometry().GetLayoutBoundingRect().GetTopLeft()) : FVector2D::ZeroVector;
		FBox2DLayout Ref = Measure(PanelSize, Sheet.Origin);
		{
			TSharedRef<FJsonObject> RefJson = MakeShared<FJsonObject>();
			RefJson->SetNumberField(TEXT("x"), 0.0);
			RefJson->SetNumberField(TEXT("y"), 0.0);
			RefJson->SetNumberField(TEXT("w"), Ref.Width);
			RefJson->SetNumberField(TEXT("h"), Ref.Height);
			Sheet.Group->SetObjectField(TEXT("__ref"), RefJson);
		}
		for (const TCHAR* Name : { TEXT("PanelSize"), TEXT("HeadSize"), TEXT("TitleText"), TEXT("TitleDividerLBox"), TEXT("TitleDividerRBox"),
			TEXT("UIE_CloseButton"), TEXT("TabTray"), TEXT("BandBox"), TEXT("BandText"), TEXT("DecisionBox"), TEXT("DecisionWhoText"),
			TEXT("DecisionPercentText"), TEXT("MatrixWell"), TEXT("ListSection"), TEXT("PityRow"), TEXT("NoteBand"), TEXT("NoteText"),
			TEXT("FootText"), TEXT("LockedHeaderText") })
		{
			Sheet.PutWidget(Name, Named<UWidget>(Panel, Name));
		}

		auto EachChild = [](const UPanelWidget* Box, TFunctionRef<void(int32, UWidget*)> Visit)
		{
			for (int32 Index = 0; Box && Index < Box->GetChildrenCount(); ++Index)
			{
				Visit(Index, Box->GetChildAt(Index));
			}
		};
		EachChild(Named<UPanelWidget>(Panel, TEXT("TabRow")), [&Sheet](int32 Index, UWidget* Child)
		{
			Sheet.PutWidget(FString::Printf(TEXT("Tab%d"), Index), Child);
		});
		EachChild(Named<UPanelWidget>(Panel, TEXT("BandChipRow")), [&Sheet](int32 Index, UWidget* Child)
		{
			Sheet.PutWidget(FString::Printf(TEXT("BandChip%d"), Index), Child);
		});
		EachChild(Named<UPanelWidget>(Panel, TEXT("SummaryRow")), [&Sheet](int32 Index, UWidget* Child)
		{
			UUserWidget* CellWidget = Cast<UUserWidget>(Child);
			Sheet.PutWidget(FString::Printf(TEXT("Cell%d"), Index), Child);
			Sheet.PutWidget(FString::Printf(TEXT("Cell%d.Grade"), Index), Named<UWidget>(CellWidget, TEXT("GradeText")));
			Sheet.PutWidget(FString::Printf(TEXT("Cell%d.Percent"), Index), Named<UWidget>(CellWidget, TEXT("PercentText")));
			Sheet.PutWidget(FString::Printf(TEXT("Cell%d.Sub"), Index), Named<UWidget>(CellWidget, TEXT("SubText")));
		});
		EachChild(Named<UPanelWidget>(Panel, TEXT("PityRow")), [&Sheet](int32 Index, UWidget* Child)
		{
			UUserWidget* PityWidget = Cast<UUserWidget>(Child);
			Sheet.PutWidget(FString::Printf(TEXT("Pity%d"), Index), Child);
			Sheet.PutWidget(FString::Printf(TEXT("Pity%d.Bar"), Index), Named<UWidget>(PityWidget, TEXT("BarSize")));
		});
		EachChild(Named<UPanelWidget>(Panel, TEXT("MatrixGrid")), [&Sheet](int32 Index, UWidget* Child)
		{
			Sheet.PutWidget(FString::Printf(TEXT("MatrixCell%d"), Index), Child);
		});
		int32 GroupIndex = 0;
		int32 RewardIndex = 0;
		int32 GridIndex = 0;
		EachChild(Named<UPanelWidget>(Panel, TEXT("ListBox")), [&](int32, UWidget* Child)
		{
			if (UUserWidget* Header = Cast<UProbabilityGroupHeaderWidget>(Child))
			{
				Sheet.PutWidget(FString::Printf(TEXT("Group%d"), GroupIndex++), Named<UWidget>(Header, TEXT("HeaderBox")));
			}
			else if (const UUniformGridPanel* Grid = Cast<UUniformGridPanel>(Child))
			{
				// 칸 수가 많아 첫 두 줄(4칸)만 잰다 ― 아래쪽은 스크롤 밖이라 그려지지 않아 지오메트리가 없다
				for (int32 ItemIndex = 0; ItemIndex < FMath::Min(4, Grid->GetChildrenCount()); ++ItemIndex)
				{
					UUserWidget* Item = Cast<UUserWidget>(Grid->GetChildAt(ItemIndex));
					Sheet.PutWidget(FString::Printf(TEXT("Item%d_%d"), GridIndex, ItemIndex), Item);
					Sheet.PutWidget(FString::Printf(TEXT("Item%d_%d.Percent"), GridIndex, ItemIndex), Named<UWidget>(Item, TEXT("PercentText")));
				}
				++GridIndex;
			}
			else if (UUserWidget* Reward = Cast<UProbabilityItemRowWidget>(Child))
			{
				Sheet.PutWidget(FString::Printf(TEXT("Reward%d"), RewardIndex), Reward);
				Sheet.PutWidget(FString::Printf(TEXT("Reward%d.Name"), RewardIndex), Named<UWidget>(Reward, TEXT("NameText")));
				Sheet.PutWidget(FString::Printf(TEXT("Reward%d.Percent"), RewardIndex), Named<UWidget>(Reward, TEXT("PercentText")));
				++RewardIndex;
			}
		});
		EachChild(Named<UPanelWidget>(Panel, TEXT("LockedBox")), [&Sheet](int32 Index, UWidget* Child)
		{
			UUserWidget* Locked = Cast<UUserWidget>(Child);
			Sheet.PutWidget(FString::Printf(TEXT("Locked%d"), Index), Child);
			Sheet.PutWidget(FString::Printf(TEXT("Locked%d.Text"), Index), Named<UWidget>(Locked, TEXT("LockedText")));
		});
	}

	// 줄바꿈을 허락한 글자(안내·맨 아래·보장 규칙)와 뽑기 품목 이름(말줄임) ― 나머지는 원하는 폭이 받은 폭을 넘으면 넘침이다
	static bool MayOverflow(const UTextBlock* Text, const UUserWidget* Host)
	{
		const FName Name = Text->GetFName();
		if (Name == FName(TEXT("NoteText")) || Name == FName(TEXT("FootText")) || Name == FName(TEXT("RuleText")))
		{
			return true;
		}
		// 출시 보상 줄(UIE_ProbabilityRewardRow)의 이름은 잘리면 안 된다 ― 뽑기 2열 칸만 말줄임
		return Name == FName(TEXT("NameText")) && Host && Host->GetClass()->GetName().StartsWith(TEXT("UIE_ProbabilityItemRow"));
	}

	struct FTextFitTally
	{
		int32 Checked = 0;
		// 창 밖 부품(탭·요약 칸·그룹 머리·품목·보장·표 칸·보상 줄) 안의 글자 ― 0 이면 부품 트리를 안 내려간 것이다
		int32 Nested = 0;
	};

	static void CheckTextFitIn(FAutomationTestBase& Test, UWidget* Widget, UUserWidget* Host, UUserWidget* Panel,
		const FString& Label, FTextFitTally& Tally, int32 Depth)
	{
		if (!Widget || Depth > 64 || !IsShown(Widget))
		{
			return;
		}
		// 부품은 자기 WidgetTree 를 가진다 ― 패널 트리의 자식 목록에는 부품 안 글자가 없다
		if (UUserWidget* Child = Cast<UUserWidget>(Widget))
		{
			CheckTextFitIn(Test, Child->GetRootWidget(), Child, Panel, Label, Tally, Depth + 1);
			return;
		}
		if (const UPanelWidget* Box = Cast<UPanelWidget>(Widget))
		{
			for (int32 Index = 0; Index < Box->GetChildrenCount(); ++Index)
			{
				CheckTextFitIn(Test, Box->GetChildAt(Index), Host, Panel, Label, Tally, Depth + 1);
			}
			return;
		}
		const UTextBlock* Text = Cast<UTextBlock>(Widget);
		if (!Text || MayOverflow(Text, Host) || Text->GetText().IsEmpty())
		{
			return;
		}
		const FVector2D Allotted = Text->GetCachedGeometry().GetLocalSize();
		if (Allotted.X <= 0.5)
		{
			// 스크롤 밖이라 그려지지 않은 줄 ― 지오메트리가 없다
			return;
		}
		++Tally.Checked;
		Tally.Nested += Host != Panel ? 1 : 0;
		const FVector2D Desired = Text->GetDesiredSize();
		if (Desired.X > Allotted.X + 1.0)
		{
			Test.AddError(FString::Printf(TEXT("%s: 「%s」(%s.%s) 글자 폭 %.1f > 받은 폭 %.1f ― 넘침"),
				*Label, *Text->GetText().ToString(), *GetNameSafe(Host ? Host->GetClass() : nullptr), *Text->GetName(), Desired.X, Allotted.X));
		}
	}

	static void CheckTextFit(FAutomationTestBase& Test, UProbabilityInfoPanelWidget* Panel, const FString& Label, FTextFitTally& Tally)
	{
		const int32 NestedBefore = Tally.Nested;
		CheckTextFitIn(Test, Panel->GetRootWidget(), Panel, Panel, Label, Tally, 0);
		Test.TestTrue(FString::Printf(TEXT("%s 부품 안 글자도 검사 (%d칸)"), *Label, Tally.Nested - NestedBefore), Tally.Nested > NestedBefore);
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoSpecRenderTest,
	"CGR.UI.ProbabilityInfo.SpecRender",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoSpecRenderTest::RunTest(const FString& Parameters)
{
	// 유니티 빌드에서 다른 파일로 새지 않게 함수 안에서만 연다
	using namespace ProbabilityInfoPanelTestLocal;
	FContext Context;
	if (!MakeContext(*this, Context))
	{
		return false;
	}
	struct FElementRow { EWidgetType Type; UClass* Parent; const TCHAR* What; };
	const FElementRow Rows[] = {
		{ EWidgetType::ProbabilityInfoPanel, UProbabilityInfoPanelWidget::StaticClass(), TEXT("ProbabilityInfoPanel") },
		{ EWidgetType::ProbabilityTabButton, UProbabilityTabButtonWidget::StaticClass(), TEXT("ProbabilityTabButton") },
		{ EWidgetType::ProbabilityGradeCell, UProbabilityGradeCellWidget::StaticClass(), TEXT("ProbabilityGradeCell") },
		{ EWidgetType::ProbabilityGroupHeader, UProbabilityGroupHeaderWidget::StaticClass(), TEXT("ProbabilityGroupHeader") },
		{ EWidgetType::ProbabilityItemRow, UProbabilityItemRowWidget::StaticClass(), TEXT("ProbabilityItemRow") },
		{ EWidgetType::ProbabilityPityRow, UProbabilityPityRowWidget::StaticClass(), TEXT("ProbabilityPityRow") },
		{ EWidgetType::ProbabilityRewardRow, UProbabilityItemRowWidget::StaticClass(), TEXT("ProbabilityRewardRow") },
		{ EWidgetType::ProbabilityMatrixCell, UProbabilityMatrixCellWidget::StaticClass(), TEXT("ProbabilityMatrixCell") },
	};
	for (const FElementRow& Row : Rows)
	{
		const TSubclassOf<UUserWidget> Cls = Context.Tables->GetWidgetClass(Row.Type);
		TestTrue(FString::Printf(TEXT("DT_WidgetClass %s 행 = %s 자식 (%s)"), Row.What, *GetNameSafe(Row.Parent), *GetNameSafe(Cls.Get())),
			Cls && Cls->IsChildOf(Row.Parent));
	}

	const FProbabilityInfoSpec Spec = ProbabilityInfoFixtures::MakeRecruitSpec();
	const FDetachedPanel Panel = CreateDetached(Context, Spec);
	if (!TestTrue(TEXT("채용형 창 생성"), Panel.IsValid()))
	{
		return false;
	}
	UProbabilityInfoPanelWidget* View = Panel.Get();

	UHorizontalBox* TabRow = Named<UHorizontalBox>(View, TEXT("TabRow"));
	TestEqual(TEXT("탭 버튼 3개"), CountChildrenOf<UProbabilityTabButtonWidget>(TabRow), 3);
	TestTrue(TEXT("탭 줄 보임"), IsShown(TabRow));
	TestEqual(TEXT("처음 고른 탭 = 0"), SelectedTabButton(TabRow), 0);
	if (UWidget* TabTray = Named<UWidget>(View, TEXT("TabTray")))
	{
		TestTrue(TEXT("탭 트레이 보임"), IsShown(TabTray));
	}
	TestEqual(TEXT("제목"), TextOf(View, TEXT("TitleText")), FString(TEXT("채용 확률 정보")));
	TestEqual(TEXT("띠 글"), TextOf(View, TEXT("BandText")), FString(TEXT("HR 31 적용 중")));
	TestTrue(TEXT("띠 보임"), IsShown(Named<UWidget>(View, TEXT("BandBox"))));
	TestFalse(TEXT("결정 띠 접힘"), IsShown(Named<UWidget>(View, TEXT("DecisionBox"))));
	TestFalse(TEXT("잠재 표 접힘"), IsShown(Named<UWidget>(View, TEXT("MatrixGrid"))));

	UUniformGridPanel* SummaryRow = Named<UUniformGridPanel>(View, TEXT("SummaryRow"));
	TestEqual(TEXT("요약 칸 5개"), CountChildrenOf<UProbabilityGradeCellWidget>(SummaryRow), 5);
	UUserWidget* FirstCell = SummaryRow && SummaryRow->GetChildrenCount() > 0 ? Cast<UUserWidget>(SummaryRow->GetChildAt(0)) : nullptr;
	UUserWidget* SecondCell = SummaryRow && SummaryRow->GetChildrenCount() > 1 ? Cast<UUserWidget>(SummaryRow->GetChildAt(1)) : nullptr;
	UUserWidget* LegendCell = SummaryRow && SummaryRow->GetChildrenCount() > 4 ? Cast<UUserWidget>(SummaryRow->GetChildAt(4)) : nullptr;
	TestEqual(TEXT("첫 칸 큰 숫자"), TextOf(FirstCell, TEXT("PercentText")), FString(TEXT("62.6%")));
	TestEqual(TEXT("첫 칸 아래 줄 「기본 63%」"), TextOf(FirstCell, TEXT("SubText")), FString(TEXT("기본 63%")));
	TestEqual(TEXT("둘째 칸 ▲"), TextOf(SecondCell, TEXT("UpText")), FString(TEXT("▲0.25")));
	TestEqual(TEXT("0% 칸 숫자 「―」"), TextOf(LegendCell, TEXT("PercentText")), FString(TEXT("―")));
	TestFalse(TEXT("0% 칸 빛 줄 접힘"), IsShown(Named<UWidget>(LegendCell, TEXT("GlowLine"))));

	UHorizontalBox* PityRow = Named<UHorizontalBox>(View, TEXT("PityRow"));
	TestEqual(TEXT("첫 탭 보장 0줄"), PityRow ? PityRow->GetChildrenCount() : -1, 0);
	TestFalse(TEXT("첫 탭 보장 줄 접힘"), IsShown(PityRow));
	TestTrue(TEXT("첫 탭 안내 보임"), IsShown(Named<UWidget>(View, TEXT("NoteText"))));
	UScrollBox* ListScroll = Named<UScrollBox>(View, TEXT("ListScroll"));
	TestEqual(TEXT("그룹 0개 → ListScroll Collapsed"), ListScroll ? ListScroll->GetVisibility() : ESlateVisibility::Visible, ESlateVisibility::Collapsed);
	if (UWidget* ListSection = Named<UWidget>(View, TEXT("ListSection")))
	{
		TestFalse(TEXT("그룹 0개 → 목록 칸 판도 접힘"), IsShown(ListSection));
	}
	TestEqual(TEXT("ListBox 비어 있음"), CountChildrenOf<UWidget>(Named<UVerticalBox>(View, TEXT("ListBox"))), 0);
	TestEqual(TEXT("맨 아래 줄"), TextOf(View, TEXT("FootText")), FString(TEXT("확률은 반올림해 표시합니다 · 진행도 막대 값은 예시")));

	View->SelectTab(1);
	TestEqual(TEXT("SelectTab(1) 뒤 선택 탭"), View->GetSelectedTab(), 1);
	TestEqual(TEXT("SelectTab(1) 뒤 버튼 선택"), SelectedTabButton(TabRow), 1);
	TestEqual(TEXT("고급 탭 보장 1줄"), CountChildrenOf<UProbabilityPityRowWidget>(PityRow), 1);
	TestTrue(TEXT("고급 탭 보장 줄 보임"), IsShown(PityRow));
	TestFalse(TEXT("고급 탭 안내 접힘"), IsShown(Named<UWidget>(View, TEXT("NoteText"))));
	if (UWidget* NoteBand = Named<UWidget>(View, TEXT("NoteBand")))
	{
		TestFalse(TEXT("고급 탭 안내 띠 접힘"), IsShown(NoteBand));
	}
	UUserWidget* AdvancedLegend = SummaryRow && SummaryRow->GetChildrenCount() > 4 ? Cast<UUserWidget>(SummaryRow->GetChildAt(4)) : nullptr;
	TestEqual(TEXT("고급 탭 레전드 2%"), TextOf(AdvancedLegend, TEXT("PercentText")), FString(TEXT("2%")));
	UUserWidget* PityWidget = PityRow && PityRow->GetChildrenCount() > 0 ? Cast<UUserWidget>(PityRow->GetChildAt(0)) : nullptr;
	TestEqual(TEXT("보장 숫자"), TextOf(PityWidget, TEXT("CountText")), FString(TEXT("12")));
	TestEqual(TEXT("보장 최대"), TextOf(PityWidget, TEXT("MaxText")), FString(TEXT("/ 60회")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoTabSwitchRebuildTest,
	"CGR.UI.ProbabilityInfo.TabSwitchRebuild",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoTabSwitchRebuildTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilityInfoPanelTestLocal;
	FContext Context;
	if (!MakeContext(*this, Context))
	{
		return false;
	}
	const FProbabilityInfoSpec Spec = ProbabilityInfoFixtures::MakeEquipmentStressSpec();
	const int32 Sequence[] = { 0, 2, 1, 1 };
	// 0회차 = 처음 열기, 1~3회차 = 닫고 다시 열기. 다시 연 창은 버튼 클릭 경로(그룹 → HandleTabSelected)로 바꾼다
	for (int32 Round = 0; Round < 4; ++Round)
	{
		UProbabilityInfoPanelWidget* Panel = UProbabilityInfoPanelWidget::Open(Context.PlayerController, Spec, PopupZOrder);
		if (!TestNotNull(FString::Printf(TEXT("%d회차 열기"), Round), Panel))
		{
			return false;
		}
		UHorizontalBox* TabRow = Named<UHorizontalBox>(Panel, TEXT("TabRow"));
		UVerticalBox* ListBox = Named<UVerticalBox>(Panel, TEXT("ListBox"));
		TestEqual(FString::Printf(TEXT("%d회차 탭 3개"), Round), CountChildrenOf<UProbabilityTabButtonWidget>(TabRow), 3);
		for (const int32 Target : Sequence)
		{
			if (Round == 0)
			{
				Panel->SelectTab(Target);
			}
			else if (UCommonButtonBase* Button = TabRow && Target < TabRow->GetChildrenCount() ? Cast<UCommonButtonBase>(TabRow->GetChildAt(Target)) : nullptr)
			{
				Button->SetIsSelected(true, /*bGiveClickFeedback*/ false);
			}
			const FString Label = FString::Printf(TEXT("%d회차 탭 %d"), Round, Target);
			TestEqual(Label + TEXT(" 선택 탭"), Panel->GetSelectedTab(), Target);
			TestEqual(Label + TEXT(" 선택 버튼"), SelectedTabButton(TabRow), Target);
			TestEqual(Label + TEXT(" ListBox 그룹 머리 수 = 그 탭 그룹 수"),
				CountChildrenOf<UProbabilityGroupHeaderWidget>(ListBox), ProbabilityInfoFixtures::GroupCount(Spec, Target));
			TestEqual(Label + TEXT(" 품목 격자 수 = 그 탭 그룹 수"),
				CountChildrenOf<UUniformGridPanel>(ListBox), ProbabilityInfoFixtures::GroupCount(Spec, Target));
			int32 ItemRows = 0;
			int32 ExpectedItems = 0;
			for (int32 Index = 0; ListBox && Index < ListBox->GetChildrenCount(); ++Index)
			{
				ItemRows += CountChildrenOf<UProbabilityItemRowWidget>(Cast<UPanelWidget>(ListBox->GetChildAt(Index)));
			}
			for (const FProbabilityGroup& Group : Spec.Tabs[Target].Groups)
			{
				ExpectedItems += Group.Items.Num();
			}
			TestEqual(Label + TEXT(" 품목 줄 수"), ItemRows, ExpectedItems);
		}
		Panel->Close();
		TestFalse(FString::Printf(TEXT("%d회차 닫힘"), Round), Panel->IsInViewport());

		// 마지막 회차는 닫은 같은 인스턴스를 다시 붙인다 ― NativeConstruct 가 새 탭 그룹으로 처음부터 다시 짜는지
		if (Round == 3)
		{
			Panel->AddToViewport(PopupZOrder);
			TestEqual(TEXT("같은 인스턴스 재부착 탭 3개"), CountChildrenOf<UProbabilityTabButtonWidget>(TabRow), 3);
			TestEqual(TEXT("같은 인스턴스 재부착 선택 탭 유지"), SelectedTabButton(TabRow), Panel->GetSelectedTab());
			if (UCommonButtonBase* Button = TabRow && TabRow->GetChildrenCount() > 2 ? Cast<UCommonButtonBase>(TabRow->GetChildAt(2)) : nullptr)
			{
				Button->SetIsSelected(true, /*bGiveClickFeedback*/ false);
			}
			TestEqual(TEXT("재부착 뒤 클릭 → 탭 2"), Panel->GetSelectedTab(), 2);
			TestEqual(TEXT("재부착 뒤 탭 2 그룹 수"), CountChildrenOf<UProbabilityGroupHeaderWidget>(ListBox),
				ProbabilityInfoFixtures::GroupCount(Spec, 2));
			Panel->Close();
			TestFalse(TEXT("재부착 창 닫힘"), Panel->IsInViewport());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoFitsViewportTest,
	"CGR.UI.ProbabilityInfo.FitsViewport",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoFitsViewportTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilityInfoPanelTestLocal;
	FContext Context;
	if (!MakeContext(*this, Context))
	{
		return false;
	}
	const FString Directory = RenderDirectory();
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FProbabilityInfoSpec Spec = ProbabilityInfoFixtures::MakeEquipmentStressSpec();

	// 갓 띄운 세션의 첫 그리기는 글꼴·재질 준비 전이라 버린다
	{
		const FDetachedPanel Warmup = CreateDetached(Context, Spec);
		FImage Discarded;
		if (Warmup.IsValid())
		{
			DrawToImage(Warmup.Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight), Discarded);
		}
	}

	for (const int32 Width : CaptureWidths)
	{
		const FString Label = FString::Printf(TEXT("%dx%d"), Width, CaptureHeight);
		const FDetachedPanel Panel = CreateDetached(Context, Spec);
		if (!TestTrue(Label + TEXT(" 창 생성"), Panel.IsValid()))
		{
			return false;
		}
		FImage Frame;
		if (!DrawToImage(Panel.Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight), Frame))
		{
			AddError(Label + TEXT(" 렌더 타깃을 못 만들었습니다 ― 판정 불가"));
			return false;
		}
		SavePNG(Frame, Directory / FString::Printf(TEXT("fits_eq_%d.png"), Width));

		const FVector2D Origin = FVector2D(Panel->GetCachedGeometry().GetLayoutBoundingRect().GetTopLeft());
		const FBox2DLayout Viewport{ true, 0.0, 0.0, static_cast<double>(Width), static_cast<double>(CaptureHeight) };
		const FBox2DLayout Window = Measure(Named<UWidget>(Panel.Get(), TEXT("PanelSize")), Origin);
		if (!Window.HasArea())
		{
			AddError(Label + TEXT(" 창 크기가 0 입니다 ― 렌더가 안 된 세션이라 판정 불가"));
			return false;
		}
		TestTrue(FString::Printf(TEXT("%s 창 %s 이 화면 안"), *Label, *Describe(Window)), Inside(Viewport, Window));
		// 창 최대 높이 = Tools/ProbabilityInfo/author_wbp.py 의 PANEL_MAX_H(1080) × PANEL_SCALE(1.25) ― 세로 1440 에서 위아래 45 를 남긴다
		TestTrue(FString::Printf(TEXT("%s 창 높이 %.1f ≤ 1350"), *Label, Window.Height), Window.Height <= 1350.0 + EdgeTolerance);

		const FBox2DLayout List = Measure(Named<UWidget>(Panel.Get(), TEXT("ListScroll")), Origin);
		TestTrue(FString::Printf(TEXT("%s ListScroll %s 높이 < 창 높이"), *Label, *Describe(List)), List.HasArea() && List.Height < Window.Height);
		TestTrue(FString::Printf(TEXT("%s ListScroll 이 창 안"), *Label), Inside(Window, List));
		for (const TCHAR* Name : { TEXT("TabTray"), TEXT("SummaryRow"), TEXT("PityRow"), TEXT("FootText"), TEXT("UIE_CloseButton") })
		{
			const FBox2DLayout Part = Measure(Named<UWidget>(Panel.Get(), Name), Origin);
			if (Part.bFound)
			{
				TestTrue(FString::Printf(TEXT("%s %s %s 이 창 안"), *Label, Name, *Describe(Part)), Inside(Window, Part));
			}
		}

		UVerticalBox* ListBox = Named<UVerticalBox>(Panel.Get(), TEXT("ListBox"));
		UUniformGridPanel* FirstGrid = ListBox && ListBox->GetChildrenCount() > 1 ? Cast<UUniformGridPanel>(ListBox->GetChildAt(1)) : nullptr;
		UUserWidget* LongRow = FirstGrid && FirstGrid->GetChildrenCount() > 0 ? Cast<UUserWidget>(FirstGrid->GetChildAt(0)) : nullptr;
		if (!TestNotNull(Label + TEXT(" 긴 이름 행"), LongRow))
		{
			continue;
		}
		TestEqual(Label + TEXT(" 첫 품목 = 긴 이름"), TextOf(LongRow, TEXT("NameText")), FString(ProbabilityInfoFixtures::LongItemName()));
		const FBox2DLayout Row = Measure(LongRow, Origin);
		const FBox2DLayout Name = Measure(Named<UWidget>(LongRow, TEXT("NameText")), Origin);
		const FBox2DLayout Tag = Measure(Named<UWidget>(LongRow, TEXT("TagText")), Origin);
		const FBox2DLayout Percent = Measure(Named<UWidget>(LongRow, TEXT("PercentText")), Origin);
		AddInfo(FString::Printf(TEXT("%s 긴 이름 행 %s 이름 %s 태그 %s %% %s"), *Label, *Describe(Row), *Describe(Name), *Describe(Tag), *Describe(Percent)));
		if (!TestTrue(Label + TEXT(" 긴 이름 행·이름·% 가 그려짐"), Row.HasArea() && Name.HasArea() && Percent.HasArea()))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s %% 오른쪽 끝 %.1f ≤ 행 오른쪽 끝 %.1f"), *Label, Percent.Right(), Row.Right()),
			Percent.Right() <= Row.Right() + EdgeTolerance);
		TestTrue(FString::Printf(TEXT("%s 이름 오른쪽 끝 %.1f ≤ %% 왼쪽 끝 %.1f"), *Label, Name.Right(), Percent.Left),
			Name.Right() <= Percent.Left + EdgeTolerance);
		if (Tag.HasArea())
		{
			TestTrue(FString::Printf(TEXT("%s 이름 %.1f ≤ 태그 %.1f, 태그 %.1f ≤ %% %.1f"), *Label, Name.Right(), Tag.Left, Tag.Right(), Percent.Left),
				Name.Right() <= Tag.Left + EdgeTolerance && Tag.Right() <= Percent.Left + EdgeTolerance);
		}
		TestTrue(FString::Printf(TEXT("%s 긴 이름 행이 목록 안"), *Label), Inside(List, Row));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoBackClosesOnlyPopupTest,
	"CGR.UI.ProbabilityInfo.BackClosesOnlyPopup",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoBackClosesOnlyPopupTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilityInfoPanelTestLocal;
	FContext Context;
	if (!MakeContext(*this, Context))
	{
		return false;
	}
	UWidget* TopBefore = CGBackNav::FindTopWindow(Context.World);
	UProbabilityInfoPanelWidget* Panel = UProbabilityInfoPanelWidget::Open(Context.PlayerController, ProbabilityInfoFixtures::MakeRecruitSpec(), PopupZOrder);
	if (!TestNotNull(TEXT("창 열기"), Panel))
	{
		return false;
	}
	int32 Closed = 0;
	const FDelegateHandle Handle = Panel->OnClosed.AddLambda([&Closed]() { ++Closed; });

	TestTrue(TEXT("FindTopWindow = 이 창"), CGBackNav::FindTopWindow(Context.World) == Panel);
	UWidget* Control = CGBackNav::FindDismissControl(*Panel);
	TestTrue(FString::Printf(TEXT("닫기 수단 = 공용 X (%s)"), *GetNameSafe(Control)),
		Control && Control->IsA<UCloseButtonWidget>() && Control->GetFName() == FName(TEXT("UIE_CloseButton")));
	if (Control)
	{
		CGBackNav::Press(*Control);
	}
	TestEqual(TEXT("뒤로가기 한 번 → OnClosed 1회"), Closed, 1);
	TestFalse(TEXT("창이 화면에서 빠짐"), Panel->IsInViewport());
	UWidget* TopAfter = CGBackNav::FindTopWindow(Context.World);
	TestTrue(TEXT("닫은 뒤 맨 위 창 ≠ 이 창"), TopAfter != Panel);
	TestTrue(FString::Printf(TEXT("아래 창은 그대로 (%s → %s)"), *GetNameSafe(TopBefore), *GetNameSafe(TopAfter)), TopAfter == TopBefore);
	Panel->Close();
	TestEqual(TEXT("이미 닫힌 창을 또 닫아도 OnClosed 그대로 1회"), Closed, 1);
	Panel->OnClosed.Remove(Handle);

	// 딤 클릭도 같은 닫기
	UProbabilityInfoPanelWidget* Again = UProbabilityInfoPanelWidget::Open(Context.PlayerController, ProbabilityInfoFixtures::MakeRecruitSpec(), PopupZOrder);
	if (!TestNotNull(TEXT("다시 열기"), Again))
	{
		return false;
	}
	int32 ClosedByBackdrop = 0;
	Again->OnClosed.AddLambda([&ClosedByBackdrop]() { ++ClosedByBackdrop; });
	UButton* Backdrop = Named<UButton>(Again, TEXT("BackgroundBtn"));
	if (TestNotNull(TEXT("딤 버튼"), Backdrop))
	{
		Backdrop->OnClicked.Broadcast();
	}
	TestEqual(TEXT("딤 클릭 → OnClosed 1회"), ClosedByBackdrop, 1);
	TestFalse(TEXT("딤 클릭 → 화면에서 빠짐"), Again->IsInViewport());
	Again->OnClosed.Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGRProbabilityInfoCaptureTest,
	"CGR.UI.ProbabilityInfo.Capture",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRProbabilityInfoCaptureTest::RunTest(const FString& Parameters)
{
	using namespace ProbabilityInfoPanelTestLocal;
	FContext Context;
	if (!MakeContext(*this, Context))
	{
		return false;
	}
	const FString Directory = RenderDirectory();
	IFileManager::Get().MakeDirectory(*Directory, true);
	const TArray<ProbabilityInfoFixtures::FFixture> Fixtures = ProbabilityInfoFixtures::AllFixtures();
	{
		const FDetachedPanel Warmup = CreateDetached(Context, Fixtures[0].Spec);
		FImage Discarded;
		if (Warmup.IsValid())
		{
			DrawToImage(Warmup.Slate.ToSharedRef(), FIntPoint(CaptureWidths[0], CaptureHeight), Discarded);
		}
	}

	FTextFitTally TextFit;
	for (const int32 Width : CaptureWidths)
	{
		TSharedRef<FJsonObject> Measures = MakeShared<FJsonObject>();
		for (const ProbabilityInfoFixtures::FFixture& Fixture : Fixtures)
		{
			const FString Label = FString::Printf(TEXT("%s@%d"), *Fixture.Key, Width);
			const FDetachedPanel Panel = CreateDetached(Context, Fixture.Spec);
			if (!TestTrue(Label + TEXT(" 창 생성"), Panel.IsValid()))
			{
				continue;
			}
			FImage Frame;
			if (!DrawToImage(Panel.Slate.ToSharedRef(), FIntPoint(Width, CaptureHeight), Frame))
			{
				AddError(Label + TEXT(" 렌더 타깃을 못 만들었습니다 ― 판정 불가"));
				return false;
			}
			const FString PngPath = Directory / FString::Printf(TEXT("%s_%d.png"), *Fixture.Key, Width);
			TestTrue(Label + TEXT(" 캡처 저장 ") + PngPath, SavePNG(Frame, PngPath));

			FMeasureSheet Sheet;
			MeasurePanel(Panel.Get(), Sheet);
			const TSharedPtr<FJsonObject>* RefJson = nullptr;
			const bool bHasRef = Sheet.Group->TryGetObjectField(TEXT("__ref"), RefJson) && RefJson && (*RefJson)->GetNumberField(TEXT("w")) > 0.5;
			if (!bHasRef)
			{
				AddError(Label + TEXT(" 창 크기 0 ― 렌더가 안 된 세션이라 판정 불가"));
				return false;
			}
			Measures->SetObjectField(Fixture.Key, Sheet.Group);
			CheckTextFit(*this, Panel.Get(), Label, TextFit);
		}
		FString Json;
		FJsonSerializer::Serialize(Measures, TJsonWriterFactory<>::Create(&Json));
		const FString MeasurePath = Directory / FString::Printf(TEXT("measure_%d.json"), Width);
		TestTrue(TEXT("측정 저장 ") + MeasurePath,
			FFileHelper::SaveStringToFile(Json, *MeasurePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	}
	TestTrue(FString::Printf(TEXT("글자 넘침 검사 %d칸 (부품 안 %d칸)"), TextFit.Checked, TextFit.Nested), TextFit.Checked > 0);
	return true;
}

#endif
