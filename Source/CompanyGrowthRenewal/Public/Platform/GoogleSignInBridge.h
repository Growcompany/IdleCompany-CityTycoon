// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

/** Google ID 토큰 요청 실패 분류 ― 호출부가 안내 문구를 고르는 기준(설계서 §3.4) */
enum class EGoogleIdTokenErrorKind : uint8
{
	None,
	/** 사용자가 계정 선택 창을 닫았다 ― 아무 안내도 하지 않는다 */
	Cancelled,
	/** 기기에 고를 수 있는 Google 계정이 없다 */
	NoCredential,
	/** 이 플랫폼·기기에서 Credential Manager 를 쓸 수 없다(Android 외 플랫폼 포함) */
	Unsupported,
	/** 설정 오류·서비스 오류·중복 요청 등 나머지 ― Message 로 원인을 본다 */
	Other,
};

COMPANYGROWTHRENEWAL_API const TCHAR* LexToString(EGoogleIdTokenErrorKind Kind);

struct COMPANYGROWTHRENEWAL_API FGoogleIdTokenResult
{
	bool bOk = false;

	/** Google 이 발급한 ID 토큰(JWT). 로그에는 길이만 남긴다 */
	FString IdToken;

	EGoogleIdTokenErrorKind ErrorKind = EGoogleIdTokenErrorKind::None;

	/** 진단용 원문(예외 타입 + 메시지). 토큰은 들어가지 않는다 */
	FString Message;
};

/**
 * Android Credential Manager 의 "Sign in with Google" 로 Google ID 토큰을 받는다(설계서 §3.8).
 * Java 쪽 구현은 CGR_UPL.xml 이 GameActivity 에 넣는다. Android 외 플랫폼은 Unsupported 로 즉시 끝난다.
 * 게임 스레드 전용. 동시에 하나만 진행하며, 진행 중에 또 부르면 Other 로 즉시 거절한다.
 */
class COMPANYGROWTHRENEWAL_API FGoogleSignInBridge
{
public:
	using FOnIdToken = TFunction<void(const FGoogleIdTokenResult&)>;

	/**
	 * 계정 선택 창을 띄워 ID 토큰을 요청한다.
	 * @param ServerClientId  토큰의 aud 가 될 웹 OAuth 클라이언트 ID(Firebase Google 제공자의 웹 SDK 구성 값)
	 * @param OnDone          게임 스레드에서 정확히 한 번 불린다. 요청을 시작하지 못하면 이 호출 안에서 바로 불린다
	 */
	static void RequestIdToken(const FString& ServerClientId, FOnIdToken OnDone);

	static bool IsRequestInFlight();
};
