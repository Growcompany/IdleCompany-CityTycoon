#include "UI/Element/WorldMap/MineStockTrayWidget.h"
#include "Manager/MineManager.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/TableManagerSubsystem.h"
#include "Enum/WidgetType.h"
#include "Table/ResourceInfo.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "CommonTextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"

namespace
{
	constexpr float kMineTrayRefreshSec = 0.5f;
}

namespace MineStockTray
{
	TArray<FMineStockTrayEntry> BuildEntries(const UGameInstance* GI)
	{
		TArray<FMineStockTrayEntry> Result;
		const UMineManager* Mines = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
		if (!Mines)
		{
			return Result;
		}

		TMap<EResourceType, FMineStockTrayEntry> ByResource;
		for (const ECountryType Country : Mines->GetActiveCountries())
		{
			TSet<EResourceType> SeenResources;
			for (const FMineLineState& Line : Mines->GetMineLines(Country))
			{
				if (SeenResources.Contains(Line.Resource)) continue;
				SeenResources.Add(Line.Resource);
				FMineIntakeState Intake;
				if (!Mines->GetIntakeState(Country, Line.Resource, Intake))
				{
					continue;
				}
				FMineStockTrayEntry* Existing = ByResource.Find(Line.Resource);
				if (!Existing)
				{
					FMineStockTrayEntry& Added = ByResource.Add(Line.Resource);
					Added.Resource = Line.Resource;
					Added.Country = Country;
					Added.Stock = Intake.Stock;
					Added.Cap = Intake.Cap;
					Added.RatePerMinute = Intake.bFull ? 0.0f : Intake.RatePerMinute;
					Added.bFull = Intake.bFull;
					continue;
				}
				// 같은 자원을 여러 나라가 캐면 창고는 하나다 ― 속도는 더하고, 한도·대표 나라는 가장 큰 라인을 따른다.
				if (!Intake.bFull)
				{
					Existing->RatePerMinute += Intake.RatePerMinute;
				}
				if (Intake.Cap > Existing->Cap)
				{
					Existing->Cap = Intake.Cap;
					Existing->Country = Country;
				}
				Existing->Stock = FMath::Max(Existing->Stock, Intake.Stock);
				Existing->bFull = Existing->Cap > 0 && Existing->Stock >= Existing->Cap;
			}
		}
		ByResource.GenerateValueArray(Result);
		Result.Sort([](const FMineStockTrayEntry& A, const FMineStockTrayEntry& B)
		{
			return static_cast<uint8>(A.Resource) < static_cast<uint8>(B.Resource);
		});
		return Result;
	}

	FText AmountText(int64 Stock, int64 Cap)
	{
		return FText::Format(NSLOCTEXT("WorldMap", "MineTrayAmount", "{0} / {1}"),
			UGlobalUtilFunctions::AbbreviateNumber(Stock, ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor),
			UGlobalUtilFunctions::AbbreviateNumber(Cap, ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor));
	}

	FText RateText(const FMineStockTrayEntry& Entry)
	{
		if (Entry.bFull)
		{
			return NSLOCTEXT("WorldMap", "MineTrayFull", "가득 참");
		}
		FNumberFormattingOptions Options;
		Options.MaximumFractionalDigits = 1;
		Options.RoundingMode = ERoundingMode::ToZero;
		return FText::Format(NSLOCTEXT("WorldMap", "MineTrayRate", "+{0}/분"), FText::AsNumber(FMath::Max(0.0f, Entry.RatePerMinute), &Options));
	}
}

bool UMineStockTrayEntryWidget::IsShowing(const FMineStockTrayEntry& Entry) const
{
	return bHasAppliedEntry
		&& AppliedEntry.Resource == Entry.Resource
		&& AppliedEntry.Country == Entry.Country
		&& AppliedEntry.Stock == Entry.Stock
		&& AppliedEntry.Cap == Entry.Cap
		&& AppliedEntry.RatePerMinute == Entry.RatePerMinute
		&& AppliedEntry.bFull == Entry.bFull;
}

