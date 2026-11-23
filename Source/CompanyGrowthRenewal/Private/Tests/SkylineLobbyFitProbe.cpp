// 스카이라인 로비·등반 피팅 단언 — 격리 -game 캡처 하네스가 상태마다 콘솔로 부른다(QA 게이트 ②).
// 파이썬은 -game 에서 위젯 지오메트리를 못 읽는다(SlateBlueprintLibrary 부재) — 그래서 C++ 콘솔 명령으로 둔다.
#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Blueprint/UserWidget.h"
#include "Data/GameSaveData.h"
#include "Engine/Engine.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/EmployeeManager.h"
#include "Manager/EntityManager.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Entity/Skyline/SkylineTowerActor.h"
#include "GameMode/SkylineGameMode.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/SideDungeonLootTable.h"
#include "Table/SkylineTenantTable.h"
#include "Table/SkylineTowerTable.h"
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "Layout/Geometry.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Components/VerticalBox.h"
#include "Data/SideContentRules.h"
#include "UI/Element/Skyline/SkylineAceCardWidget.h"
#include "UI/Element/Skyline/SkylineTowerTabWidget.h"
#include "UI/Panel/SkylineScreenWidget.h"
#include "UObject/UObjectIterator.h"

namespace CGRSkylineFitProbe
{
	struct FRect2
	{
		FVector2D Min = FVector2D::ZeroVector;
		FVector2D Max = FVector2D::ZeroVector;
		bool bValid = false;
		bool Contains(const FRect2& Other, float Slack) const
		{
			return Other.Min.X >= Min.X - Slack && Other.Min.Y >= Min.Y - Slack && Other.Max.X <= Max.X + Slack && Other.Max.Y <= Max.Y + Slack;
		}
		bool Intersects(const FRect2& Other, float Slack) const
		{
			return Min.X < Other.Max.X - Slack && Other.Min.X < Max.X - Slack && Min.Y < Other.Max.Y - Slack && Other.Min.Y < Max.Y - Slack;
		}
	};

	// 화면 루트 기준 레이아웃 좌표(가상 px) — 해상도·DPI 와 무관하게 시안 치수와 바로 비교된다
	FRect2 RectIn(const FGeometry& RootGeo, const UWidget* Widget)
	{
		FRect2 Out;
		if (!Widget || !Widget->IsVisible()) return Out;
		const FGeometry& Geo = Widget->GetCachedGeometry();
		const FVector2D Size = Geo.GetLocalSize();
		if (Size.IsNearlyZero()) return Out;
		Out.Min = RootGeo.AbsoluteToLocal(Geo.LocalToAbsolute(FVector2D::ZeroVector));
		Out.Max = RootGeo.AbsoluteToLocal(Geo.LocalToAbsolute(Size));
		Out.bValid = true;
		return Out;
	}

	// 위젯 스위처의 꺼진 장면 아래는 캐시 지오메트리가 지난 값이라 검사에서 뺀다. 안쪽 유저 위젯 경계도 넘어 올라간다.
	bool IsShown(const UWidget* Widget)
	{
		const UWidget* Node = Widget;
		while (Node)
		{
			if (!Node->IsVisible()) return false;
			const UWidget* Parent = Node->GetParent();
			if (const UWidgetSwitcher* Switcher = Cast<UWidgetSwitcher>(Parent))
			{
				if (Switcher->GetActiveWidget() != Node) return false;
			}
			if (!Parent)
			{
				const UWidgetTree* OwnerTree = Cast<UWidgetTree>(Node->GetOuter());
				Parent = OwnerTree ? Cast<UUserWidget>(OwnerTree->GetOuter()) : nullptr;
			}
			Node = Parent;
		}
		return true;
	}

	TSharedRef<FJsonObject> RectJson(const FRect2& R)
	{
		TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetNumberField(TEXT("x"), R.Min.X);
		J->SetNumberField(TEXT("y"), R.Min.Y);
		J->SetNumberField(TEXT("w"), R.Max.X - R.Min.X);
		J->SetNumberField(TEXT("h"), R.Max.Y - R.Min.Y);
		return J;
	}

	void CollectTrees(UUserWidget* Root, TArray<UUserWidget*>& Out)
	{
		if (!Root || Out.Contains(Root)) return;
		Out.Add(Root);
		if (!Root->WidgetTree) return;
		Root->WidgetTree->ForEachWidget([&Out](UWidget* Widget)
		{
			if (UUserWidget* Child = Cast<UUserWidget>(Widget)) CollectTrees(Child, Out);
		});
	}

