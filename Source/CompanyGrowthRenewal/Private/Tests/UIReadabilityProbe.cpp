// UI 가독성 실측 — 지금 화면에 실제로 그려진 글자의 실효 크기와 버튼의 터치 영역을 가상 단위(세로 1440 기준)로 잰다.
// 저작값이 아니라 ScaleBox 축소·렌더 변환·스크롤 클립까지 반영된 결과라, 격리 -game 캡처 하네스가 화면마다 콘솔로 부른다.
// 파이썬은 -game 에서 위젯 지오메트리를 못 읽어 C++ 콘솔 명령으로 둔다.
#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Input/HittestGrid.h"
#include "HAL/IConsoleManager.h"
#include "Layout/ArrangedChildren.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Types/ReflectionMetadata.h"
#include "UI/Element/Common/STouchExtentBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace CGRReadabilityProbe
{
	struct FProbeText
	{
		FString Owner;
		FString Text;
		float FontSize = 0.f;
		float EffectivePt = 0.f;
		FLinearColor Ink = FLinearColor::White;
		FBox2D Rect;
	};

	struct FProbeButton
	{
		FString Owner;
		FBox2D Rect;
		FSlateRect Absolute;
		bool bEnabled = true;
		TWeakPtr<SWidget> Widget;
		// 넓힌 터치 테두리(STouchExtentBox)의 투명 버튼 ― 이게 받은 탭도 이 버튼의 탭이다
		TWeakPtr<SWidget> ExtentHit;
		float TouchW = 0.f;
		float TouchH = 0.f;
	};

	struct FProbeContext
	{
		FGeometry RootGeometry;
		float RootScale = 1.f;
		float DPIScale = 1.f;
		FVector2D ViewSize = FVector2D::ZeroVector;
		TArray<FProbeText> Texts;
		TArray<FProbeButton> Buttons;
	};

	// UMG 가 비 Shipping 빌드에서 붙이는 메타데이터 = 위젯 이름과 소속 WBP
	FString OwnerName(const SWidget& Widget)
	{
		const TSharedPtr<FReflectionMetaData> Meta = FReflectionMetaData::GetWidgetOrParentMetaData(&Widget);
		if (!Meta.IsValid()) return Widget.GetTypeAsString();
		const UObject* Asset = Meta->Asset.Get();
		return FString::Printf(TEXT("%s.%s"), Asset ? *Asset->GetName() : TEXT("?"), *Meta->Name.ToString());
	}

	// 절대 좌표 사각형 → 창 기준 가상 단위
	FBox2D ToVirtual(const FProbeContext& Ctx, const FSlateRect& Absolute)
	{
		const FVector2f Min = Ctx.RootGeometry.AbsoluteToLocal(FVector2f(Absolute.Left, Absolute.Top));
		const FVector2f Max = Ctx.RootGeometry.AbsoluteToLocal(FVector2f(Absolute.Right, Absolute.Bottom));
		return FBox2D(FVector2D(Min.X, Min.Y) / Ctx.DPIScale, FVector2D(Max.X, Max.Y) / Ctx.DPIScale);
	}

	bool IsButtonType(const SWidget& Widget)
	{
		static const FName ButtonType(TEXT("SButton"));
		static const FName CommonButtonType(TEXT("SCommonButton"));
		return Widget.GetType() == ButtonType || Widget.GetType() == CommonButtonType;
	}

	const FName TouchExtentType(TEXT("STouchExtentBox"));

	// 버튼을 감싼 터치 확장 패널 ― 버튼 → SBox → STouchExtentBox, 폴더 탭은 → 버튼 위젯 → 마스킹 Overlay → STouchExtentBox 까지 올라간다
	TSharedPtr<STouchExtentBox> FindTouchExtent(const SWidget& Button)
	{
		TSharedPtr<SWidget> Parent = Button.GetParentWidget();
		for (int32 Depth = 0; Parent.IsValid() && Depth < 6; ++Depth, Parent = Parent->GetParentWidget())
		{
			if (Parent->GetType() == TouchExtentType)
			{
				return StaticCastSharedPtr<STouchExtentBox>(Parent);
			}
		}
		return nullptr;
	}

	// 확장 패널 자신의 투명 히트 버튼은 논리 버튼이 아니다 ― 감싼 버튼의 터치 폭에 합산된다
	bool IsExtentHitButton(const SWidget& Button)
	{
		const TSharedPtr<SWidget> Parent = Button.GetParentWidget();
		return Parent.IsValid() && Parent->GetType() == TouchExtentType
			&& StaticCastSharedPtr<STouchExtentBox>(Parent)->GetHitButton().Get() == &Button;
	}

	void Walk(FProbeContext& Ctx, const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, const FSlateRect& Clip, float Opacity)
	{
		FArrangedChildren Arranged(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Arranged);
		for (int32 Index = 0; Index < Arranged.Num(); ++Index)
		{
			const FArrangedWidget& Child = Arranged[Index];
			const TSharedRef<SWidget>& ChildWidget = Child.Widget;
			const float ChildOpacity = Opacity * ChildWidget->GetRenderOpacity();
			if (ChildOpacity <= 0.02f) continue;

			const FSlateRect Bounds = Child.Geometry.GetRenderBoundingRect();
			const FSlateRect Visible = Bounds.IntersectionWith(Clip);
			if (Visible.GetArea() <= 1.f) continue;
			const FSlateRect ChildClip = ChildWidget->GetClipping() == EWidgetClipping::Inherit ? Clip : Visible;

			static const FName TextType(TEXT("STextBlock"));
			if (ChildWidget->GetType() == TextType)
			{
				const STextBlock& Text = static_cast<const STextBlock&>(ChildWidget.Get());
				const FString String = Text.GetText().ToString().TrimStartAndEnd();
				if (!String.IsEmpty())
				{
					FProbeText& Entry = Ctx.Texts.AddDefaulted_GetRef();
					Entry.Owner = OwnerName(ChildWidget.Get());
					Entry.Text = String.Left(48).Replace(TEXT("\n"), TEXT(" "));
					Entry.FontSize = Text.GetFont().Size;
					const float GeometryScale = Child.Geometry.GetAccumulatedRenderTransform().GetMatrix().GetScale().GetVector().X;
					Entry.EffectivePt = Entry.FontSize * GeometryScale / (Ctx.RootScale * Ctx.DPIScale);
					Entry.Ink = Text.GetColorAndOpacity().GetSpecifiedColor();
					Entry.Rect = ToVirtual(Ctx, Visible);
				}
			}
			else if (IsButtonType(ChildWidget.Get()) && !IsExtentHitButton(ChildWidget.Get()))
			{
				FProbeButton& Entry = Ctx.Buttons.AddDefaulted_GetRef();
				Entry.Owner = OwnerName(ChildWidget.Get());
				Entry.Rect = ToVirtual(Ctx, Bounds);
				Entry.Absolute = Bounds;
				Entry.bEnabled = ChildWidget->IsEnabled();
				Entry.Widget = ChildWidget;
				if (const TSharedPtr<STouchExtentBox> Extent = FindTouchExtent(ChildWidget.Get()))
				{
					Entry.ExtentHit = Extent->GetHitButton();
				}
			}
			Walk(Ctx, ChildWidget, Child.Geometry, ChildClip, ChildOpacity);
		}
	}

	// 실제 Slate 히트 테스트로 잰 터치 폭 ― 중심을 지나는 가로·세로 선 위에서 이 버튼이 탭을 받는 연속 구간의 길이.
	// 겹쳐 그려진 이웃·스크롤 클립·넓힌 터치 테두리가 모두 반영된다(사각형 크기와 다를 수 있다)
	void MeasureTouch(const FProbeContext& Ctx, const TSharedRef<SWindow>& Window, FProbeButton& Button)
	{
		const TSharedPtr<SWidget> Widget = Button.Widget.Pin();
		if (!Widget.IsValid()) return;
		const TSharedPtr<SWidget> ExtentHit = Button.ExtentHit.Pin();
		const float PxPerVirtual = Ctx.RootScale * Ctx.DPIScale;
		const float Step = 2.f * PxPerVirtual;
		const float Reach = 100.f * PxPerVirtual;
		const FSlateRect WindowRect = Ctx.RootGeometry.GetRenderBoundingRect();
		const FVector2f Center = FVector2f(Button.Absolute.GetCenter());

		// 창의 히트 그리드 = 실제 입력 라우팅이 쓰는 것과 같은 판정(마지막으로 그려진 프레임 기준)
		FHittestGrid& Grid = Window->GetHittestGrid();
		auto IsHit = [&](const FVector2f& Point)
		{
			const TArray<FWidgetAndPointer> Path = Grid.GetBubblePath(Point, 0.f, false, 0);
			for (const FWidgetAndPointer& Entry : Path)
			{
				const SWidget* Hit = &Entry.Widget.Get();
				if (Hit == Widget.Get() || (ExtentHit.IsValid() && Hit == ExtentHit.Get())) return true;
			}
			return false;
		};
		// Axis 0 = 가로, 1 = 세로. 중심에서 양쪽으로 걸으며 끊기는 곳까지 센다
		auto Span = [&](int32 Axis)
		{
			if (!IsHit(Center)) return 0.f;
			const float Lo = Axis == 0 ? FMath::Max(WindowRect.Left, Button.Absolute.Left - Reach) : FMath::Max(WindowRect.Top, Button.Absolute.Top - Reach);
			const float Hi = Axis == 0 ? FMath::Min(WindowRect.Right, Button.Absolute.Right + Reach) : FMath::Min(WindowRect.Bottom, Button.Absolute.Bottom + Reach);
			const float C = Axis == 0 ? Center.X : Center.Y;
			auto At = [&](float V) { return Axis == 0 ? FVector2f(V, Center.Y) : FVector2f(Center.X, V); };
			float Min = C, Max = C;
			for (float V = C - Step; V >= Lo && IsHit(At(V)); V -= Step) Min = V;
			for (float V = C + Step; V <= Hi && IsHit(At(V)); V += Step) Max = V;
			return (Max - Min + Step) / PxPerVirtual;
		};
		Button.TouchW = Span(0);
		Button.TouchH = Span(1);
	}

	TSharedRef<FJsonObject> RectJson(const FBox2D& Rect)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), FMath::RoundToFloat(Rect.Min.X * 10.f) / 10.f);
		Json->SetNumberField(TEXT("y"), FMath::RoundToFloat(Rect.Min.Y * 10.f) / 10.f);
		Json->SetNumberField(TEXT("w"), FMath::RoundToFloat((Rect.Max.X - Rect.Min.X) * 10.f) / 10.f);
		Json->SetNumberField(TEXT("h"), FMath::RoundToFloat((Rect.Max.Y - Rect.Min.Y) * 10.f) / 10.f);
		return Json;
	}

	void Run(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1 || !World || !GEngine || !GEngine->GameViewport)
		{
			UE_LOG(LogTemp, Error, TEXT("[ReadabilityProbe] Usage: CGR.UI.ReadabilityProbe <out.json> [label] (game world required)"));
			return;
		}
		const TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow();
		if (!Window.IsValid())
		{
			UE_LOG(LogTemp, Error, TEXT("[ReadabilityProbe] No game window"));
			return;
		}

		FProbeContext Ctx;
		Ctx.RootGeometry = Window->GetWindowGeometryInScreen();
		Ctx.RootScale = Ctx.RootGeometry.GetAccumulatedRenderTransform().GetMatrix().GetScale().GetVector().X;
		Ctx.DPIScale = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(World));
		const FVector2f WindowSize = Ctx.RootGeometry.GetLocalSize();
		Ctx.ViewSize = FVector2D(WindowSize.X, WindowSize.Y) / Ctx.DPIScale;
		const FSlateRect WindowRect = Ctx.RootGeometry.GetRenderBoundingRect();
		Walk(Ctx, Window.ToSharedRef(), Ctx.RootGeometry, WindowRect, 1.f);
		for (FProbeButton& Button : Ctx.Buttons)
		{
			MeasureTouch(Ctx, Window.ToSharedRef(), Button);
		}

		// 터치 영역이 겹치는 버튼 쌍 — 넓힌 히트가 이웃을 가리는지(겹친 쪽에서 위에 그려진 버튼이 이긴다)
		TArray<TSharedPtr<FJsonValue>> Overlaps;
		for (int32 A = 0; A < Ctx.Buttons.Num(); ++A)
		{
			for (int32 B = A + 1; B < Ctx.Buttons.Num(); ++B)
			{
				const FBox2D& RA = Ctx.Buttons[A].Rect;
				const FBox2D& RB = Ctx.Buttons[B].Rect;
				const bool bNested = RA.IsInside(RB) || RB.IsInside(RA);
				const float OverlapW = FMath::Min(RA.Max.X, RB.Max.X) - FMath::Max(RA.Min.X, RB.Min.X);
				const float OverlapH = FMath::Min(RA.Max.Y, RB.Max.Y) - FMath::Max(RA.Min.Y, RB.Min.Y);
				if (bNested || OverlapW <= 2.f || OverlapH <= 2.f) continue;
				TSharedRef<FJsonObject> Pair = MakeShared<FJsonObject>();
				Pair->SetStringField(TEXT("a"), Ctx.Buttons[A].Owner);
				Pair->SetStringField(TEXT("b"), Ctx.Buttons[B].Owner);
				Pair->SetNumberField(TEXT("w"), OverlapW);
				Pair->SetNumberField(TEXT("h"), OverlapH);
				Overlaps.Add(MakeShared<FJsonValueObject>(Pair));
			}
		}

		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetStringField(TEXT("label"), Args.Num() > 1 ? Args[1] : TEXT(""));
		Report->SetNumberField(TEXT("dpi_scale"), Ctx.DPIScale);
		Report->SetNumberField(TEXT("view_w"), Ctx.ViewSize.X);
		Report->SetNumberField(TEXT("view_h"), Ctx.ViewSize.Y);

		TArray<TSharedPtr<FJsonValue>> TextArray;
		int32 Below24 = 0, Below28 = 0;
		for (const FProbeText& Text : Ctx.Texts)
		{
			TSharedRef<FJsonObject> Json = RectJson(Text.Rect);
			Json->SetStringField(TEXT("owner"), Text.Owner);
			Json->SetStringField(TEXT("text"), Text.Text);
			Json->SetNumberField(TEXT("size"), Text.FontSize);
			Json->SetNumberField(TEXT("pt"), FMath::RoundToFloat(Text.EffectivePt * 10.f) / 10.f);
			Json->SetStringField(TEXT("ink"), Text.Ink.ToFColorSRGB().ToHex().Left(6));
			TextArray.Add(MakeShared<FJsonValueObject>(Json));
			Below24 += Text.EffectivePt < 23.95f ? 1 : 0;
			Below28 += Text.EffectivePt < 27.95f ? 1 : 0;
		}
		TArray<TSharedPtr<FJsonValue>> ButtonArray;
		int32 SmallTouch = 0, SmallHit = 0;
		for (const FProbeButton& Button : Ctx.Buttons)
		{
			TSharedRef<FJsonObject> Json = RectJson(Button.Rect);
			const float MinSide = FMath::Min(Button.Rect.Max.X - Button.Rect.Min.X, Button.Rect.Max.Y - Button.Rect.Min.Y);
			const float TouchMin = FMath::Min(Button.TouchW, Button.TouchH);
			Json->SetStringField(TEXT("owner"), Button.Owner);
			Json->SetBoolField(TEXT("enabled"), Button.bEnabled);
			Json->SetNumberField(TEXT("min_side"), FMath::RoundToFloat(MinSide * 10.f) / 10.f);
			Json->SetNumberField(TEXT("touch_w"), FMath::RoundToFloat(Button.TouchW * 10.f) / 10.f);
			Json->SetNumberField(TEXT("touch_h"), FMath::RoundToFloat(Button.TouchH * 10.f) / 10.f);
			Json->SetBoolField(TEXT("touch_extended"), Button.ExtentHit.IsValid());
			ButtonArray.Add(MakeShared<FJsonValueObject>(Json));
			SmallTouch += MinSide < 141.f ? 1 : 0;
			SmallHit += TouchMin < 141.f ? 1 : 0;
		}
		Report->SetNumberField(TEXT("text_count"), Ctx.Texts.Num());
		Report->SetNumberField(TEXT("text_below_24pt"), Below24);
		Report->SetNumberField(TEXT("text_below_28pt"), Below28);
		Report->SetNumberField(TEXT("button_count"), Ctx.Buttons.Num());
		Report->SetNumberField(TEXT("button_touch_below_141"), SmallTouch);
		Report->SetNumberField(TEXT("button_hit_below_141"), SmallHit);
		Report->SetArrayField(TEXT("texts"), TextArray);
		Report->SetArrayField(TEXT("buttons"), ButtonArray);
		Report->SetArrayField(TEXT("button_overlaps"), Overlaps);

		FString Output;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
		FJsonSerializer::Serialize(Report, Writer);
		const FString OutFile = Args[0].TrimQuotes();
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutFile), true);
		FFileHelper::SaveStringToFile(Output, *OutFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Display, TEXT("[ReadabilityProbe] %s: texts=%d (<24pt %d, <28pt %d) buttons=%d (<141 rect %d, hit %d) overlaps=%d -> %s"),
			*(Args.Num() > 1 ? Args[1] : FString()), Ctx.Texts.Num(), Below24, Below28, Ctx.Buttons.Num(), SmallTouch, SmallHit, Overlaps.Num(), *OutFile);
	}

	static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("CGR.UI.ReadabilityProbe"),
		TEXT("CGR.UI.ReadabilityProbe <out.json> [label] — 현재 화면 글자의 실효 pt(축소 반영)와 버튼 사각형·실제 히트 테스트 터치 폭(가상 단위)·겹침을 JSON 으로 남긴다"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}

#endif
