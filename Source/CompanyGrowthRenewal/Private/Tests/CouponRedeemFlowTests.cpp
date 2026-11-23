#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonTextBlock.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

#include "Data/CloudCommerceRules.h"
#include "Enum/ItemType.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "Table/ResourceInfo.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Panel/CouponRedeemPanelWidget.h"
#include "UI/Panel/SettingsPanelWidget.h"
#include "UI/UIBase.h"

// 격리 -game 에서 설정창 → 계정 탭 → 쿠폰 입력 창을 실제 Slate 입력(터치·글자·ESC)으로 돌리고 상태별로 찍는다.
// 실행 = Tools/CouponRedeem/verify_runtime.ps1 (저장 폴더 사본 · 로컬 백엔드 · 소유 PID 만 종료)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRCouponRedeemFlowTest,
	"CGR.UI.CouponRedeem.Flow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace CGRCouponRedeemFlow
{
	static UWorld* FindCityWorld()
	{
		if (!GEngine) return nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* PlayWorld = Context.World();
			if (Context.WorldType == EWorldType::Game && PlayWorld && PlayWorld->GetMapName().Contains(TEXT("MainMap"))
				&& PlayWorld->GetGameInstance() && PlayWorld->GetFirstPlayerController())
			{
				return PlayWorld;
			}
		}
		return nullptr;
	}

	template <typename T> static T* FindLive(UWorld* PlayWorld, bool bRequireViewport)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, T::StaticClass(), false);
		for (UUserWidget* Candidate : Found)
		{
			T* Typed = Cast<T>(Candidate);
			if (Typed && (!bRequireViewport || Typed->IsInViewport())) return Typed;
		}
		return nullptr;
	}

	static UWidget* Named(UUserWidget* OwnerWidget, const TCHAR* Name)
	{
		return OwnerWidget ? OwnerWidget->GetWidgetFromName(FName(Name)) : nullptr;
	}

	static FBox2D AbsRect(const UWidget* Target)
	{
		if (!Target) return FBox2D(ForceInit);
		const FGeometry& Geometry = Target->GetCachedGeometry();
		return FBox2D(Geometry.LocalToAbsolute(FVector2D::ZeroVector), Geometry.LocalToAbsolute(Geometry.GetLocalSize()));
	}

	static bool Inside(const FBox2D& Inner, const FBox2D& Outer, double Slack = 1.0)
	{
		return Inner.bIsValid && Outer.bIsValid && Inner.Min.X >= Outer.Min.X - Slack && Inner.Min.Y >= Outer.Min.Y - Slack
			&& Inner.Max.X <= Outer.Max.X + Slack && Inner.Max.Y <= Outer.Max.Y + Slack;
	}

	static bool Touch(UWidget* Target)
	{
		if (!Target || !Target->IsVisible() || !Target->GetIsEnabled()) return false;
		const FGeometry& Geometry = Target->GetCachedGeometry();
		if (Geometry.GetLocalSize().X <= 1.0 || Geometry.GetLocalSize().Y <= 1.0) return false;
		FSlateApplication& App = FSlateApplication::Get();
		if (App.HasAnyMouseCaptor() || App.GetPressedMouseButtons().Num() != 0) return false;
		const FVector2D Center = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5);
		TArray<TSharedRef<SWindow>> Windows;
		App.GetAllVisibleWindowsOrdered(Windows);
		const FWidgetPath Path = App.LocateWindowUnderMouse(Center, Windows, false);
		const TSharedPtr<SWidget> SlateWidget = Target->GetCachedWidget();
		if (!SlateWidget.IsValid() || !Path.IsValid() || !Path.ContainsWidget(SlateWidget.Get())) return false;
		const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
		constexpr uint32 Finger = 1;
		App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, Center, Center, 1.f, true));
		App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, Center, Center, 1.f, false));
		return true;
	}

	static void PressEscape()
	{
		FSlateApplication& App = FSlateApplication::Get();
		const FKeyEvent Event(EKeys::Escape, FModifierKeysState(), FSlateApplicationBase::CursorUserIndex, false, 0, 0x1B);
		App.ProcessKeyDownEvent(Event);
		App.ProcessKeyUpEvent(Event);
	}

	static void TypeText(const FString& Text)
	{
		FSlateApplication& App = FSlateApplication::Get();
		for (const TCHAR Character : Text)
		{
			App.ProcessKeyCharEvent(FCharacterEvent(Character, FModifierKeysState(), FSlateApplicationBase::CursorUserIndex, false));
		}
	}

	static FString TextOf(UWidget* Target)
	{
		if (const UTextBlock* Plain = Cast<UTextBlock>(Target)) return Plain->GetText().ToString();
		if (const UEditableTextBox* Box = Cast<UEditableTextBox>(Target)) return Box->GetText().ToString();
		return FString();
	}

	struct FResolution
	{
		int32 Width;
		int32 Height;
		const TCHAR* Tag;
	};

	// 16:10 태블릿(가로 하한) · 19.5:9 · 실제 폰 픽셀(2400×1080 = 가상 3200×1440, 물리 크기 최악)
	static const FResolution Resolutions[] = {
		{ 2304, 1440, TEXT("w2304") },
		{ 3120, 1440, TEXT("w3120") },
		{ 2400, 1080, TEXT("phone2400x1080") },
	};

	enum class EPhase : uint8
	{
		WaitCity, ClearWindows, SetRes, WaitRes, OpenSettings, WaitSettings, SelectAccount, ScrollAccount,
		ShotSettings, WaitShotSettings, OpenCoupon, CheckEmpty, FocusInput, TypeCode, ShotIdle, WaitShotIdle,
		CheckMaxLength, SubmitReal, ShotFailure, WaitShotFailure, BeginPending, CheckPending, ShotPending,
		WaitShotPending, EndPending, CheckIdleAgain, ApplySuccess, ShotSuccess, WaitShotSuccess,
		EscapeCoupon, WaitCouponClosed, EscapeSettings, WaitSettingsClosed, Done
	};

	class FFlowCommand final : public IAutomationLatentCommand
	{
	public:
		FFlowCommand(FAutomationTestBase* InTest, const FString& InShotDir)
			: Test(InTest), ShotDir(InShotDir), Started(FPlatformTime::Seconds()), PhaseStarted(Started)
		{
			Manifest = MakeShared<FJsonObject>();
		}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 900.0) return Fail(TEXT("Coupon UI flow timed out"));
			if (Phase != EPhase::WaitCity && Now - PhaseStarted > 60.0) return Fail(*FString::Printf(TEXT("Phase %d timed out"), static_cast<int32>(Phase)));
			if (Now - PhaseStarted < Settle) return false;
			Settle = 0.35;

			UWorld* PlayWorld = World.Get();
			if (Phase != EPhase::WaitCity && !PlayWorld) return Fail(TEXT("City world vanished"));
			const FResolution& Res = Resolutions[ResIndex];
			USettingsPanelWidget* Settings = PlayWorld ? FindLive<USettingsPanelWidget>(PlayWorld, false) : nullptr;
			const bool bSettingsActive = Settings && Settings->IsActivated();
			UCouponRedeemPanelWidget* Coupon = PlayWorld ? FindLive<UCouponRedeemPanelWidget>(PlayWorld, true) : nullptr;
			UCloudEconomySubsystem* Cloud = PlayWorld ? PlayWorld->GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>() : nullptr;

			switch (Phase)
			{
			case EPhase::WaitCity:
			{
				if (Now - Started > 300.0) return Fail(TEXT("City world never became ready"));
				UWorld* City = FindCityWorld();
				UUIManagerSubsystem* UIMgr = City ? City->GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr;
				USaveLoadManager* Saves = City ? City->GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr;
				if (!UIMgr || !UIMgr->GetUIBase() || !Saves || !Saves->GetCurrentSaveData()) return false;
				World = City;
				return Next(EPhase::ClearWindows, 12.0);
			}
			case EPhase::ClearWindows:
				// 접속 팝업(출석·공지 등)을 실제 뒤로가기로 치운다
				if (CGBackNav::FindTopWindow(PlayWorld))
				{
					if (++ClearAttempts > 12) return Fail(TEXT("Entry windows did not close with Escape"));
					PressEscape();
					Settle = 1.2;
					return false;
				}
				return Next(EPhase::SetRes);
			case EPhase::SetRes:
				GEngine->Exec(PlayWorld, *FString::Printf(TEXT("r.SetRes %dx%dw"), Res.Width, Res.Height));
				return Next(EPhase::WaitRes);
			case EPhase::WaitRes:
				if (!ViewportIs(Res)) return false;
				return Next(EPhase::OpenSettings, 1.5);
			case EPhase::OpenSettings:
			{
				UGameInstance* GameInstance = PlayWorld->GetGameInstance();
				UTableManagerSubsystem* TableMgr = GameInstance->GetSubsystem<UTableManagerSubsystem>();
				UUIBase* Base = GameInstance->GetSubsystem<UUIManagerSubsystem>()->GetUIBase();
				const TSubclassOf<UUserWidget> SettingsClass = TableMgr ? TableMgr->GetWidgetClass(EWidgetType::SettingsPanel) : nullptr;
				if (!Base || !SettingsClass || !SettingsClass->IsChildOf(UCommonActivatableWidget::StaticClass()))
					return Fail(TEXT("Settings panel class is not registered"));
				// 메뉴 시트의 설정 버튼과 같은 경로: 프롬프트 스택 + UI 입력 모드
				Base->PushPromptClass(TSubclassOf<UCommonActivatableWidget>(SettingsClass.Get()));
				if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController())) PC->GoToUIMode();
				return Next(EPhase::WaitSettings, 1.0);
			}
			case EPhase::WaitSettings:
				if (!bSettingsActive) return false;
				return Next(EPhase::SelectAccount, 1.0);
			case EPhase::SelectAccount:
				if (!Touch(Named(Settings, TEXT("AccountTab")))) return Fail(TEXT("Account tab is not hit-testable"));
				return Next(EPhase::ScrollAccount, 0.8);
			case EPhase::ScrollAccount:
			{
				UScrollBox* Scroll = Cast<UScrollBox>(Named(Settings, TEXT("AccountScroll")));
				if (!Scroll) return Fail(TEXT("AccountScroll missing"));
				Scroll->ScrollToEnd();
				return Next(EPhase::ShotSettings, 1.5);
			}
			case EPhase::ShotSettings:
			{
				UWidget* CouponButton = Named(Settings, TEXT("CouponBtn"));
				UWidget* CouponLabel = Named(Settings, TEXT("CouponLabel"));
				const FBox2D ButtonRect = AbsRect(CouponButton);
				const FBox2D ViewRect = AbsRect(Settings);
				Check(TEXT("settings.coupon_row_visible"), CouponButton && CouponButton->IsVisible() && Inside(ButtonRect, ViewRect));
				Check(TEXT("settings.coupon_label"), TextOf(CouponLabel) == TEXT("쿠폰 입력"));
				Check(TEXT("settings.coupon_button_height_ge_96"), CouponButton && CouponButton->GetCachedGeometry().GetLocalSize().Y >= 95.0);
				return Shot(TEXT("settings_account"), EPhase::WaitShotSettings);
			}
			case EPhase::WaitShotSettings:
				if (!ShotDone()) return false;
				return Next(EPhase::OpenCoupon);
			case EPhase::OpenCoupon:
				if (!Touch(Named(Settings, TEXT("CouponBtn")))) return Fail(TEXT("Coupon row button is not hit-testable"));
				return Next(EPhase::CheckEmpty, 1.0);
			case EPhase::CheckEmpty:
			{
				if (!Coupon) return false;
				Check(TEXT("idle.settings_stays_open"), bSettingsActive);
				Check(TEXT("idle.confirm_disabled_when_empty"), IsEnabled(Coupon, TEXT("ConfirmButton")) == false);
				Check(TEXT("idle.cancel_enabled"), IsEnabled(Coupon, TEXT("CancelButton")) == true);
				Check(TEXT("idle.status_hidden"), !Named(Coupon, TEXT("StatusText"))->IsVisible());
				Check(TEXT("idle.rewards_hidden"), !Named(Coupon, TEXT("RewardSection"))->IsVisible());
				Check(TEXT("idle.title"), TextOf(Named(Coupon, TEXT("TitleText"))) == TEXT("쿠폰 입력"));
				Check(TEXT("idle.guide"), TextOf(Named(Coupon, TEXT("MessageText"))) == TEXT("쿠폰 코드를 입력합니다"));
				Check(TEXT("back.top_window_is_coupon"), CGBackNav::FindTopWindow(PlayWorld) == Coupon);
				return Next(EPhase::FocusInput);
			}
			case EPhase::FocusInput:
				if (!Coupon) return Fail(TEXT("Coupon window vanished"));
				if (!Touch(Named(Coupon, TEXT("CodeInput")))) return Fail(TEXT("Code input is not hit-testable"));
				Named(Coupon, TEXT("CodeInput"))->SetKeyboardFocus();
				return Next(EPhase::TypeCode);
			case EPhase::TypeCode:
				TypeText(TypedCode);
				return Next(EPhase::ShotIdle, 0.6);
			case EPhase::ShotIdle:
				if (!Coupon) return Fail(TEXT("Coupon window vanished"));
				Check(TEXT("idle.typed_text"), TextOf(Named(Coupon, TEXT("CodeInput"))) == TypedCode);
				Check(TEXT("idle.confirm_enabled_with_code"), IsEnabled(Coupon, TEXT("ConfirmButton")) == true);
				CheckDialogLayout(Coupon, TEXT("idle"));
				return Shot(TEXT("coupon_idle"), EPhase::WaitShotIdle);
			case EPhase::WaitShotIdle:
				if (!ShotDone()) return false;
				return Next(ResIndex == 0 ? EPhase::CheckMaxLength : EPhase::SubmitReal);
			case EPhase::CheckMaxLength:
			{
				UEditableTextBox* Input = Cast<UEditableTextBox>(Named(Coupon, TEXT("CodeInput")));
				if (!Input) return Fail(TEXT("CodeInput missing"));
				Input->SetKeyboardFocus();
				TypeText(FString::ChrN(80, TEXT('A')));
				Check(TEXT("input.max_64_typed"), Input->GetText().ToString().Len() == 64);
				Input->SetText(FText::FromString(TypedCode));
				return Next(EPhase::SubmitReal, 0.5);
			}
			case EPhase::SubmitReal:
				// 로컬 백엔드 = 실제 API 가 요청 없이 오프라인 문구로 거절한다(문구는 API 소유)
				if (!Touch(Named(Coupon, TEXT("ConfirmButton")))) return Fail(TEXT("Confirm button is not hit-testable"));
				return Next(EPhase::ShotFailure, 0.6);
			case EPhase::ShotFailure:
			{
				if (!Coupon) return Fail(TEXT("Failure closed the coupon window"));
				UTextBlock* Status = Cast<UTextBlock>(Named(Coupon, TEXT("StatusText")));
				const FLinearColor Ink = Status ? Status->GetColorAndOpacity().GetSpecifiedColor() : FLinearColor::Black;
				Check(TEXT("failure.api_message"), Status && Status->IsVisible() && TextOf(Status) == TEXT("오프라인 모드에서는 쿠폰을 사용할 수 없습니다."));
				Check(TEXT("failure.danger_ink"), Ink.R > 0.4f && Ink.G < 0.1f);
				Check(TEXT("failure.code_kept"), TextOf(Named(Coupon, TEXT("CodeInput"))) == TypedCode);
				Check(TEXT("failure.confirm_reenabled"), IsEnabled(Coupon, TEXT("ConfirmButton")) == true);
				CheckDialogLayout(Coupon, TEXT("failure"));
				return Shot(TEXT("coupon_failure"), EPhase::WaitShotFailure);
			}
			case EPhase::WaitShotFailure:
				if (!ShotDone()) return false;
				return Next(EPhase::BeginPending);
			case EPhase::BeginPending:
				// 응답을 기다리는 요청이 있는 것과 같은 잠금 ― 확인을 누르면 대기 상태로 바뀌어야 한다
				if (!Cloud || !Cloud->BeginPendingAction(UCloudEconomySubsystem::CouponActionKey())) return Fail(TEXT("Cannot hold the coupon pending lock"));
				bHoldingPending = true;
				if (!Touch(Named(Coupon, TEXT("ConfirmButton")))) return Fail(TEXT("Confirm button is not hit-testable before pending"));
				return Next(EPhase::CheckPending, 0.4);
			case EPhase::CheckPending:
			{
				UEditableTextBox* Input = Cast<UEditableTextBox>(Named(Coupon, TEXT("CodeInput")));
				UButtonWidget* Confirm = Cast<UButtonWidget>(Named(Coupon, TEXT("ConfirmButton")));
				const UCommonTextBlock* ConfirmLabel = Confirm ? Cast<UCommonTextBlock>(Confirm->GetWidgetFromName(TEXT("ButtonText"))) : nullptr;
				Check(TEXT("pending.confirm_disabled"), Confirm && !Confirm->GetIsEnabled());
				Check(TEXT("pending.confirm_label"), ConfirmLabel && ConfirmLabel->GetText().ToString() == TEXT("확인 중…"));
				Check(TEXT("pending.input_locked"), Input && Input->GetIsReadOnly());
				Check(TEXT("pending.status"), TextOf(Named(Coupon, TEXT("StatusText"))) == TEXT("쿠폰을 확인하고 있습니다."));
				Check(TEXT("pending.cancel_enabled"), IsEnabled(Coupon, TEXT("CancelButton")) == true);
				CheckDialogLayout(Coupon, TEXT("pending"));
				return Next(EPhase::ShotPending);
			}
			case EPhase::ShotPending:
				return Shot(TEXT("coupon_pending"), EPhase::WaitShotPending);
			case EPhase::WaitShotPending:
				if (!ShotDone()) return false;
				return Next(EPhase::EndPending);
			case EPhase::EndPending:
				Cloud->EndPendingAction(UCloudEconomySubsystem::CouponActionKey());
				bHoldingPending = false;
				return Next(EPhase::CheckIdleAgain, 0.8);
			case EPhase::CheckIdleAgain:
			{
				const UEditableTextBox* Input = Cast<UEditableTextBox>(Named(Coupon, TEXT("CodeInput")));
				Check(TEXT("pending_end.idle_again"), IsEnabled(Coupon, TEXT("ConfirmButton")) == true && Input && !Input->GetIsReadOnly());
				return Next(EPhase::ApplySuccess);
			}
			case EPhase::ApplySuccess:
			{
				// 서버 없이 성공 화면을 그린다 ― 콜백이 쓰는 같은 반영 함수
				FCouponRedeemOutcome Outcome;
				Outcome.bOk = true;
				Outcome.Message = NSLOCTEXT("Coupon", "Redeemed", "쿠폰이 적용되었습니다.");
				Outcome.NormalizedCode = TEXT("SAMPLE2026");
				const auto Add = [&Outcome](FCouponReward::EKind Kind, int32 Amount, EItemType Item)
				{
					FCouponReward& Reward = Outcome.Rewards.AddDefaulted_GetRef();
					Reward.Kind = Kind;
					Reward.Amount = Amount;
					Reward.Item = Item;
				};
				Add(FCouponReward::EKind::Diamond, 300, EItemType::None);
				Add(FCouponReward::EKind::Item, 5, EItemType::RecruitTicketNormal);
				Add(FCouponReward::EKind::Item, 10, EItemType::EnhanceScroll);
				Add(FCouponReward::EKind::Mileage, 50, EItemType::None);
				Coupon->ApplyRedeemOutcome(Outcome);
				return Next(EPhase::ShotSuccess, 1.0);
			}
			case EPhase::ShotSuccess:
			{
				UHorizontalBox* List = Cast<UHorizontalBox>(Named(Coupon, TEXT("RewardList")));
				UTextBlock* Status = Cast<UTextBlock>(Named(Coupon, TEXT("StatusText")));
				const FLinearColor Ink = Status ? Status->GetColorAndOpacity().GetSpecifiedColor() : FLinearColor::Black;
				Check(TEXT("success.message"), TextOf(Status) == TEXT("쿠폰이 적용되었습니다."));
				Check(TEXT("success.ink"), Ink.G > Ink.R && Ink.G > 0.2f);
				Check(TEXT("success.confirm_hidden"), !Named(Coupon, TEXT("ConfirmButton"))->IsVisible());
				Check(TEXT("success.close_label"), TextOf(Named(Named<UUserWidget>(Coupon, TEXT("CancelButton")), TEXT("ButtonText"))) == TEXT("닫기"));
				Check(TEXT("success.reward_count"), List && List->GetChildrenCount() == 4);
				Check(TEXT("success.reward_names_sot"), RewardNamesMatch(PlayWorld, List));
				const FBox2D Plate = AbsRect(Named(Coupon, TEXT("Border_237")));
				bool bRewardsInside = List && List->GetChildrenCount() > 0;
				for (int32 Index = 0; List && Index < List->GetChildrenCount(); ++Index)
				{
					bRewardsInside &= Inside(AbsRect(List->GetChildAt(Index)), Plate);
				}
				Check(TEXT("success.rewards_inside_plate"), bRewardsInside);
				CheckDialogLayout(Coupon, TEXT("success"));
				return Shot(TEXT("coupon_success"), EPhase::WaitShotSuccess);
			}
			case EPhase::WaitShotSuccess:
				if (!ShotDone()) return false;
				return Next(EPhase::EscapeCoupon);
			case EPhase::EscapeCoupon:
				PressEscape();
				return Next(EPhase::WaitCouponClosed, 0.6);
			case EPhase::WaitCouponClosed:
				if (Coupon) return false;
				Check(TEXT("back.escape_closes_coupon_first"), bSettingsActive);
				return Next(EPhase::EscapeSettings);
			case EPhase::EscapeSettings:
				PressEscape();
				return Next(EPhase::WaitSettingsClosed, 0.8);
			case EPhase::WaitSettingsClosed:
			{
				if (bSettingsActive) return false;
				const AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(PlayWorld->GetFirstPlayerController());
				Check(TEXT("back.input_mode_normal"), PC && PC->GetCurrentInputMode() == EInputMode::Normal);
				if (++ResIndex < UE_ARRAY_COUNT(Resolutions)) return Next(EPhase::SetRes, 1.0);
				WriteManifest();
				if (Failures.Num() > 0)
				{
					for (const FString& Failure : Failures) Test->AddError(Failure);
					return true;
				}
				Test->AddInfo(TEXT("Coupon UI flow passed at every resolution"));
				return true;
			}
			case EPhase::Done:
				return true;
			}
			return Fail(TEXT("Unknown coupon UI phase"));
		}

		virtual ~FFlowCommand() override
		{
			if (bHoldingPending)
			{
				if (UWorld* PlayWorld = World.Get())
				{
					if (UCloudEconomySubsystem* Cloud = PlayWorld->GetGameInstance()->GetSubsystem<UCloudEconomySubsystem>())
					{
						Cloud->EndPendingAction(UCloudEconomySubsystem::CouponActionKey());
					}
				}
			}
		}

	private:
		template <typename T = UWidget> static T* Named(UUserWidget* OwnerWidget, const TCHAR* Name)
		{
			return Cast<T>(CGRCouponRedeemFlow::Named(OwnerWidget, Name));
		}

		static bool IsEnabled(UUserWidget* OwnerWidget, const TCHAR* Name)
		{
			const UWidget* Target = CGRCouponRedeemFlow::Named(OwnerWidget, Name);
			return Target && Target->IsVisible() && Target->GetIsEnabled();
		}

		bool RewardNamesMatch(UWorld* PlayWorld, UHorizontalBox* List) const
		{
			if (!List || List->GetChildrenCount() != 4) return false;
			bool bFound = false;
			const UTableManagerSubsystem* TableMgr = PlayWorld->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
			const FResourceInfo Diamond = TableMgr ? TableMgr->GetResourceInfo(EResourceType::Diamond, bFound) : FResourceInfo();
			const TArray<FString> Expected = {
				bFound ? Diamond.DisplayName.ToString() : FString(),
				GetItemTypeDisplayName(EItemType::RecruitTicketNormal).ToString(),
				GetItemTypeDisplayName(EItemType::EnhanceScroll).ToString(),
				TEXT("채용 마일리지") };
			for (int32 Index = 0; Index < Expected.Num(); ++Index)
			{
				UWidget* Entry = List->GetChildAt(Index);
				const UPanelWidget* EntryPanel = Cast<UPanelWidget>(Entry);
				const UPanelWidget* NameBox = EntryPanel ? Cast<UPanelWidget>(EntryPanel->GetChildAt(EntryPanel->GetChildrenCount() - 1)) : nullptr;
				const UTextBlock* Name = NameBox ? Cast<UTextBlock>(NameBox->GetChildAt(0)) : nullptr;
				if (!Name || Expected[Index].IsEmpty() || Name->GetText().ToString() != Expected[Index]) return false;
			}
			return true;
		}

		void CheckDialogLayout(UCouponRedeemPanelWidget* Coupon, const TCHAR* Label)
		{
			const FBox2D Screen = AbsRect(Coupon);
			const FBox2D Dialog = AbsRect(CGRCouponRedeemFlow::Named(Coupon, TEXT("SizeBox_128")));
			const FBox2D Input = AbsRect(CGRCouponRedeemFlow::Named(Coupon, TEXT("CodeInput")));
			UWidget* StatusWidget = CGRCouponRedeemFlow::Named(Coupon, TEXT("StatusText"));
			Check(FString::Printf(TEXT("%s.dialog_inside_screen"), Label), Inside(Dialog, Screen));
			Check(FString::Printf(TEXT("%s.input_height_ge_90"), Label), Input.bIsValid && Input.GetSize().Y >= 90.0 * Coupon->GetCachedGeometry().Scale);
			if (StatusWidget && StatusWidget->IsVisible())
			{
				Check(FString::Printf(TEXT("%s.status_below_input"), Label), AbsRect(StatusWidget).Min.Y >= Input.Max.Y - 1.0);
			}
			for (const TCHAR* ButtonName : { TEXT("ConfirmButton"), TEXT("CancelButton") })
			{
				UWidget* Button = CGRCouponRedeemFlow::Named(Coupon, ButtonName);
				if (Button && Button->IsVisible())
				{
					Check(FString::Printf(TEXT("%s.%s_inside_dialog"), Label, ButtonName), Inside(AbsRect(Button), Dialog));
				}
			}
		}

		void Check(const FString& Name, bool bPassed)
		{
			const FString Key = FString::Printf(TEXT("%s.%s"), Resolutions[ResIndex].Tag, *Name);
			Checks.Add(Key, bPassed);
			if (!bPassed) Failures.Add(TEXT("Check failed: ") + Key);
		}

		bool ViewportIs(const FResolution& Res) const
		{
			const UGameViewportClient* ViewportClient = World.IsValid() ? World->GetGameViewport() : nullptr;
			return ViewportClient && ViewportClient->Viewport && ViewportClient->Viewport->GetSizeXY() == FIntPoint(Res.Width, Res.Height);
		}

		bool Shot(const TCHAR* Label, EPhase WaitPhase)
		{
			const FResolution& Res = Resolutions[ResIndex];
			if (!ViewportIs(Res) || FScreenshotRequest::IsScreenshotRequested()) return false;
			PendingShot = ShotDir / FString::Printf(TEXT("%s_%s.png"), Label, Res.Tag);
			IFileManager::Get().Delete(*PendingShot, false, true, true);
			FScreenshotRequest::RequestScreenshot(PendingShot, true, false);
			Shots.Add(PendingShot);
			return Next(WaitPhase);
		}

		bool ShotDone() const
		{
			return IFileManager::Get().FileSize(*PendingShot) > 0;
		}

		void WriteManifest()
		{
			TSharedRef<FJsonObject> ChecksJson = MakeShared<FJsonObject>();
			for (const TPair<FString, bool>& Entry : Checks) ChecksJson->SetBoolField(Entry.Key, Entry.Value);
			TArray<TSharedPtr<FJsonValue>> ShotValues;
			for (const FString& Path : Shots) ShotValues.Add(MakeShared<FJsonValueString>(Path));
			Manifest->SetObjectField(TEXT("checks"), ChecksJson);
			Manifest->SetArrayField(TEXT("shots"), ShotValues);
			Manifest->SetBoolField(TEXT("success"), Failures.Num() == 0);
			FString Text;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
			FJsonSerializer::Serialize(Manifest.ToSharedRef(), Writer);
			FFileHelper::SaveStringToFile(Text, *(ShotDir / TEXT("manifest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		bool Next(EPhase NewPhase, double InSettle = 0.35)
		{
			Phase = NewPhase;
			PhaseStarted = FPlatformTime::Seconds();
			Settle = InSettle;
			return false;
		}

		bool Fail(const TCHAR* Message)
		{
			Failures.Add(Message);
			WriteManifest();
			for (const FString& Failure : Failures) Test->AddError(Failure);
			Phase = EPhase::Done;
			return true;
		}

		FAutomationTestBase* Test;
		FString ShotDir;
		TWeakObjectPtr<UWorld> World;
		TSharedPtr<FJsonObject> Manifest;
		TMap<FString, bool> Checks;
		TArray<FString> Failures;
		TArray<FString> Shots;
		FString PendingShot;
		const FString TypedCode = TEXT("SAMPLE-2026");
		int32 ResIndex = 0;
		int32 ClearAttempts = 0;
		bool bHoldingPending = false;
		double Started;
		double PhaseStarted;
		double Settle = 0.35;
		EPhase Phase = EPhase::WaitCity;
	};
}

bool FCGRCouponRedeemFlowTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_CouponRedeemUI")))
	{
		AddError(TEXT("Run only in the isolated CouponRedeemUI saved directory"));
		return false;
	}
	if (!FSlateApplication::IsInitialized())
	{
		AddError(TEXT("Slate is required"));
		return false;
	}
	const FString ShotDir = FPaths::ProjectSavedDir() / TEXT("CouponRedeemUI");
	IFileManager::Get().MakeDirectory(*ShotDir, true);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CGRCouponRedeemFlow::FFlowCommand>(this, ShotDir));
	return true;
}

#endif
