// Fill out your copyright notice in the Description page of Project Settings.

#include "Platform/GoogleSignInBridge.h"

#include "Async/Async.h"

// USE_ANDROID_JNI 는 Android 헤더에만 정의된다 ― 다른 플랫폼에서 미정의 매크로를 #if 에 쓰지 않게 한 번 감싼다
#if PLATFORM_ANDROID
	#define CGR_GOOGLE_SIGNIN_JNI USE_ANDROID_JNI
#else
	#define CGR_GOOGLE_SIGNIN_JNI 0
#endif

#if CGR_GOOGLE_SIGNIN_JNI
#include "Android/AndroidApplication.h"
#include "Android/AndroidJNI.h"
#include "Android/AndroidJavaEnv.h"
#endif

const TCHAR* LexToString(EGoogleIdTokenErrorKind Kind)
{
	switch (Kind)
	{
	case EGoogleIdTokenErrorKind::None:         return TEXT("None");
	case EGoogleIdTokenErrorKind::Cancelled:    return TEXT("Cancelled");
	case EGoogleIdTokenErrorKind::NoCredential: return TEXT("NoCredential");
	case EGoogleIdTokenErrorKind::Unsupported:  return TEXT("Unsupported");
	case EGoogleIdTokenErrorKind::Other:        return TEXT("Other");
	}
	return TEXT("Other");
}

namespace
{
	// 게임 스레드에서만 읽고 쓴다 ― JNI 콜백은 게임 스레드로 넘긴 뒤에만 만진다
	bool bGoogleSignInInFlight = false;
	FGoogleSignInBridge::FOnIdToken GoogleSignInPendingCallback;

	FGoogleIdTokenResult MakeGoogleSignInFailure(EGoogleIdTokenErrorKind Kind, const FString& Message)
	{
		FGoogleIdTokenResult Failure;
		Failure.bOk = false;
		Failure.ErrorKind = Kind;
		Failure.Message = Message;
		return Failure;
	}

	void GoogleSignInFinish(FGoogleIdTokenResult Result)
	{
		check(IsInGameThread());

		if (!bGoogleSignInInFlight)
		{
			UE_LOG(LogTemp, Warning, TEXT("[GoogleSignIn] result ignored — 대기 중인 요청 없음"));
			return;
		}

		// 성공인데 토큰이 비었으면 호출부가 빈 토큰으로 서버를 두드리지 않게 실패로 바꾼다
		if (Result.bOk && Result.IdToken.IsEmpty())
		{
			Result = MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Other, TEXT("platform reported success with an empty id token"));
		}
		if (Result.bOk)
		{
			Result.ErrorKind = EGoogleIdTokenErrorKind::None;
		}
		else
		{
			Result.IdToken.Empty();
			if (Result.ErrorKind == EGoogleIdTokenErrorKind::None)
			{
				Result.ErrorKind = EGoogleIdTokenErrorKind::Other;
			}
		}

		bGoogleSignInInFlight = false;
		FGoogleSignInBridge::FOnIdToken Callback = MoveTemp(GoogleSignInPendingCallback);
		GoogleSignInPendingCallback.Reset();

		if (Result.bOk)
		{
			UE_LOG(LogTemp, Log, TEXT("[GoogleSignIn] id token ok len=%d"), Result.IdToken.Len());
		}
		else if (Result.ErrorKind == EGoogleIdTokenErrorKind::Cancelled)
		{
			UE_LOG(LogTemp, Log, TEXT("[GoogleSignIn] id token cancelled msg=%s"), *Result.Message);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[GoogleSignIn] id token fail kind=%s msg=%s"),
				LexToString(Result.ErrorKind), *Result.Message);
		}

		if (Callback)
		{
			Callback(Result);
		}
	}

#if CGR_GOOGLE_SIGNIN_JNI
	// Java 쪽 CGR_GOOGLE_ERR_* 값과 같아야 한다(CGR_UPL.xml gameActivityClassAdditions)
	EGoogleIdTokenErrorKind GoogleSignInKindFromPlatform(int32 Code)
	{
		switch (Code)
		{
		case 0: return EGoogleIdTokenErrorKind::None;
		case 1: return EGoogleIdTokenErrorKind::Cancelled;
		case 2: return EGoogleIdTokenErrorKind::NoCredential;
		case 3: return EGoogleIdTokenErrorKind::Unsupported;
		default: return EGoogleIdTokenErrorKind::Other;
		}
	}