	void Run(const TArray<FString>& Args)
	{
		const FString OutFile = Args.Num() > 0 ? Args[0].TrimQuotes() : FPaths::ProjectSavedDir() / TEXT("SkylineUI/fit.json");
		const FString Label = Args.Num() > 1 ? Args[1] : TEXT("state");

		USkylineScreenWidget* Screen = nullptr;
		for (TObjectIterator<USkylineScreenWidget> It; It; ++It)
		{
			if (It->GetCachedWidget().IsValid() && It->GetWorld() && !It->HasAnyFlags(RF_ClassDefaultObject)) { Screen = *It; break; }
		}
		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetStringField(TEXT("label"), Label);
		if (!Screen)
		{
			Report->SetStringField(TEXT("error"), TEXT("no constructed SkylineScreenWidget"));
		}
		else
		{
			const FGeometry& RootGeo = Screen->GetCachedGeometry();
			const FVector2D Canvas = RootGeo.GetLocalSize();
			Report->SetNumberField(TEXT("canvas_w"), Canvas.X);
			Report->SetNumberField(TEXT("canvas_h"), Canvas.Y);
			const FRect2 ScreenRect{ FVector2D::ZeroVector, Canvas, true };

			TArray<TSharedPtr<FJsonValue>> Fails;
			auto Fail = [&Fails](const FString& Kind, const FString& Name, const FString& Detail)
			{
				TSharedRef<FJsonObject> F = MakeShared<FJsonObject>();
				F->SetStringField(TEXT("kind"), Kind);
				F->SetStringField(TEXT("name"), Name);
				F->SetStringField(TEXT("detail"), Detail);
				Fails.Add(MakeShared<FJsonValueObject>(F));
			};

			// ① 글자: 할당 ≥ 희망(넘침 없음) · 화면 안 · 축소(DownOnly) 배율과 실효 pt 기록
			TArray<UUserWidget*> Trees;
			CollectTrees(Screen, Trees);
			TArray<TSharedPtr<FJsonValue>> Texts;
			int32 Checked = 0;
			for (UUserWidget* Tree : Trees)
			{
				if (!Tree->WidgetTree || !IsShown(Tree)) continue;
				Tree->WidgetTree->ForEachWidget([&](UWidget* Widget)
				{
					UTextBlock* Text = Cast<UTextBlock>(Widget);
					if (!Text || !IsShown(Text) || Text->GetText().IsEmpty()) return;
					const FRect2 R = RectIn(RootGeo, Text);
					if (!R.bValid) return;
					++Checked;
					const FVector2D Alloc = Text->GetCachedGeometry().GetLocalSize();
					const FVector2D Desired = Text->GetDesiredSize();
					const float Scale = (R.Max.X - R.Min.X) / FMath::Max(Alloc.X, 1.0);
					const float EffectivePt = Text->GetFont().Size * Scale;
					const FString Name = Tree->GetClass()->GetName() + TEXT(".") + Text->GetName();
					TSharedRef<FJsonObject> J = RectJson(R);
					J->SetStringField(TEXT("name"), Name);
					J->SetStringField(TEXT("text"), Text->GetText().ToString().Left(40));
					J->SetNumberField(TEXT("desired_w"), Desired.X);
					J->SetNumberField(TEXT("alloc_w"), Alloc.X);
					J->SetNumberField(TEXT("scale"), Scale);
					J->SetNumberField(TEXT("pt"), EffectivePt);
					Texts.Add(MakeShared<FJsonValueObject>(J));
					if (Desired.X > Alloc.X + 1.5 || Desired.Y > Alloc.Y + 1.5)
					{
						Fail(TEXT("text_overflow"), Name, FString::Printf(TEXT("desired %.1fx%.1f > alloc %.1fx%.1f"), Desired.X, Desired.Y, Alloc.X, Alloc.Y));
					}
					if (!ScreenRect.Contains(R, 1.0f)) Fail(TEXT("text_offscreen"), Name, TEXT("outside canvas"));
					if (EffectivePt < 21.0f - 0.25f) Fail(TEXT("text_below_21pt"), Name, FString::Printf(TEXT("%.1fpt (scale %.2f)"), EffectivePt, Scale));
				});
			}
			Report->SetNumberField(TEXT("texts_checked"), Checked);
			Report->SetArrayField(TEXT("texts"), Texts);

			// ② 블록끼리 겹침 없음(지금 보이는 장면의 골격)
			auto Find = [Screen](const TCHAR* Name) -> UWidget* { return Screen->WidgetTree ? Screen->WidgetTree->FindWidget(FName(Name)) : nullptr; };
			const UWidgetSwitcher* Scenes = Cast<UWidgetSwitcher>(Find(TEXT("SceneSwitcher")));
			const int32 Scene = Scenes ? Scenes->GetActiveWidgetIndex() : 0;
			Report->SetNumberField(TEXT("scene"), Scene);
			const TArray<const TCHAR*> Blocks = Scene == 2
				? TArray<const TCHAR*>{ TEXT("ResultTitleRow"), TEXT("ResultBandSwitcher"), TEXT("ResultFloorBlock"), TEXT("ResultStopSwitcher"),
					TEXT("ResultRewardBlock"), TEXT("ResultButtons") }
				: Scene == 1
				? TArray<const TCHAR*>{ TEXT("ClimbCounter"), TEXT("TenantCard"), TEXT("LogCard"), TEXT("ClashBox"), TEXT("AceStripBox"), TEXT("ClimbButtons") }
				: TArray<const TCHAR*>{ TEXT("BackBox"), TEXT("TitleRow"), TEXT("EntryChipBox"), TEXT("RailBox"), TEXT("SideBox"),
					TEXT("CounterBlock"), TEXT("GateCard"), TEXT("LadderArea"), TEXT("CtaRow") };
			TMap<FString, FRect2> Rects;
			TSharedRef<FJsonObject> BlockJson = MakeShared<FJsonObject>();
			for (const TCHAR* Name : Blocks)
			{
				const UWidget* BlockWidget = Find(Name);
				if (!IsShown(BlockWidget)) continue;
				const FRect2 R = RectIn(RootGeo, BlockWidget);
				if (!R.bValid) continue;
				Rects.Add(Name, R);
				BlockJson->SetObjectField(Name, RectJson(R));
				if (!ScreenRect.Contains(R, 1.0f)) Fail(TEXT("block_offscreen"), Name, TEXT("outside canvas"));
			}
			// 결과 판은 블록을 모두 품는다 — 겹침 대신 화면 안·블록이 판 안에 드는지 본다
			if (Scene == 2)
			{
				const FRect2 Card = RectIn(RootGeo, Find(TEXT("ResultCard")));
				if (Card.bValid)
				{
					BlockJson->SetObjectField(TEXT("ResultCard"), RectJson(Card));
					if (!ScreenRect.Contains(Card, 1.0f)) Fail(TEXT("block_offscreen"), TEXT("ResultCard"), TEXT("outside canvas"));
					for (const TPair<FString, FRect2>& Pair : Rects)
					{
						if (!Card.Contains(Pair.Value, 1.0f)) Fail(TEXT("block_outside_card"), Pair.Key, TEXT("outside ResultCard"));
					}
				}
			}
			Report->SetObjectField(TEXT("blocks"), BlockJson);
			TArray<FString> Keys;
			Rects.GetKeys(Keys);
			for (int32 A = 0; A < Keys.Num(); ++A)
			{
				for (int32 B = A + 1; B < Keys.Num(); ++B)
				{
					if (Rects[Keys[A]].Intersects(Rects[Keys[B]], 1.0f)) Fail(TEXT("block_overlap"), Keys[A] + TEXT(" x ") + Keys[B], TEXT(""));
				}
			}

			// 들린 에이스 카드(조건 대상)는 슬롯 밖으로 그려진다 — 위 블록(파워 막대)과 안 겹치는지 따로 본다
			if (const FRect2* Clash = Rects.Find(TEXT("ClashBox")))
			{
				TArray<UUserWidget*> Cards;
				for (UUserWidget* Tree : Trees)
				{
					if (Tree != Screen && Tree->GetClass()->GetName().Contains(TEXT("SkylineAceCard")) && IsShown(Tree)) Cards.Add(Tree);
				}
				for (UUserWidget* Card : Cards)
				{
					const FRect2 Lifted = RectIn(RootGeo, Card->WidgetTree ? Card->WidgetTree->FindWidget(TEXT("CardLift")) : nullptr);
					if (Lifted.bValid && Lifted.Intersects(*Clash, 1.0f)) Fail(TEXT("block_overlap"), Card->GetName() + TEXT(" x ClashBox"), TEXT("lifted card"));
				}
			}

			// ③ 누르는 것: 시각 판 기준 터치 하한 141(공용 Header X 예외 없음 — 이 화면엔 헤더 X 가 없다)
			const TCHAR* Buttons[] = { TEXT("BackButton"), TEXT("RewardsButton"), TEXT("ChallengeButton"), TEXT("ResultConfirmButton") };
			for (const TCHAR* Name : Buttons)
			{
				if (!IsShown(Find(Name))) continue;
				const FRect2 R = RectIn(RootGeo, Find(Name));
				if (R.bValid && ((R.Max.X - R.Min.X) < 141.0f || (R.Max.Y - R.Min.Y) < 141.0f))
				{
					Fail(TEXT("touch_small"), Name, FString::Printf(TEXT("%.0fx%.0f"), R.Max.X - R.Min.X, R.Max.Y - R.Min.Y));
				}
			}
			Report->SetArrayField(TEXT("fails"), Fails);
			Report->SetBoolField(TEXT("pass"), Fails.Num() == 0 && Checked > 0);
		}

		FString Json;
		FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
		FFileHelper::SaveStringToFile(Json, *OutFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Display, TEXT("[SkylineFitProbe] %s -> %s"), *Label, *OutFile);
	}

