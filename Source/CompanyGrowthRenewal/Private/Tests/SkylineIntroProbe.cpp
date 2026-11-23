// 스카이라인 최초 안내(PanelIntro SkylineUnlock · SkylineMenu · SkylineLobby) 격리 -game 점검용 콘솔 명령.
// 파이썬은 CommonButton 의 네이티브 클릭을 못 쏘고 UENUM 도 못 넘긴다 — 실제 버튼의 클릭 이벤트를 여기서 그대로 발사해 실제 경로를 태운다.
//
//   CGR.SkylineIntro.Probe click hq|menu|skyline   도시 [본사] · 도시 [메뉴] · 메뉴 시트 스카이라인 칸
//                                menuclose|hqclose|skyback   메뉴 바깥 탭 · 본사 창 닫기 · 대기실 [뒤로]
//                                closepopups                 접속 자동 창(출석·공지) 닫기
//   CGR.SkylineIntro.Probe advance                 떠 있는 패널 안내의 "다음" 탭
//   CGR.SkylineIntro.Probe dump <파일>              상태를 key<TAB>value 줄로 기록

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "CommonActivatableWidget.h"
#include "CommonButtonBase.h"
#include "CommonRichTextBlock.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Core/CGGameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/PanelIntroSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Misc/FileHelper.h"
#include "UI/Element/Buttons/MenuTileWidget.h"
#include "UI/Element/Common/AlertMarkWidget.h"
#include "UI/Element/Common/GuideTooltipWidget.h"
#include "UI/HUD/PanelIntroOverlayWidget.h"
#include "UI/Panel/BuildOpenWidget.h"
#include "UI/Panel/HQManagePanelWidget.h"
#include "UI/Panel/MenuPanelWidget.h"
#include "UI/Panel/SkylineScreenWidget.h"
#include "UObject/UObjectIterator.h"

namespace SkylineIntroProbe
{
	static const TCHAR* Tag = TEXT("[SkylineIntroProbe]");

	// BindWidget 멤버는 protected 라 이름으로 읽는다 — 이름이 바뀌면 null 로 드러난다
	template <typename T>
	T* GetMember(UObject* Owner, FName Name)
	{
		const FObjectPropertyBase* Property = Owner ? FindFProperty<FObjectPropertyBase>(Owner->GetClass(), Name) : nullptr;
		return Property ? Cast<T>(Property->GetObjectPropertyValue_InContainer(Owner)) : nullptr;
	}

	template <typename T>
	T* FindLive(UWorld* World, TFunctionRef<bool(T&)> Predicate)
	{
		for (TObjectIterator<T> It; It; ++It)
		{
			if (!It->IsTemplate() && It->GetWorld() == World && Predicate(**It))
			{
				return *It;
			}
		}
		return nullptr;
	}

	static UBuildOpenWidget* FindBuildOpen(UWorld* World)
	{
		// CommonUI 스택 안이라 UMG 부모가 없다 — 슬레이트 위젯이 만들어졌는지로 본다
		return FindLive<UBuildOpenWidget>(World, [](UBuildOpenWidget& W) { return W.GetCachedWidget().IsValid(); });
	}

	static UMenuPanelWidget* FindMenu(UWorld* World)
	{
		return FindLive<UMenuPanelWidget>(World, [](UMenuPanelWidget& W) { return W.IsActivated(); });
	}

	static UPanelIntroOverlayWidget* FindIntro(UWorld* World)
	{
		return FindLive<UPanelIntroOverlayWidget>(World, [](UPanelIntroOverlayWidget& W) { return W.IsInViewport(); });
	}