void UMineStockTrayEntryWidget::ApplyEntry(const FMineStockTrayEntry& Entry, UTexture2D* Icon)
{
	AppliedEntry = Entry;
	bHasAppliedEntry = true;
	Country = Entry.Country;
	Resource = Entry.Resource;
	if (IconImage)
	{
		IconImage->SetBrushResourceObject(Icon);
		IconImage->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (AmountText)
	{
		AmountText->SetText(MineStockTray::AmountText(Entry.Stock, Entry.Cap));
	}
	if (RateText)
	{
		RateText->SetText(MineStockTray::RateText(Entry));
		RateText->SetColorAndOpacity(FSlateColor(Entry.bFull ? FullInk : RateInk));
		RateText->SetVisibility(Entry.bFull ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UMineStockTrayEntryWidget::NativeOnClicked()
{
	Super::NativeOnClicked();
	OnCountryRequested.ExecuteIfBound(Country);
}

void UMineStockTrayWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 패널이 풀에서 재사용되면 칸은 그대로 남아 NativeDestruct 에서 끊긴 바인딩을 다시 잇는다.
	for (UMineStockTrayEntryWidget* Entry : Entries)
	{
		if (Entry)
		{
			Entry->OnCountryRequested.BindUObject(this, &UMineStockTrayWidget::HandleEntryClicked);
		}
	}
	Refresh();
}

void UMineStockTrayWidget::NativeDestruct()
{
	for (UMineStockTrayEntryWidget* Entry : Entries)
	{
		if (Entry)
		{
			Entry->OnCountryRequested.Unbind();
		}
	}
	Super::NativeDestruct();
}

void UMineStockTrayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshElapsed += InDeltaTime;
	if (RefreshElapsed >= kMineTrayRefreshSec)
	{
		RefreshElapsed = 0.f;
		Refresh();
	}
}

void UMineStockTrayWidget::Refresh()
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* Tables = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!EntryBox || !Tables)
	{
		return;
	}
	const TArray<FMineStockTrayEntry> Data = MineStockTray::BuildEntries(GI);

	bool bSameResources = Data.Num() == Entries.Num();
	for (int32 Index = 0; bSameResources && Index < Data.Num(); ++Index)
	{
		bSameResources = Entries[Index] && Entries[Index]->GetResource() == Data[Index].Resource;
	}
	if (!bSameResources)
	{
		EntryBox->ClearChildren();
		Entries.Reset();
		const TSubclassOf<UUserWidget> EntryClass = Tables->GetWidgetClass(EWidgetType::MineStockTrayEntry);
		if (!EntryClass || !EntryClass->IsChildOf(UMineStockTrayEntryWidget::StaticClass()))
		{
			if (!bMissingClassWarned && Data.Num() > 0)
			{
				bMissingClassWarned = true;
				UE_LOG(LogTemp, Warning, TEXT("[MineStockTray] MineStockTrayEntry 위젯 클래스가 DT_WidgetClass 에 없습니다."));
			}
			EntryBox->SetVisibility(ESlateVisibility::Collapsed);
			return;
		}
		for (int32 Index = 0; Index < Data.Num(); ++Index)
		{
			UMineStockTrayEntryWidget* Entry = CreateWidget<UMineStockTrayEntryWidget>(this, EntryClass);
			if (!Entry)
			{
				continue;
			}
			Entry->OnCountryRequested.BindUObject(this, &UMineStockTrayWidget::HandleEntryClicked);
			EntryBox->AddChild(Entry);
			Entries.Add(Entry);
		}
	}

	for (int32 Index = 0; Index < Data.Num() && Index < Entries.Num(); ++Index)
	{
		// 0.5초 갱신마다 오지만 창고 값은 채굴 단위로만 바뀐다 — 같은 값이면 행 조회·문구 포맷을 건너뛴다
		if (Entries[Index]->IsShowing(Data[Index]))
		{
			continue;
		}
		bool bFound = false;
		const FResourceInfo Info = Tables->GetResourceInfo(Data[Index].Resource, bFound);
		Entries[Index]->ApplyEntry(Data[Index], bFound && !Info.Icon.IsNull() ? Info.Icon.LoadSynchronous() : nullptr);
	}
	// 자기 자신을 접으면 틱이 멈춰 다시 나타나지 못한다 ― 안쪽 상자만 접는다.
	EntryBox->SetVisibility(Entries.Num() > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UMineStockTrayWidget::HandleEntryClicked(ECountryType Country)
{
	OnCountryRequested.ExecuteIfBound(Country);
}
