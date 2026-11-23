// Fill out your copyright notice in the Description page of Project Settings.

#include "Utils/AuthTokenStore.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

// USE_ANDROID_JNI 는 Android 헤더에만 정의된다 ― 다른 플랫폼에서 미정의 매크로를 #if 에 쓰지 않게 한 번 감싼다
#if PLATFORM_ANDROID
	#define CGR_AUTH_STORE_JNI USE_ANDROID_JNI
#else
	#define CGR_AUTH_STORE_JNI 0
#endif

#if CGR_AUTH_STORE_JNI
#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"
#include "Android/AndroidJavaEnv.h"
#endif

namespace
{
	const TCHAR* const AuthStoreKeyVersion = TEXT("v");
	const TCHAR* const AuthStoreKeyRefreshToken = TEXT("refreshToken");
	const TCHAR* const AuthStoreKeyUid = TEXT("uid");
	const TCHAR* const AuthStoreKeyLastPid = TEXT("lastPid");
	const TCHAR* const AuthStoreKeyProvider = TEXT("provider");
	const TCHAR* const AuthStoreKeyDeletionPending = TEXT("deletionPending");
	const TCHAR* const AuthStoreKeyGuestOrigin = TEXT("guestOrigin");
	const TCHAR* const AuthStoreKeyGuestSince = TEXT("guestSince");
	const TCHAR* const AuthStoreKeySwitch = TEXT("switch");
	const TCHAR* const AuthStoreKeyFromPid = TEXT("fromPid");
	const TCHAR* const AuthStoreKeyToPid = TEXT("toPid");
	const TCHAR* const AuthStoreKeyStage = TEXT("stage");
	const TCHAR* const AuthStoreKeyGeneration = TEXT("generation");
	constexpr int32 AuthStoreFormatVersion = 1;

#if CGR_AUTH_STORE_JNI
	// Java 쪽 이름·시그니처는 CGR_UPL.xml gameActivityClassAdditions 와 같아야 한다
	jmethodID AuthStoreFindMethod(JNIEnv* Env, const char* Name, const char* Signature)
	{
		return Env ? FJavaWrapper::FindMethod(Env, FJavaWrapper::GameActivityClassID, Name, Signature, /*bIsOptional=*/true) : nullptr;
	}

	bool AuthStoreClearJavaException(JNIEnv* Env)
	{
		if (Env && Env->ExceptionCheck())
		{
			Env->ExceptionDescribe();
			Env->ExceptionClear();
			return true;
		}
		return false;
	}

	/** 저장소 문자열을 읽는다. 없으면 빈 문자열 + true, Java 호출이 실패하면 false */
	bool AuthStoreReadPrefs(FString& OutJson)
	{
		OutJson.Reset();
		JNIEnv* Env = FAndroidApplication::GetJavaEnv();
		static jmethodID ReadMethod = nullptr;
		if (!ReadMethod)
		{
			ReadMethod = AuthStoreFindMethod(Env, "AndroidThunkJava_CGRAuthStoreRead", "()Ljava/lang/String;");
		}
		if (!Env || !ReadMethod)
		{
			return false;
		}
		jobject Raw = FJavaWrapper::CallObjectMethod(Env, FJavaWrapper::GameActivityThis, ReadMethod);
		if (AuthStoreClearJavaException(Env) || !Raw)
		{
			return false;
		}
		OutJson = FJavaHelper::FStringFromLocalRef(Env, static_cast<jstring>(Raw));
		return true;
	}

	/** 빈 문자열이면 키를 지운다. commit 1회 */
	bool AuthStoreWritePrefs(const FString& Json)
	{
		JNIEnv* Env = FAndroidApplication::GetJavaEnv();
		static jmethodID WriteMethod = nullptr;
		if (!WriteMethod)
		{
			WriteMethod = AuthStoreFindMethod(Env, "AndroidThunkJava_CGRAuthStoreWrite", "(Ljava/lang/String;)Z");
		}
		if (!Env || !WriteMethod)
		{
			return false;
		}
		const FScopedJavaObject<jstring> JJson = FJavaHelper::ToJavaString(Env, Json);
		const bool bCommitted = FJavaWrapper::CallBooleanMethod(Env, FJavaWrapper::GameActivityThis, WriteMethod, *JJson);
		return !AuthStoreClearJavaException(Env) && bCommitted;
	}
#endif
}

const TCHAR* FAuthTokenStore::WhereName()
{
#if CGR_AUTH_STORE_JNI
	return TEXT("prefs");
#else
	return TEXT("file");
#endif
}