	static void Click(UWorld* World, const FString& Target)
	{
		bool bFired = false;
		if (Target == TEXT("hq"))
		{
			if (UCommonButtonBase* Button = GetMember<UCommonButtonBase>(FindBuildOpen(World), TEXT("HeadquartersBtn")))
			{
				Button->OnClicked().Broadcast();
				bFired = true;
			}
		}
		else if (Target == TEXT("menu"))
		{
			if (UButton* Button = GetMember<UButton>(FindBuildOpen(World), TEXT("MenuBtn")))
			{
				Button->OnClicked.Broadcast();
				bFired = true;
			}
		}
		else if (Target == TEXT("skyline"))
		{
			if (UMenuTileWidget* Tile = GetMember<UMenuTileWidget>(FindMenu(World), TEXT("SkylineTile")))
			{
				Tile->OnClicked().Broadcast();
				bFired = true;
			}
		}
		else if (Target == TEXT("menuclose"))
		{
			if (UButton* Button = GetMember<UButton>(FindMenu(World), TEXT("BackgroundBtn")))
			{
				Button->OnClicked.Broadcast();
				bFired = true;
			}
		}
		else if (Target == TEXT("hqclose"))
		{
			if (UHQManagePanelWidget* Panel = FindLive<UHQManagePanelWidget>(World, [](UHQManagePanelWidget& W) { return W.IsActivated(); }))
			{
				Panel->DeactivateWidget();
				bFired = true;
			}
		}
		else if (Target == TEXT("closepopups"))
		{
			// 접속 자동 창(출석 → 공지)이 메뉴·본사 버튼을 덮는다
			for (TObjectIterator<UCommonActivatableWidget> It; It; ++It)
			{
				const FString ClassName = It->GetClass()->GetName();
				if (!It->IsTemplate() && It->GetWorld() == World && It->IsActivated()
					&& (ClassName.Contains(TEXT("Attendance")) || ClassName.Contains(TEXT("News"))))
				{
					It->DeactivateWidget();
					bFired = true;
				}
			}
		}
		else if (Target == TEXT("skyback"))
		{
			USkylineScreenWidget* Screen = FindLive<USkylineScreenWidget>(World, [](USkylineScreenWidget& W) { return W.IsActivated(); });
			if (UCommonButtonBase* Button = GetMember<UCommonButtonBase>(Screen, TEXT("BackButton")))
			{
				Button->OnClicked().Broadcast();
				bFired = true;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("%s click %s -> %s"), Tag, *Target, bFired ? TEXT("fired") : TEXT("NOT FOUND"));
	}

	static void Advance(UWorld* World)
	{
		UButton* Button = GetMember<UButton>(FindIntro(World), TEXT("AdvanceButton"));
		if (Button)
		{
			Button->OnClicked.Broadcast();
		}
		UE_LOG(LogTemp, Display, TEXT("%s advance -> %s"), Tag, Button ? TEXT("fired") : TEXT("NO INTRO"));
	}

	static void Dump(UWorld* World, const FString& Path)
	{
		TArray<FString> Lines;
		auto Add = [&Lines](const TCHAR* Key, const FString& Value) { Lines.Add(FString::Printf(TEXT("%s\t%s"), Key, *Value)); };
		auto Bool = [](bool b) { return FString(b ? TEXT("1") : TEXT("0")); };

		UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
		const UMissionManagerSubsystem* Missions = GI ? GI->GetSubsystem<UMissionManagerSubsystem>() : nullptr;
		const UPanelIntroSubsystem* IntroMgr = GI ? GI->GetSubsystem<UPanelIntroSubsystem>() : nullptr;
		const UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;

		Add(TEXT("world"), World ? World->GetName() : FString());
		Add(TEXT("hq"), FString::FromInt(SaveMgr ? SaveMgr->GetHQLevel() : -1));
		Add(TEXT("required"), FString::FromInt(USideContentSubsystem::ReadSkylineRequiredHQLevel(Tables)));
		Add(TEXT("tutorial_done"), Bool(Missions && Missions->IsTutorialCompleted()));
		Add(TEXT("active_mission"), Bool(Missions && Missions->HasActiveMission()));
		Add(TEXT("intro_playing"), Bool(IntroMgr && IntroMgr->IsIntroPlaying()));
		for (const TCHAR* Key : {TEXT("ManufacturingUnlock"), TEXT("SkylineUnlock"), TEXT("SkylineMenu"), TEXT("SkylineLobby")})
		{
			Add(*FString::Printf(TEXT("seen.%s"), Key), Bool(IntroMgr && IntroMgr->HasSeen(Key)));
			Add(*FString::Printf(TEXT("should.%s"), Key), Bool(IntroMgr && IntroMgr->ShouldPlay(Key)));
		}

		UGuideTooltipWidget* Tooltip = GetMember<UGuideTooltipWidget>(FindIntro(World), TEXT("Tooltip"));
		const UCommonTextBlock* Eyebrow = GetMember<UCommonTextBlock>(Tooltip, TEXT("EyebrowText"));
		const UCommonRichTextBlock* Body = GetMember<UCommonRichTextBlock>(Tooltip, TEXT("BodyText"));
		Add(TEXT("intro_eyebrow"), Eyebrow ? Eyebrow->GetText().ToString() : FString());
		Add(TEXT("intro_body"), Body ? Body->GetText().ToString() : FString());
		// 말풍선이 화면 안에 들어가는지 — 오버레이(전체 화면) 기준 말풍선 상자, 가상 px
		const UPanelIntroOverlayWidget* Overlay = FindIntro(World);
		if (Tooltip && Overlay)
		{
			const FGeometry& OverlayGeo = Overlay->GetCachedGeometry();
			const FGeometry& TipGeo = Tooltip->GetCachedGeometry();
			const FVector2D TopLeft = OverlayGeo.AbsoluteToLocal(TipGeo.LocalToAbsolute(FVector2D::ZeroVector));
			const FVector2D BottomRight = OverlayGeo.AbsoluteToLocal(TipGeo.LocalToAbsolute(TipGeo.GetLocalSize()));
			Add(TEXT("intro_box"), FString::Printf(TEXT("%.1f,%.1f,%.1f,%.1f"), TopLeft.X, TopLeft.Y, BottomRight.X, BottomRight.Y));
			Add(TEXT("intro_screen"), FString::Printf(TEXT("%.1f,%.1f"), OverlayGeo.GetLocalSize().X, OverlayGeo.GetLocalSize().Y));
		}

		UMenuPanelWidget* Menu = FindMenu(World);
		const UMenuTileWidget* Tile = GetMember<UMenuTileWidget>(Menu, TEXT("SkylineTile"));
		Add(TEXT("menu_open"), Bool(Menu != nullptr));
		Add(TEXT("menu_skyline_locked"), Tile ? Bool(Tile->IsLocked()) : FString(TEXT("-")));
		Add(TEXT("menu_skyline_badge"), Tile ? Bool(Tile->IsBadgeVisible()) : FString(TEXT("-")));

		const UAlertMarkWidget* HubDot = GetMember<UAlertMarkWidget>(FindBuildOpen(World), TEXT("MenuAlertMark"));
		Add(TEXT("menu_button_dot"), HubDot ? Bool(HubDot->IsShown()) : FString(TEXT("-")));

		const bool bSaved = FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *Path,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Display, TEXT("%s dump %s -> %s"), Tag, *Path, bSaved ? TEXT("saved") : TEXT("FAILED"));
	}

	static void Run(const TArray<FString>& Args, UWorld* World)
	{
		const FString Op = Args.Num() > 0 ? Args[0] : FString();
		if (Op == TEXT("click") && Args.Num() == 2) { Click(World, Args[1]); return; }
		if (Op == TEXT("advance")) { Advance(World); return; }
		if (Op == TEXT("dump") && Args.Num() == 2) { Dump(World, Args[1]); return; }
		UE_LOG(LogTemp, Error, TEXT("%s Usage: CGR.SkylineIntro.Probe click hq|menu|skyline|menuclose|hqclose|skyback|closepopups | advance | dump <file>"), Tag);
	}

	static FAutoConsoleCommandWithWorldAndArgs ProbeCommand(TEXT("CGR.SkylineIntro.Probe"),
		TEXT("Skyline first-use coachmark probe: click hq|menu|skyline, advance, dump <file>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}

#endif