	static FAutoConsoleCommand Command(TEXT("CGR.Skyline.FitProbe"),
		TEXT("CGR.Skyline.FitProbe <out.json> [label] — 스카이라인 로비·등반·결과 글자 넘침·화면 밖·블록 겹침·터치 하한 단언"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Run));
}

// 등반 장면 검수 — 하네스는 OS 입력 없이 이 명령으로만 장면을 세운다. 화면 위젯의 비공개 재생 함수를 쓰는 유일한 출입구.
struct FSkylineClimbPreviewAccess
{
	static USkylineScreenWidget* FindScreen()
	{
		for (TObjectIterator<USkylineScreenWidget> It; It; ++It)
		{
			if (It->GetCachedWidget().IsValid() && It->GetWorld() && !It->HasAnyFlags(RF_ClassDefaultObject)) return *It;
		}
		return nullptr;
	}

	/**
	 * 합성 결과 — 실제 탑·에이스·요구치 곡선·입주사 DT 를 그대로 쓰고 통과 여부만 정한다(세이브는 건드리지 않는다).
	 * stress = 가장 긴 입주사 이름 · 5자리 요구치/파워 · 빈 슬롯까지 카드로 채워 카드 줄 최대 폭(산업 탑 6장, 콜라보 타워 4장)·5자리 에이스 파워.
	 * bHonest = 유효 파워·통과를 실제 규칙으로(팀 + SkylineConditionBonus, 유효 ≥ 요구) — 「보이는 숫자가 맞는다」 검수용. 아니면 요구치 x1.18/0.82 연출값.
	 */
	static FSkylineRunResult MakeResult(const USideContentSubsystem& Side, const UTableManagerSubsystem& Tables, FName Tower,
		int32 FromFloor, int32 Count, int32 FailAt, bool bStress, bool bHonest = false)
	{
		FSkylineRunResult Result;
		Result.TowerKey = Tower;
		Result.FromFloor = FromFloor;
		Result.Aces = Side.GetSkylineAces(Tower);
		TArray<int32> Filled;
		for (int32 Index = 0; Index < Result.Aces.Num(); ++Index)
		{
			if (!Result.Aces[Index].IsEmpty()) Filled.Add(Index);
		}
		if (bStress && Filled.Num() > 0)
		{
			const int32 Source = Result.Aces[Filled[0]].EmployeeID;
			for (int32 Index = 0; Index < Result.Aces.Num(); ++Index)
			{
				if (Result.Aces[Index].IsEmpty()) Result.Aces[Index].EmployeeID = Source;
				Result.Aces[Index].Power = 19234.f - 777.f * Index;
			}
			Filled.Reset();
			for (int32 Index = 0; Index < Result.Aces.Num(); ++Index) Filled.Add(Index);
		}
		for (const FSkylineAce& Ace : Result.Aces) Result.TeamPower += Ace.Power;

		const FSkylineTowerRow* TowerRow = Tables.GetSkylineTower(Tower);
		const TArray<FName> Tenants = Tables.GetSkylineTenantKeys(TowerRow ? TowerRow->Industry : ECompanyType::None);
		FName Longest;
		int32 LongestLen = -1;
		for (const FName& Key : Tenants)
		{
			const FSkylineTenantRow* Row = Tables.GetSkylineTenant(Key);
			const int32 Len = Row ? Row->DisplayName.ToString().Len() + Row->Subtitle.ToString().Len() : -1;
			if (Len > LongestLen) { LongestLen = Len; Longest = Key; }
		}

		for (int32 Index = 0; Index < Count; ++Index)
		{
			FSkylineFloorBeat& Beat = Result.Floors.AddDefaulted_GetRef();
			Beat.Floor = FromFloor + 1 + Index;
			Beat.bBoss = Side.IsSkylineBossFloor(Tower, Beat.Floor);
			Beat.TenantRow = Beat.bBoss ? NAME_None : (bStress ? Longest : (Tenants.Num() > 0 ? Tenants[(Beat.Floor * 3 + 1) % Tenants.Num()] : NAME_None));
			Beat.ConditionAceIndex = (!Beat.bBoss && Filled.Num() > 0) ? Filled[(Index + 1) % Filled.Num()] : INDEX_NONE;
			Beat.Requirement = bStress ? 12345.f + 1111.f * Index : Side.GetSkylineRequirement(Tower, Beat.Floor);
			if (bHonest)
			{
				Beat.EffectivePower = Result.TeamPower + (Result.Aces.IsValidIndex(Beat.ConditionAceIndex)
					? FSideContentRules::SkylineConditionBonus(Result.Aces[Beat.ConditionAceIndex].Power, TowerRow ? TowerRow->ConditionMul : 1.5f) : 0.f);
				Beat.bPassed = Beat.Requirement > 0.f && Beat.EffectivePower >= Beat.Requirement;
			}
			else
			{
				Beat.bPassed = Index != FailAt;
				Beat.EffectivePower = Beat.Requirement * (Beat.bPassed ? 1.18f : 0.82f);
			}
			if (Beat.bPassed) { Result.ClearedFloors.Add(Beat.Floor); Result.ReachedFloor = Beat.Floor; }
			if (Beat.bPassed && Beat.bBoss) Result.ClearedBossFloors.Add(Beat.Floor);
			if (!Beat.bPassed) break;
		}
		if (Result.ClearedFloors.Num() == 0) Result.ReachedFloor = FromFloor;
		return Result;
	}