FString FAuthTokenStore::DefaultFilePath()
{
	return FPaths::ProjectSavedDir() / TEXT("Auth") / TEXT("AuthToken.json");
}

bool FAuthTokenStore::Load(FAuthTokenRecord& OutRecord)
{
	OutRecord = FAuthTokenRecord();
#if CGR_AUTH_STORE_JNI
	FString Json;
	if (!AuthStoreReadPrefs(Json))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store load fail where=%s ― SharedPreferences 를 읽지 못했다(CGR_UPL.xml 적용 확인)"), WhereName());
		return false;
	}
	if (!Json.IsEmpty() && !Deserialize(Json, OutRecord))
	{
		OutRecord = FAuthTokenRecord();
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] token store load ok where=%s ― 깨진 레코드는 없음으로 취급"), WhereName());
		return true;
	}
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store load ok where=%s %s"), WhereName(), *DescribeForLog(OutRecord));
	return true;
#else
	return LoadFromFile(DefaultFilePath(), OutRecord);
#endif
}

bool FAuthTokenStore::Save(const FAuthTokenRecord& Record)
{
#if CGR_AUTH_STORE_JNI
	const bool bSaved = AuthStoreWritePrefs(Serialize(Record));
	if (bSaved)
	{
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store save ok where=%s %s"), WhereName(), *DescribeForLog(Record));
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store save fail where=%s"), WhereName());
	}
	return bSaved;
#else
	return SaveToFile(DefaultFilePath(), Record);
#endif
}

bool FAuthTokenStore::Clear()
{
#if CGR_AUTH_STORE_JNI
	const bool bCleared = AuthStoreWritePrefs(FString());
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store clear %s where=%s"), bCleared ? TEXT("ok") : TEXT("fail"), WhereName());
	return bCleared;
#else
	return RemoveFile(DefaultFilePath());
#endif
}

bool FAuthTokenStore::LoadFromFile(const FString& Path, FAuthTokenRecord& OutRecord)
{
	OutRecord = FAuthTokenRecord();
	IFileManager& FileManager = IFileManager::Get();
	if (!FileManager.FileExists(*Path))
	{
		UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store load ok where=file (없음)"));
		return true;
	}
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store load fail where=file ― 파일을 읽지 못했다"));
		return false;
	}
	if (!Deserialize(Json, OutRecord))
	{
		// 깨진 파일은 없음으로 취급한다 ― 같은 기기의 진행은 새 게스트에 재표식된다(설계 §6.1)
		OutRecord = FAuthTokenRecord();
		UE_LOG(LogTemp, Warning, TEXT("[FirebaseAuth] token store load ok where=file ― 깨진 파일은 없음으로 취급"));
		return true;
	}
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store load ok where=file %s"), *DescribeForLog(OutRecord));
	return true;
}

bool FAuthTokenStore::SaveToFile(const FString& Path, const FAuthTokenRecord& Record)
{
	IFileManager& FileManager = IFileManager::Get();
	FileManager.MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);
	// 임시 파일에 다 쓴 뒤 이름을 바꾼다 ― 쓰는 도중 죽어도 옛 레코드나 새 레코드 둘 중 하나만 남는다
	const FString TempPath = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Serialize(Record), *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store save fail where=file ― 임시 파일 쓰기 실패"));
		return false;
	}
	if (!FileManager.Move(*Path, *TempPath, /*Replace=*/true, /*EvenIfReadOnly=*/true))
	{
		FileManager.Delete(*TempPath, false, true, true);
		UE_LOG(LogTemp, Error, TEXT("[FirebaseAuth] token store save fail where=file ― 이름 바꾸기 실패"));
		return false;
	}
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store save ok where=file %s"), *DescribeForLog(Record));
	return true;
}

bool FAuthTokenStore::RemoveFile(const FString& Path)
{
	IFileManager& FileManager = IFileManager::Get();
	const bool bCleared = !FileManager.FileExists(*Path) || FileManager.Delete(*Path, false, true, true);
	UE_LOG(LogTemp, Log, TEXT("[FirebaseAuth] token store clear %s where=file"), bCleared ? TEXT("ok") : TEXT("fail"));
	return bCleared;
}

