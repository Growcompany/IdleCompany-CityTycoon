#if WITH_EDITOR && !UE_BUILD_SHIPPING

#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UObjectIterator.h"

// 재출시 UI 실행 검증(Tools/RerunUI) ― 화면에 그려진 버튼 한가운데를 실제 Slate 터치로 누른다.
// 핸들러 직접 호출과 달리 위에 덮인 위젯·꺼진 버튼·접힌 칸이면 누르지 못하고 그 이유를 남긴다.
namespace CGRRerunUIRuntime
{
	static bool ClassChainHas(const UClass* Class, const FString& Name)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			if (Class->GetName() == Name) return true;
		}
		return false;
	}

	static void WriteResult(const FString& Owner, const FString& Target, bool bOk, const FString& Reason)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("owner"), Owner);
		Json->SetStringField(TEXT("widget"), Target);
		Json->SetBoolField(TEXT("ok"), bOk);
		Json->SetStringField(TEXT("reason"), Reason);
		FString Text;
		FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Text));
		FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("RerunUI/tap.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Display, TEXT("[RerunUI] Tap %s.%s -> %s %s"), *Owner, *Target, bOk ? TEXT("OK") : TEXT("FAIL"), *Reason);
	}

	static void Tap(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() != 2 || !World || !FSlateApplication::IsInitialized())
		{
			UE_LOG(LogTemp, Error, TEXT("[RerunUI] Usage: CGR.RerunUI.Tap <OwnerClassName> <WidgetName>"));
			return;
		}
		UWidget* Target = nullptr;
		for (TObjectIterator<UUserWidget> It; It; ++It)
		{
			UUserWidget* Owner = *It;
			if (!Owner || Owner->IsTemplate() || Owner->GetWorld() != World || !ClassChainHas(Owner->GetClass(), Args[0])) continue;
			if (!Owner->GetCachedWidget().IsValid() || !Owner->IsVisible()) continue;
			UWidget* Candidate = Owner->GetWidgetFromName(FName(*Args[1]));
			if (Candidate && Candidate->IsVisible() && Candidate->GetCachedGeometry().GetLocalSize().X > 1.0)
			{
				Target = Candidate;
				break;
			}
		}
		if (!Target) { WriteResult(Args[0], Args[1], false, TEXT("no visible widget")); return; }
		if (!Target->GetIsEnabled()) { WriteResult(Args[0], Args[1], false, TEXT("disabled")); return; }
		FSlateApplication& App = FSlateApplication::Get();
		if (App.HasAnyMouseCaptor() || App.GetPressedMouseButtons().Num() != 0) { WriteResult(Args[0], Args[1], false, TEXT("pointer busy")); return; }
		const FGeometry& Geometry = Target->GetCachedGeometry();
		const FVector2D Center = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5);
		TArray<TSharedRef<SWindow>> Windows;
		App.GetAllVisibleWindowsOrdered(Windows);
		const FWidgetPath Path = App.LocateWindowUnderMouse(Center, Windows, false);
		const TSharedPtr<SWidget> SlateWidget = Target->GetCachedWidget();
		if (!SlateWidget.IsValid() || !Path.IsValid() || !Path.ContainsWidget(SlateWidget.Get()))
		{
			WriteResult(Args[0], Args[1], false, TEXT("covered or not hit-testable at its center"));
			return;
		}
		const uint32 User = static_cast<uint32>(App.GetUserIndexForMouse());
		constexpr uint32 Finger = 1;
		App.ProcessTouchStartedEvent(nullptr, FPointerEvent(User, Finger, Center, Center, 1.f, true));
		App.ProcessTouchEndedEvent(FPointerEvent(User, Finger, Center, Center, 1.f, false));
		WriteResult(Args[0], Args[1], true, FString::Printf(TEXT("center=(%.0f,%.0f)"), Center.X, Center.Y));
	}

	static FAutoConsoleCommandWithWorldAndArgs TapCommand(TEXT("CGR.RerunUI.Tap"),
		TEXT("<OwnerClassName> <WidgetName>: touch the center of a visible widget through Slate (result in Saved/RerunUI/tap.json)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Tap));
}

#endif