	// CGR.Skyline.ClimbPreview <normal|condition|boss|fail|stress|honest> — 지금 로비에 고른 탑 기준
	static void Preview(const TArray<FString>& Args)
	{
		USkylineScreenWidget* Screen = FindScreen();
		UGameInstance* GI = Screen ? Screen->GetGameInstance() : nullptr;
		USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
		UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (!Screen || !Side || !Tables)
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineClimbPreview] 화면·서브시스템 없음"));
			return;
		}
		const FString Scenario = Args.Num() > 0 ? Args[0] : TEXT("normal");
		const FName Tower = Screen->SelectedTower;
		const int32 Best = Side->GetSkylineBestFloor(Tower);

		// 보스 장면은 다음 보스 층이 세 번째 층이 되게 시작 층을 당긴다
		int32 From = Best;
		int32 Beat = 3;
		int32 FailAt = INDEX_NONE;
		bool bResolve = false;
		bool bStress = false;
		if (Scenario == TEXT("normal")) { Beat = 4; bResolve = true; }
		else if (Scenario == TEXT("condition")) { Beat = 5; }
		else if (Scenario == TEXT("boss"))
		{
			int32 Boss = Best + 1;
			while (Boss <= Side->GetSkylineMaxFloor() && !Side->IsSkylineBossFloor(Tower, Boss)) ++Boss;
			From = FMath::Max(0, Boss - 3);
			Beat = Boss - From - 1;
		}
		else if (Scenario == TEXT("fail")) { Beat = 4; FailAt = 4; bResolve = true; }
		else if (Scenario == TEXT("stress")) { Beat = 4; bStress = true; }
		const bool bHonest = Scenario == TEXT("honest");
		FSkylineRunResult Result = MakeResult(*Side, *Tables, Tower, From, bHonest ? 6 : Beat + 3, FailAt, bStress, bHonest);
		// 실제 규칙 장면 = 둘째 층(조건 칸이 첫 칸과 다르게 걸린다), 그 전에 멈췄으면 멈춘 층
		if (bHonest) Beat = FMath::Clamp(1, 0, FMath::Max(Result.Floors.Num() - 1, 0));
		Screen->PreviewBeatForCapture(Result, Beat, bResolve);
		UE_LOG(LogTemp, Display, TEXT("[SkylineClimbPreview] %s tower=%s from=%d beat=%d floors=%d"), *Scenario, *Tower.ToString(), From, Beat, Result.Floors.Num());
	}

	/** 합성 결과의 첫 돌파 보상 — 탑 DT 의 드랍표에서 층마다 덮는 행을 그대로 쓴다(보스·마일스톤 포함). 지급은 하지 않는다. */
	static void AddPreviewRewards(const UTableManagerSubsystem& Tables, const FSkylineTowerRow& TowerRow, FSkylineRunResult& Result)
	{
		auto AddRows = [&Tables, &Result](FName LootKey, int32 Floor, bool bExactStart, int32 Pick)
		{
			if (LootKey.IsNone()) return;
			TArray<const FSideDungeonLootRow*> Covering;
			for (const FSideDungeonLootRow& Row : Tables.GetSideDungeonLootRows(LootKey))
			{
				if (bExactStart ? Row.MinStage == Floor : (Floor >= Row.MinStage && Floor <= Row.MaxStage)) Covering.Add(&Row);
			}
			for (int32 Index = 0; Index < Covering.Num(); ++Index)
			{
				if (Pick >= 0 && Index != Pick % Covering.Num()) continue;
				FMissionReward& Reward = Result.Rewards.AddDefaulted_GetRef();
				Reward.ItemType = Covering[Index]->ItemType;
				Reward.ItemAmount = Covering[Index]->ItemType != EItemType::None ? Covering[Index]->ItemAmountMin : 0;
				Reward.ResourceType = Covering[Index]->ResourceType;
				Reward.Amount = Covering[Index]->ResourceAmountMin;
			}
		};
		for (const int32 Floor : Result.ClearedFloors)
		{
			AddRows(TowerRow.LootKey, Floor, false, Floor);
			if (Result.ClearedBossFloors.Contains(Floor)) AddRows(TowerRow.BossLootKey, Floor, false, 0);
			AddRows(TowerRow.MilestoneLootKey, Floor, true, -1);
		}
	}

	// CGR.Skyline.ResultPreview <record|gray|zero|summit|many> — 결과 카드를 합성 결과로 세운다(세이브 무변경)
	static void ResultPreview(const TArray<FString>& Args)
	{
		USkylineScreenWidget* Screen = FindScreen();
		UGameInstance* GI = Screen ? Screen->GetGameInstance() : nullptr;
		USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
		UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		const FSkylineTowerRow* TowerRow = Tables ? Tables->GetSkylineTower(Screen->SelectedTower) : nullptr;
		if (!Screen || !Side || !Tables || !TowerRow)
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineResultPreview] 화면·서브시스템·탑 없음"));
			return;
		}
		const FString Scenario = Args.Num() > 0 ? Args[0] : TEXT("record");
		const FName Tower = Screen->SelectedTower;
		const int32 MaxFloor = Side->GetSkylineMaxFloor();
		const int32 Best = FMath::Min(Side->GetSkylineBestFloor(Tower), FMath::Max(MaxFloor - 13, 0));

		// record·gray = 12층 돌파 후 다음 층에서 멈춤 · zero = 첫 층에서 멈춤 · summit = 마지막 6층 돌파 · many = 0층부터 89층(보상 종류 최대)
		int32 From = Best;
		int32 Count = 13;
		int32 FailAt = 12;
		if (Scenario == TEXT("zero")) { Count = 1; FailAt = 0; }
		else if (Scenario == TEXT("summit")) { From = FMath::Max(MaxFloor - 6, 0); Count = MaxFloor - From; FailAt = INDEX_NONE; }
		else if (Scenario == TEXT("many")) { From = 0; Count = FMath::Min(90, MaxFloor); FailAt = Count - 1; }
		FSkylineRunResult Result = MakeResult(*Side, *Tables, Tower, From, Count, FailAt, false);
		Result.StopFloor = Result.ReachedFloor < MaxFloor ? Result.ReachedFloor + 1 : 0;
		Result.StopRequirement = Result.StopFloor > 0 ? Side->GetSkylineRequirement(Tower, Result.StopFloor) : 0.f;
		AddPreviewRewards(*Tables, *TowerRow, Result);
		const int32 BestBefore = Scenario == TEXT("gray") ? Result.ReachedFloor + 5 : From;
		Screen->PreviewResultForCapture(Result, BestBefore);
		UE_LOG(LogTemp, Display, TEXT("[SkylineResultPreview] %s tower=%s from=%d reached=%d rewards=%d"), *Scenario, *Tower.ToString(),
			Result.FromFloor, Result.ReachedFloor, Result.Rewards.Num());
	}

	// CGR.Skyline.ClimbRun — [도전하기]와 같은 경로(실제 Climb · 저장)로 재생을 시작한다. 격리 세이브 사본에서만 쓴다.
	static void Run(const TArray<FString>& Args)
	{
		if (USkylineScreenWidget* Screen = FindScreen()) Screen->HandleChallenge();
	}

	// CGR.Skyline.ClimbFinish — 앱 백그라운드·화면 비활성과 같은 내부 마무리(SkipPlayback). 플레이어 조작이 아니다 — 하네스가 멈춘 미리보기를 끝낼 때만.
	static void Finish(const TArray<FString>& Args)
	{
		if (USkylineScreenWidget* Screen = FindScreen()) Screen->SkipPlayback();
	}

	// CGR.Skyline.ClimbBack — 시스템 뒤로(ESC·안드로이드)와 같은 처리기.
	static void Back(const TArray<FString>& Args)
	{
		if (USkylineScreenWidget* Screen = FindScreen()) Screen->HandleBack();
	}

	// CGR.Skyline.JuiceBurst [resolve|present] — 멈춘 미리보기 층에 실제 재생과 같은 처리기를 한 번 돌린다(연출 연속 캡처용)
	static void JuiceBurst(const TArray<FString>& Args)
	{
		USkylineScreenWidget* Screen = FindScreen();
		if (!Screen) return;
		const int32 Index = Screen->Playback.GetCurrentIndex();
		const bool bPresent = Args.Num() > 0 && Args[0] == TEXT("present");
		if (bPresent) Screen->PresentBeat(Index, false);
		else Screen->ResolveBeat(Index, false);
		UE_LOG(LogTemp, Display, TEXT("[SkylineJuiceBurst] %s index=%d floor=%d boss=%d"), bPresent ? TEXT("present") : TEXT("resolve"), Index,
			Screen->RunResult.Floors.IsValidIndex(Index) ? Screen->RunResult.Floors[Index].Floor : -1,
			Screen->RunResult.Floors.IsValidIndex(Index) && Screen->RunResult.Floors[Index].bBoss ? 1 : 0);
	}

	// 화면에 실제로 찍힌 숫자 글자를 그대로 읽는다(쉼표 제거) — 「칸 합 = 팀 파워」를 값이 아니라 보이는 글자로 단언한다
	static int64 ShownNumber(const UWidget* Widget)
	{
		const UTextBlock* Text = Cast<UTextBlock>(Widget);
		return Text ? FCString::Atoi64(*Text->GetText().ToString().Replace(TEXT(","), TEXT(""))) : -1;
	}

	static FString ShownText(const UWidget* Widget)
	{
		const UTextBlock* Text = Cast<UTextBlock>(Widget);
		return Text ? Text->GetText().ToString() : FString();
	}

	static bool IsShownWidget(const UWidget* Widget)
	{
		return Widget && Widget->GetVisibility() != ESlateVisibility::Collapsed && Widget->GetVisibility() != ESlateVisibility::Hidden;
	}

	static void AddShownNumbers(USkylineScreenWidget& Screen, FJsonObject& J)
	{
		int64 RowSum = 0;
		int32 Rows = 0;
		if (Screen.AceListBox)
		{
			for (int32 Index = 0; Index < Screen.AceListBox->GetChildrenCount(); ++Index)
			{
				const UUserWidget* Row = Cast<UUserWidget>(Screen.AceListBox->GetChildAt(Index));
				if (!Row || !IsShownWidget(Row->GetWidgetFromName(TEXT("PowerBox")))) continue;
				RowSum += ShownNumber(Row->GetWidgetFromName(TEXT("PowerText")));
				++Rows;
			}
		}
		J.SetNumberField(TEXT("shown_lobby_rows"), Rows);
		J.SetNumberField(TEXT("shown_lobby_row_sum"), static_cast<double>(RowSum));
		J.SetNumberField(TEXT("shown_lobby_team"), static_cast<double>(ShownNumber(Screen.TeamPowerText.Get())));
		J.SetStringField(TEXT("shown_verdict_title"), ShownText(Screen.VerdictTitleText.Get()));

		// 등반 카드는 원래 값을 보이고 조건 카드에 「×1.5」 칩을 단다 — 칩이 있는 카드만 배율을 곱해(정수 반올림) 더한다
		const UGameInstance* GI = Screen.GetGameInstance();
		const UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		const FSkylineTowerRow* Tower = TableMgr ? TableMgr->GetSkylineTower(Screen.RunResult.TowerKey) : nullptr;
		const float Mul = Tower ? Tower->ConditionMul : 1.5f;
		int64 CardSum = 0;
		int32 HotCards = 0;
		for (const TObjectPtr<USkylineAceCardWidget>& Card : Screen.AceCards)
		{
			if (!Card) continue;
			const int64 Shown = ShownNumber(Card->GetWidgetFromName(TEXT("PowerText")));
			const bool bHot = IsShownWidget(Card->GetWidgetFromName(TEXT("MulChip")));
			HotCards += bHot ? 1 : 0;
			CardSum += bHot ? FMath::RoundToInt64(static_cast<double>(Shown) * Mul) : Shown;
		}
		J.SetNumberField(TEXT("shown_climb_cards"), Screen.AceCards.Num());
		J.SetNumberField(TEXT("shown_climb_hot_cards"), HotCards);
		J.SetNumberField(TEXT("shown_climb_card_sum"), static_cast<double>(CardSum));
		J.SetNumberField(TEXT("shown_climb_power"), static_cast<double>(ShownNumber(Screen.ClashPowerText.Get())));
		J.SetNumberField(TEXT("shown_climb_requirement"), static_cast<double>(ShownNumber(Screen.ClashRequirementText.Get())));
		// 줄임 표기(만/억)는 숫자로 못 읽는다 — 글자 그대로도 남긴다
		J.SetStringField(TEXT("shown_lobby_team_text"), ShownText(Screen.TeamPowerText.Get()));
		J.SetStringField(TEXT("shown_verdict_sub"), ShownText(Screen.VerdictSubText.Get()));
		J.SetStringField(TEXT("shown_climb_power_text"), ShownText(Screen.ClashPowerText.Get()));
		J.SetStringField(TEXT("shown_climb_requirement_text"), ShownText(Screen.ClashRequirementText.Get()));
		J.SetStringField(TEXT("shown_result_stop_req"), ShownText(Screen.ResultStopReqText.Get()));
		J.SetStringField(TEXT("shown_result_power_label"), ShownText(Screen.ResultPowerLabelText.Get()));
		J.SetStringField(TEXT("shown_result_short"), ShownText(Screen.ResultShortText.Get()));

		TArray<TSharedPtr<FJsonValue>> Tabs;
		for (const TObjectPtr<USkylineTowerTabWidget>& Tab : Screen.TowerTabs)
		{
			if (!Tab) continue;
			TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
			T->SetStringField(TEXT("tower"), Tab->GetTowerKey().ToString());
			T->SetBoolField(TEXT("locked"), Tab->IsTowerLocked());
			const UWidget* Tagline = Tab->GetWidgetFromName(TEXT("TaglineText"));
			T->SetStringField(TEXT("tagline"), IsShownWidget(Tagline) ? ShownText(Tagline) : FString());
			// 잠금과 무관하게 탭 글리프가 그려져야 한다(잠긴 산업 탭이 아이콘을 잃던 회귀)
			const UImage* Glyph = Cast<UImage>(Tab->GetWidgetFromName(TEXT("GlyphImage")));
			T->SetBoolField(TEXT("glyph"), Glyph && IsShownWidget(Glyph) && Glyph->GetBrush().GetResourceObject() != nullptr);
			Tabs.Add(MakeShared<FJsonValueObject>(T));
		}
		J.SetArrayField(TEXT("tabs"), Tabs);
	}

	// CGR.Skyline.ClimbState <out.json> — 장면·재생·결과·빌딩 불 상태(하네스 판정용)
	static void State(const TArray<FString>& Args)
	{
		const FString OutFile = Args.Num() > 0 ? Args[0].TrimQuotes() : FPaths::ProjectSavedDir() / TEXT("SkylineUI/climb_state.json");
		USkylineScreenWidget* Screen = FindScreen();
		TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		if (Screen)
		{
			UGameInstance* GI = Screen->GetGameInstance();
			const USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
			const ASkylineGameMode* GameMode = Screen->GetSkylineGameMode();
			const ASkylineTowerActor* TowerActor = GameMode ? GameMode->GetTower() : nullptr;
			J->SetNumberField(TEXT("scene"), static_cast<int32>(Screen->GetActiveScene()));
			J->SetBoolField(TEXT("playing"), Screen->bPlaybackActive);
			J->SetNumberField(TEXT("index"), Screen->Playback.GetCurrentIndex());
			J->SetStringField(TEXT("tower"), Screen->SelectedTower.ToString());
			J->SetNumberField(TEXT("from"), Screen->RunResult.FromFloor);
			J->SetNumberField(TEXT("reached"), Screen->RunResult.ReachedFloor);
			J->SetNumberField(TEXT("floors"), Screen->RunResult.Floors.Num());
			J->SetNumberField(TEXT("rewards"), Screen->RunResult.Rewards.Num());
			J->SetNumberField(TEXT("lit"), TowerActor ? TowerActor->GetLitFloors() : -1);
			J->SetNumberField(TEXT("best"), Side ? Side->GetSkylineBestFloor(Screen->SelectedTower) : -1);
			J->SetNumberField(TEXT("entries"), Side ? Side->GetSkylineEntries() : -1);
			J->SetBoolField(TEXT("lobby_dirty"), Screen->bLobbyDirty);
			J->SetNumberField(TEXT("reward_tiles"), Screen->RewardTiles.Num());
			J->SetStringField(TEXT("last_tower"), Side ? Side->GetLastSkylineTower().ToString() : FString());
			if (TowerActor)
			{
				const FSkylineTowerFxStats& Fx = TowerActor->GetFxStats();
				J->SetNumberField(TEXT("fx_bursts"), Fx.Bursts);
				J->SetNumberField(TEXT("fx_sparks"), Fx.SparksSpawned);
				J->SetNumberField(TEXT("fx_sparks_dropped"), Fx.SparksDropped);
				J->SetNumberField(TEXT("fx_sparks_peak"), Fx.PeakSparks);
				J->SetNumberField(TEXT("fx_sparks_alive"), Fx.AliveSparks);
				J->SetNumberField(TEXT("fx_rings"), Fx.RingsSpawned);
				J->SetNumberField(TEXT("fx_rings_peak"), Fx.PeakRings);
				J->SetNumberField(TEXT("fx_rings_alive"), Fx.AliveRings);
			}
			J->SetNumberField(TEXT("streak"), Screen->ClearStreak);
			J->SetNumberField(TEXT("ui_sparks"), Screen->ScreenSparksSpawned);
			J->SetNumberField(TEXT("ui_sparks_peak"), Screen->ScreenSparksPeak);
			J->SetNumberField(TEXT("ui_sparks_alive"), Screen->ScreenSparks.Num());
			J->SetNumberField(TEXT("sounds"), Screen->ClimbSoundsPlayed);
			AddShownNumbers(*Screen, *J);
		}
		FString Json;
		FJsonSerializer::Serialize(J, TJsonWriterFactory<>::Create(&Json));
		FFileHelper::SaveStringToFile(Json, *OutFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
};

// 콜라보 타워 열림 상태 검수 — 세이브의 빌딩 업종을 메모리에서 바꾼다. 다음 저장이 바뀐 업종을 디스크에 쓰지 않도록
// 처음 부르는 순간 그 세션의 저장을 끈다(SuppressSaving, 게임 재시작까지) — 격리 세이브 사본 실행 전용
struct FSkylineCollabFixture
{
	// 경고는 세션(SaveLoadManager)마다 한 번 — 끄기 자체는 매번 한다(PIE 를 다시 띄우면 새 매니저라 다시 켜져 있다)
	static inline TWeakObjectPtr<USaveLoadManager> WarnedSaveMgr;

	// CGR.Skyline.CollabFixture <BuildingIndex> <ECompanyType 이름>
	static void Apply(const TArray<FString>& Args)
	{
		const int64 Industry = Args.Num() >= 2 ? StaticEnum<ECompanyType>()->GetValueByNameString(Args[1]) : INDEX_NONE;
		if (Args.Num() < 2 || Industry == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineCollabFixture] 사용법: CGR.Skyline.CollabFixture <BuildingIndex> <Game|IT|Electronics|Automobile>"));
			return;
		}
		const int32 BuildingIndex = FCString::Atoi(*Args[0]);

		UGameInstance* GI = nullptr;
		UWorld* GameWorld = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE) && Context.OwningGameInstance)
			{
				GI = Context.OwningGameInstance;
				GameWorld = Context.World();
				break;
			}
		}
		USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
		USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
		FBuildingEntitySaveData* Building = SaveData
			? SaveData->GameData.Buildings.FindByPredicate([BuildingIndex](const FBuildingEntitySaveData& Entry) { return Entry.BuildingIndex == BuildingIndex; })
			: nullptr;
		if (!Building)
		{
			UE_LOG(LogTemp, Warning, TEXT("[SkylineCollabFixture] 세이브에 빌딩 %d 없음"), BuildingIndex);
			return;
		}
		SaveMgr->SuppressSaving();
		if (WarnedSaveMgr.Get() != SaveMgr)
		{
			WarnedSaveMgr = SaveMgr;
			UE_LOG(LogTemp, Warning, TEXT("[SkylineCollabFixture] 빌딩 업종을 메모리에서 바꿨으므로 이 세션의 저장을 끈다(게임 재시작까지)"));
		}
		Building->BuildingData.CompanyType = static_cast<ECompanyType>(Industry);
		// 저장 때 세이브 빌딩 목록은 액터에서 다시 모인다 — 액터 쪽도 같이 바꿔야 되돌아가지 않는다
		UEntityManager* EntityMgr = GameWorld ? GameWorld->GetSubsystem<UEntityManager>() : nullptr;
		ABuildingBaseActor* Actor = EntityMgr ? EntityMgr->GetBuildingByIndex(BuildingIndex) : nullptr;
		if (Actor) Actor->SetCompanyType(static_cast<ECompanyType>(Industry));
		if (USideContentSubsystem* Side = GI->GetSubsystem<USideContentSubsystem>()) Side->OnSideContentChanged.Broadcast();
		const UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
		UE_LOG(LogTemp, Display, TEXT("[SkylineCollabFixture] 빌딩 %d 업종 = %s (액터 %s, 읽기 %d, 소속 %d명)"), BuildingIndex, *Args[1],
			Actor ? TEXT("있음") : TEXT("없음"), EmployeeMgr ? static_cast<int32>(EmployeeMgr->GetCompanyTypeForBuilding(BuildingIndex)) : -1,
			EmployeeMgr ? EmployeeMgr->GetEmployeeCountInBuilding(BuildingIndex) : -1);
	}
};

