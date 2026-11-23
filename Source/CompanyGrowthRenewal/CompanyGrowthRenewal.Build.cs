// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class CompanyGrowthRenewal : ModuleRules
{
	public CompanyGrowthRenewal(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicIncludePaths.AddRange(new string[] { "CompanyGrowthRenewal/Public" });
        PrivateIncludePaths.AddRange(new string[] { "CompanyGrowthRenewal/Private" });

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" , "UMG", "CommonUI", "CommonInput",
            "ProceduralMeshComponent",
            "NavigationSystem",
            "AIModule",
            "ImageWrapper",
            "Niagara",
            "NiagaraUIRenderer",
            // GameplayTags (UI 사운드 / 향후 도메인 통합용)
            "GameplayTags",
            // UDeveloperSettings (CGDevSettings — Project Settings 개발 시작 모드)
            "DeveloperSettings",
            // HTTP/JSON (Firebase REST API)
            "HTTP",
            "Json",
            "JsonUtilities"
        });

		// Slate UI
		PrivateDependencyModuleNames.AddRange(new string[] {"CoreUObject", "Engine", "Slate", "SlateCore", "RHI", "RenderCore", "MoviePlayer" });
		// 모바일 프레임 제한을 화면 박자(FPlatformRHIFramePacer)로 건다
		PrivateDependencyModuleNames.Add("ApplicationCore");
		PrivateDependencyModuleNames.Add("Landscape");
		PrivateDependencyModuleNames.Add("PhysicsCore");

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			// 가챠 공용 틀 저작 헬퍼(GachaFrameAuthoringLibrary) ― 위젯 복제·NamedSlot 저작
			PrivateDependencyModuleNames.Add("UMGEditor");
			PrivateDependencyModuleNames.Add("ImageCore");
			PrivateDependencyModuleNames.Add("Renderer");
			PrivateDependencyModuleNames.AddRange(new string[] { "MovieScene", "MovieSceneTracks" });
			// 애님 그래프 노드 리바인딩 프로브(FunnyRootScaleProbeTests) — 에디터 타겟 한정
			PrivateDependencyModuleNames.AddRange(new string[] { "AnimGraph", "BlueprintGraph", "IKRig", "IKRigEditor", "MaterialEditor" });
		}

		// Android: UPL 로 매니페스트 후처리(WRITE_EXTERNAL_STORAGE maxSdkVersion → 부팅 권한 게이트 회피) + Google ID 토큰 브리지(Gradle 의존성·Java·ProGuard)
		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(ModuleDirectory, "CGR_UPL.xml"));
			// Google ID 토큰 브리지(Platform/GoogleSignInBridge)가 FJavaWrapper(Launch/Public/Android/AndroidJNI.h)로 GameActivity 를 부른다
			PrivateDependencyModuleNames.Add("Launch");
		}

        // Uncomment if you are using online features
        // PrivateDependencyModuleNames.Add("OnlineSubsystem");

        // To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
    }
}
