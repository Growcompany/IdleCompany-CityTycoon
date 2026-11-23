#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "CommonTextBlock.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Core/CGGameInstance.h"
#include "Components/Image.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SaveLoadManager.h"
#include "Misc/Paths.h"
#include "Slate/SceneViewport.h"
#include "UnrealClient.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/ModalFrameWidget.h"
#include "UI/Panel/OfficeMainWidget.h"
#include "UI/Panel/OperationAccelerationWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGROperationAccelerationWidgetFlowTest,
	"CGR.Production.OperationAcceleration.UIFlow",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace CGROperationAccelerationUI
{
	static UWorld* FindOfficeWorld()
	{
		if (!GEngine) return nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* PlayWorld = Context.World();
			if (Context.WorldType == EWorldType::Game && PlayWorld && PlayWorld->GetMapName().Contains(TEXT("OfficeMap")))
				return PlayWorld;
		}
		return nullptr;
	}

	template <typename T> static T* FindVisibleWidget(UWorld* PlayWorld)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, T::StaticClass(), false);
		for (UUserWidget* Candidate : Found)
		{
			T* Typed = Cast<T>(Candidate);
			if (Typed && Typed->IsVisible() && Typed->GetCachedGeometry().GetLocalSize().X > 1.0) return Typed;
		}
		return nullptr;
	}

	static UOperationAccelerationWidget* FindModal(UWorld* PlayWorld)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PlayWorld, Found, UOperationAccelerationWidget::StaticClass(), false);
		for (UUserWidget* Candidate : Found)
		{
			UOperationAccelerationWidget* Modal = Cast<UOperationAccelerationWidget>(Candidate);
			if (Modal && Modal->IsInViewport()) return Modal;
		}
		return nullptr;
	}

	static UWidget* Named(UUserWidget* OwnerWidget, const TCHAR* Name)
	{
		return OwnerWidget ? OwnerWidget->GetWidgetFromName(FName(Name)) : nullptr;
	}

	static void SetTicketCount(UItemInventoryManager* Inventory, int32 Count)
	{
		TMap<EItemType, int32> Contents = Inventory->GetAllItems();
		Contents.Add(EItemType::AccelerationTicket, Count);
		Inventory->SetAllItems(Contents, false);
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

	enum class EPhase : uint8
	{
		CaptureCard, WaitCardShot, OpenZero, CheckZero, CheckVideoUnavailable, CloseX, WaitClosed,
		OpenOne, CheckOne, AddEnough, CheckEnough, CaptureModal, WaitModalShot,
		Escape, WaitEscape, Reopen, CheckReopen, UseOne, VerifyOne, UseAll, VerifyAll
	};

	class FFlowCommand final : public IAutomationLatentCommand
	{
	public:
		FFlowCommand(FAutomationTestBase* InTest, UWorld* InWorld, UOfficeMainWidget* InOffice,
			UCGGameInstance* InGame, UProjectOperationManager* InOperations, UItemInventoryManager* InItems,
			UResourceItemManager* InResources, USaveLoadManager* InSaves, int32 InBuildingID, const FString& InShotDir)
			: Test(InTest), World(InWorld), Office(InOffice), Game(InGame), Operations(InOperations), Items(InItems),
			Resources(InResources), Saves(InSaves), BuildingID(InBuildingID), ShotDir(InShotDir), Started(FPlatformTime::Seconds()), PhaseStarted(Started) {}

		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - Started > 180.0 || Now - PhaseStarted > 30.0) return Fail(TEXT("UI flow timed out"));
			if (!World.IsValid() || !Office.IsValid() || !Game.IsValid() || !Operations.IsValid() || !Items.IsValid() || !Resources.IsValid() || !Saves.IsValid())
				return Fail(TEXT("Office runtime vanished"));
			if (Now - PhaseStarted < 0.35) return false;
			UOperationAccelerationWidget* Modal = FindModal(World.Get());
			switch (Phase)
			{
			case EPhase::CaptureCard:
				if (!ReadyShot()) return false;
				CardShot = ShotDir / FString::Printf(TEXT("card_%dx%d.png"), Width, Height);
				FScreenshotRequest::RequestScreenshot(CardShot, true, false);
				return Next(EPhase::WaitCardShot);
			case EPhase::WaitCardShot:
				if (IFileManager::Get().FileSize(*CardShot) <= 0) return false;
				SetTicketCount(Items.Get(), 0);
				return Next(EPhase::OpenZero);
			case EPhase::OpenZero:
				if (!Touch(Named(Office.Get(), TEXT("OpAccelerationButton")))) return Fail(TEXT("Operating card acceleration button is not hit-testable"));
				return Next(EPhase::CheckZero);
			case EPhase::CheckZero:
				if (!Modal) return false;
				if (!ButtonsAre(Modal, false, false)) return Fail(TEXT("Zero-ticket modal buttons are not both disabled"));
				if (!CheckUnavailableVideo(Modal)) return true;
				return Next(EPhase::CheckVideoUnavailable);
			case EPhase::CheckVideoUnavailable:
			{
				if (Now - PhaseStarted < 1.1) return false;
				const UCommonTextBlock* Description = Cast<UCommonTextBlock>(Named(Modal, TEXT("VideoDescription")));
				if (!Modal || !Description || Description->GetText().ToString() != TEXT("동영상 가속은 아직 이용할 수 없습니다."))
					return Fail(TEXT("Unavailable video feedback vanished or closed the modal"));
				return Next(EPhase::CloseX);
			}
			case EPhase::CloseX:
			{
				UModalFrameWidget* Frame = Cast<UModalFrameWidget>(Named(Modal, TEXT("ModalFrame")));
				if (!Frame || !Touch(Frame->GetCloseButton())) return Fail(TEXT("Modal X is not hit-testable"));
				return Next(EPhase::WaitClosed);
			}
			case EPhase::WaitClosed:
				if (Modal) return false;
				SetTicketCount(Items.Get(), 1);
				return Next(EPhase::OpenOne);
			case EPhase::OpenOne:
				if (!Touch(Named(Office.Get(), TEXT("OpAccelerationButton")))) return Fail(TEXT("Card cannot reopen after X"));
				return Next(EPhase::CheckOne);
			case EPhase::CheckOne:
				if (!Modal) return false;
				if (Operations->GetAccelerationQuote(BuildingID, true).TicketsRequired <= 1)
					return Fail(TEXT("Fixture requires more than one ticket for all remaining"));
				if (!ButtonsAre(Modal, true, false)) return Fail(TEXT("One ticket must enable only the one-minute action"));
				return Next(EPhase::AddEnough);
			case EPhase::AddEnough:
			{
				const int32 Needed = Operations->GetAccelerationQuote(BuildingID, true).TicketsRequired;
				if (Needed <= 1 || Needed > MAX_int32 - 5) return Fail(TEXT("Invalid full acceleration ticket cost"));
				SetTicketCount(Items.Get(), Needed + 5);
				return Next(EPhase::CheckEnough);
			}
			case EPhase::CheckEnough:
				if (!Modal || !ButtonsAre(Modal, true, true)) return false; // widget refreshes each second
				if (!CheckVideoAvailability(Modal)) return true;
				return Next(EPhase::CaptureModal);
			case EPhase::CaptureModal:
			{
				if (!ReadyShot()) return false;
				const UImage* Cover = Cast<UImage>(Named(Modal, TEXT("ProjectIcon")));
				const UTexture2D* Texture = Cover ? Cast<UTexture2D>(Cover->GetBrush().GetResourceObject()) : nullptr;
				if (!Texture || Texture->GetSizeY() <= 0) return Fail(TEXT("Project cover texture is missing"));
				const FGeometry& CoverGeometry = Cover->GetCachedGeometry();
				const FVector2D CoverExtent = CoverGeometry.LocalToAbsolute(CoverGeometry.GetLocalSize())
					- CoverGeometry.LocalToAbsolute(FVector2D::ZeroVector);
				const double SourceAspect = static_cast<double>(Texture->GetSizeX()) / Texture->GetSizeY();
				if (CoverExtent.Y <= 1.0 || !FMath::IsNearlyEqual(CoverExtent.X / CoverExtent.Y, SourceAspect, 0.01))
					return Fail(TEXT("Project cover is stretched instead of preserving its source aspect ratio"));
				Test->AddInfo(FString::Printf(TEXT("Project cover aspect preserved: texture=%dx%d screen=%.1fx%.1f"),
					Texture->GetSizeX(), Texture->GetSizeY(), CoverExtent.X, CoverExtent.Y));
				ModalShot = ShotDir / FString::Printf(TEXT("modal_%dx%d.png"), Width, Height);
				FScreenshotRequest::RequestScreenshot(ModalShot, true, false);
				return Next(EPhase::WaitModalShot);
			}
			case EPhase::WaitModalShot:
				if (IFileManager::Get().FileSize(*ModalShot) <= 0) return false;
				return Next(EPhase::Escape);
			case EPhase::Escape:
			{
				FSlateApplication& App = FSlateApplication::Get();
				const FKeyEvent Event(EKeys::Escape, FModifierKeysState(), FSlateApplicationBase::CursorUserIndex, false, 0, 0x1B);
				App.ProcessKeyDownEvent(Event);
				App.ProcessKeyUpEvent(Event);
				return Next(EPhase::WaitEscape);
			}
			case EPhase::WaitEscape:
				if (Modal) return false;
				return Next(EPhase::Reopen);
			case EPhase::Reopen:
				if (!Touch(Named(Office.Get(), TEXT("OpAccelerationButton")))) return Fail(TEXT("Card cannot reopen after Escape"));
				return Next(EPhase::CheckReopen);
			case EPhase::CheckReopen:
				if (!Modal || !ButtonsAre(Modal, true, true)) return false;
				return Next(EPhase::UseOne);
			case EPhase::UseOne:
			{
				const FOperationData* Before = Operations->GetOperationByBuildingID(BuildingID);
				if (!Before) return Fail(TEXT("Operation ended before one-minute touch"));
				ElapsedBefore = Before->ElapsedTime;
				MoneyBefore = Resources->GetResourceAmount(EResourceType::Money);
				TicketsBefore = Items->GetItemCount(EItemType::AccelerationTicket);
				if (!Touch(Named(Modal, TEXT("OneButton")))) return Fail(TEXT("One-minute button is not hit-testable"));
				return Next(EPhase::VerifyOne);
			}
			case EPhase::VerifyOne:
			{
				const FOperationData* After = Operations->GetOperationByBuildingID(BuildingID);
				if (!After) return Fail(TEXT("One-minute touch completed an operation with more than one minute remaining"));
				if (Items->GetItemCount(EItemType::AccelerationTicket) != TicketsBefore - 1 ||
					Resources->GetResourceAmount(EResourceType::Money) <= MoneyBefore || After->ElapsedTime < ElapsedBefore + 60.0f)
					return Fail(TEXT("One-minute touch did not consume one ticket, pay Money, and advance 60 seconds"));
				return Next(EPhase::UseAll);
			}
			case EPhase::UseAll:
				if (!Modal || !ButtonsAre(Modal, true, true)) return false;
				MarketCapBefore = Resources->GetResourceAmount(EResourceType::MarketCap);
				if (!Touch(Named(Modal, TEXT("AllButton")))) return Fail(TEXT("All-remaining button is not hit-testable"));
				return Next(EPhase::VerifyAll);
			case EPhase::VerifyAll:
				if (Operations->HasActiveOperation(BuildingID)) return false;
				if (Resources->GetResourceAmount(EResourceType::MarketCap) <= MarketCapBefore ||
					!Saves->GetCurrentSaveData()->GameData.OfficeDataMap.FindChecked(BuildingID).bHasPendingReport)
					return Fail(TEXT("All-remaining touch did not produce normal report and market cap"));
				Test->AddInfo(TEXT("Operation acceleration input and settlement flow passed"));
				return true;
			}
			return Fail(TEXT("Unknown acceleration UI phase"));
		}

	private:
		bool CheckUnavailableVideo(UOperationAccelerationWidget* Modal)
		{
			const FOperationData* Before = Operations->GetOperationByBuildingID(BuildingID);
			if (!Before) { Fail(TEXT("Operation missing before unavailable video request")); return false; }
			const float Elapsed = Before->ElapsedTime;
			const int64 Money = Resources->GetResourceAmount(EResourceType::Money);
			const int32 Tickets = Items->GetItemCount(EItemType::AccelerationTicket);
			const bool bTouched = Touch(Named(Modal, TEXT("VideoButton")));
			const FOperationData* After = Operations->GetOperationByBuildingID(BuildingID);
			const bool bUnchanged = After && After->ElapsedTime == Elapsed &&
				Resources->GetResourceAmount(EResourceType::Money) == Money &&
				Items->GetItemCount(EItemType::AccelerationTicket) == Tickets;
			if (!bTouched || !bUnchanged || !Modal->IsInViewport())
			{
				Fail(TEXT("Unavailable video must remain clickable without changing time, Money, tickets or modal lifetime"));
				return false;
			}
			return true;
		}

		bool CheckVideoAvailability(UOperationAccelerationWidget* Modal)
		{
			UButtonWidget* Video = Cast<UButtonWidget>(Named(Modal, TEXT("VideoButton")));
			if (!Video) { Fail(TEXT("Video button binding is missing")); return false; }
			Modal->SetVideoAvailability(0);
			const UCommonTextBlock* Label = Cast<UCommonTextBlock>(Named(Video, TEXT("ButtonText")));
			const bool bExhausted = !Video->GetIsEnabled() && Label && Label->GetText().ToString() == TEXT("내일 다시")
				&& ButtonsAre(Modal, true, true);
			Modal->SetVideoAvailability(1);
			const TSharedRef<int32> Requests = MakeShared<int32>(0);
			const FDelegateHandle RequestHandle = Modal->OnVideoRequested().AddLambda([Requests]() { ++*Requests; });
			const bool bRequested = Touch(Video);
			const bool bLocked = !Video->GetIsEnabled() && ButtonsAre(Modal, false, false) && !Touch(Video) && *Requests == 1;
			Modal->OnVideoRequested().Remove(RequestHandle);
			Modal->SetVideoAvailability(INDEX_NONE);
			if (!bExhausted || !bRequested || !bLocked || !ButtonsAre(Modal, true, true) || !Video->GetIsEnabled())
			{
				Fail(TEXT("Video exhaustion, single-request lock or availability reset failed"));
				return false;
			}
			return true;
		}

		bool Next(EPhase NewPhase) { Phase = NewPhase; PhaseStarted = FPlatformTime::Seconds(); return false; }
		bool Fail(const TCHAR* Message) { Test->AddError(Message); return true; }
		bool ButtonsAre(UOperationAccelerationWidget* Modal, bool bOne, bool bAll) const
		{
			UWidget* One = Named(Modal, TEXT("OneButton"));
			UWidget* All = Named(Modal, TEXT("AllButton"));
			return One && All && One->GetIsEnabled() == bOne && All->GetIsEnabled() == bAll;
		}
		bool ReadyShot()
		{
			UGameViewportClient* ViewportClient = World->GetGameViewport();
			if (!ViewportClient || !ViewportClient->Viewport) return false;
			const FIntPoint Size = ViewportClient->Viewport->GetSizeXY();
			Width = Size.X;
			Height = Size.Y;
			return Height == 1440 && (Width == 2304 || Width == 3120) && !FScreenshotRequest::IsScreenshotRequested();
		}

		FAutomationTestBase* Test;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UOfficeMainWidget> Office;
		TWeakObjectPtr<UCGGameInstance> Game;
		TWeakObjectPtr<UProjectOperationManager> Operations;
		TWeakObjectPtr<UItemInventoryManager> Items;
		TWeakObjectPtr<UResourceItemManager> Resources;
		TWeakObjectPtr<USaveLoadManager> Saves;
		int32 BuildingID;
		FString ShotDir;
		FString CardShot;
		FString ModalShot;
		int32 Width = 0;
		int32 Height = 0;
		float ElapsedBefore = 0.0f;
		int32 TicketsBefore = 0;
		int64 MoneyBefore = 0;
		int64 MarketCapBefore = 0;
		double Started;
		double PhaseStarted;
		EPhase Phase = EPhase::CaptureCard;
	};
}