FString FAuthTokenStore::Serialize(const FAuthTokenRecord& Record)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(AuthStoreKeyVersion, AuthStoreFormatVersion);
	Root->SetStringField(AuthStoreKeyRefreshToken, Record.RefreshToken);
	Root->SetStringField(AuthStoreKeyUid, Record.Uid);
	Root->SetStringField(AuthStoreKeyLastPid, Record.LastPid);
	Root->SetStringField(AuthStoreKeyProvider, Record.Provider);
	Root->SetBoolField(AuthStoreKeyDeletionPending, Record.bDeletionPending);
	Root->SetStringField(AuthStoreKeyGuestOrigin, FAuthRules::LexGuestOrigin(Record.GuestOrigin));
	// int64 ― 세대와 같은 이유로 문자열로 둔다
	Root->SetStringField(AuthStoreKeyGuestSince, FString::Printf(TEXT("%lld"), Record.GuestSinceUnix));
	if (Record.Switch.IsActive())
	{
		const TSharedRef<FJsonObject> Switch = MakeShared<FJsonObject>();
		Switch->SetStringField(AuthStoreKeyFromPid, Record.Switch.FromPid);
		Switch->SetStringField(AuthStoreKeyToPid, Record.Switch.ToPid);
		Switch->SetStringField(AuthStoreKeyStage, FAuthRules::LexSwitchStage(Record.Switch.Stage));
		// 세대는 int64 ― double 정밀도 밖으로 나가지 않게 문자열로 둔다
		Switch->SetStringField(AuthStoreKeyGeneration, FString::Printf(TEXT("%lld"), Record.Switch.Generation));
		Root->SetObjectField(AuthStoreKeySwitch, Switch);
	}

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return Json;
}

bool FAuthTokenStore::Deserialize(const FString& Json, FAuthTokenRecord& OutRecord)
{
	OutRecord = FAuthTokenRecord();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	Root->TryGetStringField(AuthStoreKeyRefreshToken, OutRecord.RefreshToken);
	Root->TryGetStringField(AuthStoreKeyUid, OutRecord.Uid);
	Root->TryGetStringField(AuthStoreKeyLastPid, OutRecord.LastPid);
	Root->TryGetStringField(AuthStoreKeyProvider, OutRecord.Provider);
	Root->TryGetBoolField(AuthStoreKeyDeletionPending, OutRecord.bDeletionPending);
	FString Origin;
	if (Root->TryGetStringField(AuthStoreKeyGuestOrigin, Origin))
	{
		OutRecord.GuestOrigin = FAuthRules::GuestOriginFromString(Origin);
	}
	FString GuestSince;
	if (Root->TryGetStringField(AuthStoreKeyGuestSince, GuestSince) && GuestSince.IsNumeric())
	{
		OutRecord.GuestSinceUnix = FCString::Atoi64(*GuestSince);
	}

	const TSharedPtr<FJsonObject>* Switch = nullptr;
	if (Root->TryGetObjectField(AuthStoreKeySwitch, Switch) && Switch && Switch->IsValid())
	{
		(*Switch)->TryGetStringField(AuthStoreKeyFromPid, OutRecord.Switch.FromPid);
		(*Switch)->TryGetStringField(AuthStoreKeyToPid, OutRecord.Switch.ToPid);
		FString Stage;
		(*Switch)->TryGetStringField(AuthStoreKeyStage, Stage);
		OutRecord.Switch.Stage = FAuthRules::SwitchStageFromString(Stage);
		FString Generation;
		if ((*Switch)->TryGetStringField(AuthStoreKeyGeneration, Generation) && Generation.IsNumeric())
		{
			OutRecord.Switch.Generation = FCString::Atoi64(*Generation);
		}
		// 모르는 단계·대상 없는 기록은 기록이 아니다
		if (!OutRecord.Switch.IsActive())
		{
			OutRecord.Switch = FAuthSwitchRecord();
		}
	}
	return true;
}

FString FAuthTokenStore::DescribeForLog(const FAuthTokenRecord& Record)
{
	FString Text = FString::Printf(TEXT("token=%d lastPid=%s provider=%s"),
		Record.HasToken() ? 1 : 0,
		Record.LastPid.IsEmpty() ? TEXT("-") : *FAuthRules::ShortPid(Record.LastPid),
		Record.Provider.IsEmpty() ? TEXT("-") : *Record.Provider);
	if (Record.GuestOrigin != EAuthGuestOrigin::None)
	{
		Text += FString::Printf(TEXT(" guestOrigin=%s"), FAuthRules::LexGuestOrigin(Record.GuestOrigin));
	}
	if (Record.bDeletionPending)
	{
		Text += TEXT(" deletionPending=1");
	}
	if (Record.Switch.IsActive())
	{
		Text += FString::Printf(TEXT(" switch=%s from=%s to=%s"), FAuthRules::LexSwitchStage(Record.Switch.Stage),
			*FAuthRules::ShortPid(Record.Switch.FromPid), *FAuthRules::ShortPid(Record.Switch.ToPid));
	}
	return Text;
}

#undef CGR_AUTH_STORE_JNI
