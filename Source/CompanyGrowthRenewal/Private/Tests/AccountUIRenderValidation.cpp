#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "CommonAnimatedSwitcher.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include "Table/WidgetDataTable.h"
#include "UI/AccountUIRules.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/HUD/GoogleLinkBannerWidget.h"
#include "UI/Panel/AccountNoticeModalWidget.h"
#include "UI/Panel/SettingsPanelWidget.h"
#include "UI/UIBase.h"

// 익명 ns 금지 ― 유니티 TU 병합 시 재정의 충돌
namespace AccountUIRender
{
	static const TCHAR* ModalClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/Common/UI_AccountNoticeModal.UI_AccountNoticeModal_C");
	static const TCHAR* SettingsClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_SettingsPanel.UI_SettingsPanel_C");
	static const TCHAR* BannerClassPath = TEXT("/Game/CompanyGrowth/UI/Elements/HUD/UIE_GoogleLinkBanner.UIE_GoogleLinkBanner_C");
	static const TCHAR* InGameLayerClassPath = TEXT("/Game/CompanyGrowth/UI/Panels/MainMap/UI_InGameLayer.UI_InGameLayer_C");
	static const TCHAR* WidgetTablePath = TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass");
	// 16:10 태블릿(가로 최악)과 19.5:9 폰 ― 세로는 어느 기기나 1440 (플레이북 §4.5)
	static const FIntPoint Screens[] = { FIntPoint(2304, 1440), FIntPoint(3120, 1440) };
	static constexpr int64 Now = 1795010700;
	// 버튼 판 높이 하한 ― 공용 확인 창 100, 설정 행 96(저작값), 배너 80
	static constexpr float MinModalButtonHeight = 95.f;
	static constexpr float MinRowButtonHeight = 92.f;
	static constexpr float MinBannerButtonHeight = 76.f;
	// 안내 창 본문이 창 바깥선에서 들어와야 하는 최소 폭(테 12 + 흰 판 12 + 본문 여백 48 = 72, 여백 0 이면 24)
	static constexpr float MinMessageInset = 60.f;
	static constexpr float MinExtraInset = 40.f;
	// 계정 탭과 사운드 탭 내용판에서 바뀐 화소 비율 하한 ― 같은 그림이면 0
	static constexpr double MinTabContentChange = 0.02;

	static FString OutDir() { return FPaths::ProjectSavedDir() / TEXT("AccountUI/render"); }