bool FCGROperationAccelerationWidgetFlowTest::RunTest(const FString& Parameters)
{
	if (!FPaths::ProjectSavedDir().Contains(TEXT("Saved_OperationAccelerationUI")))
	{
		AddError(TEXT("Run only in the isolated OperationAccelerationUI saved directory"));
		return false;
	}
	UWorld* PlayWorld = CGROperationAccelerationUI::FindOfficeWorld();
	if (!TestNotNull(TEXT("Existing OfficeMap game world"), PlayWorld) || !FSlateApplication::IsInitialized()) return false;
	UOfficeMainWidget* Office = CGROperationAccelerationUI::FindVisibleWidget<UOfficeMainWidget>(PlayWorld);
	if (!TestNotNull(TEXT("Existing visible OfficeMain"), Office)) return false;
	UCGGameInstance* Game = Cast<UCGGameInstance>(PlayWorld->GetGameInstance());
	if (!TestNotNull(TEXT("Game instance"), Game)) return false;
	const int32 BuildingID = Game->GetCurrentManagedBuildingIndex();
	UProjectOperationManager* Operations = Game->GetSubsystem<UProjectOperationManager>();
	UItemInventoryManager* Items = Game->GetSubsystem<UItemInventoryManager>();
	UResourceItemManager* Resources = Game->GetSubsystem<UResourceItemManager>();
	USaveLoadManager* Saves = Game->GetSubsystem<USaveLoadManager>();
	if (!TestTrue(TEXT("Real operation transaction subsystems"), Operations && Items && Resources && Saves)) return false;
	const FOperationData* Operation = Operations->GetOperationByBuildingID(BuildingID);
	if (!TestTrue(TEXT("Managed building has long-running operation"), Operation && Operation->State == EOperationState::Operating && Operation->RemainingTime > 180.0f)) return false;
	if (!TestTrue(TEXT("Isolated save is writable"), Saves->CanCommitEquipmentTransaction())) return false;
	IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir() / TEXT("OperationAccelerationUI")), true);
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CGROperationAccelerationUI::FFlowCommand>(
		this, PlayWorld, Office, Game, Operations, Items, Resources, Saves, BuildingID,
		FPaths::ProjectSavedDir() / TEXT("OperationAccelerationUI")));
	return true;
}

#endif