#endif
}

bool FGoogleSignInBridge::IsRequestInFlight()
{
	return bGoogleSignInInFlight;
}

void FGoogleSignInBridge::RequestIdToken(const FString& ServerClientId, FOnIdToken OnDone)
{
	check(IsInGameThread());

	// 진행 중인 요청의 콜백을 덮어쓰지 않는다 ― 새 요청만 거절한다
	if (bGoogleSignInInFlight)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GoogleSignIn] request rejected — 이전 요청이 아직 진행 중"));
		if (OnDone)
		{
			OnDone(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Other, TEXT("request already in flight")));
		}
		return;
	}

	bGoogleSignInInFlight = true;
	GoogleSignInPendingCallback = MoveTemp(OnDone);

	if (ServerClientId.IsEmpty())
	{
		GoogleSignInFinish(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Other, TEXT("server client id is empty")));
		return;
	}

#if CGR_GOOGLE_SIGNIN_JNI
	JNIEnv* Env = FAndroidApplication::GetJavaEnv();

	// UPL 이 빠진 빌드에서 크래시 대신 Unsupported 로 끝나게 선택 조회로 찾는다
	static jmethodID RequestMethod = nullptr;
	if (Env && !RequestMethod)
	{
		RequestMethod = FJavaWrapper::FindMethod(Env, FJavaWrapper::GameActivityClassID,
			"AndroidThunkJava_CGRRequestGoogleIdToken", "(Ljava/lang/String;)Z", /*bIsOptional=*/true);
	}
	if (!Env || !RequestMethod)
	{
		GoogleSignInFinish(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Unsupported,
			TEXT("GameActivity.AndroidThunkJava_CGRRequestGoogleIdToken not found — CGR_UPL.xml not applied?")));
		return;
	}

	const FScopedJavaObject<jstring> JServerClientId = FJavaHelper::ToJavaString(Env, ServerClientId);
	const bool bDispatched = FJavaWrapper::CallBooleanMethod(Env, FJavaWrapper::GameActivityThis, RequestMethod, *JServerClientId);
	if (Env->ExceptionCheck())
	{
		Env->ExceptionDescribe();
		Env->ExceptionClear();
		GoogleSignInFinish(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Other, TEXT("java exception while dispatching the request")));
		return;
	}
	if (!bDispatched)
	{
		GoogleSignInFinish(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Other, TEXT("java bridge refused the request")));
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[GoogleSignIn] request dispatched — 계정 선택 창 대기"));
#else
	GoogleSignInFinish(MakeGoogleSignInFailure(EGoogleIdTokenErrorKind::Unsupported, TEXT("Credential Manager is Android-only")));
#endif
}

#if CGR_GOOGLE_SIGNIN_JNI
JNI_METHOD void Java_com_epicgames_unreal_GameActivity_nativeCGRGoogleIdTokenResult(
	JNIEnv* Env, jobject /*Thiz*/, jboolean bOk, jstring IdToken, jint ErrorKind, jstring Message)
{
	FGoogleIdTokenResult Result;
	Result.bOk = bOk == JNI_TRUE;
	Result.IdToken = FJavaHelper::FStringFromParam(Env, IdToken);
	Result.ErrorKind = GoogleSignInKindFromPlatform(static_cast<int32>(ErrorKind));
	Result.Message = FJavaHelper::FStringFromParam(Env, Message);

	// Java 콜백 스레드에서 들어온다 ― 대기 상태와 호출부 콜백은 게임 스레드에서만 다룬다
	AsyncTask(ENamedThreads::GameThread, [Delivered = MoveTemp(Result)]() mutable
	{
		GoogleSignInFinish(MoveTemp(Delivered));
	});
}
#endif

#undef CGR_GOOGLE_SIGNIN_JNI