	static UGameInstance* FindPlayGameInstance()
	{
		for (EWorldType::Type Wanted : { EWorldType::PIE, EWorldType::Game })
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == Wanted && Context.World() && Context.World()->GetGameInstance())
				{
					return Context.World()->GetGameInstance();
				}
			}
		}
		return nullptr;
	}

	// 3패스 ― 첫 패스는 등장 팝(0.2초)을 끝내고 레이아웃을 세우며, 뒤 두 패스가 줄바꿈·판 크기 주입을 실치수로 맞춘다
	static bool Draw(const TSharedRef<SWidget>& Slate, const FVector2D& Size, const FString& PngName, FImage* OutImage = nullptr)
	{
		FWidgetRenderer Renderer(true);
		TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(Size, TF_Bilinear, false));
		if (!Target.IsValid())
		{
			return false;
		}
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Renderer.DrawWidget(Target.Get(), Slate, 1.f, Size, Pass == 0 ? 1.f : 0.f);
			FlushRenderingCommands();
			if (Pass == 0 && GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}
		FImage Image;
		if (!FImageUtils::GetRenderTargetImage(Target.Get(), Image))
		{
			return false;
		}
		Image.GammaSpace = EGammaSpace::sRGB;
		TArray64<uint8> Bytes;
		IFileManager::Get().MakeDirectory(*OutDir(), true);
		if (FImageUtils::CompressImage(Bytes, TEXT("png"), Image))
		{
			FFileHelper::SaveArrayToFile(Bytes, *(OutDir() / PngName));
		}
		if (OutImage)
		{
			*OutImage = MoveTemp(Image);
		}
		return true;
	}

	// 같은 크기 두 장의 사각형 안에서 색이 눈에 띄게(채널 평균 차 > 24) 다른 화소의 비율(0~1). 크기·형식이 다르면 -1.
	// 평균 차는 어두운 판끼리라 작게 나와 기준을 잡기 어렵다 ― 바뀐 화소 비율은 같은 그림이면 정확히 0 이다
	static double ChangedPixelRatio(const FImage& Left, const FImage& Right, const FBox2D& Rect)
	{
		if (Left.SizeX != Right.SizeX || Left.SizeY != Right.SizeY || Left.Format != ERawImageFormat::BGRA8 || Right.Format != ERawImageFormat::BGRA8)
		{
			return -1.0;
		}
		const TArrayView64<const FColor> LeftPixels = Left.AsBGRA8();
		const TArrayView64<const FColor> RightPixels = Right.AsBGRA8();
		const int32 MinX = FMath::Clamp(FMath::FloorToInt32(Rect.Min.X), 0, Left.SizeX);
		const int32 MaxX = FMath::Clamp(FMath::CeilToInt32(Rect.Max.X), 0, Left.SizeX);
		const int32 MinY = FMath::Clamp(FMath::FloorToInt32(Rect.Min.Y), 0, Left.SizeY);
		const int32 MaxY = FMath::Clamp(FMath::CeilToInt32(Rect.Max.Y), 0, Left.SizeY);
		double Sum = 0.0;
		int64 Count = 0;
		for (int32 Y = MinY; Y < MaxY; ++Y)
		{
			for (int32 X = MinX; X < MaxX; ++X)
			{
				const FColor& A = LeftPixels[static_cast<int64>(Y) * Left.SizeX + X];
				const FColor& B = RightPixels[static_cast<int64>(Y) * Left.SizeX + X];
				const double Diff = (FMath::Abs(A.R - B.R) + FMath::Abs(A.G - B.G) + FMath::Abs(A.B - B.B)) / 3.0;
				Sum += Diff > 24.0 ? 1.0 : 0.0;
				++Count;
			}
		}
		return Count > 0 ? Sum / Count : -1.0;
	}

	static bool BoxContains(const FBox2D& Outer, const FBox2D& Inner, float Slack = 0.5f)
	{
		return Inner.Min.X >= Outer.Min.X - Slack && Inner.Min.Y >= Outer.Min.Y - Slack
			&& Inner.Max.X <= Outer.Max.X + Slack && Inner.Max.Y <= Outer.Max.Y + Slack;
	}

	static FBox2D RectIn(const UWidget* Widget, const UWidget* Root)
	{
		const FGeometry& RootGeo = Root->GetCachedGeometry();
		const FGeometry& Geo = Widget->GetCachedGeometry();
		return FBox2D(RootGeo.AbsoluteToLocal(Geo.GetAbsolutePosition()), RootGeo.AbsoluteToLocal(Geo.LocalToAbsolute(Geo.GetLocalSize())));
	}

	static bool IsShownInTree(const UWidget* Widget)
	{
		return Widget && Widget->IsVisible() && Widget->GetCachedGeometry().GetLocalSize().X > 0.5f;
	}

	// 글자가 할당 폭보다 넓으면 Slate 는 자르지 않고 옆으로 넘친다 ― desired ≤ 할당이어야 한다
	static void CheckTextFits(FAutomationTestBase& Test, const UTextBlock* Text, const FString& Tag)
	{
		if (!IsShownInTree(Text))
		{
			return;
		}
		const float Allocated = Text->GetCachedGeometry().GetLocalSize().X;
		const float Desired = Text->GetDesiredSize().X;
		Test.TestTrue(*FString::Printf(TEXT("%s '%s' fits (%.1f <= %.1f)"), *Tag, *Text->GetText().ToString(), Desired, Allocated),
			Desired <= Allocated + 0.5f);
	}

	// 이 상태에서 반드시 실제로 그려져야 하는 위젯 ― CheckTextFits 처럼 안 그려졌을 때 조용히 건너뛰면
	// 내용판이 통째로 다른 탭이어도 통과한다(2026-11-18 계정 탭 대신 사운드 탭이 찍힌 사례)
	static bool RequireDrawnInside(FAutomationTestBase& Test, const UWidget* Widget, const UWidget* Root, const FBox2D& Area, const FString& Tag)
	{
		if (!Test.TestNotNull(*(Tag + TEXT(" bound")), Widget))
		{
			return false;
		}
		const FBox2D Box = RectIn(Widget, Root);
		const bool bDrawn = Widget->IsVisible() && Box.GetSize().X > 0.5f && Box.GetSize().Y > 0.5f;
		Test.TestTrue(*FString::Printf(TEXT("%s drawn (%.0fx%.0f)"), *Tag, Box.GetSize().X, Box.GetSize().Y), bDrawn);
		Test.TestTrue(*FString::Printf(TEXT("%s starts inside the content area (%.0f,%.0f)"), *Tag, Box.Min.X, Box.Min.Y),
			Box.Min.X >= Area.Min.X - 1.f && Box.Min.Y >= Area.Min.Y - 1.f && Box.Min.X < Area.Max.X && Box.Min.Y < Area.Max.Y);
		return bDrawn;
	}

	static void CheckButtonFits(FAutomationTestBase& Test, UWidget* Button, float MinHeight, const FString& Tag)
	{
		if (!IsShownInTree(Button))
		{
			return;
		}
		Test.TestTrue(*FString::Printf(TEXT("%s height %.0f >= %.0f"), *Tag, Button->GetCachedGeometry().GetLocalSize().Y, MinHeight),
			Button->GetCachedGeometry().GetLocalSize().Y >= MinHeight);
		if (const UUserWidget* User = Cast<UUserWidget>(Button))
		{
			CheckTextFits(Test, Cast<UTextBlock>(User->GetWidgetFromName(TEXT("ButtonText"))), Tag + TEXT(" label"));
		}
	}

	static void CheckInsideScreen(FAutomationTestBase& Test, const UWidget* Widget, const UWidget* Root, const FIntPoint& Screen, const FString& Tag)
	{
		if (!IsShownInTree(Widget))
		{
			Test.AddError(Tag + TEXT(" is not laid out"));
			return;
		}
		const FBox2D Box = RectIn(Widget, Root);
		Test.TestTrue(*FString::Printf(TEXT("%s inside %dx%d (%.0f,%.0f)-(%.0f,%.0f)"), *Tag, Screen.X, Screen.Y, Box.Min.X, Box.Min.Y, Box.Max.X, Box.Max.Y),
			Box.Min.X >= -0.5f && Box.Min.Y >= -0.5f && Box.Max.X <= Screen.X + 0.5f && Box.Max.Y <= Screen.Y + 0.5f);
	}

	static FAuthNoticeView MakeNotice(EAuthNoticeKind Kind, EAuthNoticeButtons Buttons, const TCHAR* Title, const TCHAR* Body)
	{
		FAuthNoticeView View;
		View.Id = 1;
		View.Kind = Kind;
		View.Buttons = Buttons;
		View.Title = FText::FromString(Title);
		View.Body = FText::FromString(Body);
		return View;
	}

	static FCloudBackupMeta MakeMeta()
	{
		FCloudBackupMeta Meta;
		Meta.bExists = true;
		Meta.Generation = 9;
		Meta.HqLevel = 27;
		Meta.MarketCapStr = TEXT("98765432109");
		Meta.SavedAtUnix = Now - 26 * 3600;
		Meta.UploadedAtUnix = Now - 26 * 3600 + 30;
		return Meta;
	}

	struct FModalCase
	{
		FString Name;
		FAccountModalContent Content;
		// 뒤로가기가 눌러야 하는 버튼 이름(닫기형이면 CancelButton, 아니면 아무것도 하지 않는 딤)
		FName BackControl;
	};

	static TArray<FModalCase> MakeModalCases()
	{
		const FTimespan Kst = FTimespan::FromHours(9);
		TArray<FModalCase> Cases;

		FAuthNoticeView Conflict = MakeNotice(EAuthNoticeKind::CloudConflict, EAuthNoticeButtons::ConfirmCancel, TEXT("클라우드 진행"), TEXT(""));
		Conflict.ConfirmLabel = FText::FromString(TEXT("불러오기"));
		Conflict.CancelLabel = FText::FromString(TEXT("이 기기 진행 유지"));
		Conflict.bHasBackupMeta = true;
		Conflict.BackupMeta = MakeMeta();
		Cases.Add({ TEXT("cloud_conflict"), FAccountUIRules::BuildNoticeContent(Conflict, Now, Kst), TEXT("BackgroundBtn") });

		FAuthNoticeView Switch = MakeNotice(EAuthNoticeKind::SwitchConfirm, EAuthNoticeButtons::ConfirmCancel, TEXT("계정 불러오기"),
			TEXT("이 Google 계정에는 다른 진행이 있습니다. 불러올까요?\n지금 기기의 게스트 진행은 사라지고 되돌릴 수 없습니다."));
		Switch.ConfirmLabel = FText::FromString(TEXT("불러오기"));
		Switch.CancelLabel = FText::FromString(TEXT("취소"));
		Cases.Add({ TEXT("switch_confirm"), FAccountUIRules::BuildNoticeContent(Switch, Now, Kst), TEXT("CancelButton") });

		Cases.Add({ TEXT("switch_progress"), FAccountUIRules::BuildNoticeContent(MakeNotice(EAuthNoticeKind::SwitchProgress, EAuthNoticeButtons::None,
			TEXT("계정 불러오기"), TEXT("계정을 바꾸고 있습니다. 잠시만 기다려 주세요.")), Now, Kst), TEXT("BackgroundBtn") });

		FAuthNoticeView Restart = MakeNotice(EAuthNoticeKind::Restart, EAuthNoticeButtons::Ok, TEXT("계정 불러오기"), TEXT(""));
		Restart.ConfirmLabel = FText::FromString(TEXT("다시 시작"));
		Restart.RestartReason = EAuthRestartReason::SwitchStaged;
		Restart.bHasBackupMeta = true;
		Restart.BackupMeta = MakeMeta();
		Cases.Add({ TEXT("restart"), FAccountUIRules::BuildNoticeContent(Restart, Now, Kst), TEXT("BackgroundBtn") });

		FAuthNoticeView Failed = MakeNotice(EAuthNoticeKind::GoogleLinkFailed, EAuthNoticeButtons::Ok, TEXT("Google 계정"),
			TEXT("Google 계정을 연결하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		Failed.Code = TEXT("FEDERATED_USER_ID_ALREADY_LINKED");
		Cases.Add({ TEXT("link_failed"), FAccountUIRules::BuildNoticeContent(Failed, Now, Kst), TEXT("BackgroundBtn") });

		Cases.Add({ TEXT("delete_step1"), FAccountUIRules::BuildDeletionConfirm(1), TEXT("CancelButton") });
		Cases.Add({ TEXT("delete_step2"), FAccountUIRules::BuildDeletionConfirm(2), TEXT("CancelButton") });
		return Cases;
	}

	static void CheckModal(FAutomationTestBase& Test, UAccountNoticeModalWidget* Modal, const TSharedRef<SWidget>& Slate, const FModalCase& Case, const FIntPoint& Screen)
	{
		const FString Tag = FString::Printf(TEXT("[%s %d]"), *Case.Name, Screen.X);
		Modal->ShowContent(Case.Content, nullptr, nullptr);
		Test.TestTrue(*(Tag + TEXT(" drawn")), Draw(Slate, FVector2D(Screen), FString::Printf(TEXT("modal_%s_%d.png"), *Case.Name, Screen.X)));
		Test.TestTrue(*(Tag + TEXT(" shown")), Modal->IsShowingForTest());

		UWidget* Panel = Modal->GetWidgetFromName(TEXT("SizeBox_128"));
		CheckInsideScreen(Test, Panel, Modal, Screen, Tag + TEXT(" dialog"));

		const struct { const TCHAR* Name; bool bExpected; } Visibility[] = {
			{ TEXT("ConfirmButton"), Case.Content.bShowConfirm },
			{ TEXT("CancelButton"), Case.Content.bShowCancel },
			{ TEXT("ChoiceButton"), Case.Content.bShowChoice },
			{ TEXT("ProgressRow"), Case.Content.bShowProgress },
			{ TEXT("SummarySection"), !Case.Content.Facts.IsEmpty() },
			{ TEXT("FootnoteText"), !Case.Content.Footnote.IsEmpty() },
		};
		for (const auto& Entry : Visibility)
		{
			UWidget* Widget = Modal->GetWidgetFromName(Entry.Name);
			if (!Test.TestNotNull(*FString::Printf(TEXT("%s %s bound"), *Tag, Entry.Name), Widget))
			{
				continue;
			}
			Test.TestEqual(*FString::Printf(TEXT("%s %s visibility"), *Tag, Entry.Name), Widget->IsVisible(), Entry.bExpected);
		}

		CheckTextFits(Test, Cast<UTextBlock>(Modal->GetWidgetFromName(TEXT("MessageText"))), Tag + TEXT(" message"));
		// 본문·요약·각주가 흰 판 좌우 끝에 붙지 않는다 ― 창 테(12) + 흰 판 안쪽(12) 뒤로 본문은 48, 요약·각주는 24 더 들어온다
		if (IsShownInTree(Panel))
		{
			const FBox2D DialogBox = RectIn(Panel, Modal);
			const struct { const TCHAR* Name; float MinInset; } Insets[] = {
				{ TEXT("MessageText"), MinMessageInset }, { TEXT("SummarySection"), MinExtraInset }, { TEXT("FootnoteText"), MinExtraInset } };
			for (const auto& Entry : Insets)
			{
				const UWidget* Inner = Modal->GetWidgetFromName(Entry.Name);
				if (!IsShownInTree(Inner))
				{
					continue;
				}
				const FBox2D Box = RectIn(Inner, Modal);
				const float Left = Box.Min.X - DialogBox.Min.X;
				const float Right = DialogBox.Max.X - Box.Max.X;
				Test.TestTrue(*FString::Printf(TEXT("%s %s side inset %.0f/%.0f >= %.0f"), *Tag, Entry.Name, Left, Right, Entry.MinInset),
					Left >= Entry.MinInset && Right >= Entry.MinInset);
			}
			Test.TestTrue(*(Tag + TEXT(" message wraps within the dialog")),
				!IsShownInTree(Modal->GetWidgetFromName(TEXT("MessageText")))
				|| Modal->GetWidgetFromName(TEXT("MessageText"))->GetDesiredSize().X <= DialogBox.GetSize().X);
		}
		CheckTextFits(Test, Cast<UTextBlock>(Modal->GetWidgetFromName(TEXT("SummaryTitleText"))), Tag + TEXT(" summary title"));
		CheckTextFits(Test, Cast<UTextBlock>(Modal->GetWidgetFromName(TEXT("FootnoteText"))), Tag + TEXT(" footnote"));
		for (const TCHAR* ButtonName : { TEXT("ConfirmButton"), TEXT("CancelButton"), TEXT("ChoiceButton") })
		{
			CheckButtonFits(Test, Modal->GetWidgetFromName(ButtonName), MinModalButtonHeight, Tag + TEXT(" ") + ButtonName);
		}

		if (const UVerticalBox* List = Cast<UVerticalBox>(Modal->GetWidgetFromName(TEXT("SummaryList"))))
		{
			Test.TestEqual(*(Tag + TEXT(" summary rows")), List->GetChildrenCount(), Case.Content.Facts.Num());
			for (int32 Index = 0; Index < List->GetChildrenCount(); ++Index)
			{
				if (const UHorizontalBox* Row = Cast<UHorizontalBox>(List->GetChildAt(Index)))
				{
					for (int32 Cell = 0; Cell < Row->GetChildrenCount(); ++Cell)
					{
						CheckTextFits(Test, Cast<UTextBlock>(Row->GetChildAt(Cell)), FString::Printf(TEXT("%s fact%d.%d"), *Tag, Index, Cell));
					}
				}
			}
		}

		Test.TestEqual(*(Tag + TEXT(" danger face")), Modal->IsDangerConfirmForTest(), Case.Content.bDangerConfirm);

		// 뒤로가기 정책 ― 결정형(ChoiceButton)·확인 버튼은 절대 누르지 않고, 닫기형이 없으면 아무 일도 않는 딤을 누른다
		const UWidget* BackControl = CGBackNav::FindDismissControl(*Modal);
		Test.TestTrue(*FString::Printf(TEXT("%s back presses %s (got %s)"), *Tag, *Case.BackControl.ToString(), BackControl ? *BackControl->GetName() : TEXT("nothing")),
			BackControl && BackControl->GetFName() == Case.BackControl);
	}

	static FAccountTabState MakeTabState(EAuthConnectionState Connection, EAuthAccountKind Kind, ECloudBackupState Backup)
	{
		FAccountTabState State;
		State.Connection = Connection;
		State.Kind = Kind;
		// 20자 상한 이름 ― 프로필 카드·입력칸 둘 다 가장 넓다
		State.DisplayName = TEXT("가나다라마바사아자차카타파하가나다라마바");
		State.bGoogleSupported = true;
		State.bCanDeleteAccount = Connection == EAuthConnectionState::Ready;
		State.Backup.State = Backup;
		State.Backup.Remote = MakeMeta();
		State.Backup.Remote.UploadedAtUnix = Now - 3 * 86400;
		State.NowUnix = Now;
		State.UtcOffset = FTimespan::FromHours(9);
		return State;
	}

	static void CheckSettings(FAutomationTestBase& Test, USettingsPanelWidget* Panel, const TSharedRef<SWidget>& Slate, const FString& Name,
		const FAccountTabState& State, const FIntPoint& Screen, const FImage& SoundShot)
	{
		const FString Tag = FString::Printf(TEXT("[settings %s %d]"), *Name, Screen.X);
		Panel->SelectTabForTest(2);
		Panel->ApplyAccountTabStateForTest(State);
		Test.TestTrue(*(Tag + TEXT(" drawn")), Draw(Slate, FVector2D(Screen), FString::Printf(TEXT("settings_%s_%d.png"), *Name, Screen.X)));
		// 판 크기 주입이 직전 패스의 기하를 읽는 경우를 위해 한 번 더 입힌다
		Panel->ApplyAccountTabStateForTest(State);
		FImage AccountShot;
		Draw(Slate, FVector2D(Screen), FString::Printf(TEXT("settings_%s_%d.png"), *Name, Screen.X), &AccountShot);

		// 레일 선택만이 아니라 내용판이 정말 계정 탭이어야 한다 ― 스위처가 전환 중이면 이전 탭이 그대로 그려진다
		UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Panel->GetWidgetFromName(TEXT("ContentSwitcher")));
		if (!Test.TestNotNull(*(Tag + TEXT(" content switcher bound")), Switcher))
		{
			return;
		}
		const UWidget* Active = Switcher->GetActiveWidget();
		Test.TestTrue(*FString::Printf(TEXT("%s active content is AccountScroll (got %s)"), *Tag, Active ? *Active->GetName() : TEXT("nothing")),
			Active && Active->GetFName() == TEXT("AccountScroll"));
		const FBox2D ContentArea = RectIn(Switcher, Panel);
		for (const TCHAR* Unique : { TEXT("StatusChipText"), TEXT("NickNameText"), TEXT("NickInput"), TEXT("NickHintText"), TEXT("NickCountText"), TEXT("NickChangeBtn") })
		{
			RequireDrawnInside(Test, Panel->GetWidgetFromName(Unique), Panel, ContentArea, Tag + TEXT(" ") + Unique);
		}
		const double TabChange = ChangedPixelRatio(SoundShot, AccountShot, ContentArea);
		Test.TestTrue(*FString::Printf(TEXT("%s account content differs from the sound tab (changed %.1f%% >= %.0f%%)"), *Tag, TabChange * 100.0, MinTabContentChange * 100.0),
			TabChange >= MinTabContentChange);

		const FGoogleRowView Google = FAccountUIRules::ResolveGoogleRow(State);
		const FBackupRowView Backup = FAccountUIRules::ResolveBackupRow(State);
		const struct { const TCHAR* Name; bool bExpected; } Rows[] = {
			{ TEXT("GoogleLinkRow"), Google.Mode != EGoogleRowMode::Hidden },
			{ TEXT("CloudBackupRow"), Backup.bVisible },
			{ TEXT("CloudBackupBtn"), Backup.bVisible && Backup.Action != EBackupRowAction::None },
			{ TEXT("AccountDeleteCard"), FAccountUIRules::ShowsAccountDelete(State) },
		};
		for (const auto& Row : Rows)
		{
			UWidget* Widget = Panel->GetWidgetFromName(Row.Name);
			if (Test.TestNotNull(*FString::Printf(TEXT("%s %s bound"), *Tag, Row.Name), Widget))
			{
				Test.TestEqual(*FString::Printf(TEXT("%s %s visibility"), *Tag, Row.Name), Widget->IsVisible(), Row.bExpected);
				// 보여야 하는 행은 실제로 자리를 받아 그려졌는지까지 본다(보이기 플래그만으로는 다른 탭이어도 참).
				// 맨 아래 계정 삭제 카드는 스크롤 밖이라 이 그림에서는 그려지지 않는다 ― 아래 끝까지 내린 그림에서 본다
				if (Row.bExpected && FCString::Strcmp(Row.Name, TEXT("AccountDeleteCard")) != 0)
				{
					Test.TestTrue(*FString::Printf(TEXT("%s %s laid out"), *Tag, Row.Name), Widget->GetCachedGeometry().GetLocalSize().Y > 0.5f);
				}
			}
		}

		for (const TCHAR* TextName : { TEXT("StatusChipText"), TEXT("NickNameText"), TEXT("AccountNoteText"), TEXT("NickHintText"), TEXT("NickCountText"),
			TEXT("GoogleLinkTitleText"), TEXT("GoogleLinkCaptionText"), TEXT("CloudBackupStatusText") })
		{
			CheckTextFits(Test, Cast<UTextBlock>(Panel->GetWidgetFromName(TextName)), Tag + TEXT(" ") + TextName);
		}
		for (const TCHAR* ButtonName : { TEXT("NickChangeBtn"), TEXT("GoogleLinkBtn"), TEXT("CloudBackupBtn"), TEXT("CouponBtn"), TEXT("ResetBtn"), TEXT("AccountDeleteBtn") })
		{
			CheckButtonFits(Test, Panel->GetWidgetFromName(ButtonName), MinRowButtonHeight, Tag + TEXT(" ") + ButtonName);
		}

		// 안내 한 줄은 입력칸 바로 아래, 입력칸과 같은 왼쪽 선에서 시작한다
		const UWidget* Input = Panel->GetWidgetFromName(TEXT("NickInput"));
		const UWidget* Hint = Panel->GetWidgetFromName(TEXT("NickHintText"));
		if (IsShownInTree(Input) && IsShownInTree(Hint))
		{
			const FBox2D InputBox = RectIn(Input, Panel);
			const FBox2D HintBox = RectIn(Hint, Panel);
			Test.TestTrue(*FString::Printf(TEXT("%s hint starts under the input (%.1f vs %.1f)"), *Tag, HintBox.Min.X, InputBox.Min.X),
				FMath::Abs(HintBox.Min.X - InputBox.Min.X) <= 2.f);
			Test.TestTrue(*FString::Printf(TEXT("%s hint below the input"), *Tag), HintBox.Min.Y >= InputBox.Max.Y - 0.5f);
		}

		// 탭 맨 아래(쿠폰 · 데이터 초기화 · 계정 삭제)는 끝까지 내려서 그린다
		if (UScrollBox* Scroll = Cast<UScrollBox>(Panel->GetWidgetFromName(TEXT("AccountScroll"))); Test.TestNotNull(*(Tag + TEXT(" account scroll bound")), Scroll))
		{
			Scroll->ScrollToEnd();
			Draw(Slate, FVector2D(Screen), FString::Printf(TEXT("settings_%s_%d_end.png"), *Name, Screen.X));
			const FBox2D ScrollArea = RectIn(Scroll, Panel);
			RequireDrawnInside(Test, Panel->GetWidgetFromName(TEXT("ResetBtn")), Panel, ScrollArea, Tag + TEXT(" end ResetBtn"));
			if (FAccountUIRules::ShowsAccountDelete(State))
			{
				const UWidget* DeleteButton = Panel->GetWidgetFromName(TEXT("AccountDeleteBtn"));
				if (RequireDrawnInside(Test, DeleteButton, Panel, ScrollArea, Tag + TEXT(" end AccountDeleteBtn")))
				{
					Test.TestTrue(*(Tag + TEXT(" end AccountDeleteBtn fully inside the scroll area")), BoxContains(ScrollArea, RectIn(DeleteButton, Panel), 1.f));
				}
			}
			for (const TCHAR* ButtonName : { TEXT("CouponBtn"), TEXT("ResetBtn"), TEXT("AccountDeleteBtn") })
			{
				CheckButtonFits(Test, Panel->GetWidgetFromName(ButtonName), MinRowButtonHeight, Tag + TEXT(" end ") + ButtonName);
			}
			Scroll->SetScrollOffset(0.f);
			Draw(Slate, FVector2D(Screen), FString::Printf(TEXT("settings_%s_%d.png"), *Name, Screen.X));
		}

		// 카드 높이가 바뀌어도 SDF 모서리가 실치수로 주입된다(56 / 높이)
		if (UBorder* Card = Cast<UBorder>(Panel->GetWidgetFromName(TEXT("AccountManageCard"))); Card && IsShownInTree(Card))
		{
			const float Height = Card->GetCachedGeometry().GetLocalSize().Y;
			if (UMaterialInstanceDynamic* Material = Card->GetDynamicMaterial())
			{
				const float Radius = Material->K2_GetScalarParameterValue(TEXT("CornerRadius"));
				Test.TestTrue(*FString::Printf(TEXT("%s manage card corner %.1f == 56 (height %.0f)"), *Tag, Radius * Height, Height),
					FMath::Abs(Radius * Height - 56.f) <= 1.f);
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIRenderValidation, "CGR.AccountUI.Render",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FAccountUIRenderValidation::RunTest(const FString& Parameters)
{
	using namespace AccountUIRender;
	if (!FApp::CanEverRender())
	{
		AddError(TEXT("실제 RHI 로 실행해야 한다(-NullRHI 금지)."));
		return false;
	}
	UGameInstance* GameInstance = FindPlayGameInstance();
	if (!GameInstance)
	{
		AddError(TEXT("플레이 월드가 없다 ― -game 스탠드얼론으로 띄우거나 PIE 를 시작한 뒤 실행한다."));
		return false;
	}

	// ① 계정 안내 창 ― 표시자가 아닌 인스턴스(설정의 삭제 확인과 같은 경로)로 상태별로 그린다
	UClass* ModalClass = LoadClass<UAccountNoticeModalWidget>(nullptr, ModalClassPath);
	if (TestNotNull(TEXT("UI_AccountNoticeModal class"), ModalClass))
	{
		TStrongObjectPtr<UAccountNoticeModalWidget> Modal(CreateWidget<UAccountNoticeModalWidget>(GameInstance, ModalClass));
		if (TestNotNull(TEXT("modal instance"), Modal.Get()))
		{
			const TSharedRef<SWidget> ModalSlate = Modal->TakeWidget();
			for (const FModalCase& Case : MakeModalCases())
			{
				for (const FIntPoint& Screen : Screens)
				{
					CheckModal(*this, Modal.Get(), ModalSlate, Case, Screen);
				}
			}
		}
	}

	// ② 설정 「계정」 탭 ― 상태를 직접 넣어 두 폭에서 그린다
	UClass* SettingsClass = LoadClass<USettingsPanelWidget>(nullptr, SettingsClassPath);
	if (TestNotNull(TEXT("UI_SettingsPanel class"), SettingsClass))
	{
		TStrongObjectPtr<USettingsPanelWidget> Panel(CreateWidget<USettingsPanelWidget>(GameInstance, SettingsClass));
		if (TestNotNull(TEXT("settings instance"), Panel.Get()))
		{
			const TSharedRef<SWidget> PanelSlate = Panel->TakeWidget();
			TestNull(TEXT("logout button removed"), Panel->GetWidgetFromName(TEXT("LogoutBtn")));
			// 화면 폭마다 사운드 탭 그림을 기준으로 남긴다 ― 계정 탭 그림이 이것과 같으면 내용이 안 바뀐 것이다
			TArray<FImage> SoundShots;
			for (const FIntPoint& Screen : Screens)
			{
				Panel->SelectTabForTest(0);
				Draw(PanelSlate, FVector2D(Screen), FString::Printf(TEXT("settings_sound_%d.png"), Screen.X), &SoundShots.AddDefaulted_GetRef());
			}
			const struct { const TCHAR* Name; FAccountTabState State; } States[] = {
				{ TEXT("guest"), MakeTabState(EAuthConnectionState::Ready, EAuthAccountKind::Guest, ECloudBackupState::NotEligible) },
				{ TEXT("google_backed_up"), MakeTabState(EAuthConnectionState::Ready, EAuthAccountKind::Google, ECloudBackupState::UpToDate) },
				{ TEXT("google_conflict"), MakeTabState(EAuthConnectionState::Ready, EAuthAccountKind::Google, ECloudBackupState::Conflict) },
				{ TEXT("relogin"), MakeTabState(EAuthConnectionState::GoogleRelogin, EAuthAccountKind::Google, ECloudBackupState::Pending) },
				{ TEXT("offline"), MakeTabState(EAuthConnectionState::Local, EAuthAccountKind::None, ECloudBackupState::NotEligible) },
			};
			for (const auto& Entry : States)
			{
				for (int32 ScreenIndex = 0; ScreenIndex < static_cast<int32>(UE_ARRAY_COUNT(Screens)); ++ScreenIndex)
				{
					CheckSettings(*this, Panel.Get(), PanelSlate, Entry.Name, Entry.State, Screens[ScreenIndex], SoundShots[ScreenIndex]);
				}
			}
		}
	}

	// ③ 연결 유도 배너 ― HUD 왼쪽 열(미션 카드 폭 620)에 맞는지
	UClass* BannerClass = LoadClass<UGoogleLinkBannerWidget>(nullptr, BannerClassPath);
	if (TestNotNull(TEXT("UIE_GoogleLinkBanner class"), BannerClass))
	{
		TStrongObjectPtr<UGoogleLinkBannerWidget> Banner(CreateWidget<UGoogleLinkBannerWidget>(GameInstance, BannerClass));
		if (TestNotNull(TEXT("banner instance"), Banner.Get()))
		{
			const TSharedRef<SWidget> BannerSlate = Banner->TakeWidget();
			Banner->SetOfferedForTest(true);
			// 미리 넓은 판에 그리지 않는다 ― HUD 열은 배너가 처음 재는 높이를 그대로 주므로, 첫 프리패스 높이가 틀리면
			// 아래 버튼이 판 밖으로 나간다(자동 줄바꿈이 첫 프레임에 한 줄로 재던 2026-11-18 결함)
			Banner->ForceLayoutPrepass();
			const FVector2D Desired = Banner->GetDesiredSize();
			TestTrue(*FString::Printf(TEXT("banner width %.0f in (400, 640]"), Desired.X), Desired.X > 400.f && Desired.X <= 640.f);
			TestTrue(*FString::Printf(TEXT("banner height %.0f <= 320"), Desired.Y), Desired.Y > 1.f && Desired.Y <= 320.f);
			const FVector2D DrawSize(FMath::CeilToFloat(FMath::Max(Desired.X, 1.f)), FMath::CeilToFloat(FMath::Max(Desired.Y, 1.f)));
			TestTrue(TEXT("banner drawn"), Draw(BannerSlate, DrawSize, TEXT("banner.png")));
			Banner->ForceLayoutPrepass();
			TestTrue(*FString::Printf(TEXT("banner height is stable after drawing (%.0f -> %.0f)"), Desired.Y, Banner->GetDesiredSize().Y),
				FMath::Abs(Banner->GetDesiredSize().Y - Desired.Y) <= 1.f);
			const UWidget* Plate = Banner->GetWidgetFromName(TEXT("BannerPlate"));
			if (TestNotNull(TEXT("banner plate bound"), Plate))
			{
				const FBox2D PlateBox = RectIn(Plate, Banner.Get());
				TestTrue(*FString::Printf(TEXT("banner plate inside the drawn banner (%.0fx%.0f in %.0fx%.0f)"), PlateBox.Max.X, PlateBox.Max.Y, DrawSize.X, DrawSize.Y),
					BoxContains(FBox2D(FVector2D::ZeroVector, DrawSize), PlateBox));
				for (const TCHAR* ButtonName : { TEXT("LinkButton"), TEXT("LaterButton") })
				{
					const UWidget* Button = Banner->GetWidgetFromName(ButtonName);
					if (IsShownInTree(Button))
					{
						const FBox2D ButtonBox = RectIn(Button, Banner.Get());
						TestTrue(*FString::Printf(TEXT("banner %s inside the plate (bottom %.0f <= %.0f)"), ButtonName, ButtonBox.Max.Y, PlateBox.Max.Y),
							BoxContains(PlateBox, ButtonBox));
					}
				}
			}
			for (const TCHAR* TextName : { TEXT("BannerTitle"), TEXT("BannerBody") })
			{
				const UTextBlock* Text = Cast<UTextBlock>(Banner->GetWidgetFromName(TextName));
				TestNotNull(*FString::Printf(TEXT("banner %s bound"), TextName), Text);
				CheckTextFits(*this, Text, FString::Printf(TEXT("banner %s"), TextName));
			}
			for (const TCHAR* ButtonName : { TEXT("LinkButton"), TEXT("LaterButton") })
			{
				UWidget* Button = Banner->GetWidgetFromName(ButtonName);
				TestTrue(*FString::Printf(TEXT("banner %s shown"), ButtonName), IsShownInTree(Button));
				CheckButtonFits(*this, Button, MinBannerButtonHeight, FString::Printf(TEXT("banner %s"), ButtonName));
			}
			Banner->SetOfferedForTest(false);
			TestEqual(TEXT("banner collapses when not offered"), Banner->GetVisibility(), ESlateVisibility::Collapsed);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountUIAssetsValidation, "CGR.AccountUI.Assets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAccountUIAssetsValidation::RunTest(const FString& Parameters)
{
	using namespace AccountUIRender;

	const auto TreeOf = [this](const TCHAR* Path, UClass* Expected) -> UWidgetTree*
	{
		UWidgetBlueprintGeneratedClass* Class = Cast<UWidgetBlueprintGeneratedClass>(LoadClass<UUserWidget>(nullptr, Path));
		if (!TestNotNull(*FString::Printf(TEXT("%s loads"), Path), Class))
		{
			return nullptr;
		}
		TestTrue(*FString::Printf(TEXT("%s parent is %s"), Path, *Expected->GetName()), Class->IsChildOf(Expected));
		return Class->GetWidgetTreeArchetype();
	};
	const auto Expect = [this](UWidgetTree* Tree, const TCHAR* Owner, const TCHAR* Name, UClass* Type)
	{
		UWidget* Widget = Tree ? Tree->FindWidget(FName(Name)) : nullptr;
		if (TestNotNull(*FString::Printf(TEXT("%s has %s"), Owner, Name), Widget) && Type)
		{
			TestTrue(*FString::Printf(TEXT("%s.%s is %s"), Owner, Name, *Type->GetName()), Widget->IsA(Type));
		}
		return Widget;
	};

	// 계정 안내 창 ― 딤은 내용판 아래 칸에 있어야 버튼을 가리지 않는다
	if (UWidgetTree* Tree = TreeOf(ModalClassPath, UAccountNoticeModalWidget::StaticClass()))
	{
		UWidget* Backdrop = Expect(Tree, TEXT("modal"), TEXT("BackgroundBtn"), UButton::StaticClass());
		Expect(Tree, TEXT("modal"), TEXT("ChoiceButton"), UButtonWidget::StaticClass());
		Expect(Tree, TEXT("modal"), TEXT("ConfirmButton"), UButtonWidget::StaticClass());
		Expect(Tree, TEXT("modal"), TEXT("CancelButton"), UButtonWidget::StaticClass());
		for (const TCHAR* Name : { TEXT("ProgressRow"), TEXT("SummarySection"), TEXT("SummaryList"), TEXT("SummaryTitleText"),
			TEXT("SummarySampleLabel"), TEXT("SummarySampleValue"), TEXT("FootnoteText"), TEXT("MessageText"), TEXT("SizeBox_128") })
		{
			Expect(Tree, TEXT("modal"), Name, nullptr);
		}
		UWidget* Panel = Tree->FindWidget(TEXT("SizeBox_128"));
		UPanelWidget* Root = Backdrop ? Backdrop->GetParent() : nullptr;
		if (Root && Panel)
		{
			const UWidget* PanelBranch = Panel;
			while (PanelBranch && PanelBranch->GetParent() != Root)
			{
				PanelBranch = PanelBranch->GetParent();
			}
			TestTrue(TEXT("modal backdrop is drawn under the dialog"),
				PanelBranch && Root->GetChildIndex(Backdrop) < Root->GetChildIndex(PanelBranch));
		}
		const UClass* LoadedModalClass = LoadClass<UUserWidget>(nullptr, ModalClassPath);
		const UObject* ModalDefaults = LoadedModalClass ? LoadedModalClass->GetDefaultObject() : nullptr;
		if (const FClassProperty* DangerProp = FindFProperty<FClassProperty>(UAccountNoticeModalWidget::StaticClass(), TEXT("DangerConfirmStyle")); DangerProp && ModalDefaults)
		{
			TestNotNull(TEXT("modal danger style authored"), DangerProp->GetObjectPropertyValue_InContainer(ModalDefaults));
		}
	}

	// 설정 계정 탭 ― 새 행과 로그아웃 제거
	if (UWidgetTree* Tree = TreeOf(SettingsClassPath, USettingsPanelWidget::StaticClass()))
	{
		for (const TCHAR* Name : { TEXT("NickHintText"), TEXT("NickCountText"), TEXT("GoogleLinkTitleText"), TEXT("GoogleLinkCaptionText"),
			TEXT("CloudBackupStatusText") })
		{
			Expect(Tree, TEXT("settings"), Name, UTextBlock::StaticClass());
		}
		for (const TCHAR* Name : { TEXT("CloudBackupBtn"), TEXT("AccountDeleteBtn"), TEXT("CouponBtn"), TEXT("ResetBtn"), TEXT("GoogleLinkBtn"), TEXT("NickChangeBtn") })
		{
			Expect(Tree, TEXT("settings"), Name, UButtonWidget::StaticClass());
		}
		Expect(Tree, TEXT("settings"), TEXT("CloudBackupRow"), nullptr);
		Expect(Tree, TEXT("settings"), TEXT("AccountDeleteCard"), nullptr);
		for (const TCHAR* Gone : { TEXT("LogoutBtn"), TEXT("AccRow4Size"), TEXT("LOLabel"), TEXT("GLLabel"), TEXT("LinkRedesignCaption") })
		{
			TestNull(*FString::Printf(TEXT("settings no longer has %s"), Gone), Tree->FindWidget(FName(Gone)));
		}
	}

	// 배너 ― 목록·열에 박히는 부품이라 루트가 Canvas 면 desired 가 0 이 된다(플레이북 §4 엔트리 루트 함정)
	if (UWidgetTree* Tree = TreeOf(BannerClassPath, UGoogleLinkBannerWidget::StaticClass()))
	{
		Expect(Tree, TEXT("banner"), TEXT("LinkButton"), UButtonWidget::StaticClass());
		Expect(Tree, TEXT("banner"), TEXT("LaterButton"), UButtonWidget::StaticClass());
		Expect(Tree, TEXT("banner"), TEXT("BannerTitle"), UTextBlock::StaticClass());
		Expect(Tree, TEXT("banner"), TEXT("BannerBody"), UTextBlock::StaticClass());
		TestFalse(TEXT("banner root is not a canvas"), !Tree->RootWidget || Tree->RootWidget->IsA<UCanvasPanel>());
	}

	// 도시 HUD 왼쪽 열 ― 자원 칩 자리(TrackerTopSpacer) 바로 다음 칸
	if (UWidgetTree* Tree = TreeOf(InGameLayerClassPath, UUserWidget::StaticClass()))
	{
		UWidget* Banner = Expect(Tree, TEXT("ingame"), TEXT("GoogleLinkBanner"), UGoogleLinkBannerWidget::StaticClass());
		UPanelWidget* Column = Banner ? Banner->GetParent() : nullptr;
		if (TestNotNull(TEXT("ingame banner has a parent"), Column))
		{
			TestEqual(TEXT("ingame banner sits in TrackerColumn"), Column->GetName(), FString(TEXT("TrackerColumn")));
			TestEqual(TEXT("ingame banner is right under the top spacer"), Column->GetChildIndex(Banner), 1);
		}
	}

	// DT_WidgetClass 행
	if (const UDataTable* Table = LoadObject<UDataTable>(nullptr, WidgetTablePath); TestNotNull(TEXT("DT_WidgetClass loads"), Table))
	{
		const FWidgetDataTable* Found = nullptr;
		for (const TPair<FName, uint8*>& Entry : Table->GetRowMap())
		{
			const FWidgetDataTable* Row = reinterpret_cast<const FWidgetDataTable*>(Entry.Value);
			if (Row && Row->WidgetType == EWidgetType::AccountNoticeModal)
			{
				TestNull(TEXT("AccountNoticeModal registered once"), Found);
				Found = Row;
			}
		}
		if (TestNotNull(TEXT("AccountNoticeModal row"), Found))
		{
			TestTrue(TEXT("row points at UI_AccountNoticeModal"), Found->WidgetClass && Found->WidgetClass->GetName() == TEXT("UI_AccountNoticeModal_C"));
		}
	}

	for (const TCHAR* IconPath : { TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/Settings/T_UIIcon_Set_CloudBackup.T_UIIcon_Set_CloudBackup"),
		TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/Settings/T_UIIcon_Set_DeleteAccount.T_UIIcon_Set_DeleteAccount") })
	{
		TestNotNull(*FString::Printf(TEXT("icon %s"), IconPath), LoadObject<UTexture2D>(nullptr, IconPath));
	}
	return true;
}

#endif