namespace CGRSkylineFitProbe
{
	static FAutoConsoleCommand CollabFixtureCommand(TEXT("CGR.Skyline.CollabFixture"),
		TEXT("CGR.Skyline.CollabFixture <BuildingIndex> <Industry> — 콜라보 타워 열림 검수용으로 세이브 빌딩 업종을 메모리에서 바꾸고 그 세션의 저장을 끈다(격리 사본 전용)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineCollabFixture::Apply));
	static FAutoConsoleCommand PreviewCommand(TEXT("CGR.Skyline.ClimbPreview"),
		TEXT("CGR.Skyline.ClimbPreview <normal|condition|boss|fail|stress|honest> — 등반 장면을 합성 결과로 멈춘 채 세운다(세이브 무변경, honest = 실제 규칙 숫자)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::Preview));
	static FAutoConsoleCommand ResultPreviewCommand(TEXT("CGR.Skyline.ResultPreview"),
		TEXT("CGR.Skyline.ResultPreview <record|gray|zero|summit|many> — 결과 카드를 합성 결과로 세운다(세이브 무변경)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::ResultPreview));
	static FAutoConsoleCommand RunCommand(TEXT("CGR.Skyline.ClimbRun"),
		TEXT("CGR.Skyline.ClimbRun — [도전하기]와 같은 경로로 실제 등반·재생(격리 세이브 사본 전용)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::Run));
	static FAutoConsoleCommand FinishCommand(TEXT("CGR.Skyline.ClimbFinish"),
		TEXT("CGR.Skyline.ClimbFinish — 앱 백그라운드와 같은 내부 마무리로 재생을 끝낸다(검수 하네스 전용, 플레이어 조작 아님)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::Finish));
	static FAutoConsoleCommand BackCommand(TEXT("CGR.Skyline.ClimbBack"),
		TEXT("CGR.Skyline.ClimbBack — 시스템 뒤로와 같은 처리기(등반 중 = 아무것도 안 함, 결과 = 로비)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::Back));
	static FAutoConsoleCommand JuiceBurstCommand(TEXT("CGR.Skyline.JuiceBurst"),
		TEXT("CGR.Skyline.JuiceBurst [resolve|present] — 멈춘 등반 미리보기 층에 돌파(또는 등장) 처리기를 한 번 돌린다(연출 연속 캡처)"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::JuiceBurst));
	static FAutoConsoleCommand StateCommand(TEXT("CGR.Skyline.ClimbState"),
		TEXT("CGR.Skyline.ClimbState <out.json> — 등반 장면·재생·빌딩 불 상태 기록"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&FSkylineClimbPreviewAccess::State));
}

#endif
